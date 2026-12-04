// 全局热键字符串解析："Home" / "End" / "Ctrl+Alt+H" / "F9"
#pragma once
#include <string>

namespace hotkey {

/** 解析成 RegisterHotKey 要的 mods + 虚拟键码；无法识别返回 false */
bool parse(const std::string& spec, unsigned& mods, unsigned& vk);

/** 是不是"不带修饰键"的热键 —— 这种会被全局独占，要给用户提个醒 */
bool isBareKey(const std::string& spec);

}  // namespace hotkey
