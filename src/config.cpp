#include "config.h"

#include <map>

#include "outbound.h"
#include "util.h"

namespace config {

namespace {

Entry makeEntry(const Node& n, int port, const std::string& listen, const Auth& auth) {
    Entry e;
    e.node = n;
    e.port = port;
    e.listen = listen.empty() ? "127.0.0.1" : listen;
    if (!auth.empty()) e.auth = auth;
    e.label = n.remark.empty() ? n.name : (n.remark + "（" + n.name + "）");
    return e;
}

}  // namespace

const Node* defaultNode(const std::vector<Node>& nodes, const Settings& s) {
    const Node* first = nullptr;
    const Node* enabled = nullptr;
    for (const Node& n : nodes) {
        if (!n.supported) continue;
        if (n.id == s.defaultNodeId) return &n;
        if (!first) first = &n;
        if (!enabled && n.enabled) enabled = &n;
    }
    return enabled ? enabled : first;
}

std::vector<Entry> activeEntries(const std::vector<Node>& nodes, const Settings& s) {
    std::vector<Entry> out;
    if (const Node* n = defaultNode(nodes, s))
        out.push_back(makeEntry(*n, kDefaultProxyPort, s.defaultProxyListen, s.defaultProxyAuth));
    for (const Node& n : nodes) {
        if (!n.enabled) continue;
        out.push_back(makeEntry(n, n.localPort,
                                n.localListen.empty() ? s.defaultListen : n.localListen,
                                n.localAuth));
    }
    return out;
}

Result generate(const std::vector<Node>& nodes, const Settings& s) {
    Result res;
    std::vector<Entry> entries = activeEntries(nodes, s);
    if (entries.empty()) res.errors.push_back("没有可用节点，请先导入节点");

    // 按端口号去重，不看监听地址：入站 tag 是 in-<port>，同号不同地址会撞 tag，
    // 而且 127.0.0.1:P 和 0.0.0.0:P 同时监听本身就是有歧义的配置
    struct Taken {
        std::string label;
        std::string listen;
    };
    std::map<int, Taken> seenPort;

    js::Value inbounds = js::Value::array();
    js::Value rules = js::Value::array();
    std::vector<std::pair<std::string, js::Value>> outbounds;  // tag -> 出站，保持顺序

    for (const Entry& e : entries) {
        if (e.port < 1 || e.port > 65535) {
            res.errors.push_back("「" + e.label + "」的端口非法：" + std::to_string(e.port));
            continue;
        }
        auto it = seenPort.find(e.port);
        if (it != seenPort.end()) {
            res.errors.push_back("端口 " + std::to_string(e.port) + " 重复：「" +
                                 it->second.label + "」(" + it->second.listen + ") 和「" +
                                 e.label + "」(" + e.listen + ") 用了同一个端口号");
            continue;
        }
        seenPort[e.port] = Taken{e.label, e.listen};

        js::Value ob;
        std::string reason;
        if (!outbound::build(e.node, ob, reason)) {
            res.errors.push_back("「" + e.label + "」用不了：" + reason);
            continue;
        }
        const std::string outTag = ob.str("tag");
        bool exists = false;
        for (const auto& pair : outbounds)
            if (pair.first == outTag) exists = true;
        if (!exists) outbounds.emplace_back(outTag, ob);

        const std::string inTag = "in-" + std::to_string(e.port);
        js::Value inbound = js::Value::object();
        inbound.set("type", "mixed");
        inbound.set("tag", inTag);
        inbound.set("listen", e.listen);
        inbound.set("listen_port", e.port);
        if (!e.auth.empty()) {
            js::Value user = js::Value::object();
            user.set("username", e.auth.username);
            user.set("password", e.auth.password);
            js::Value users = js::Value::array();
            users.push(user);
            inbound.set("users", users);
        } else if (e.listen != "127.0.0.1" && e.listen != "::1" && e.listen != "localhost") {
            res.warnings.push_back("「" + e.label + "」监听在 " + e.listen +
                                   " 且没设账号密码，同网段任何人都能用这个代理");
        }
        inbounds.push(inbound);

        js::Value rule = js::Value::object();
        js::Value inboundTags = js::Value::array();
        inboundTags.push(inTag);
        rule.set("inbound", inboundTags);
        rule.set("action", "route");
        rule.set("outbound", outTag);
        rules.push(rule);

        SummaryLine line;
        line.nodeId = e.node.id;
        line.port = e.port;
        line.listen = e.listen;
        line.node = e.node.name;
        line.remark = e.node.remark;
        line.type = e.node.type;
        res.summary.push_back(line);
    }

    if (!res.errors.empty()) {
        res.ok = false;
        return res;
    }

    js::Value root = js::Value::object();

    js::Value log = js::Value::object();
    log.set("level", s.logLevel.empty() ? "info" : s.logLevel);
    log.set("timestamp", true);
    root.set("log", log);

    // 本地 DNS 只用于解析节点自己的域名地址；业务域名交给远端节点解析，不在本地泄漏
    js::Value dns = js::Value::object();
    js::Value servers = js::Value::array();
    js::Value local = js::Value::object();
    local.set("type", "local");
    local.set("tag", "local");
    servers.push(local);
    dns.set("servers", servers);
    root.set("dns", dns);

    root.set("inbounds", inbounds);

    js::Value obArr = js::Value::array();
    for (auto& pair : outbounds) obArr.push(pair.second);
    js::Value direct = js::Value::object();
    direct.set("type", "direct");
    direct.set("tag", "direct");
    obArr.push(direct);
    root.set("outbounds", obArr);

    js::Value route = js::Value::object();
    route.set("rules", rules);
    route.set("final", "direct");
    route.set("default_domain_resolver", "local");
    root.set("route", route);

    res.config = root;
    res.ok = true;
    return res;
}

}  // namespace config
