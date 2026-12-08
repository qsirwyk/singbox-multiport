#include "probe.h"

#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <ws2tcpip.h>

#include <cmath>
#include <cstdlib>
#include <memory>
#include <vector>

#include "json.h"
#include "util.h"

namespace probe {

namespace {

std::string localProxyHost(const std::string& host) {
    return (host.empty() || host == "0.0.0.0" || host == "::") ? "127.0.0.1" : host;
}

std::string quotePowerShell(const std::string& arg) {
    std::wstring quoted = L"'";
    for (wchar_t c : util::toWide(arg)) {
        if (c == L'\'' || (c >= L'\u2018' && c <= L'\u201b')) quoted += c;
        quoted += c;
    }
    quoted += L'\'';
    return util::toUtf8(quoted);
}

bool connectWithTimeout(SOCKET s, const sockaddr* addr, int addrLen, int timeoutMs) {
    u_long nb = 1;
    ioctlsocket(s, FIONBIO, &nb);
    int rc = connect(s, addr, addrLen);
    if (rc == 0) {
        nb = 0;
        ioctlsocket(s, FIONBIO, &nb);
        return true;
    }
    if (WSAGetLastError() != WSAEWOULDBLOCK) return false;

    fd_set wr, ex;
    FD_ZERO(&wr);
    FD_ZERO(&ex);
    FD_SET(s, &wr);
    FD_SET(s, &ex);
    timeval tv = {timeoutMs / 1000, (timeoutMs % 1000) * 1000};
    rc = select(0, nullptr, &wr, &ex, &tv);
    if (rc <= 0 || FD_ISSET(s, &ex)) return false;

    int err = 0;
    int len = sizeof(err);
    if (getsockopt(s, SOL_SOCKET, SO_ERROR, (char*)&err, &len) != 0 || err != 0) return false;

    nb = 0;
    ioctlsocket(s, FIONBIO, &nb);
    return true;
}

/** 经本地代理执行一次轻量 HTTP/HTTPS GET（WinHTTP，支持代理认证） */
bool httpGetViaProxy(const std::string& host, int port, const std::string& url, const Auth& auth,
                     int timeoutMs, int& outStatus, std::string& outBody, std::string& outErr) {
    outStatus = 0;
    outBody.clear();
    outErr.clear();

    const std::wstring wurl = util::toWide(url);
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256] = {};
    wchar_t pathBuf[2048] = {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = (DWORD)(sizeof(hostBuf) / sizeof(hostBuf[0]));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = (DWORD)(sizeof(pathBuf) / sizeof(pathBuf[0]));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.dwHostNameLength == 0 ||
        (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS)) {
        outErr = "地址格式无效";
        return false;
    }

    const std::string ph = localProxyHost(host);
    const bool v6 = ph.find(':') != std::string::npos;
    const std::wstring wproxy = util::toWide((v6 ? "[" + ph + "]" : ph) + ":" + std::to_string(port));

    using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    const HttpHandle session(WinHttpOpen(L"singbox-multiport-gui/1.0",
                                         WINHTTP_ACCESS_TYPE_NAMED_PROXY, wproxy.c_str(),
                                         WINHTTP_NO_PROXY_BYPASS, 0),
                             WinHttpCloseHandle);
    if (!session) {
        outErr = "初始化 WinHTTP 失败";
        return false;
    }
    WinHttpSetTimeouts(session.get(), timeoutMs, timeoutMs, timeoutMs, timeoutMs);

    const HttpHandle connection(WinHttpConnect(session.get(), hostBuf, uc.nPort, 0),
                                WinHttpCloseHandle);
    if (!connection) {
        outErr = "连不上本地代理";
        return false;
    }
    const DWORD reqFlags =
        (uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) | WINHTTP_FLAG_REFRESH;
    const std::wstring reqPath = uc.dwUrlPathLength > 0 ? std::wstring(pathBuf) : L"/";
    const HttpHandle request(WinHttpOpenRequest(connection.get(), L"GET", reqPath.c_str(), nullptr,
                                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                reqFlags),
                             WinHttpCloseHandle);
    if (!request) {
        outErr = "创建请求失败";
        return false;
    }
    if (!auth.empty()) {
        const std::wstring wuser = util::toWide(auth.username);
        const std::wstring wpass = util::toWide(auth.password);
        WinHttpSetCredentials(request.get(), WINHTTP_AUTH_TARGET_PROXY, WINHTTP_AUTH_SCHEME_BASIC,
                              wuser.c_str(), wpass.c_str(), nullptr);
    }
    if (!WinHttpSendRequest(request.get(), L"Accept: application/json\r\n", (DWORD)-1,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        const DWORD err = GetLastError();
        outErr = (err == ERROR_WINHTTP_TIMEOUT) ? "超时" : "代理请求失败";
        return false;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                             WINHTTP_NO_HEADER_INDEX)) {
        outErr = "读取状态码失败";
        return false;
    }
    outStatus = (int)status;

    constexpr size_t maxResponseBytes = 256 * 1024;
    char buffer[4096];
    DWORD count = 0;
    do {
        if (!WinHttpReadData(request.get(), buffer, sizeof(buffer), &count) ||
            outBody.size() + count > maxResponseBytes) {
            outErr = "读取响应失败";
            return false;
        }
        outBody.append(buffer, count);
    } while (count != 0);
    return true;
}

bool probeIpPure(const std::string& host, int port, const Auth& auth, int timeoutMs, ProbeResult& r,
                 std::string& errOut) {
    int status = 0;
    std::string body, err;
    if (!httpGetViaProxy(host, port, "https://my.ippure.com/v1/info", auth, timeoutMs, status, body,
                         err)) {
        errOut = "IPPure: " + err;
        return false;
    }
    if (status != 200) {
        errOut = "IPPure: HTTP " + std::to_string(status);
        return false;
    }
    js::Value j;
    std::string jerr;
    if (!js::parse(util::trim(body), j, jerr) || !j.isObj()) {
        errOut = "IPPure: JSON 解析失败";
        return false;
    }
    const std::string ip = j.str("ip");
    if (ip.empty()) {
        errOut = "IPPure: 未返回 IP";
        return false;
    }
    r.ok = true;
    r.ip = ip;
    r.countryCode = j.str("countryCode");
    r.city = j.str("city");
    r.quality.status = IpQuality::Status::Available;
    r.quality.source = "ippure";
    r.quality.asn = j.integer("asn");
    r.quality.org = j.str("asOrganization");
    if (const auto* v = j.find("isResidential"); v && v->isBool())
        r.quality.type = v->asBool() ? IpQuality::Type::Residential : IpQuality::Type::Datacenter;
    if (const auto* v = j.find("isBroadcast"); v && v->isBool())
        r.quality.broadcast = v->asBool();
    if (const auto* v = j.find("fraudScore"); v && v->isNum() && v->asNum() >= 0 && v->asNum() <= 100)
        r.quality.fraudScore = (int)std::round(v->asNum());
    return true;
}

}  // namespace

bool init() {
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
}

void shutdown() { WSACleanup(); }

std::string canonicalIp(const std::string& ip) {
    if (ip.find('\0') != std::string::npos) return {};
    in_addr ipv4 = {};
    in6_addr ipv6 = {};
    char address[INET6_ADDRSTRLEN] = {};
    if (InetPtonA(AF_INET, ip.c_str(), &ipv4) == 1 &&
        InetNtopA(AF_INET, &ipv4, address, sizeof(address))) return address;
    if (InetPtonA(AF_INET6, ip.c_str(), &ipv6) == 1 &&
        InetNtopA(AF_INET6, &ipv6, address, sizeof(address))) return address;
    return {};
}

std::string curlCommand(const Entry& entry, const std::string& url) {
    const util::Uri target = util::parseUri(url);
    const std::string host = localProxyHost(entry.listen);
    in_addr addr = {};
    if (!target.ok || target.scheme != "http" || url.find_first_of("\r\n\"") != std::string::npos ||
        entry.port < 1 || entry.port > 65535 || InetPtonA(AF_INET, host.c_str(), &addr) != 1)
        return {};

    std::string cmd = "curl.exe -x " +
                      quotePowerShell("http://" + host + ":" + std::to_string(entry.port));
    if (!entry.auth.empty())
        cmd += " --proxy-header 'Proxy-Authorization: Basic " +
               util::base64Encode(entry.auth.username + ":" + entry.auth.password) + "'";
    return cmd + " " + quotePowerShell(url);
}

ProbeResult one(const std::string& host, int port, const std::string& url, const Auth& auth,
                int timeoutMs) {
    ProbeResult r;
    r.done = true;
    if (timeoutMs <= 0) timeoutMs = 8000;

    const ULONGLONG t0 = GetTickCount64();
    auto elapsed = [&]() { return std::max(1, (int)(GetTickCount64() - t0)); };

    // 1. 优先 IPPure（一次请求拿到出口 IP、地区、住宅/机房、原生/广播与欺诈分）
    std::string ipPureErr;
    if (probeIpPure(host, port, auth, std::min(timeoutMs, 6000), r, ipPureErr)) {
        r.ms = elapsed();
        return r;
    }

    // 2. IPPure 失败时回退到备用接口（默认 ip-api.com，兼容用户自定义 http/https 接口）
    std::string fallbackUrl = url;
    if (fallbackUrl == "http://ip-api.com/json/?fields=status,message,country,countryCode,city,query")
        fallbackUrl =
            "http://ip-api.com/json/?fields=status,message,country,countryCode,city,isp,as,hosting,query";

    int status = 0;
    std::string body, fbErr;
    if (!httpGetViaProxy(host, port, fallbackUrl, auth, timeoutMs, status, body, fbErr)) {
        r.ms = elapsed();
        r.error = ipPureErr + "；备用接口: " + fbErr;
        return r;
    }
    r.ms = elapsed();
    if (status != 200) {
        r.error = "代理返回 HTTP " + std::to_string(status);
        return r;
    }

    js::Value j;
    std::string jerr;
    if (!js::parse(util::trim(body), j, jerr) || !j.isObj()) {
        r.ok = true;
        std::string t = util::trim(body);
        r.ip = t.size() > 60 ? t.substr(0, 60) : t;
        return r;
    }
    const std::string st = j.str("status");
    if (!st.empty() && st != "success") {
        r.error = "探测接口返回：" + j.str("message", st);
        return r;
    }
    r.ok = true;
    r.ip = j.str("query", j.str("ip", j.str("origin")));
    r.countryCode = j.str("countryCode");
    r.city = j.str("city");
    r.quality.status = IpQuality::Status::Available;
    r.quality.source = "ip-api";
    r.quality.org = j.str("isp");
    const std::string asStr = j.str("as");
    if (asStr.size() > 2 && (asStr[0] == 'A' || asStr[0] == 'a') &&
        (asStr[1] == 'S' || asStr[1] == 's')) {
        r.quality.asn = atoi(asStr.c_str() + 2);
    }
    if (const auto* v = j.find("hosting"); v && v->isBool())
        r.quality.type = v->asBool() ? IpQuality::Type::Datacenter : IpQuality::Type::Residential;
    return r;
}

SpeedResult speedOne(const std::string& host, int port, const std::string& url, const Auth& auth,
                     int timeoutMs) {
    SpeedResult r;
    r.done = true;
    if (timeoutMs <= 0) timeoutMs = 5000;

    util::Uri target = util::parseUri(url);
    if (!target.ok || target.scheme != "http") {
        r.error = "测速地址必须是 http://";
        return r;
    }

    const ULONGLONG t0 = GetTickCount64();
    auto elapsed = [&]() { return (int)(GetTickCount64() - t0); };

    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        r.error = "创建 socket 失败";
        r.ms = elapsed();
        return r;
    }

    sockaddr_in addr = {};
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    const std::string h = localProxyHost(host);
    if (InetPtonA(AF_INET, h.c_str(), &addr.sin_addr) != 1) {
        closesocket(s);
        r.error = "本地地址非法：" + h;
        r.ms = elapsed();
        return r;
    }

    if (!connectWithTimeout(s, (sockaddr*)&addr, sizeof(addr), timeoutMs)) {
        closesocket(s);
        r.error = "连不上本地端口";
        r.ms = elapsed();
        return r;
    }

    DWORD tv = (DWORD)timeoutMs;
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof(tv));

    std::string hostHeader = target.host;
    if (target.port && target.port != 80) hostHeader += ":" + std::to_string(target.port);
    std::string req = "GET " + url + " HTTP/1.1\r\n";
    req += "Host: " + hostHeader + "\r\n";
    req += "User-Agent: singbox-multiport-gui/1.0\r\n";
    req += "Accept: */*\r\n";
    req += "Proxy-Connection: close\r\n";
    req += "Connection: close\r\n";
    if (!auth.empty())
        req += "Proxy-Authorization: Basic " +
               util::base64Encode(auth.username + ":" + auth.password) + "\r\n";
    req += "\r\n";

    // 本地回环建连完成后开始计时，收到 HTTP 响应头立刻停表，避免计入本机建连与 FIN 关闭耗时
    const ULONGLONG tReq = GetTickCount64();
    auto reqElapsed = [&]() { return (int)(GetTickCount64() - tReq); };

    int sent = 0;
    while (sent < (int)req.size()) {
        int n = send(s, req.data() + sent, (int)req.size() - sent, 0);
        if (n <= 0) {
            closesocket(s);
            r.error = "发送失败";
            r.ms = reqElapsed();
            return r;
        }
        sent += n;
    }

    std::string raw;
    char buf[1024];
    while (true) {
        int n = recv(s, buf, sizeof(buf), 0);
        if (n > 0) {
            raw.append(buf, n);
            if (raw.find("\r\n\r\n") != std::string::npos || raw.size() > 16 * 1024) break;
            continue;
        }
        if (n == 0) break;
        if (WSAGetLastError() == WSAETIMEDOUT) {
            closesocket(s);
            r.error = "超时";
            r.ms = reqElapsed();
            return r;
        }
        break;
    }
    r.ms = std::max(1, reqElapsed());
    closesocket(s);

    if (raw.empty()) {
        r.error = "无响应";
        return r;
    }
    size_t eol = raw.find("\r\n");
    std::string statusLine = eol == std::string::npos ? raw : raw.substr(0, eol);
    int status = 0;
    size_t sp = statusLine.find(' ');
    if (sp != std::string::npos) status = atoi(statusLine.c_str() + sp + 1);
    if (status >= 200 && status < 400) {
        r.ok = true;
        return r;
    }
    r.error = status > 0 ? ("HTTP " + std::to_string(status)) : "响应异常";
    return r;
}

SpeedResult tcpPingOne(const std::string& host, int port, int timeoutMs) {
    SpeedResult r;
    r.done = true;
    if (timeoutMs <= 0) timeoutMs = 4000;
    if (host.empty() || port < 1 || port > 65535) {
        r.error = "节点地址或端口无效";
        return r;
    }

    addrinfo hints = {};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_protocol = IPPROTO_TCP;
    addrinfo* res = nullptr;
    const std::string portStr = std::to_string(port);
    if (getaddrinfo(host.c_str(), portStr.c_str(), &hints, &res) != 0 || !res) {
        r.error = "域名解析失败";
        return r;
    }

    bool connected = false;
    for (addrinfo* ai = res; ai != nullptr; ai = ai->ai_next) {
        SOCKET s = socket(ai->ai_family, ai->ai_socktype, ai->ai_protocol);
        if (s == INVALID_SOCKET) continue;
        // DNS 解析完成后才开始计时，只测纯 TCP 三次握手 RTT
        const ULONGLONG t0 = GetTickCount64();
        if (connectWithTimeout(s, ai->ai_addr, (int)ai->ai_addrlen, timeoutMs)) {
            r.ms = std::max(1, (int)(GetTickCount64() - t0));
            r.ok = true;
            connected = true;
            closesocket(s);
            break;
        }
        closesocket(s);
    }
    freeaddrinfo(res);
    if (!connected) r.error = "TCP 连接超时或被拒绝";
    return r;
}

DownloadSpeedResult downloadSpeedOne(
    const std::string& host, int port, const std::string& url, const Auth& auth, int maxDurationMs,
    const std::atomic<bool>* stopFlag,
    const std::function<void(double currentMBps, double peakMBps, size_t bytes)>& onProgress) {
    DownloadSpeedResult r;
    r.done = true;
    if (maxDurationMs < 2000) maxDurationMs = 6000;

    const std::wstring wurl = util::toWide(url);
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    wchar_t hostBuf[256] = {};
    wchar_t pathBuf[2048] = {};
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = (DWORD)(sizeof(hostBuf) / sizeof(hostBuf[0]));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = (DWORD)(sizeof(pathBuf) / sizeof(pathBuf[0]));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.dwHostNameLength == 0 ||
        (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS)) {
        r.error = "测速地址格式无效";
        return r;
    }

    const std::string ph = localProxyHost(host);
    const bool v6 = ph.find(':') != std::string::npos;
    const std::string proxySpec = (v6 ? "[" + ph + "]" : ph) + ":" + std::to_string(port);
    const std::wstring wproxy = util::toWide(proxySpec);

    using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    const HttpHandle session(WinHttpOpen(L"singbox-multiport-gui/1.0",
                                         WINHTTP_ACCESS_TYPE_NAMED_PROXY, wproxy.c_str(),
                                         WINHTTP_NO_PROXY_BYPASS, 0),
                             WinHttpCloseHandle);
    if (!session) {
        r.error = "初始化 WinHTTP 失败";
        return r;
    }
    const int ioTimeout = 5000;
    WinHttpSetTimeouts(session.get(), ioTimeout, ioTimeout, ioTimeout, ioTimeout);

    const HttpHandle connection(WinHttpConnect(session.get(), hostBuf, uc.nPort, 0),
                                WinHttpCloseHandle);
    if (!connection) {
        r.error = "连接代理失败";
        return r;
    }
    const DWORD reqFlags =
        (uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) | WINHTTP_FLAG_REFRESH;
    const std::wstring reqPath = uc.dwUrlPathLength > 0 ? std::wstring(pathBuf) : L"/";
    const HttpHandle request(WinHttpOpenRequest(connection.get(), L"GET", reqPath.c_str(), nullptr,
                                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                reqFlags),
                             WinHttpCloseHandle);
    if (!request) {
        r.error = "创建请求失败";
        return r;
    }

    if (!auth.empty()) {
        const std::wstring wuser = util::toWide(auth.username);
        const std::wstring wpass = util::toWide(auth.password);
        WinHttpSetCredentials(request.get(), WINHTTP_AUTH_TARGET_PROXY, WINHTTP_AUTH_SCHEME_BASIC,
                              wuser.c_str(), wpass.c_str(), nullptr);
    }

    const DWORD tStart = GetTickCount();
    if (!WinHttpSendRequest(request.get(), L"Cache-Control: no-cache\r\n", (DWORD)-1,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        const DWORD err = GetLastError();
        r.ms = (int)(GetTickCount() - tStart);
        r.error = (err == ERROR_WINHTTP_TIMEOUT) ? "连接超时" : "代理连接失败";
        return r;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    if (!WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize,
                             WINHTTP_NO_HEADER_INDEX) ||
        status < 200 || status >= 300) {
        r.ms = (int)(GetTickCount() - tStart);
        r.error = status > 0 ? ("HTTP " + std::to_string(status)) : "响应异常";
        return r;
    }

    // 收到首个响应头后开始计时下载速率，用 400ms 滑动窗口取稳定峰值
    const ULONGLONG dlStart = GetTickCount64();
    ULONGLONG winStart = dlStart;
    size_t winBytes = 0;
    size_t totalBytes = 0;
    double peakMBps = 0.0;
    double lastCurrentMBps = 0.0;

    std::vector<char> buf(64 * 1024);
    while (true) {
        if (stopFlag && stopFlag->load()) {
            r.error = "已取消";
            return r;
        }
        DWORD got = 0;
        if (!WinHttpReadData(request.get(), buf.data(), (DWORD)buf.size(), &got)) {
            if (totalBytes == 0) {
                const DWORD err = GetLastError();
                r.ms = (int)(GetTickCount64() - dlStart);
                r.error = (err == ERROR_WINHTTP_TIMEOUT) ? "下载超时" : "读取中断";
                return r;
            }
            break;
        }
        if (got == 0) break;
        totalBytes += got;
        winBytes += got;

        const ULONGLONG now = GetTickCount64();
        const ULONGLONG winElapsed = now - winStart;
        if (winElapsed >= 400) {
            const double cur =
                (double)winBytes / ((double)winElapsed / 1000.0) / (1024.0 * 1024.0);
            lastCurrentMBps = cur;
            if (cur > peakMBps) peakMBps = cur;
            if (onProgress) onProgress(cur, peakMBps, totalBytes);
            winStart = now;
            winBytes = 0;
        }
        if ((int)(now - dlStart) >= maxDurationMs) break;
    }

    const ULONGLONG totalElapsed = std::max<ULONGLONG>(1, GetTickCount64() - dlStart);
    r.ms = (int)totalElapsed;
    r.bytes = totalBytes;
    if (totalBytes == 0) {
        r.error = "未收到数据";
        return r;
    }

    // 处理最后一个未满 400ms 的尾窗（仅当持续 >= 180ms 才计入峰值，避免缓冲瞬时毛刺）
    const ULONGLONG tailElapsed = GetTickCount64() - winStart;
    if (winBytes > 0 && tailElapsed >= 180) {
        const double tailSpeed =
            (double)winBytes / ((double)tailElapsed / 1000.0) / (1024.0 * 1024.0);
        if (tailSpeed > peakMBps) peakMBps = tailSpeed;
    }
    const double avg = (double)totalBytes / ((double)totalElapsed / 1000.0) / (1024.0 * 1024.0);
    if (peakMBps < avg) peakMBps = avg;
    r.ok = true;
    r.avgMBps = avg;
    r.peakMBps = peakMBps;
    r.currentMBps = lastCurrentMBps > 0.0 ? lastCurrentMBps : avg;
    return r;
}

namespace {

std::string queryCustomHeader(HINTERNET request, const wchar_t* name) {
    DWORD size = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name, WINHTTP_NO_OUTPUT_BUFFER, &size,
                        WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) return "";
    std::wstring buf(size / sizeof(wchar_t) + 1, L'\0');
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, name, &buf[0], &size,
                             WINHTTP_NO_HEADER_INDEX))
        return "";
    buf.resize(size / sizeof(wchar_t));
    return util::toUtf8(buf);
}

}  // namespace

FetchResult fetchUrl(const std::string& url, const std::string& proxyHost, int proxyPort,
                     const Auth& auth, int timeoutMs) {
    FetchResult r;
    const std::wstring wurl = util::toWide(util::trim(url));
    URL_COMPONENTS uc = {};
    uc.dwStructSize = sizeof(uc);
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &uc) || uc.dwHostNameLength == 0 ||
        (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS)) {
        r.error = "订阅地址无效（需要 http:// 或 https:// 开头）";
        return r;
    }
    const std::wstring host(uc.lpszHostName, uc.dwHostNameLength);
    std::wstring path = uc.dwUrlPathLength ? std::wstring(uc.lpszUrlPath, uc.dwUrlPathLength) : L"/";
    if (uc.dwExtraInfoLength) path += std::wstring(uc.lpszExtraInfo, uc.dwExtraInfoLength);

    using HttpHandle = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    // v2rayN 的 UA：多数机场据此返回 base64 分享链接格式
    const wchar_t* ua = L"v2rayN/7.0";
    HINTERNET rawSession;
    if (proxyPort > 0) {
        const std::string ph = localProxyHost(proxyHost);
        const bool v6 = ph.find(':') != std::string::npos;
        const std::wstring wproxy =
            util::toWide((v6 ? "[" + ph + "]" : ph) + ":" + std::to_string(proxyPort));
        rawSession = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_NAMED_PROXY, wproxy.c_str(),
                                 WINHTTP_NO_PROXY_BYPASS, 0);
    } else {
        rawSession = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME,
                                 WINHTTP_NO_PROXY_BYPASS, 0);
    }
    const HttpHandle session(rawSession, WinHttpCloseHandle);
    if (!session) {
        r.error = "初始化 WinHTTP 失败";
        return r;
    }
    WinHttpSetTimeouts(session.get(), timeoutMs, timeoutMs, timeoutMs, timeoutMs);
    // 允许 TLS 1.2 / 1.3
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
#ifdef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3
    protocols |= WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
#endif
    WinHttpSetOption(session.get(), WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));

    const HttpHandle connection(WinHttpConnect(session.get(), host.c_str(), uc.nPort, 0),
                                WinHttpCloseHandle);
    if (!connection) {
        r.error = "连接失败";
        return r;
    }
    const DWORD reqFlags =
        (uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0) | WINHTTP_FLAG_REFRESH;
    const HttpHandle request(WinHttpOpenRequest(connection.get(), L"GET", path.c_str(), nullptr,
                                                WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                reqFlags),
                             WinHttpCloseHandle);
    if (!request) {
        r.error = "创建请求失败";
        return r;
    }
    if (proxyPort > 0 && !auth.empty()) {
        const std::wstring wuser = util::toWide(auth.username);
        const std::wstring wpass = util::toWide(auth.password);
        WinHttpSetCredentials(request.get(), WINHTTP_AUTH_TARGET_PROXY, WINHTTP_AUTH_SCHEME_BASIC,
                              wuser.c_str(), wpass.c_str(), nullptr);
    }
    if (!WinHttpSendRequest(request.get(), WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr)) {
        const DWORD err = GetLastError();
        if (err == ERROR_WINHTTP_TIMEOUT) r.error = "请求超时";
        else if (err == ERROR_WINHTTP_NAME_NOT_RESOLVED) r.error = "域名解析失败";
        else if (err == ERROR_WINHTTP_CANNOT_CONNECT) r.error = proxyPort > 0 ? "连不上本地代理" : "连不上订阅服务器";
        else if (err == ERROR_WINHTTP_SECURE_FAILURE) r.error = "TLS 握手失败";
        else r.error = "请求失败（WinHTTP 错误 " + std::to_string((unsigned long)err) + "）";
        return r;
    }

    DWORD status = 0;
    DWORD statusSize = sizeof(status);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
    r.status = (int)status;
    r.userInfo = queryCustomHeader(request.get(), L"subscription-userinfo");
    r.profileTitle = queryCustomHeader(request.get(), L"profile-title");

    constexpr size_t maxBytes = 16 * 1024 * 1024;
    char buffer[16384];
    DWORD count = 0;
    do {
        if (!WinHttpReadData(request.get(), buffer, sizeof(buffer), &count)) {
            r.error = "读取响应失败";
            return r;
        }
        if (r.body.size() + count > maxBytes) {
            r.error = "响应过大（超过 16 MB）";
            return r;
        }
        r.body.append(buffer, count);
    } while (count != 0);

    if (r.status != 200) {
        r.error = "HTTP " + std::to_string(r.status);
        return r;
    }
    r.ok = true;
    return r;
}

}  // namespace probe
