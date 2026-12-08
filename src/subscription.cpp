#include "subscription.h"

#include <cstdio>
#include <ctime>

#include "links.h"
#include "util.h"

namespace subscription {

bool decodeBody(const std::string& body, std::string& linksText, std::string& err) {
    std::string text = body;
    // 去掉 UTF-8 BOM
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF)
        text.erase(0, 3);
    text = util::trim(text);
    if (text.empty()) {
        err = "订阅内容为空";
        return false;
    }
    if (links::looksLikeLinks(text)) {
        linksText = text;
        return true;
    }

    std::string compact;
    compact.reserve(text.size());
    for (char c : text)
        if (c != '\r' && c != '\n' && c != ' ' && c != '\t') compact += c;
    std::string decoded;
    if (util::base64Decode(compact, decoded) && links::looksLikeLinks(decoded)) {
        linksText = decoded;
        return true;
    }

    const std::string low = util::lower(text.substr(0, 4096));
    if (util::contains(low, "proxies:") || util::contains(low, "proxy-groups:"))
        err = "这是 Clash YAML 格式的订阅，暂不支持；请在机场后台换成通用 / v2rayN（base64）订阅地址";
    else if (!text.empty() && text[0] == '{')
        err = "这是 JSON 格式的订阅（sing-box / Xray 配置），暂不支持；请换成通用 / v2rayN（base64）订阅地址";
    else if (util::contains(low, "<html") || util::contains(low, "<!doctype"))
        err = "服务器返回的是网页而不是订阅内容（地址错误或需要登录？）";
    else
        err = "订阅内容里没有可识别的分享链接";
    return false;
}

void parseUserInfo(const std::string& header, Subscription& sub) {
    for (const std::string& part : util::split(header, ';')) {
        const size_t eq = part.find('=');
        if (eq == std::string::npos) continue;
        const std::string key = util::lower(util::trim(part.substr(0, eq)));
        const std::string val = util::trim(part.substr(eq + 1));
        long long v = 0;
        try {
            v = (long long)std::stod(val);
        } catch (...) {
            continue;
        }
        if (key == "upload") sub.upload = v;
        else if (key == "download") sub.download = v;
        else if (key == "total") sub.total = v;
        else if (key == "expire") sub.expire = v;
    }
}

std::string parseProfileTitle(const std::string& header) {
    std::string t = util::trim(header);
    if (util::startsWith(util::lower(t), "base64:")) {
        std::string decoded;
        if (util::base64Decode(t.substr(7), decoded)) return util::trim(decoded);
        return "";
    }
    return util::urlDecode(t);
}

std::string nameFromUrl(const std::string& url) {
    std::string rest = url;
    const size_t scheme = rest.find("://");
    if (scheme != std::string::npos) rest = rest.substr(scheme + 3);
    const size_t end = rest.find_first_of("/?#");
    if (end != std::string::npos) rest = rest.substr(0, end);
    const size_t at = rest.rfind('@');
    if (at != std::string::npos) rest = rest.substr(at + 1);
    if (!rest.empty() && rest[0] == '[') {
        const size_t rb = rest.find(']');
        return rb == std::string::npos ? rest : rest.substr(1, rb - 1);
    }
    const size_t colon = rest.find(':');
    if (colon != std::string::npos) rest = rest.substr(0, colon);
    return rest.empty() ? "订阅" : rest;
}

std::string formatBytes(long long bytes) {
    static const char* units[] = {"B", "KB", "MB", "GB", "TB", "PB"};
    double v = (double)(bytes < 0 ? 0 : bytes);
    int u = 0;
    while (v >= 1024.0 && u < 5) {
        v /= 1024.0;
        ++u;
    }
    char buf[32];
    snprintf(buf, sizeof(buf), u == 0 ? "%.0f %s" : "%.2f %s", v, units[u]);
    return buf;
}

std::string formatTime(long long unixSec) {
    if (unixSec <= 0) return "";
    const time_t t = (time_t)unixSec;
    struct tm lt;
#ifdef _WIN32
    if (localtime_s(&lt, &t) != 0) return "";
#else
    if (!localtime_r(&t, &lt)) return "";
#endif
    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M", &lt);
    return buf;
}

}  // namespace subscription
