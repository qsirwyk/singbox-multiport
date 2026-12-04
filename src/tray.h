// 托盘图标 + 右键菜单
#pragma once
#include <string>

namespace tray {

// 菜单项命令 id（通过 WM_COMMAND 回到窗口过程）
enum Command {
    CMD_TOGGLE_WINDOW = 0xA001,
    CMD_START = 0xA002,
    CMD_STOP = 0xA003,
    CMD_RESTART = 0xA004,
    CMD_PROBE = 0xA005,
    CMD_IMPORT_CLIPBOARD = 0xA006,
    CMD_QUIT = 0xA007,
    CMD_SET_SYSTEM_PROXY = 0xA008,
    CMD_CLEAR_SYSTEM_PROXY = 0xA009,
};

/** trayMsg 是自定义消息 id，托盘事件会发到窗口 */
bool add(void* hwnd, unsigned trayMsg, bool systemProxyEnabled);
void remove();

/** 内核或系统代理状态变化时更新图标和悬停提示 */
void update(bool running, int ports, bool systemProxyEnabled);

/** 右键弹菜单 */
void showMenu(void* hwnd, bool running, bool windowVisible);

}  // namespace tray
