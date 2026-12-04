#include "tray.h"

#include <windows.h>
#include <shellapi.h>

#include "app_icon.h"
#include "util.h"

namespace tray {

namespace {

const UINT kIconId = 1;

NOTIFYICONDATAW g_nid = {};
bool g_added = false;
HICON g_proxyOffIcon = nullptr;
HICON g_proxyOnIcon = nullptr;

HICON loadTrayIcon(int resourceId) {
    const HMODULE module = GetModuleHandleW(nullptr);
    const int width = GetSystemMetrics(SM_CXSMICON);
    const int height = GetSystemMetrics(SM_CYSMICON);
    const auto icon = static_cast<HICON>(
        LoadImageW(module, MAKEINTRESOURCEW(resourceId), IMAGE_ICON, width, height, LR_SHARED));
    return icon ? icon : LoadIconW(module, MAKEINTRESOURCEW(IDI_APP));
}

HICON proxyIcon(bool systemProxyEnabled) {
    const HICON icon = systemProxyEnabled ? g_proxyOnIcon : g_proxyOffIcon;
    return icon ? icon : LoadIcon(nullptr, IDI_APPLICATION);
}

}  // namespace

bool add(void* hwndRaw, unsigned trayMsg, bool systemProxyEnabled) {
    HWND hwnd = (HWND)hwndRaw;
    g_proxyOffIcon = loadTrayIcon(IDI_TRAY_PROXY_OFF);
    g_proxyOnIcon = loadTrayIcon(IDI_TRAY_PROXY_ON);

    g_nid = {};
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = hwnd;
    g_nid.uID = kIconId;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = trayMsg;
    g_nid.hIcon = proxyIcon(systemProxyEnabled);
    wcscpy(g_nid.szTip, L"sing-box 多端口分流");

    g_added = Shell_NotifyIconW(NIM_ADD, &g_nid) == TRUE;
    return g_added;
}

void remove() {
    if (g_added) {
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        g_added = false;
    }
}

void update(bool running, int ports, bool systemProxyEnabled) {
    if (!g_added) return;
    g_nid.uFlags = NIF_ICON | NIF_TIP;
    g_nid.hIcon = proxyIcon(systemProxyEnabled);

    std::string tip = "sing-box 多端口分流\n";
    tip += running ? (std::to_string(ports) + " 个端口运行中") : std::string("已停止");
    tip += systemProxyEnabled ? "\n系统代理已开启" : "\n系统代理已关闭";
    std::wstring w = util::toWide(tip);
    if (w.size() > 127) w.resize(127);
    wcscpy(g_nid.szTip, w.c_str());
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

void showMenu(void* hwndRaw, bool running, bool windowVisible) {
    HWND hwnd = (HWND)hwndRaw;
    HMENU menu = CreatePopupMenu();
    if (!menu) return;

    AppendMenuW(menu, MF_STRING, CMD_TOGGLE_WINDOW,
                windowVisible ? L"隐藏窗口 (End 退出 / Home 切换)" : L"显示窗口 (Home)");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (running ? MF_GRAYED : 0), CMD_START, L"启动");
    AppendMenuW(menu, MF_STRING | (running ? 0 : MF_GRAYED), CMD_RESTART, L"重启");
    AppendMenuW(menu, MF_STRING | (running ? 0 : MF_GRAYED), CMD_STOP, L"停止");
    AppendMenuW(menu, MF_STRING | (running ? 0 : MF_GRAYED), CMD_PROBE, L"测全部出口");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING | (running ? 0 : MF_GRAYED), CMD_SET_SYSTEM_PROXY,
                L"自动配置系统代理");
    AppendMenuW(menu, MF_STRING, CMD_CLEAR_SYSTEM_PROXY, L"清除系统代理");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CMD_IMPORT_CLIPBOARD, L"从剪贴板导入节点");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(menu, MF_STRING, CMD_QUIT, L"退出");

    POINT pt;
    GetCursorPos(&pt);
    SetForegroundWindow(hwnd);  // 不然菜单点击外部不会消失
    TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, hwnd, nullptr);
    PostMessageW(hwnd, WM_NULL, 0, 0);
    DestroyMenu(menu);
}

}  // namespace tray
