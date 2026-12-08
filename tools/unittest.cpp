// 逻辑层单元测试：JSON / 链接解析 / 出站转换 / 配置生成 / 持久化
// 控制台程序，退出码非 0 表示有失败项
#include <windows.h>

#include <cstdio>
#include <string>

#include "config.h"
#include "json.h"
#include "hotkey.h"
#include "links.h"
#include "outbound.h"
#include "store.h"
#include "subscription.h"
#include "util.h"

static int g_fail = 0;

static void ok(bool cond, const std::string& label, const std::string& detail = "") {
    if (cond) {
        printf("  [ok] %s\n", label.c_str());
    } else {
        ++g_fail;
        printf("  [FAIL] %s\n", label.c_str());
        if (!detail.empty()) printf("         %s\n", detail.c_str());
    }
}

static void section(const char* name) { printf("\n== %s ==\n", name); }

/* ---------------- JSON ---------------- */
static void testJson() {
    section("JSON");
    js::Value v;
    std::string err;

    ok(js::parse(R"({"a":1,"b":"x","c":[1,2,{"d":true}],"e":null})", v, err),
       "解析嵌套对象", err);
    ok(v.integer("a") == 1 && v.str("b") == "x", "取值 a=1 b=x");
    const js::Value* c = v.find("c");
    ok(c && c->isArr() && c->arr().size() == 3, "数组长度 3");
    ok(c && c->arr()[2].boolean("d"), "嵌套对象里的 bool");

    ok(js::parse(R"({"s":"中文 中文 \"quoted\" \\ \n"})", v, err), "转义与 UTF-8", err);
    ok(v.str("s").find("中文 中文") == 0, "\\u 转义解出中文", v.str("s"));

    ok(!js::parse("{\"a\":1,", v, err), "截断的 JSON 被拒绝");
    ok(!js::parse("", v, err), "空串被拒绝");
    ok(js::parse("{\"a\":1,}", v, err), "容忍末尾逗号", err);

    // 生成：键序保持、字符串转义
    js::Value o = js::Value::object();
    o.set("type", "mixed");
    o.set("listen_port", 10810);
    o.set("note", "引号\"和反斜杠\\");
    std::string dumped = o.dump();
    ok(dumped.find("\"type\":\"mixed\"") == 1, "生成保持键序", dumped);
    ok(dumped.find("\\\"") != std::string::npos && dumped.find("\\\\") != std::string::npos,
       "生成正确转义", dumped);

    js::Value back;
    ok(js::parse(dumped, back, err) && back.integer("listen_port") == 10810, "生成能被解析回来",
       err);
}

/* ---------------- 工具 ---------------- */
static void testUtil() {
    section("util");
    std::string out;
    ok(util::base64Decode("aGVsbG8=", out) && out == "hello", "base64 标准");
    ok(util::base64Decode("aGVsbG8", out) && out == "hello", "base64 缺填充");
    // url-safe 字母表：'-' 和 '_' 分别是 62/63，"-_8" 应解出 0xFB 0xFF
    ok(util::base64Decode("-_8", out) && out.size() == 2 &&
           (unsigned char)out[0] == 0xFB && (unsigned char)out[1] == 0xFF,
       "base64 url-safe 字母表");
    ok(!util::base64Decode("abc!def", out), "base64 非法字符被拒绝");
    ok(util::urlDecode("%E4%B8%AD%E6%96%87") == "中文", "百分号解码");

    util::Uri u = util::parseUri("vless://uuid-1@a.example.com:443?type=ws&path=%2Fabc#名字");
    ok(u.ok && u.scheme == "vless" && u.user == "uuid-1" && u.host == "a.example.com" &&
           u.port == 443,
       "URI 拆解");
    ok(util::queryGet(u.query, "type") == "ws" && util::queryGet(u.query, "path") == "/abc",
       "query 取值并解码");
    ok(u.fragment == "名字", "fragment 解码", u.fragment);

    util::Uri v6 = util::parseUri("trojan://pw@[2001:db8::1]:8443");
    ok(v6.ok && v6.host == "2001:db8::1" && v6.port == 8443, "IPv6 地址", v6.host);
}

/* ---------------- 链接解析 ---------------- */
static void testLinks() {
    section("链接解析");
    Node n;
    std::string err;

    // vmess: base64(JSON)
    const char* vmessJson =
        R"({"v":"2","ps":"测试vmess","add":"a.example.com","port":"443","id":"11111111-2222-3333-4444-555555555555","aid":"0","scy":"auto","net":"ws","path":"/p","host":"a.example.com","tls":"tls"})";
    std::string b64;
    {  // 手搓 base64 编码（测试里只用一次）
        static const char* abc =
            "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string in = vmessJson;
        for (size_t i = 0; i < in.size(); i += 3) {
            unsigned v = (unsigned char)in[i] << 16;
            if (i + 1 < in.size()) v |= (unsigned char)in[i + 1] << 8;
            if (i + 2 < in.size()) v |= (unsigned char)in[i + 2];
            b64 += abc[(v >> 18) & 63];
            b64 += abc[(v >> 12) & 63];
            b64 += i + 1 < in.size() ? abc[(v >> 6) & 63] : '=';
            b64 += i + 2 < in.size() ? abc[v & 63] : '=';
        }
    }
    n = Node();
    ok(links::parseOne("vmess://" + b64, n, err), "vmess 解析", err);
    ok(n.type == "vmess" && n.name == "测试vmess" && n.server == "a.example.com" &&
           n.port == 443 && n.network == "ws" && n.tls == "tls" && n.path == "/p",
       "vmess 字段正确");

    n = Node();
    ok(links::parseOne(
           "vless://aaaa-bbbb@b.example.com:12345?encryption=none&security=reality&sni=x.com&fp="
           "chrome&pbk=PUBKEY&sid=abcd&type=tcp&flow=xtls-rprx-vision#vless节点",
           n, err),
       "vless+reality 解析", err);
    ok(n.type == "vless" && n.uuid == "aaaa-bbbb" && n.tls == "reality" &&
           n.publicKey == "PUBKEY" && n.shortId == "abcd" && n.flow == "xtls-rprx-vision",
       "vless+reality 字段正确");

    n = Node();
    ok(links::parseOne("trojan://pass@c.example.com:443?sni=c.example.com#t", n, err),
       "trojan 解析", err);
    ok(n.type == "trojan" && n.password == "pass" && n.tls == "tls", "trojan 默认开 TLS");

    n = Node();
    ok(links::parseOne(
           "hysteria2://pw@d.example.com:8443?sni=d.example.com&insecure=1&obfs=salamander&obfs-"
           "password=ob#hy2",
           n, err),
       "hysteria2 解析", err);
    ok(n.type == "hysteria2" && n.password == "pw" && n.obfsPassword == "ob" && n.insecure,
       "hysteria2 字段正确");

    n = Node();
    ok(links::parseOne("ss://YWVzLTI1Ni1nY206cGFzc3dvcmQ@e.example.com:8388#ss节点", n, err),
       "ss SIP002 解析", err);
    ok(n.type == "shadowsocks" && n.method == "aes-256-gcm" && n.password == "password" &&
           n.port == 8388,
       "ss 字段正确");

    n = Node();
    ok(!links::parseOne("ssr://whatever", n, err) && util::contains(err, "SSR"),
       "ssr 被拒绝", err);
    n = Node();
    ok(!links::parseOne("http://example.com", n, err), "非分享链接被拒绝", err);

    // 多行 + 去重指纹
    links::ParseResult r = links::parseMany(
        "vless://u1@f.example.com:443?type=tcp#a\n"
        "ssr://bad\n"
        "trojan://pw@g.example.com:443#b\n");
    ok(r.nodes.size() == 2 && r.errors.size() == 1, "多行解析：2 成功 1 失败",
       std::to_string(r.nodes.size()) + "/" + std::to_string(r.errors.size()));

    Node a = r.nodes[0], a2 = r.nodes[0];
    a2.name = "改了名字";
    ok(links::fingerprint(a) == links::fingerprint(a2), "指纹忽略备注名");
    a2.server = "other.example.com";
    ok(links::fingerprint(a) != links::fingerprint(a2), "指纹区分服务器地址");

    // 反向生成分享链接：parseOne(toShareLink(n)) 的指纹必须和原节点一致
    const char* roundTrip[] = {
        "vmess://" ,  // 占位，下面用上面那条 vmess
        "vless://aaaa-bbbb@b.example.com:12345?encryption=none&security=reality&sni=x.com&fp="
        "chrome&pbk=PUBKEY&sid=abcd&type=tcp&flow=xtls-rprx-vision#vless节点",
        "vless://u2@h.example.com:443?security=tls&type=ws&path=%2Fws%3Fed%3D2048&host=h.cdn.com"
        "&sni=h.cdn.com&alpn=h2,http/1.1#ws 节点",
        "trojan://p%40ss%3Aword@c.example.com:443?sni=c.example.com&allowInsecure=1#t",
        "hysteria2://pw@d.example.com:8443?sni=d.example.com&insecure=1&obfs=salamander&obfs-"
        "password=ob&upmbps=50&downmbps=200#hy2",
        "ss://YWVzLTI1Ni1nY206cGFzc3dvcmQ@e.example.com:8388#ss节点",
        "vless://u3@[2001:db8::1]:443?security=none&type=tcp#v6",
    };
    for (const char* raw : roundTrip) {
        std::string src = raw;
        if (src == "vmess://") src += b64;
        Node orig, back;
        std::string e1, e2;
        bool p1 = links::parseOne(src, orig, e1);
        orig.remark = "我的备注";
        std::string link = links::toShareLink(orig);
        bool p2 = !link.empty() && links::parseOne(link, back, e2);
        ok(p1 && p2 && links::fingerprint(orig) == links::fingerprint(back) &&
               back.name == "我的备注" && back.insecure == orig.insecure &&
               back.alpn == orig.alpn && back.upMbps == orig.upMbps,
           "往返 " + orig.type + " " + orig.server, e1 + e2 + " -> " + link);
    }
    Node socksNode;
    socksNode.type = "socks";
    ok(links::toShareLink(socksNode).empty(), "不支持的类型返回空串");

    ok(links::looksLikeLinks("随便一段话 vless://x 还有别的"), "剪贴板内容识别");
    ok(!links::looksLikeLinks("just some text"), "普通文本不误判");
}

/* ---------------- 出站转换 ---------------- */
static void testOutbound() {
    section("出站转换");
    std::string err, reason;
    js::Value ob;

    Node n;
    n.id = "n_test";
    n.type = "vless";
    n.server = "a.com";
    n.port = 443;
    n.uuid = "uuid";
    n.network = "tcp";
    n.tls = "tls";
    n.flow = "xtls-rprx-vision";
    n.fingerprint = "edge";
    ok(outbound::build(n, ob, reason), "vless/tcp/tls/vision", reason);
    ok(ob.str("type") == "vless" && ob.str("flow") == "xtls-rprx-vision" &&
           ob.str("packet_encoding") == "xudp",
       "vless 基本字段");
    const js::Value* tls = ob.find("tls");
    ok(tls && tls->boolean("enabled") && tls->str("server_name") == "a.com", "TLS 块");
    const js::Value* utls = tls ? tls->find("utls") : nullptr;
    ok(utls && utls->str("fingerprint") == "edge", "uTLS 指纹透传");

    n.flow = "xtls-rprx-direct";
    ok(!outbound::build(n, ob, reason) && util::contains(reason, "vision"), "非 vision flow 拒绝",
       reason);
    n.flow = "xtls-rprx-vision";

    n.network = "xhttp";
    ok(!outbound::build(n, ob, reason) && util::contains(reason, "xhttp"), "xhttp 拒绝", reason);
    n.network = "kcp";
    ok(!outbound::build(n, ob, reason) && util::contains(reason, "mKCP"), "mKCP 拒绝", reason);

    n.network = "tcp";
    n.headerType = "http";
    ok(!outbound::build(n, ob, reason) && util::contains(reason, "HTTP 伪装"),
       "tcp+http 伪装拒绝", reason);
    n.headerType = "none";

    // reality 必须带 utls
    n.tls = "reality";
    n.publicKey = "pk";
    n.shortId = "sid";
    n.fingerprint = "";
    ok(outbound::build(n, ob, reason), "reality 生成", reason);
    tls = ob.find("tls");
    const js::Value* reality = tls ? tls->find("reality") : nullptr;
    utls = tls ? tls->find("utls") : nullptr;
    ok(reality && reality->str("public_key") == "pk" && reality->str("short_id") == "sid",
       "reality 字段");
    ok(utls && utls->boolean("enabled"), "reality 自动补 utls（sing-box 强制要求）");

    // ws + ?ed= 早期数据
    Node w;
    w.id = "n_ws";
    w.type = "vmess";
    w.server = "b.com";
    w.port = 80;
    w.uuid = "u";
    w.network = "ws";
    w.path = "/p?ed=2048";
    w.host = "b.com";
    w.tls = "none";
    ok(outbound::build(w, ob, reason), "vmess/ws 生成", reason);
    const js::Value* tr = ob.find("transport");
    ok(tr && tr->str("type") == "ws" && tr->str("path") == "/p" &&
           tr->integer("max_early_data") == 2048 &&
           tr->str("early_data_header_name") == "Sec-WebSocket-Protocol",
       "ws 早期数据参数拆解");
    const js::Value* headers = tr ? tr->find("headers") : nullptr;
    ok(headers && headers->str("Host") == "b.com", "ws Host 头");

    // hysteria2 obfs
    Node h;
    h.id = "n_hy";
    h.type = "hysteria2";
    h.server = "c.com";
    h.port = 8443;
    h.password = "pw";
    h.obfsPassword = "ob";
    h.sni = "c.com";
    h.insecure = true;
    ok(outbound::build(h, ob, reason), "hysteria2 生成", reason);
    const js::Value* obfs = ob.find("obfs");
    ok(obfs && obfs->str("type") == "salamander" && obfs->str("password") == "ob", "salamander obfs");
    ok(ob.find("tls") && ob.find("tls")->boolean("enabled"), "hysteria2 强制 TLS");

    Node bad;
    bad.id = "x";
    bad.type = "vless";
    bad.server = "a.com";
    bad.port = 443;
    ok(!outbound::build(bad, ob, reason) && util::contains(reason, "UUID"), "缺 UUID 拒绝", reason);

    Node unknown;
    unknown.id = "y";
    unknown.type = "tuic";
    unknown.server = "a.com";
    unknown.port = 443;
    ok(!outbound::build(unknown, ob, reason) && util::contains(reason, "tuic"), "未支持协议拒绝",
       reason);
    (void)err;
}

/* ---------------- 配置生成 ---------------- */
static Node mkNode(const std::string& id, const std::string& name, int localPort, bool enabled) {
    Node n;
    n.id = id;
    n.name = name;
    n.type = "vless";
    n.server = name + ".example.com";
    n.port = 443;
    n.uuid = "uuid-" + id;
    n.network = "tcp";
    n.tls = "tls";
    n.localPort = localPort;
    n.localListen = "127.0.0.1";
    n.enabled = enabled;
    return n;
}

static void testConfig() {
    section("配置生成");
    std::vector<Node> nodes = {mkNode("a", "na", 10810, true), mkNode("b", "nb", 10811, true),
                               mkNode("c", "nc", 10812, false)};
    Settings s;

    config::Result r = config::generate(nodes, s);
    ok(r.ok, "默认代理与独立端口配置生成成功",
       r.errors.empty() ? "" : r.errors[0]);
    const js::Value* inbounds = r.config.find("inbounds");
    ok(inbounds && inbounds->arr().size() == 3, "默认代理和两个独立端口");
    ok(r.summary.size() == 3 && r.summary[0].port == 10808 &&
           r.summary[0].nodeId == "a" && r.summary[1].port == 10810, "默认节点与端口摘要正确");
    const js::Value* route = r.config.find("route");
    const js::Value* rules = route ? route->find("rules") : nullptr;
    ok(rules && rules->arr().size() == 3, "每个入口一条 route 规则");
    ok(route && route->str("final") == "direct" &&
           route->str("default_domain_resolver") == "local",
       "route 兜底与域名解析器");
    const js::Value* dns = r.config.find("dns");
    const js::Value* servers = dns ? dns->find("servers") : nullptr;
    ok(servers && servers->arr().size() == 1 && servers->arr()[0].str("type") == "local",
       "本地 DNS（1.12 方言）");
    // 入站 tag 必须含端口号
    ok(inbounds && inbounds->arr()[0].str("tag") == "in-10808", "默认入站 tag");

    // 端口撞车
    nodes[1].localPort = 10810;
    r = config::generate(nodes, s);
    ok(!r.ok && util::contains(r.errors[0], "端口 10810 重复"), "同端口号被拒绝",
       r.errors.empty() ? "" : r.errors[0]);

    // 同端口号不同监听地址也要拒（否则 inbound tag 撞车）
    nodes[1].localListen = "0.0.0.0";
    r = config::generate(nodes, s);
    ok(!r.ok && util::contains(r.errors[0], "端口 10810 重复"),
       "同端口号不同监听地址也被拒绝（避免 duplicate inbound tag）",
       r.errors.empty() ? "" : r.errors[0]);
    nodes[1].localPort = 10811;
    nodes[1].localListen = "127.0.0.1";

    // 0.0.0.0 无认证要告警，带认证则不告警
    nodes[0].localListen = "0.0.0.0";
    r = config::generate(nodes, s);
    ok(r.ok && !r.warnings.empty() && util::contains(r.warnings[0], "0.0.0.0"),
       "裸暴露 0.0.0.0 有告警");
    nodes[0].localAuth = Auth{"u", "p"};
    r = config::generate(nodes, s);
    ok(r.ok && r.warnings.empty(), "带认证后不再告警");
    const js::Value* users = r.config.find("inbounds")->arr()[1].find("users");
    ok(users && users->arr().size() == 1 && users->arr()[0].str("username") == "u",
       "认证写入 inbound.users");
    nodes[0].localListen = "127.0.0.1";
    nodes[0].localAuth = Auth{};

    // 独立端口全部关闭时仍保留默认代理。
    for (Node& n : nodes) n.enabled = false;
    s.defaultNodeId = "c";
    s.defaultProxyAuth = {"default-user", "default-password"};
    r = config::generate(nodes, s);
    ok(r.ok && r.summary.size() == 1 && r.summary[0].port == 10808 &&
           r.summary[0].nodeId == "c", "关闭所有独立端口后保留选中的默认节点");
    users = r.ok ? r.config.find("inbounds")->arr()[0].find("users") : nullptr;
    ok(users && users->arr()[0].str("username") == "default-user", "10808 使用自己的认证");
    nodes[0].enabled = nodes[1].enabled = true;
    s.defaultNodeId = "b";
    r = config::generate(nodes, s);
    rules = r.ok ? r.config.find("route")->find("rules") : nullptr;
    ok(rules && rules->arr()[0].str("outbound") == rules->arr()[2].str("outbound") &&
           rules->arr()[0].str("outbound") != rules->arr()[1].str("outbound"),
       "切换默认节点只改变 10808 的出口");
    nodes[0].localPort = 10808;
    r = config::generate(nodes, s);
    ok(!r.ok && util::contains(r.errors[0], "端口 10808 重复"), "独立端口不能使用 10808");
    nodes[0].localPort = 10810;

    // 不可用节点
    nodes[0].network = "xhttp";
    r = config::generate(nodes, s);
    ok(!r.ok && util::contains(r.errors[0], "xhttp"), "不可用节点在生成时被拒绝",
       r.errors.empty() ? "" : r.errors[0]);
}

/* ---------------- 持久化 ---------------- */
static void testStore() {
    section("持久化");
    const std::wstring path = L"build\\test-profiles.json";
    DeleteFileW(path.c_str());

    store::Profile p;
    p.settings.defaultNodeId = "a";
    p.settings.defaultProxyAuth = Auth{"su", "sp"};
    p.settings.hotkeyShow = "Ctrl+Alt+H";
    p.settings.theme = "daylight";
    p.settings.fontPath = "D:\\fonts\\custom.ttf";
    p.settings.fontSize = 20;
    p.nodes.push_back(mkNode("a", "na", 10810, true));
    p.nodes.push_back(mkNode("b", "nb", 10811, false));
    p.nodes[0].remark = "香港";
    p.nodes[0].localAuth = Auth{"u1", "p1"};
    p.nodes[0].alpn = {"h2", "http/1.1"};

    ok(store::save(path, p), "写入 profiles.json");

    store::Profile q;
    std::string notice;
    ok(store::load(path, q, notice), "读回 profiles.json", notice);
    ok(q.settings.defaultNodeId == "a" && q.settings.defaultProxyAuth.username == "su",
       "设置往返一致");
    ok(q.settings.hotkeyShow == "Ctrl+Alt+H", "热键设置往返一致");
    ok(q.settings.theme == "daylight", "主题设置往返一致");
    ok(q.settings.fontPath == "D:\\fonts\\custom.ttf" && q.settings.fontSize == 20,
       "字体设置往返一致");
    {
        store::Profile badTheme;
        badTheme.settings.theme = "unknown_theme_xyz";
        store::normalize(badTheme);
        ok(badTheme.settings.theme == "graphite", "非法主题名自动回退到默认主题");
    }
    ok(q.nodes.size() == 2 && q.nodes[0].remark == "香港" &&
           q.nodes[0].localAuth.password == "p1" && q.nodes[0].enabled &&
           !q.nodes[1].enabled,
       "节点往返一致");
    ok(q.nodes[0].alpn.size() == 2 && q.nodes[0].alpn[1] == "http/1.1", "alpn 数组往返");
    ok(q.nodes[0].supported, "读回后刷新了可用性判定");

    // 端口冲突自愈
    store::Profile dup;
    dup.nodes.push_back(mkNode("a", "na", 10810, true));
    dup.nodes.push_back(mkNode("b", "nb", 10810, true));
    dup.nodes.push_back(mkNode("c", "nc", 0, true));
    store::normalize(dup);
    ok(dup.nodes[0].localPort == 10810 && dup.nodes[1].localPort != 10810 &&
           dup.nodes[2].localPort != 10810 &&
           dup.nodes[1].localPort != dup.nodes[2].localPort,
       "重复/缺失端口会重新分配",
       std::to_string(dup.nodes[0].localPort) + "," + std::to_string(dup.nodes[1].localPort) +
           "," + std::to_string(dup.nodes[2].localPort));

    store::Profile stale;
    stale.settings.defaultNodeId = "ghost";
    stale.nodes.push_back(mkNode("replacement", "na", 10808, false));
    store::normalize(stale);
    ok(stale.settings.defaultNodeId == "replacement" && stale.nodes[0].localPort != 10808,
       "默认节点失效时回退到可用节点，并为旧独立端口腾出 10808");

    // 坏文件
    util::writeFileAtomic(L"build\\test-broken.json", "{not json");
    store::Profile broken;
    std::string n2;
    ok(!store::load(L"build\\test-broken.json", broken, n2) && !n2.empty(),
       "坏配置被拒绝且给出提示", n2);

    // web 版 v1 格式（nodes + mappings）
    const char* v1 =
        R"({"version":1,"settings":{"mode":"single","singleListen":"0.0.0.0","singleAuth":{"username":"old","password":"pass"},"activeNodeId":"a"},"nodes":[{"id":"a","name":"na","type":"vless","server":"a.com","port":443,"uuid":"u","network":"tcp","tls":"tls"}],)"
        R"("mappings":[{"id":"m1","port":10901,"listen":"0.0.0.0","nodeId":"a","remark":"迁移来的","enabled":true,"auth":{"username":"mu","password":"mp"}}]})";
    util::writeFileAtomic(L"build\\test-v1.json", v1);
    store::Profile mig;
    std::string n3;
    ok(store::load(L"build\\test-v1.json", mig, n3), "读 web 版 v1 配置");
    ok(mig.settings.defaultNodeId == "a" && mig.settings.defaultProxyListen == "0.0.0.0" &&
           mig.settings.defaultProxyAuth.username == "old", "迁移原单节点选项到 10808");
    ok(mig.nodes.size() == 1 && mig.nodes[0].localPort == 10901 &&
           mig.nodes[0].localListen == "0.0.0.0" && mig.nodes[0].enabled &&
           mig.nodes[0].remark == "迁移来的" && mig.nodes[0].localAuth.username == "mu",
       "v1 的 mappings 并入了节点", n3);
    ok(util::contains(n3, "端口映射"), "给出迁移提示", n3);

    DeleteFileW(path.c_str());
    DeleteFileW(L"build\\test-broken.json");
    DeleteFileW(L"build\\test-v1.json");
}

/* ---------------- 热键解析 ---------------- */
static void testHotkey() {
    section("热键解析");
    unsigned mods = 0, vk = 0;

    ok(hotkey::parse("Home", mods, vk) && mods == 0 && vk == VK_HOME, "Home");
    ok(hotkey::parse("End", mods, vk) && mods == 0 && vk == VK_END, "End");
    ok(hotkey::parse("ctrl+alt+h", mods, vk) && (mods & MOD_CONTROL) && (mods & MOD_ALT) &&
           vk == 'H',
       "Ctrl+Alt+H（大小写不敏感）");
    ok(hotkey::parse("Ctrl + Shift + F9", mods, vk) && (mods & MOD_CONTROL) &&
           (mods & MOD_SHIFT) && vk == VK_F9,
       "带空格的 Ctrl+Shift+F9");
    ok(hotkey::parse("Win+PgUp", mods, vk) && (mods & MOD_WIN) && vk == VK_PRIOR, "Win+PgUp");
    ok(hotkey::parse("Alt+1", mods, vk) && (mods & MOD_ALT) && vk == '1', "Alt+1");
    ok(!hotkey::parse("", mods, vk), "空串＝不注册");
    ok(!hotkey::parse("Ctrl", mods, vk), "只有修饰键不算热键");
    ok(!hotkey::parse("怪东西", mods, vk), "不认识的写法被拒绝");
    ok(hotkey::isBareKey("Home") && hotkey::isBareKey("F9"), "裸键识别");
    ok(!hotkey::isBareKey("Ctrl+Alt+H") && !hotkey::isBareKey(""), "带修饰键不算裸键");
}

static void testSubscription() {
    section("订阅");
    const std::string plain =
        "vless://11111111-2222-3333-4444-555555555555@a.com:443?security=tls&type=tcp#A\r\n"
        "trojan://pw@b.com:443#B\n";
    std::string text, err;
    ok(subscription::decodeBody(plain, text, err) && links::parseMany(text).nodes.size() == 2,
       "明文链接列表", err);

    // 整体 base64，带 BOM 和换行
    std::string b64 = util::base64Encode(plain);
    std::string wrapped = "\xEF\xBB\xBF" + b64.substr(0, 20) + "\r\n" + b64.substr(20) + "\n";
    text.clear();
    ok(subscription::decodeBody(wrapped, text, err) && links::parseMany(text).nodes.size() == 2,
       "base64（带 BOM / 换行）", err);

    // url-safe 无填充
    std::string urlsafe = b64;
    for (char& c : urlsafe) {
        if (c == '+') c = '-';
        else if (c == '/') c = '_';
    }
    while (!urlsafe.empty() && urlsafe.back() == '=') urlsafe.pop_back();
    ok(subscription::decodeBody(urlsafe, text, err) && links::parseMany(text).nodes.size() == 2,
       "url-safe base64 无填充", err);

    ok(!subscription::decodeBody("proxies:\n  - name: a\n", text, err) &&
           util::contains(err, "Clash"),
       "Clash YAML 给出明确提示", err);
    ok(!subscription::decodeBody("<html><body>login</body></html>", text, err) &&
           util::contains(err, "网页"),
       "返回网页时给出提示", err);
    ok(!subscription::decodeBody("   \n", text, err), "空内容被拒绝");

    Subscription sub;
    subscription::parseUserInfo("upload=1024; download=2048; total=10737418240; expire=1767225600",
                                sub);
    ok(sub.upload == 1024 && sub.download == 2048 && sub.total == 10737418240LL &&
           sub.expire == 1767225600LL,
       "解析 subscription-userinfo");
    ok(subscription::parseProfileTitle("base64:" + util::base64Encode("我的机场")) == "我的机场",
       "解析 base64 profile-title");
    ok(subscription::nameFromUrl("https://user@sub.example.com:8443/api?token=1") ==
           "sub.example.com",
       "从 URL 推断名称");
    ok(subscription::formatBytes(1536) == "1.50 KB", "流量格式化", subscription::formatBytes(1536));

    // 持久化：订阅 + 节点归属
    const std::wstring path = L"build\\test-subs.json";
    store::Profile p;
    Subscription s1;
    s1.id = "s1";
    s1.name = "机场A";
    s1.url = "https://a.example/sub";
    s1.viaProxy = true;
    s1.updatedAt = 1765180800;
    s1.total = 10737418240LL;
    p.subscriptions.push_back(s1);
    p.nodes.push_back(mkNode("a", "na", 10810, true));
    p.nodes.push_back(mkNode("b", "nb", 10811, false));
    p.nodes[1].subId = "s1";
    p.nodes.push_back(mkNode("c", "nc", 10812, false));
    p.nodes[2].subId = "ghost";  // 订阅已不存在
    ok(store::save(path, p), "写入带订阅的配置");
    store::Profile q;
    std::string notice;
    ok(store::load(path, q, notice), "读回带订阅的配置", notice);
    ok(q.subscriptions.size() == 1 && q.subscriptions[0].name == "机场A" &&
           q.subscriptions[0].viaProxy && q.subscriptions[0].updatedAt == 1765180800 &&
           q.subscriptions[0].total == 10737418240LL,
       "订阅往返一致");
    ok(q.nodes.size() == 3 && q.nodes[0].subId.empty() && q.nodes[1].subId == "s1",
       "节点归属往返一致", "nodes=" + std::to_string(q.nodes.size()));
    ok(q.nodes.size() == 3 && q.nodes[2].subId.empty(), "订阅不存在的节点归回本地");
    DeleteFileW(path.c_str());
}

int main() {
    SetConsoleOutputCP(CP_UTF8);
    testJson();
    testUtil();
    testLinks();
    testOutbound();
    testConfig();
    testStore();
    testSubscription();
    testHotkey();
    printf("\n%s\n", g_fail ? ("结果: " + std::to_string(g_fail) + " 项失败").c_str()
                            : "结果: 全部通过");
    return g_fail ? 1 : 0;
}
