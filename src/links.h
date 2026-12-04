// 分享链接解析：vmess:// vless:// trojan:// hysteria2:// hy2:// ss://
#pragma once
#include <string>
#include <vector>

#include "model.h"

namespace links {

struct LineError {
    std::string line;
    std::string error;
};

struct ParseResult {
    std::vector<Node> nodes;
    std::vector<LineError> errors;
};

/** 解析单条链接；失败时 err 写明原因 */
bool parseOne(const std::string& raw, Node& out, std::string& err);

/** 解析多行文本 */
ParseResult parseMany(const std::string& text);

/** 节点指纹：只取决定"连到哪、怎么连"的字段，备注名不参与 */
std::string fingerprint(const Node& n);

/** 反向生成分享链接（「复制」按钮用）。不支持的类型返回空串 */
std::string toShareLink(const Node& n);

/** 文本里是否含分享链接（用来判断剪贴板内容值不值得解析） */
bool looksLikeLinks(const std::string& text);

}  // namespace links
