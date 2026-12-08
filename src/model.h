// 数据模型：一个出口节点 = 一条记录，本地端口直接挂在节点上
#pragma once
#include <optional>
#include <string>
#include <vector>

struct Auth {
    std::string username;
    std::string password;
    bool empty() const { return username.empty(); }
};

struct Node {
    // 标识
    std::string id;      // 内部 id
    std::string srcKey;  // 指纹，重复导入时据此就地更新
    std::string name;    // 分享链接里的名字
    std::string remark;  // 用户自己的备注
    std::string subId;   // 所属订阅 id，空＝本地（手动导入）

    // 连接参数
    std::string type;  // vmess / vless / trojan / shadowsocks / hysteria2 / socks / http
    std::string server;
    int port = 0;  // 远端服务器端口（不是本地监听端口！）
    std::string uuid;
    std::string password;
    std::string method;    // shadowsocks 加密方式
    std::string username;  // socks / http
    std::string cipher;    // vmess security
    int alterId = 0;
    std::string flow;  // vless
    std::string network;     // tcp / ws / grpc / h2 / httpupgrade / quic / xhttp ...
    std::string headerType;  // none / http
    std::string path;
    std::string host;
    std::string tls;  // none / tls / reality
    std::string sni;
    std::string fingerprint;
    std::string publicKey;  // reality
    std::string shortId;    // reality
    std::string obfsPassword;  // hysteria2 salamander
    std::vector<std::string> alpn;
    bool insecure = false;
    int upMbps = 0;
    int downMbps = 0;

    // 本地字段
    int localPort = 0;
    std::string localListen = "127.0.0.1";
    Auth localAuth;
    bool enabled = false;

    // 运行期判定，不持久化
    bool supported = true;
    std::string reason;
};

inline constexpr int kDefaultProxyPort = 10808;

/** 订阅：一个 URL，内容是一批分享链接（明文或整体 base64） */
struct Subscription {
    std::string id;
    std::string name;
    std::string url;
    bool viaProxy = false;    // 经默认代理 10808 拉取（内核在运行时才生效）
    long long updatedAt = 0;  // 上次成功更新（unix 秒）
    // subscription-userinfo 响应头（字节 / unix 秒，0＝未知）
    long long upload = 0, download = 0, total = 0, expire = 0;

    // 运行期状态，不持久化
    bool updating = false;
    std::string lastError;
};

struct Settings {
    int basePort = 10810;
    std::string defaultListen = "127.0.0.1";

    std::string defaultProxyListen = "127.0.0.1";
    Auth defaultProxyAuth;
    std::string defaultNodeId;

    std::string corePath;  // 留空＝自动探测
    std::string logLevel = "info";
    std::string probeUrl =
        "http://ip-api.com/json/?fields=status,message,country,countryCode,city,isp,as,hosting,query";
    int probeTimeoutMs = 8000;
    std::string speedTestUrl = "http://www.gstatic.com/generate_204";
    int speedTestTimeoutMs = 5000;
    std::string downloadSpeedUrl =
        "https://dl.google.com/linux/direct/google-chrome-stable_current_amd64.deb";
    int downloadSpeedMaxMs = 6000;
    std::string latencyMode = "tcp";  // "tcp" = TCP 握手延迟（默认）, "http" = 真连接延迟 (generate_204)

    // 全局热键，空字符串＝不注册
    std::string hotkeyShow = "Home";
    std::string hotkeyQuit = "End";
    bool autoStartCore = true;  // 程序启动时自动拉起内核
    bool alwaysOnTop = false;   // 窗口置顶
    bool showRemarkColumn = true;  // 节点列表是否显示「备注」列

    // 界面外观（空字体＝自动探测同目录 font.ttf/otf/ttc，否则用内置 Go Mono for Powerline + 微软雅黑）
    std::string theme = "graphite";
    std::string fontPath;
    int fontSize = 18;  // 基准字号（px，范围 13~24）
};

/** 一条生效的入站（两种模式都归一成这个）。
 *  节点按值存：探测、生成都在工作线程上跑，不留指向 vector 的悬垂引用。 */
struct Entry {
    Node node;
    int port = 0;
    std::string listen;
    Auth auth;
    std::string label;  // 日志里显示的名字
};

struct IpQuality {
    enum class Status { Unknown, Pending, Available, Failed };
    enum class Type { Unknown, Residential, Datacenter, Mobile };

    Status status = Status::Unknown;
    Type type = Type::Unknown;
    std::optional<bool> broadcast;   // true=广播, false=原生（来自 IPPure isBroadcast）
    std::optional<int> fraudScore;   // IPPure 欺诈分 0-100（越低越干净：<=20 纯净，<=50 一般，>50 较差）
    std::string org;                 // AS 组织 / 运营商
    int asn = 0;
    std::string source;              // "ippure" / "ip-api"
};

struct ProbeResult {
    bool done = false;
    bool ok = false;
    int ms = 0;
    bool tcpLatency = true;
    std::string ip;
    std::string countryCode;
    std::string city;
    std::string error;
    IpQuality quality;
};

struct SpeedResult {
    bool done = false;
    bool ok = false;
    int ms = 0;
    std::string error;
};

struct DownloadSpeedResult {
    bool done = false;
    bool ok = false;
    double peakMBps = 0.0;
    double currentMBps = 0.0;
    double avgMBps = 0.0;
    size_t bytes = 0;
    int ms = 0;
    std::string error;
};
