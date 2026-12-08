#include "store.h"

#include <set>

#include "config.h"
#include "json.h"
#include "links.h"
#include "outbound.h"
#include "theme.h"
#include "util.h"

namespace store {

namespace {

const int kSchemaVersion = 3;

Auth readAuth(const js::Value& v, const char* key) {
    Auth a;
    const js::Value* o = v.find(key);
    if (o && o->isObj()) {
        a.username = o->str("username");
        a.password = o->str("password");
        if (a.username.empty()) a.password.clear();
    }
    return a;
}

js::Value writeAuth(const Auth& a) {
    if (a.empty()) return js::Value();  // null
    js::Value o = js::Value::object();
    o.set("username", a.username);
    o.set("password", a.password);
    return o;
}

Node readNode(const js::Value& v) {
    Node n;
    n.id = v.str("id");
    n.srcKey = v.str("srcKey");
    n.name = v.str("name");
    n.remark = v.str("remark");
    n.subId = v.str("subId");
    n.type = v.str("type");
    n.server = v.str("server");
    n.port = v.integer("port");
    n.uuid = v.str("uuid");
    n.password = v.str("password");
    n.method = v.str("method");
    n.username = v.str("username");
    n.cipher = v.str("cipher");
    n.alterId = v.integer("alterId");
    n.flow = v.str("flow");
    n.network = v.str("network");
    n.headerType = v.str("headerType");
    n.path = v.str("path");
    n.host = v.str("host");
    n.tls = v.str("tls", "none");
    n.sni = v.str("sni");
    n.fingerprint = v.str("fingerprint");
    n.publicKey = v.str("publicKey");
    n.shortId = v.str("shortId");
    n.obfsPassword = v.str("obfsPassword");
    n.insecure = v.boolean("insecure");
    n.upMbps = v.integer("upMbps");
    n.downMbps = v.integer("downMbps");
    const js::Value* alpn = v.find("alpn");
    if (alpn && alpn->isArr())
        for (const auto& a : alpn->arr())
            if (a.isStr()) n.alpn.push_back(a.asStr());

    n.localPort = v.integer("localPort");
    n.localListen = v.str("localListen", "127.0.0.1");
    n.localAuth = readAuth(v, "localAuth");
    n.enabled = v.boolean("enabled");
    return n;
}

js::Value writeNode(const Node& n) {
    js::Value o = js::Value::object();
    o.set("id", n.id);
    if (!n.srcKey.empty()) o.set("srcKey", n.srcKey);
    o.set("name", n.name);
    o.set("remark", n.remark);
    if (!n.subId.empty()) o.set("subId", n.subId);
    o.set("type", n.type);
    o.set("server", n.server);
    o.set("port", n.port);
    if (!n.uuid.empty()) o.set("uuid", n.uuid);
    if (!n.password.empty()) o.set("password", n.password);
    if (!n.method.empty()) o.set("method", n.method);
    if (!n.username.empty()) o.set("username", n.username);
    if (!n.cipher.empty()) o.set("cipher", n.cipher);
    if (n.alterId) o.set("alterId", n.alterId);
    if (!n.flow.empty()) o.set("flow", n.flow);
    o.set("network", n.network);
    if (!n.headerType.empty()) o.set("headerType", n.headerType);
    if (!n.path.empty()) o.set("path", n.path);
    if (!n.host.empty()) o.set("host", n.host);
    o.set("tls", n.tls);
    if (!n.sni.empty()) o.set("sni", n.sni);
    if (!n.fingerprint.empty()) o.set("fingerprint", n.fingerprint);
    if (!n.publicKey.empty()) o.set("publicKey", n.publicKey);
    if (!n.shortId.empty()) o.set("shortId", n.shortId);
    if (!n.obfsPassword.empty()) o.set("obfsPassword", n.obfsPassword);
    if (n.insecure) o.set("insecure", true);
    if (n.upMbps) o.set("upMbps", n.upMbps);
    if (n.downMbps) o.set("downMbps", n.downMbps);
    if (!n.alpn.empty()) {
        js::Value alpn = js::Value::array();
        for (const auto& a : n.alpn) alpn.push(a);
        o.set("alpn", alpn);
    }
    o.set("localPort", n.localPort);
    o.set("localListen", n.localListen);
    o.set("localAuth", writeAuth(n.localAuth));
    o.set("enabled", n.enabled);
    return o;
}

Subscription readSub(const js::Value& v) {
    Subscription s;
    s.id = v.str("id");
    s.name = v.str("name");
    s.url = v.str("url");
    s.viaProxy = v.boolean("viaProxy");
    s.updatedAt = (long long)v.number("updatedAt");
    s.upload = (long long)v.number("upload");
    s.download = (long long)v.number("download");
    s.total = (long long)v.number("total");
    s.expire = (long long)v.number("expire");
    return s;
}

js::Value writeSub(const Subscription& s) {
    js::Value o = js::Value::object();
    o.set("id", s.id);
    o.set("name", s.name);
    o.set("url", s.url);
    o.set("viaProxy", s.viaProxy);
    o.set("updatedAt", (double)s.updatedAt);
    if (s.upload) o.set("upload", (double)s.upload);
    if (s.download) o.set("download", (double)s.download);
    if (s.total) o.set("total", (double)s.total);
    if (s.expire) o.set("expire", (double)s.expire);
    return o;
}

}  // namespace

bool load(const std::wstring& path, Profile& p, std::string& notice) {
    std::string text;
    if (!util::readFile(path, text) || util::trim(text).empty()) return false;

    js::Value root;
    std::string err;
    if (!js::parse(text, root, err) || !root.isObj()) {
        // 损坏就备份一份，别让程序起不来
        std::wstring bak = path + L".broken";
        util::writeFileAtomic(bak, text);
        notice = "profiles.json 解析失败（已备份为 profiles.json.broken）：" + err;
        return false;
    }

    const js::Value* s = root.find("settings");
    if (s && s->isObj()) {
        Settings& st = p.settings;
        st.basePort = s->integer("basePort", st.basePort);
        st.defaultListen = s->str("defaultListen", st.defaultListen);
        st.defaultProxyListen = s->str("defaultProxyListen", s->str("singleListen", st.defaultProxyListen));
        st.defaultProxyAuth = readAuth(*s, s->has("defaultProxyAuth") ? "defaultProxyAuth" : "singleAuth");
        st.defaultNodeId = s->str("defaultNodeId", s->str("activeNodeId"));
        st.corePath = s->str("corePath");
        st.logLevel = s->str("logLevel", st.logLevel);
        st.probeUrl = s->str("probeUrl", st.probeUrl);
        st.probeTimeoutMs = s->integer("probeTimeoutMs", st.probeTimeoutMs);
        st.speedTestUrl = s->str("speedTestUrl", st.speedTestUrl);
        st.speedTestTimeoutMs = s->integer("speedTestTimeoutMs", st.speedTestTimeoutMs);
        st.downloadSpeedUrl = s->str("downloadSpeedUrl", st.downloadSpeedUrl);
        st.downloadSpeedMaxMs = s->integer("downloadSpeedMaxMs", st.downloadSpeedMaxMs);
        st.latencyMode = s->str("latencyMode", st.latencyMode);
        st.hotkeyShow = s->str("hotkeyShow", st.hotkeyShow);
        st.hotkeyQuit = s->str("hotkeyQuit", st.hotkeyQuit);
        st.autoStartCore = s->boolean("autoStartCore", st.autoStartCore);
        st.alwaysOnTop = s->boolean("alwaysOnTop", st.alwaysOnTop);
        st.showRemarkColumn = s->boolean("showRemarkColumn", st.showRemarkColumn);
        st.theme = s->str("theme", st.theme);
        st.fontPath = s->str("fontPath", st.fontPath);
        st.fontSize = s->integer("fontSize", st.fontSize);
    }

    const js::Value* nodes = root.find("nodes");
    if (nodes && nodes->isArr()) {
        for (const auto& nv : nodes->arr()) {
            if (!nv.isObj()) continue;
            Node n = readNode(nv);
            if (n.id.empty()) n.id = util::randomId("n");
            if (n.srcKey.empty()) n.srcKey = links::fingerprint(n);
            p.nodes.push_back(std::move(n));
        }
    }

    const js::Value* subs = root.find("subscriptions");
    if (subs && subs->isArr()) {
        for (const auto& sv : subs->arr()) {
            if (!sv.isObj()) continue;
            Subscription sub = readSub(sv);
            if (sub.url.empty()) continue;
            if (sub.id.empty()) sub.id = util::randomId("s");
            p.subscriptions.push_back(std::move(sub));
        }
    }

    // 老版本（web 版 v1：nodes + mappings 两张表）
    const js::Value* mappings = root.find("mappings");
    if (mappings && mappings->isArr() && !mappings->arr().empty()) {
        int moved = 0;
        for (const auto& mv : mappings->arr()) {
            if (!mv.isObj()) continue;
            const std::string nodeId = mv.str("nodeId");
            for (Node& n : p.nodes) {
                if (n.id != nodeId) continue;
                n.localPort = mv.integer("port", n.localPort);
                n.localListen = mv.str("listen", n.localListen);
                n.localAuth = readAuth(mv, "auth");
                n.enabled = mv.boolean("enabled", true);
                if (!mv.str("remark").empty()) n.remark = mv.str("remark");
                ++moved;
                break;
            }
        }
        if (moved)
            notice = "已把 " + std::to_string(moved) + " 条端口映射并入节点记录（来自 web 版配置）";
    }

    for (const Node& n : p.nodes) {
        if (n.localPort != kDefaultProxyPort) continue;
        if (!notice.empty()) notice += "\n";
        notice += "10808 已保留给默认代理，原本占用该端口的节点已重新分配独立端口";
        break;
    }
    normalize(p);
    return true;
}

bool save(const std::wstring& path, const Profile& p) {
    js::Value root = js::Value::object();
    root.set("version", kSchemaVersion);

    js::Value s = js::Value::object();
    const Settings& st = p.settings;
    s.set("basePort", st.basePort);
    s.set("defaultListen", st.defaultListen);
    s.set("defaultProxyListen", st.defaultProxyListen);
    s.set("defaultProxyAuth", writeAuth(st.defaultProxyAuth));
    s.set("defaultNodeId", st.defaultNodeId);
    s.set("corePath", st.corePath);
    s.set("logLevel", st.logLevel);
    s.set("probeUrl", st.probeUrl);
    s.set("probeTimeoutMs", st.probeTimeoutMs);
    s.set("speedTestUrl", st.speedTestUrl);
    s.set("speedTestTimeoutMs", st.speedTestTimeoutMs);
    s.set("downloadSpeedUrl", st.downloadSpeedUrl);
    s.set("downloadSpeedMaxMs", st.downloadSpeedMaxMs);
    s.set("latencyMode", st.latencyMode);
    s.set("hotkeyShow", st.hotkeyShow);
    s.set("hotkeyQuit", st.hotkeyQuit);
    s.set("autoStartCore", st.autoStartCore);
    s.set("alwaysOnTop", st.alwaysOnTop);
    s.set("showRemarkColumn", st.showRemarkColumn);
    s.set("theme", st.theme);
    s.set("fontPath", st.fontPath);
    s.set("fontSize", st.fontSize);
    root.set("settings", s);

    js::Value nodes = js::Value::array();
    for (const Node& n : p.nodes) nodes.push(writeNode(n));
    root.set("nodes", nodes);

    js::Value subs = js::Value::array();
    for (const Subscription& sub : p.subscriptions) subs.push(writeSub(sub));
    root.set("subscriptions", subs);

    return util::writeFileAtomic(path, root.dump(2) + "\n");
}

void normalize(Profile& p) {
    if (p.settings.basePort < 1 || p.settings.basePort > 65535) p.settings.basePort = 10810;
    if (p.settings.defaultListen.empty()) p.settings.defaultListen = "127.0.0.1";
    if (p.settings.defaultProxyListen.empty()) p.settings.defaultProxyListen = "127.0.0.1";
    if (p.settings.fontSize < 13 || p.settings.fontSize > 24) p.settings.fontSize = 18;
    if (p.settings.speedTestUrl.empty())
        p.settings.speedTestUrl = "http://www.gstatic.com/generate_204";
    if (p.settings.speedTestTimeoutMs <= 0) p.settings.speedTestTimeoutMs = 5000;
    if (p.settings.downloadSpeedUrl.empty() ||
        p.settings.downloadSpeedUrl == "https://speed.cloudflare.com/__down?bytes=25000000")
        p.settings.downloadSpeedUrl =
            "https://dl.google.com/linux/direct/google-chrome-stable_current_amd64.deb";
    if (p.settings.downloadSpeedMaxMs < 2000 || p.settings.downloadSpeedMaxMs > 30000)
        p.settings.downloadSpeedMaxMs = 6000;
    if (p.settings.latencyMode != "tcp" && p.settings.latencyMode != "http")
        p.settings.latencyMode = "tcp";
    p.settings.theme = theme::normalizeId(p.settings.theme);

    // 订阅被删了的节点归回本地
    std::set<std::string> subIds;
    for (const Subscription& sub : p.subscriptions) subIds.insert(sub.id);
    for (Node& n : p.nodes)
        if (!n.subId.empty() && !subIds.count(n.subId)) n.subId.clear();

    // 先占住所有合法端口（重复的留给后面重新分配）
    std::set<int> taken{kDefaultProxyPort};
    for (Node& n : p.nodes) {
        if (n.localPort >= 1 && n.localPort <= 65535 && !taken.count(n.localPort)) {
            taken.insert(n.localPort);
        } else {
            n.localPort = 0;  // 待分配
        }
    }
    int cursor = p.settings.basePort;
    for (Node& n : p.nodes) {
        if (n.localPort == 0) {
            for (int tried = 0; tried < 65535; ++tried) {
                if (taken.insert(cursor).second) {
                    n.localPort = cursor;
                    break;
                }
                cursor = cursor % 65535 + 1;
            }
        }
        if (n.localListen.empty()) n.localListen = p.settings.defaultListen;
        if (n.localAuth.username.empty()) n.localAuth = Auth{};
        if (n.tls.empty()) n.tls = "none";
        if (n.network.empty()) n.network = "tcp";
        // 刷新可用性判定
        std::string reason;
        n.supported = outbound::check(n, reason);
        n.reason = n.supported ? "" : reason;
    }

    ensureDefaultNode(p);
}

void ensureDefaultNode(Profile& p) {
    const Node* node = config::defaultNode(p.nodes, p.settings);
    p.settings.defaultNodeId = node ? node->id : "";
}

}  // namespace store
