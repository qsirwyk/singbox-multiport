#include "links.h"

#include <cstdlib>
#include <cstring>

#include "json.h"
#include "util.h"

namespace links {

namespace {

bool truthy(const std::string& v) {
    std::string s = util::lower(util::trim(v));
    return s == "1" || s == "true" || s == "yes";
}

std::vector<std::string> splitAlpn(const std::string& v) {
    std::vector<std::string> out;
    for (auto& part : util::split(v, ',')) {
        std::string t = util::trim(part);
        if (!t.empty()) out.push_back(t);
    }
    return out;
}

std::string normNetwork(const std::string& v) {
    std::string s = util::lower(util::trim(v));
    if (s.empty() || s == "tcp" || s == "raw" || s == "none") return "tcp";
    if (s == "websocket") return "ws";
    if (s == "h2" || s == "http") return "h2";
    return s;
}

std::string normTls(const std::string& v) {
    std::string s = util::lower(util::trim(v));
    if (s == "tls" || s == "xtls") return "tls";
    if (s == "reality") return "reality";
    return "none";
}

/** vmess:// 是 base64(JSON)，v2rayN 风格 */
bool parseVmess(const std::string& link, Node& out, std::string& err) {
    std::string body = link.substr(strlen("vmess://"));
    std::string text;
    if (!util::base64Decode(body, text) || text.empty() || text[0] != '{') {
        err = "vmess 链接不是标准的 base64(JSON) 格式";
        return false;
    }
    js::Value j;
    std::string jerr;
    if (!js::parse(text, j, jerr) || !j.isObj()) {
        err = "vmess 内嵌 JSON 解析失败：" + jerr;
        return false;
    }

    out.type = "vmess";
    out.name = j.str("ps", j.str("add"));
    out.server = j.str("add");
    out.port = j.integer("port");
    out.uuid = j.str("id");
    out.alterId = j.has("aid") ? j.integer("aid") : j.integer("alterId");
    out.cipher = j.str("scy", j.str("security", "auto"));
    out.network = normNetwork(j.str("net"));
    out.headerType = j.str("type", "none");
    out.path = j.str("path");
    out.host = j.str("host");
    out.tls = normTls(j.str("tls"));
    out.sni = j.str("sni");
    out.alpn = splitAlpn(j.str("alpn"));
    out.insecure = truthy(j.str("allowInsecure"));
    out.fingerprint = j.str("fp");
    if (out.name.empty()) out.name = out.server;
    if (out.server.empty()) {
        err = "缺少服务器地址";
        return false;
    }
    if (out.port <= 0) {
        err = "缺少端口";
        return false;
    }
    return true;
}

/** vless:// trojan:// hysteria2:// 这类 URI 形式 */
bool parseUriStyle(const std::string& link, const std::string& type, Node& out,
                   std::string& err) {
    util::Uri u = util::parseUri(link);
    if (!u.ok) {
        err = "链接格式错误（缺少服务器地址）";
        return false;
    }

    out.type = type;
    out.server = u.host;
    out.port = u.port ? u.port : (type == "hysteria2" ? 443 : 0);
    out.name = u.fragment.empty() ? u.host : u.fragment;
    out.network = normNetwork(util::queryGet(u.query, "type", util::queryGet(u.query, "network")));
    out.headerType = util::queryGet(u.query, "headerType", "none");
    out.path = util::queryGet(u.query, "path", util::queryGet(u.query, "serviceName"));
    out.host = util::queryGet(u.query, "host");
    out.tls = normTls(util::queryGet(u.query, "security"));
    out.sni = util::queryGet(u.query, "sni", util::queryGet(u.query, "peer"));
    out.alpn = splitAlpn(util::queryGet(u.query, "alpn"));
    out.insecure = truthy(util::queryGet(u.query, "allowInsecure")) ||
                   truthy(util::queryGet(u.query, "insecure"));
    out.fingerprint = util::queryGet(u.query, "fp");
    out.publicKey = util::queryGet(u.query, "pbk");
    out.shortId = util::queryGet(u.query, "sid");

    if (type == "vless") {
        out.uuid = u.user;
        out.flow = util::queryGet(u.query, "flow");
    } else if (type == "trojan") {
        out.password = u.user;
        if (out.tls == "none") out.tls = "tls";  // trojan 默认走 TLS
    } else if (type == "hysteria2") {
        out.password = u.user;
        out.tls = "tls";
        out.network = "tcp";
        if (util::lower(util::queryGet(u.query, "obfs")) == "salamander") {
            out.obfsPassword = util::queryGet(u.query, "obfs-password",
                                              util::queryGet(u.query, "obfs_password"));
        }
        std::string up = util::queryGet(u.query, "upmbps");
        std::string down = util::queryGet(u.query, "downmbps");
        if (!up.empty()) out.upMbps = atoi(up.c_str());
        if (!down.empty()) out.downMbps = atoi(down.c_str());
    }

    if (out.port <= 0) {
        err = "缺少端口";
        return false;
    }
    return true;
}

/** ss:// 两种格式：SIP002 和旧版整段 base64 */
bool parseShadowsocks(const std::string& link, Node& out, std::string& err) {
    std::string rest = link.substr(strlen("ss://"));
    std::string name;
    size_t hashPos = rest.find('#');
    if (hashPos != std::string::npos) {
        name = util::urlDecode(rest.substr(hashPos + 1));
        rest = rest.substr(0, hashPos);
    }
    std::string query;
    size_t qPos = rest.find('?');
    if (qPos != std::string::npos) {
        query = rest.substr(qPos + 1);
        rest = rest.substr(0, qPos);
    }

    std::string method, password, host;
    int port = 0;

    size_t at = rest.rfind('@');
    if (at != std::string::npos) {
        std::string userPart = rest.substr(0, at);
        std::string hostPart = rest.substr(at + 1);
        std::string decoded = userPart;
        if (userPart.find(':') == std::string::npos) {
            if (!util::base64Decode(userPart, decoded)) {
                err = "ss 链接的 method:password 段不是合法 base64";
                return false;
            }
        }
        size_t ci = decoded.find(':');
        if (ci == std::string::npos) {
            err = "ss 链接的 method:password 段解析失败";
            return false;
        }
        method = decoded.substr(0, ci);
        password = decoded.substr(ci + 1);

        size_t colon = hostPart.rfind(':');
        if (colon == std::string::npos) {
            err = "ss 链接的 host:port 段解析失败";
            return false;
        }
        host = hostPart.substr(0, colon);
        if (!host.empty() && host.front() == '[' && host.back() == ']')
            host = host.substr(1, host.size() - 2);
        port = atoi(hostPart.c_str() + colon + 1);
    } else {
        std::string decoded;
        if (!util::base64Decode(rest, decoded)) {
            err = "ss 链接（旧版整段 base64）解码失败";
            return false;
        }
        size_t at2 = decoded.rfind('@');
        size_t ci = decoded.find(':');
        if (at2 == std::string::npos || ci == std::string::npos || ci > at2) {
            err = "ss 链接（旧版整段 base64）格式不对";
            return false;
        }
        method = decoded.substr(0, ci);
        password = decoded.substr(ci + 1, at2 - ci - 1);
        std::string hostPart = decoded.substr(at2 + 1);
        size_t colon = hostPart.rfind(':');
        if (colon == std::string::npos) {
            err = "ss 链接缺少端口";
            return false;
        }
        host = hostPart.substr(0, colon);
        port = atoi(hostPart.c_str() + colon + 1);
    }

    std::string plugin = util::queryGet(query, "plugin");
    if (!plugin.empty()) {
        err = "sing-box 出站暂不支持 ss plugin（" + plugin + "）";
        return false;
    }
    if (host.empty() || port <= 0) {
        err = "ss 链接缺少服务器地址或端口";
        return false;
    }

    out.type = "shadowsocks";
    out.name = name.empty() ? host : name;
    out.server = host;
    out.port = port;
    out.method = method;
    out.password = password;
    out.network = "tcp";
    out.tls = "none";
    return true;
}

}  // namespace

bool parseOne(const std::string& raw, Node& out, std::string& err) {
    std::string link = util::trim(raw);
    if (link.empty()) {
        err = "空链接";
        return false;
    }
    std::string low = util::lower(link);

    if (util::startsWith(low, "vmess://")) return parseVmess(link, out, err);
    if (util::startsWith(low, "vless://")) return parseUriStyle(link, "vless", out, err);
    if (util::startsWith(low, "trojan://")) return parseUriStyle(link, "trojan", out, err);
    if (util::startsWith(low, "hysteria2://")) return parseUriStyle(link, "hysteria2", out, err);
    if (util::startsWith(low, "hy2://")) {
        std::string fixed = "hysteria2://" + link.substr(strlen("hy2://"));
        return parseUriStyle(fixed, "hysteria2", out, err);
    }
    if (util::startsWith(low, "ss://")) return parseShadowsocks(link, out, err);
    if (util::startsWith(low, "ssr://")) {
        err = "SSR 协议 sing-box 不支持";
        return false;
    }
    size_t sep = low.find("://");
    err = sep == std::string::npos ? "不是分享链接"
                                   : ("不认识的协议 \"" + low.substr(0, sep) + "\"");
    return false;
}

ParseResult parseMany(const std::string& text) {
    ParseResult res;
    for (const std::string& rawLine : util::splitLines(text)) {
        std::string line = util::trim(rawLine);
        if (line.empty()) continue;
        Node n;
        std::string err;
        if (parseOne(line, n, err)) {
            res.nodes.push_back(std::move(n));
        } else {
            LineError le;
            le.line = line.size() > 60 ? line.substr(0, 60) + "…" : line;
            le.error = err;
            res.errors.push_back(std::move(le));
        }
    }
    return res;
}

std::string fingerprint(const Node& n) {
    std::string key;
    key += n.type;
    key += '|' + n.server;
    key += '|' + std::to_string(n.port);
    key += '|' + (!n.uuid.empty() ? n.uuid : n.password);
    key += '|' + n.method;
    key += '|' + n.network;
    key += '|' + n.path;
    key += '|' + n.host;
    key += '|' + n.tls;
    key += '|' + n.sni;
    key += '|' + n.flow;
    key += '|' + n.publicKey;
    key += '|' + n.shortId;
    key += '|' + n.obfsPassword;
    return "link:" + util::shortHash(key);
}

std::string toShareLink(const Node& n) {
    const std::string name = util::urlEncode(n.remark.empty() ? n.name : n.remark);
    // IPv6 地址要用 [..] 包起来，否则别的客户端分不清端口
    const std::string hostPort =
        (n.server.find(':') != std::string::npos ? "[" + n.server + "]" : n.server) + ":" +
        std::to_string(n.port);

    auto joinAlpn = [&]() {
        std::string s;
        for (size_t i = 0; i < n.alpn.size(); ++i) {
            if (i) s += ",";
            s += n.alpn[i];
        }
        return s;
    };

    if (n.type == "vmess") {
        js::Value j = js::Value::object();
        j.set("v", "2");
        j.set("ps", n.remark.empty() ? n.name : n.remark);
        j.set("add", n.server);
        j.set("port", std::to_string(n.port));
        j.set("id", n.uuid);
        j.set("aid", std::to_string(n.alterId));
        j.set("scy", n.cipher.empty() ? "auto" : n.cipher);
        j.set("net", n.network.empty() ? "tcp" : n.network);
        j.set("type", n.headerType.empty() ? "none" : n.headerType);
        j.set("host", n.host);
        j.set("path", n.path);
        j.set("tls", n.tls == "none" ? "" : n.tls);
        j.set("sni", n.sni);
        j.set("alpn", joinAlpn());
        j.set("fp", n.fingerprint);
        return "vmess://" + util::base64Encode(j.dump());
    }

    std::string q;
    auto add = [&q](const std::string& k, const std::string& v) {
        if (v.empty()) return;
        if (!q.empty()) q += "&";
        q += k + "=" + util::urlEncode(v);
    };

    if (n.type == "vless" || n.type == "trojan") {
        const std::string user = n.type == "vless" ? n.uuid : n.password;
        if (n.type == "vless") add("encryption", "none");
        add("security", n.tls == "none" ? "none" : n.tls);
        add("type", n.network.empty() ? "tcp" : n.network);
        add("sni", n.sni);
        add("fp", n.fingerprint);
        add("alpn", joinAlpn());
        if (n.type == "vless") add("flow", n.flow);
        add("path", n.path);
        add("host", n.host);
        add("pbk", n.publicKey);
        add("sid", n.shortId);
        if (n.insecure) add("allowInsecure", "1");
        if (n.headerType != "none") add("headerType", n.headerType);
        return n.type + "://" + util::urlEncode(user) + "@" + hostPort + (q.empty() ? "" : "?" + q) + "#" + name;
    }

    if (n.type == "hysteria2") {
        add("sni", n.sni);
        if (n.insecure) add("insecure", "1");
        if (!n.obfsPassword.empty()) {
            add("obfs", "salamander");
            add("obfs-password", n.obfsPassword);
        }
        if (n.upMbps) add("upmbps", std::to_string(n.upMbps));
        if (n.downMbps) add("downmbps", std::to_string(n.downMbps));
        return "hysteria2://" + util::urlEncode(n.password) + "@" + hostPort + (q.empty() ? "" : "?" + q) + "#" + name;
    }

    if (n.type == "shadowsocks") {
        // SIP002：base64(method:password)@host:port#name
        const std::string userInfo = util::base64Encode(n.method + ":" + n.password);
        return "ss://" + userInfo + "@" + hostPort + "#" + name;
    }

    return "";
}

bool looksLikeLinks(const std::string& text) {
    std::string low = util::lower(text);
    static const char* schemes[] = {"vmess://", "vless://", "trojan://", "hysteria2://",
                                    "hy2://",   "ss://",    "ssr://"};
    for (const char* s : schemes)
        if (low.find(s) != std::string::npos) return true;
    return false;
}

}  // namespace links
