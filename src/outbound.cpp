#include "outbound.h"

#include <cstdlib>
#include <set>

#include "util.h"

namespace outbound {

namespace {

const std::set<std::string> kUtlsFingerprints = {"chrome", "firefox", "edge",    "safari",
                                                 "360",    "qq",      "ios",     "android",
                                                 "random", "randomized"};

const std::set<std::string> kSupportedTypes = {"vmess", "vless", "trojan",    "shadowsocks",
                                               "hysteria2", "socks", "http"};

/** sing-box 不支持的传输层（Xray 独有的那几种） */
bool unsupportedNetwork(const std::string& net, std::string& reason) {
    if (net == "xhttp") {
        reason = "sing-box 不支持 xhttp 传输层（Xray 独有）";
        return true;
    }
    if (net == "splithttp") {
        reason = "sing-box 不支持 splithttp 传输层（Xray 独有）";
        return true;
    }
    if (net == "kcp" || net == "mkcp") {
        reason = "sing-box 不支持 mKCP 传输层";
        return true;
    }
    if (net == "ds") {
        reason = "sing-box 不支持 domainsocket 传输层";
        return true;
    }
    return false;
}

bool buildTls(const Node& n, js::Value& tls, bool forceEnable) {
    const std::string mode = forceEnable ? "tls" : n.tls;
    if (mode != "tls" && mode != "reality") return false;

    tls = js::Value::object();
    tls.set("enabled", true);
    std::string serverName = !n.sni.empty() ? n.sni : (!n.host.empty() ? n.host : n.server);
    tls.set("server_name", serverName);
    if (n.insecure && mode != "reality") tls.set("insecure", true);
    if (!n.alpn.empty()) {
        js::Value alpn = js::Value::array();
        for (const auto& a : n.alpn) alpn.push(a);
        tls.set("alpn", alpn);
    }

    std::string fp = util::lower(n.fingerprint);
    bool haveUtls = kUtlsFingerprints.count(fp) > 0;
    if (haveUtls) {
        js::Value utls = js::Value::object();
        utls.set("enabled", true);
        utls.set("fingerprint", fp);
        tls.set("utls", utls);
    }

    if (mode == "reality") {
        if (!haveUtls) {  // reality 必须配 utls，sing-box 会拒绝没有 utls 的 reality
            js::Value utls = js::Value::object();
            utls.set("enabled", true);
            utls.set("fingerprint", "chrome");
            tls.set("utls", utls);
        }
        js::Value reality = js::Value::object();
        reality.set("enabled", true);
        reality.set("public_key", n.publicKey);
        if (!n.shortId.empty()) reality.set("short_id", n.shortId);
        tls.set("reality", reality);
    }
    return true;
}

/** 返回 0=没有传输层，1=有，-1=不支持 */
int buildTransport(const Node& n, js::Value& transport, std::string& reason) {
    const std::string net = util::lower(n.network);
    if (unsupportedNetwork(net, reason)) return -1;

    if (net.empty() || net == "tcp" || net == "raw") {
        // 裸 TCP。Xray 的 tcp+header=http 伪装 sing-box 没有对应实现
        if (util::lower(n.headerType) == "http") {
            reason = "sing-box 不支持 TCP + HTTP 伪装（tcp header=http）";
            return -1;
        }
        return 0;
    }

    if (net == "ws") {
        transport = js::Value::object();
        transport.set("type", "ws");
        std::string p = n.path.empty() ? "/" : n.path;
        // v2rayN 常见的 path?ed=2048 早期数据写法
        size_t edPos = p.find("?ed=");
        if (edPos != std::string::npos) {
            int early = atoi(p.c_str() + edPos + 4);
            p = p.substr(0, edPos);
            if (p.empty()) p = "/";
            if (early > 0) {
                transport.set("max_early_data", early);
                transport.set("early_data_header_name", "Sec-WebSocket-Protocol");
            }
        }
        if (p.empty() || p[0] != '/') p = "/" + p;
        transport.set("path", p);
        if (!n.host.empty()) {
            js::Value headers = js::Value::object();
            headers.set("Host", n.host);
            transport.set("headers", headers);
        }
        return 1;
    }

    if (net == "grpc") {
        transport = js::Value::object();
        transport.set("type", "grpc");
        std::string svc = n.path;
        if (!svc.empty() && svc[0] == '/') svc = svc.substr(1);
        transport.set("service_name", svc);
        return 1;
    }

    if (net == "h2" || net == "http") {
        transport = js::Value::object();
        transport.set("type", "http");
        if (!n.host.empty()) {
            js::Value hosts = js::Value::array();
            for (auto& h : util::split(n.host, ',')) {
                std::string t = util::trim(h);
                if (!t.empty()) hosts.push(t);
            }
            transport.set("host", hosts);
        }
        transport.set("path", n.path.empty() ? "/" : n.path);
        return 1;
    }

    if (net == "httpupgrade") {
        transport = js::Value::object();
        transport.set("type", "httpupgrade");
        transport.set("path", n.path.empty() ? "/" : n.path);
        if (!n.host.empty()) transport.set("host", n.host);
        return 1;
    }

    if (net == "quic") {
        if (n.tls == "none") {
            reason = "QUIC 传输层必须开启 TLS";
            return -1;
        }
        transport = js::Value::object();
        transport.set("type", "quic");
        return 1;
    }

    reason = "未知传输层 \"" + net + "\"";
    return -1;
}

}  // namespace

std::string tagOf(const Node& n) {
    std::string tag = "out-";
    for (char c : n.id) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
            c == '_' || c == '-')
            tag += c;
    }
    return tag;
}

bool build(const Node& n, js::Value& out, std::string& reason) {
    const std::string type = util::lower(n.type);
    if (type.empty()) {
        reason = "节点缺少类型";
        return false;
    }
    if (!kSupportedTypes.count(type)) {
        reason = "sing-box 出站不支持类型 \"" + n.type + "\"";
        return false;
    }
    if (n.server.empty()) {
        reason = "节点缺少服务器地址";
        return false;
    }
    if (n.port < 1 || n.port > 65535) {
        reason = "节点端口非法：" + std::to_string(n.port);
        return false;
    }

    out = js::Value::object();
    out.set("type", type);
    out.set("tag", tagOf(n));
    out.set("server", n.server);
    out.set("server_port", n.port);

    if (type == "vmess" || type == "vless") {
        if (n.uuid.empty()) {
            reason = "缺少 UUID";
            return false;
        }
        out.set("uuid", n.uuid);
    }

    if (type == "vmess") {
        out.set("security", (!n.cipher.empty() && n.cipher != "none") ? n.cipher : "auto");
        out.set("alter_id", n.alterId);
    }

    if (type == "vless") {
        std::string flow = util::trim(n.flow);
        if (!flow.empty()) {
            if (flow != "xtls-rprx-vision") {
                reason = "sing-box 只支持 flow=xtls-rprx-vision，当前为 \"" + flow + "\"";
                return false;
            }
            out.set("flow", flow);
        }
    }

    if (type == "trojan" || type == "hysteria2") {
        if (n.password.empty()) {
            reason = "缺少密码";
            return false;
        }
        out.set("password", n.password);
    }

    if (type == "shadowsocks") {
        if (n.method.empty()) {
            reason = "缺少加密方式";
            return false;
        }
        if (n.password.empty()) {
            reason = "缺少密码";
            return false;
        }
        out.set("method", n.method);
        out.set("password", n.password);
    }

    if (type == "socks" || type == "http") {
        if (!n.username.empty()) out.set("username", n.username);
        if (!n.password.empty()) out.set("password", n.password);
        if (type == "socks") out.set("version", "5");
    }

    if (type == "hysteria2") {
        js::Value tls;
        buildTls(n, tls, /*forceEnable=*/true);  // hysteria2 走 QUIC，必然 TLS
        out.set("tls", tls);
        if (!n.obfsPassword.empty()) {
            js::Value obfs = js::Value::object();
            obfs.set("type", "salamander");
            obfs.set("password", n.obfsPassword);
            out.set("obfs", obfs);
        }
        if (n.upMbps > 0) out.set("up_mbps", n.upMbps);
        if (n.downMbps > 0) out.set("down_mbps", n.downMbps);
        return true;
    }

    js::Value tls;
    if (buildTls(n, tls, false)) out.set("tls", tls);

    if (type != "socks" && type != "http") {
        js::Value transport;
        int r = buildTransport(n, transport, reason);
        if (r < 0) return false;
        if (r > 0) out.set("transport", transport);
    }

    if (type == "vmess" || type == "vless") out.set("packet_encoding", "xudp");
    return true;
}

bool check(const Node& n, std::string& reason) {
    js::Value tmp;
    return build(n, tmp, reason);
}

}  // namespace outbound
