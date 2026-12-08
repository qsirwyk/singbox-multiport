// profiles.json 读写 + 端口分配
#pragma once
#include <string>
#include <vector>

#include "model.h"

namespace store {

struct Profile {
    Settings settings;
    std::vector<Node> nodes;
    std::vector<Subscription> subscriptions;
};

/** 读配置；文件不存在返回 false（调用方用默认值即可）。notice 带回提示信息 */
bool load(const std::wstring& path, Profile& p, std::string& notice);
bool save(const std::wstring& path, const Profile& p);

/** 补齐缺失的本地字段：没有端口的节点从 basePort 起分配且不与已有重复 */
void normalize(Profile& p);

void ensureDefaultNode(Profile& p);

}  // namespace store
