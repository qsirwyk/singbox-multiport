// 可选的监听地址：回环 / 全部网卡 / 本机各个局域网地址
#pragma once
#include <string>
#include <vector>

namespace netinfo {

struct ListenOption {
    std::string value;  // 实际写进配置的地址
    std::string label;  // 界面上显示的文字
};

std::vector<ListenOption> listenOptions();

}  // namespace netinfo
