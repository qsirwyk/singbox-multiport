// 字符串 / 编码 / 文件 / 时间 小工具
#pragma once
#include <string>
#include <string_view>
#include <vector>

namespace util {

// UTF-8 <-> UTF-16（Win32 API 一律用宽字符，界面和配置一律用 UTF-8）
std::wstring toWide(const std::string& utf8);
std::string toUtf8(const std::wstring& wide);

std::string trim(const std::string& s);
std::string lower(const std::string& s);
std::vector<std::string> split(const std::string& s, char sep);
std::vector<std::string> splitLines(const std::string& s);
bool startsWith(const std::string& s, const std::string& prefix);
bool endsWith(const std::string& s, const std::string& suffix);
bool contains(const std::string& s, const std::string& sub);
std::string replaceAll(std::string s, const std::string& from, const std::string& to);

/** base64 解码，兼容 url-safe 和缺省填充；失败返回 false */
bool base64Decode(const std::string& in, std::string& out);
std::string base64Encode(const std::string& in);
/** 百分号解码（%E4%B8%AD -> 中） */
std::string urlDecode(const std::string& in);
/** 百分号编码，未保留字符全部转义 */
std::string urlEncode(const std::string& in);

/** 简易 URL 拆解，够解析 vless://uuid@host:port?query#frag 这类分享链接 */
struct Uri {
    std::string scheme;
    std::string user;      // @ 前面的部分（已解码）
    std::string host;
    int port = 0;
    std::string path;
    std::string query;     // 不含 ?
    std::string fragment;  // 已解码
    bool ok = false;
};
Uri parseUri(const std::string& raw);
/** 取 query 里的参数，缺省返回 def */
std::string queryGet(const std::string& query, const std::string& key,
                     const std::string& def = "");

bool readFile(const std::wstring& path, std::string& out);
bool writeFileAtomic(const std::wstring& path, std::string_view data);
bool fileExists(const std::wstring& path);
bool ensureDir(const std::wstring& path);

std::string nowClock();  // "15:04:05"
long long nowMs();

/** sha1 的十六进制前 16 位，用来给节点算指纹 */
std::string shortHash(std::string_view data);

std::string randomId(const char* prefix);

}  // namespace util
