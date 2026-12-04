// 生成 sing-box 配置
// 默认代理和节点的独立端口各有一个 mixed 入站，按 inbound tag 定向
#pragma once
#include <string>
#include <vector>

#include "json.h"
#include "model.h"

namespace config {

struct SummaryLine {
    std::string nodeId;
    int port = 0;
    std::string listen;
    std::string node;
    std::string remark;
    std::string type;
};

struct Result {
    bool ok = false;
    js::Value config;
    std::vector<std::string> errors;
    std::vector<std::string> warnings;
    std::vector<SummaryLine> summary;
};

/** 当前该生效的入站清单，生成和探测共用 */
const Node* defaultNode(const std::vector<Node>& nodes, const Settings& s);
std::vector<Entry> activeEntries(const std::vector<Node>& nodes, const Settings& s);

Result generate(const std::vector<Node>& nodes, const Settings& s);

}  // namespace config
