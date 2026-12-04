// 统一节点模型 -> sing-box 1.12 出站
#pragma once
#include <string>

#include "json.h"
#include "model.h"

namespace outbound {

/** 转成 sing-box 出站；失败时 reason 写明为什么用不了 */
bool build(const Node& n, js::Value& out, std::string& reason);

/** 只做可用性判定，用于界面标灰 */
bool check(const Node& n, std::string& reason);

/** 出站 tag */
std::string tagOf(const Node& n);

}  // namespace outbound
