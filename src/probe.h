// 出口探测：直接把 HTTP 请求丢给本地 mixed 入站
// （mixed 同时是 SOCKS5 和 HTTP 代理，所以用绝对 URI 的 HTTP 代理协议即可，
//  不用自己实现 SOCKS5 握手）
#pragma once
#include <atomic>
#include <functional>
#include <string>

#include "model.h"

namespace probe {

/** 进程启动时调一次 */
bool init();
void shutdown();

std::string curlCommand(const Entry& entry, const std::string& url);

std::string canonicalIp(const std::string& ip);

/** 出口探测：优先经代理请求 IPPure（含 IP/地区/住宅机房/原生广播/欺诈分），失败回退 fallbackUrl (ip-api.com) */
ProbeResult one(const std::string& host, int port, const std::string& url, const Auth& auth,
                int timeoutMs);

SpeedResult speedOne(const std::string& host, int port, const std::string& url, const Auth& auth,
                     int timeoutMs);

/** 直连远端节点服务器测 TCP 三次握手延迟 (ms，不含 DNS 解析耗时) */
SpeedResult tcpPingOne(const std::string& host, int port, int timeoutMs);

/** 通过本地代理下载测速流，计算峰值与平均下载速度 (MB/s) */
DownloadSpeedResult downloadSpeedOne(
    const std::string& host, int port, const std::string& url, const Auth& auth, int maxDurationMs,
    const std::atomic<bool>* stopFlag = nullptr,
    const std::function<void(double currentMBps, double peakMBps, size_t bytes)>& onProgress = {});

/** 拉取订阅等普通 HTTP(S) 资源。proxyPort=0 表示直连（不走任何代理）。
 *  headers 里带回 subscription-userinfo / profile-title 等响应头（键为小写） */
struct FetchResult {
    bool ok = false;
    int status = 0;
    std::string body;
    std::string userInfo;
    std::string profileTitle;
    std::string error;
};
FetchResult fetchUrl(const std::string& url, const std::string& proxyHost, int proxyPort,
                     const Auth& auth, int timeoutMs);

}  // namespace probe
