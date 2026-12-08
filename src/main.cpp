// sing-box 多端口分流 —— ImGui 版（带托盘 + 全局热键）
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <shellapi.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include "app.h"
#include "country_flags.h"
#include "backends/imgui_impl_dx11.h"
#include "backends/imgui_impl_win32.h"
#include "hotkey.h"
#include "imgui.h"
#include "tray.h"
#include "ui.h"
#include "util.h"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {

const wchar_t* kWindowClass = L"SingboxMultiportGui";
const wchar_t* kWindowTitle = L"sing-box 多端口分流";
const UINT WM_TRAY = WM_APP + 1;
const UINT WM_SHOW_FROM_OTHER = WM_APP + 2;
const int HOTKEY_SHOW = 1;
const int HOTKEY_QUIT = 2;

ID3D11Device* g_device = nullptr;
ID3D11DeviceContext* g_context = nullptr;
IDXGISwapChain* g_swap = nullptr;
ID3D11RenderTargetView* g_rtv = nullptr;
HWND g_hWnd = nullptr;
bool g_windowVisible = true;
bool g_selftest = false;
int g_selftestScript = 0;       // 1=多选+右键菜单 2=编辑弹窗 3=设置弹窗
std::string g_selftestTheme;
bool g_selftestSubs = false;  // 启动后更新全部订阅，等更新完再截图
bool g_quit = false;
UINT g_resizeW = 0, g_resizeH = 0;

/* ---------------- DX11 ---------------- */

void createRtv() {
    ID3D11Texture2D* back = nullptr;
    g_swap->GetBuffer(0, IID_PPV_ARGS(&back));
    if (back) {
        g_device->CreateRenderTargetView(back, nullptr, &g_rtv);
        back->Release();
    }
}

void releaseRtv() {
    if (g_rtv) {
        g_rtv->Release();
        g_rtv = nullptr;
    }
}

bool createDevice(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0};
    D3D_FEATURE_LEVEL got;
    HRESULT hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0,
                                               levels, 2, D3D11_SDK_VERSION, &sd, &g_swap,
                                               &g_device, &got, &g_context);
    if (FAILED(hr))
        hr = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, levels, 2,
                                           D3D11_SDK_VERSION, &sd, &g_swap, &g_device, &got,
                                           &g_context);
    if (FAILED(hr)) return false;
    createRtv();
    return true;
}

void destroyDevice() {
    releaseRtv();
    if (g_swap) {
        g_swap->Release();
        g_swap = nullptr;
    }
    if (g_context) {
        g_context->Release();
        g_context = nullptr;
    }
    if (g_device) {
        g_device->Release();
        g_device = nullptr;
    }
}

/** 自检用：把后台缓冲存成 BMP */
bool captureBmp(const char* path) {
    ID3D11Texture2D* back = nullptr;
    if (FAILED(g_swap->GetBuffer(0, IID_PPV_ARGS(&back))) || !back) return false;
    D3D11_TEXTURE2D_DESC desc = {};
    back->GetDesc(&desc);
    D3D11_TEXTURE2D_DESC sd = desc;
    sd.Usage = D3D11_USAGE_STAGING;
    sd.BindFlags = 0;
    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    sd.MiscFlags = 0;

    ID3D11Texture2D* staging = nullptr;
    if (FAILED(g_device->CreateTexture2D(&sd, nullptr, &staging))) {
        back->Release();
        return false;
    }
    g_context->CopyResource(staging, back);
    D3D11_MAPPED_SUBRESOURCE map = {};
    if (FAILED(g_context->Map(staging, 0, D3D11_MAP_READ, 0, &map))) {
        staging->Release();
        back->Release();
        return false;
    }

    const int w = (int)desc.Width, h = (int)desc.Height;
    const int rowBytes = w * 3;
    const int pad = (4 - (rowBytes % 4)) % 4;
    BITMAPFILEHEADER fh = {};
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(BITMAPFILEHEADER) + sizeof(BITMAPINFOHEADER);
    fh.bfSize = fh.bfOffBits + (rowBytes + pad) * h;
    BITMAPINFOHEADER ih = {};
    ih.biSize = sizeof(ih);
    ih.biWidth = w;
    ih.biHeight = h;
    ih.biPlanes = 1;
    ih.biBitCount = 24;
    ih.biCompression = BI_RGB;

    bool ok = false;
    if (FILE* f = fopen(path, "wb")) {
        fwrite(&fh, sizeof(fh), 1, f);
        fwrite(&ih, sizeof(ih), 1, f);
        std::vector<unsigned char> row(rowBytes + pad, 0);
        for (int y = h - 1; y >= 0; --y) {
            const unsigned char* src = (const unsigned char*)map.pData + (size_t)y * map.RowPitch;
            for (int x = 0; x < w; ++x) {
                row[x * 3 + 0] = src[x * 4 + 2];
                row[x * 3 + 1] = src[x * 4 + 1];
                row[x * 3 + 2] = src[x * 4 + 0];
            }
            fwrite(row.data(), 1, row.size(), f);
        }
        fclose(f);
        ok = true;
    }
    g_context->Unmap(staging, 0);
    staging->Release();
    back->Release();
    return ok;
}

/* ---------------- 自检交互脚本 ---------------- */

/** 直接往 ImGui 的输入队列里灌事件（不碰真实鼠标键盘），返回 true 表示脚本已跑完 */
bool runSelftestScript(int frame) {
    ImGuiIO& io = ImGui::GetIO();
    auto click = [&](int row, int button, int at, int target = 0) {
        float x, y;
        const bool ok = target == 1 ? ui::debugEditCenter(row, x, y)
                        : target == 2 ? ui::debugViewCenter(row, x, y)
                                      : ui::debugRowCenter(row, x, y);
        if (frame == at && ok) io.AddMousePosEvent(x, y);
        if (frame == at + 1) io.AddMouseButtonEvent(button, true);
        if (frame == at + 2) io.AddMouseButtonEvent(button, false);
    };
    if (g_selftestScript == 1) {
        // 单击第 0 行 → Shift 点第 2 行（选中 0-2）→ Ctrl 点第 4 行（加选）→ 右键第 1 行弹菜单
        click(0, 0, 10);
        if (frame == 16) io.AddKeyEvent(ImGuiMod_Shift, true);
        click(2, 0, 18);
        if (frame == 23) io.AddKeyEvent(ImGuiMod_Shift, false);
        if (frame == 26) io.AddKeyEvent(ImGuiMod_Ctrl, true);
        click(4, 0, 28);
        if (frame == 33) io.AddKeyEvent(ImGuiMod_Ctrl, false);
        click(1, 1, 36);
        return frame >= 45;
    }
    if (g_selftestScript == 2) {
        click(1, 0, 10, 1);
        return frame >= 22;
    }
    if (g_selftestScript == 4) {
        click(1, 0, 10, 2);
        return frame >= 22;
    }
    return true;
}

/* ---------------- 热键 ---------------- */

void registerHotkeys(HWND hwnd) {
    std::string showSpec, quitSpec;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        showSpec = g_app.profile.settings.hotkeyShow;
        quitSpec = g_app.profile.settings.hotkeyQuit;
    }

    UnregisterHotKey(hwnd, HOTKEY_SHOW);
    UnregisterHotKey(hwnd, HOTKEY_QUIT);

    unsigned mods = 0, vk = 0;
    if (hotkey::parse(showSpec, mods, vk)) {
        if (RegisterHotKey(hwnd, HOTKEY_SHOW, mods | MOD_NOREPEAT, vk))
            g_app.log("热键 " + showSpec + " = 显示/隐藏窗口", LOG_DIM);
        else
            g_app.log("热键 " + showSpec + " 注册失败（被别的程序占用了？）", LOG_WARN);
    } else if (!util::trim(showSpec).empty()) {
        g_app.log("热键写法不认识：" + showSpec, LOG_WARN);
    }

    if (hotkey::parse(quitSpec, mods, vk)) {
        if (RegisterHotKey(hwnd, HOTKEY_QUIT, mods | MOD_NOREPEAT, vk))
            g_app.log("热键 " + quitSpec + " = 退出程序", LOG_DIM);
        else
            g_app.log("热键 " + quitSpec + " 注册失败（被别的程序占用了？）", LOG_WARN);
    } else if (!util::trim(quitSpec).empty()) {
        g_app.log("热键写法不认识：" + quitSpec, LOG_WARN);
    }

    if (hotkey::isBareKey(showSpec) || hotkey::isBareKey(quitSpec))
        g_app.log("提示：不带修饰键的热键（如 Home/End）会被本程序全局独占，"
                  "别的程序里就按不动这些键了。可在设置里改成 Ctrl+Alt+H 之类。",
                  LOG_WARN);
}

/* ---------------- 窗口 ---------------- */

void showWindow(bool show) {
    g_windowVisible = show;
    if (show) {
        ShowWindow(g_hWnd, IsIconic(g_hWnd) ? SW_RESTORE : SW_SHOW);
        SetForegroundWindow(g_hWnd);
    } else {
        ShowWindow(g_hWnd, SW_HIDE);
    }
    tray::update(g_app.proc.running(), g_app.activeCount(), g_app.systemProxyEnabled());
}

/** 当前 DPI 下的窗口边框粗细（无边框窗口的缩放热区、最大化时的内缩都用它） */
int frameThickness(HWND hWnd, bool vertical) {
    const UINT dpi = GetDpiForWindow(hWnd);
    return GetSystemMetricsForDpi(vertical ? SM_CYFRAME : SM_CXFRAME, dpi) +
           GetSystemMetricsForDpi(SM_CXPADDEDBORDER, dpi);
}

/** 无边框窗口的命中测试：四边四角可缩放，标题栏可拖动，其余交给 ImGui */
LRESULT hitTest(HWND hWnd, LPARAM lp) {
    POINT pt = {GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
    ScreenToClient(hWnd, &pt);
    RECT rc;
    GetClientRect(hWnd, &rc);

    if (!IsZoomed(hWnd)) {
        const int bx = frameThickness(hWnd, false), by = frameThickness(hWnd, true);
        const bool left = pt.x < bx, right = pt.x >= rc.right - bx;
        const bool top = pt.y < by, bottom = pt.y >= rc.bottom - by;
        if (top && left) return HTTOPLEFT;
        if (top && right) return HTTOPRIGHT;
        if (bottom && left) return HTBOTTOMLEFT;
        if (bottom && right) return HTBOTTOMRIGHT;
        if (left) return HTLEFT;
        if (right) return HTRIGHT;
        if (bottom) return HTBOTTOM;
        // 顶边只留很窄一条给缩放，否则标题栏按钮的上沿点不到
        if (pt.y < by / 2 + 1) return HTTOP;
    }
    if (ui::isCaptionArea(pt.x, pt.y)) return HTCAPTION;
    return HTCLIENT;
}

LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp) {
    // 命中测试要先于 ImGui：它决定了鼠标消息是客户区的还是标题栏/边框的
    if (msg == WM_NCHITTEST) return hitTest(hWnd, lp);
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wp, lp)) return true;

    switch (msg) {
        case WM_NCCALCSIZE:
            // 客户区铺满整个窗口，系统标题栏和边框都不画（但保留缩放、贴边、动画等原生行为）
            if (wp) {
                if (IsZoomed(hWnd)) {
                    // 最大化时窗口会超出屏幕一圈边框的宽度，往里收回来
                    auto* p = (NCCALCSIZE_PARAMS*)lp;
                    const int bx = frameThickness(hWnd, false), by = frameThickness(hWnd, true);
                    p->rgrc[0].left += bx;
                    p->rgrc[0].right -= bx;
                    p->rgrc[0].top += by;
                    p->rgrc[0].bottom -= by;
                }
                return 0;
            }
            break;

        case WM_NCACTIVATE:
            // 别让系统在激活切换时重画（已经不存在的）非客户区
            return DefWindowProcW(hWnd, msg, wp, -1);

        case WM_GETMINMAXINFO: {
            auto* mmi = (MINMAXINFO*)lp;
            const float scale = (float)GetDpiForWindow(hWnd) / 96.0f;
            mmi->ptMinTrackSize.x = (LONG)(960 * scale);
            mmi->ptMinTrackSize.y = (LONG)(600 * scale);
            return 0;
        }

        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) {
                g_resizeW = LOWORD(lp);
                g_resizeH = HIWORD(lp);
            }
            return 0;

        case WM_SYSCOMMAND:
            if ((wp & 0xfff0) == SC_KEYMENU) return 0;  // 屏蔽 Alt 菜单
            break;

        case WM_CLOSE:
            // 关窗口＝收进托盘，真正退出走托盘菜单或退出热键
            showWindow(false);
            g_app.log("窗口已收进托盘（Home 可唤出，End 退出程序）", LOG_DIM);
            return 0;

        case WM_HOTKEY:
            if (wp == HOTKEY_SHOW) {
                const bool show = !g_windowVisible || IsIconic(hWnd);
                if (show) ui::setAlwaysOnTop(hWnd, true);
                showWindow(show);
            } else if (wp == HOTKEY_QUIT) {
                g_quit = true;
            }
            return 0;

        case WM_SHOW_FROM_OTHER:  // 第二个实例叫我们出来
            showWindow(true);
            return 0;

        case WM_TRAY:
            if (LOWORD(lp) == WM_LBUTTONDBLCLK || LOWORD(lp) == WM_LBUTTONUP)
                showWindow(!g_windowVisible);
            else if (LOWORD(lp) == WM_RBUTTONUP)
                tray::showMenu(hWnd, g_app.proc.running(), g_windowVisible);
            return 0;

        case WM_COMMAND:
            switch (LOWORD(wp)) {
                case tray::CMD_TOGGLE_WINDOW: showWindow(!g_windowVisible); return 0;
                case tray::CMD_START: g_app.startCore(); return 0;
                case tray::CMD_STOP: g_app.stopCore(); return 0;
                case tray::CMD_RESTART: g_app.restartCore(); return 0;
                case tray::CMD_PROBE: g_app.probeAll(); return 0;
                case tray::CMD_SET_SYSTEM_PROXY: g_app.configureSystemProxy(); return 0;
                case tray::CMD_CLEAR_SYSTEM_PROXY: g_app.clearSystemProxy(); return 0;
                case tray::CMD_IMPORT_CLIPBOARD: g_app.importFromClipboard(hWnd); return 0;
                case tray::CMD_QUIT: g_quit = true; return 0;
            }
            break;

        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hWnd, msg, wp, lp);
}

}  // namespace

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    bool startHidden = false;
    {
        int argc = 0;
        LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        for (int i = 1; i < argc; ++i) {
            if (wcscmp(argv[i], L"--selftest") == 0) g_selftest = true;
            if (wcscmp(argv[i], L"--selftest-select") == 0) {
                g_selftest = true;
                g_selftestScript = 1;
            }
            if (wcscmp(argv[i], L"--selftest-edit") == 0) {
                g_selftest = true;
                g_selftestScript = 2;
            }
            if (wcscmp(argv[i], L"--selftest-settings") == 0) {
                g_selftest = true;
                g_selftestScript = 3;
            }
            if (wcscmp(argv[i], L"--selftest-view") == 0) {
                g_selftest = true;
                g_selftestScript = 4;
            }
            if (wcscmp(argv[i], L"--selftest-theme") == 0 && i + 1 < argc) {
                g_selftest = true;
                g_selftestTheme = util::toUtf8(argv[++i]);
            }
            if (wcscmp(argv[i], L"--selftest-subs") == 0) {
                g_selftest = true;
                g_selftestSubs = true;
            }
            if (wcscmp(argv[i], L"--hidden") == 0) startHidden = true;
        }
        LocalFree(argv);
    }

    // 单实例：已经在跑就把那个实例叫出来
    HANDLE once = CreateMutexW(nullptr, FALSE, L"Global\\SingboxMultiportGui.Single");
    if (once && GetLastError() == ERROR_ALREADY_EXISTS && !g_selftest) {
        if (HWND other = FindWindowW(kWindowClass, nullptr))
            PostMessageW(other, WM_SHOW_FROM_OTHER, 0, 0);
        return 0;
    }

    ImGui_ImplWin32_EnableDpiAwareness();

    WNDCLASSEXW wc = {sizeof(wc), CS_CLASSDC, WndProc, 0, 0, hInstance, nullptr,
                      LoadCursor(nullptr, IDC_ARROW), nullptr, nullptr, kWindowClass, nullptr};
    RegisterClassExW(&wc);

    // 自检时把窗口挪到屏幕外：不能最小化，否则客户区 0x0，ImGui 画不出东西
    const int x = g_selftest ? -3000 : CW_USEDEFAULT;
    const int y = g_selftest ? -3000 : CW_USEDEFAULT;
    // 保留 WS_OVERLAPPEDWINDOW 的全部能力（缩放、Aero Snap、最小化动画），
    // 再用 WM_NCCALCSIZE 把系统边框去掉、自己画标题栏
    const float dpiScale = ImGui_ImplWin32_GetDpiScaleForMonitor(
        MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY));
    g_hWnd = CreateWindowW(kWindowClass, kWindowTitle, WS_OVERLAPPEDWINDOW, x, y,
                           (int)(1280 * dpiScale), (int)(800 * dpiScale), nullptr, nullptr,
                           hInstance, nullptr);
    if (!g_hWnd) return 2;
    {
        // 留 1px 的 DWM 边框，系统才会给无边框窗口画阴影；Win11 上顺便启用原生圆角
        MARGINS m = {1, 1, 1, 1};
        DwmExtendFrameIntoClientArea(g_hWnd, &m);
        const DWORD roundPref = 2;  // DWMWCP_ROUND (Win11 22000+, Win10 会静默忽略)
        DwmSetWindowAttribute(g_hWnd, 33 /* DWMWA_WINDOW_CORNER_PREFERENCE */, &roundPref,
                              sizeof(roundPref));
        SetWindowPos(g_hWnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    if (!createDevice(g_hWnd)) {
        if (g_selftest)
            fprintf(stderr, "selftest: DirectX 11 init failed\n");
        else
            MessageBoxW(nullptr, L"DirectX 11 初始化失败", kWindowTitle, MB_ICONERROR);
        DestroyWindow(g_hWnd);
        return 3;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ui::setup(ImGui_ImplWin32_GetDpiScaleForHwnd(g_hWnd));
    ImGui_ImplWin32_Init(g_hWnd);
    ImGui_ImplDX11_Init(g_device, g_context);
    country_flags::load(g_device);

    g_app.init();
    if (!g_selftestTheme.empty()) {
        std::lock_guard<std::mutex> lk(g_app.mu);
        g_app.profile.settings.theme = g_selftestTheme;
    }
    if (g_selftestScript == 3) ui::openSettingsDialog();
    ui::syncAppearance();
    int windowHeight = ui::initialWindowHeight();
    RECT windowRect = {};
    GetWindowRect(g_hWnd, &windowRect);
    MONITORINFO monitor = {};
    monitor.cbSize = sizeof(monitor);
    int windowY = windowRect.top;
    if (!g_selftest && GetMonitorInfoW(MonitorFromWindow(g_hWnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
        const RECT& work = monitor.rcWork;
        windowHeight = std::min(windowHeight, static_cast<int>(work.bottom - work.top));
        windowY = std::clamp(windowY, static_cast<int>(work.top),
                            static_cast<int>(work.bottom) - windowHeight);
    }
    SetWindowPos(g_hWnd, nullptr, windowRect.left, windowY, windowRect.right - windowRect.left,
                 windowHeight, SWP_NOZORDER | SWP_NOACTIVATE);
    {
        bool topmost;
        {
            std::lock_guard<std::mutex> lk(g_app.mu);
            topmost = g_app.profile.settings.alwaysOnTop;
        }
        if (topmost) ui::setAlwaysOnTop(g_hWnd, true);
    }
    bool lastSystemProxy = g_app.systemProxyEnabled();
    tray::add(g_hWnd, WM_TRAY, lastSystemProxy);
    // 自检时不注册全局热键：那会短暂抢占整个系统的 Home/End
    if (!g_selftest) registerHotkeys(g_hWnd);

    g_windowVisible = !startHidden;
    ShowWindow(g_hWnd, g_selftest ? SW_SHOWNOACTIVATE
                                  : (startHidden ? SW_HIDE : SW_SHOWDEFAULT));
    UpdateWindow(g_hWnd);
    bool lastRunning = g_app.proc.running();
    tray::update(lastRunning, g_app.activeCount(), lastSystemProxy);
    int frames = 0;
    int exitCode = 0;
    bool probeStarted = false;

    while (!g_quit) {
        MSG msg;
        // 窗口藏起来的时候别空转烧 CPU/GPU，等消息就行（后台线程照常跑）
        // 最小化时同理：客户区是 0x0，画了也白画
        const bool idle = (!g_windowVisible || IsIconic(g_hWnd)) && !g_selftest;
        if (idle) {
            MsgWaitForMultipleObjects(0, nullptr, FALSE, 500, QS_ALLINPUT);
        }
        bool quitMsg = false;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            if (msg.message == WM_QUIT) quitMsg = true;
        }
        if (quitMsg) break;

        g_app.tick();
        if (g_app.quitRequested.load()) g_quit = true;

        // 即使窗口隐藏，也根据 Windows 的实际系统代理状态更新托盘。
        bool running = g_app.proc.running();
        const bool systemProxy = g_app.systemProxyEnabled();
        if (running != lastRunning || systemProxy != lastSystemProxy) {
            lastRunning = running;
            lastSystemProxy = systemProxy;
            tray::update(running, g_app.activeCount(), systemProxy);
        }

        if (idle) continue;  // 藏起来 / 最小化就不渲染

        if (g_resizeW && g_resizeH) {
            releaseRtv();
            g_swap->ResizeBuffers(0, g_resizeW, g_resizeH, DXGI_FORMAT_UNKNOWN, 0);
            g_resizeW = g_resizeH = 0;
            createRtv();
        }

        bool scriptDone = true;
        if (g_selftestScript) scriptDone = runSelftestScript(frames);
        ui::syncAppearance();
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        ui::draw(g_hWnd);
        ImGui::Render();

        float clear[4] = {};
        ui::clearColor(clear);
        g_context->OMSetRenderTargets(1, &g_rtv, nullptr);
        g_context->ClearRenderTargetView(g_rtv, clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        if (g_selftest) {
            ++frames;
            // 先把出口探测跑起来，这样截图里能看到真实结果
            if (frames == 5 && g_app.proc.running() && !probeStarted) {
                probeStarted = true;
                printf("selftest: 内核在运行，跑一次出口探测 …\n");
                g_app.probeAll();
            }
            if (frames == 5 && g_selftestSubs) {
                printf("selftest: 更新全部订阅 …\n");
                g_app.updateSubscriptions({});
            }
            const bool waiting = (g_app.probing.load() && frames < 1500) ||  // 最多等约 25 秒
                                 (g_selftestSubs && g_app.subUpdating.load() && frames < 3000) ||
                                 !scriptDone;
            if (frames >= 5 && !waiting) {
                if (probeStarted) {
                    std::lock_guard<std::mutex> lk(g_app.mu);
                    int okCount = 0;
                    for (const Node& n : g_app.profile.nodes) {
                        auto it = g_app.probes.find(n.id);
                        if (it == g_app.probes.end() || !it->second.done) continue;
                        const ProbeResult& r = it->second;
                        if (r.ok) ++okCount;
                        printf("  %s %5d  %-24s %s\n", r.ok ? "ok" : "--", n.localPort,
                               r.ok ? r.ip.c_str() : r.error.c_str(),
                               (r.countryCode + " " + r.city).c_str());
                    }
                    printf("selftest: %d 个端口探测成功\n", okCount);
                    if (okCount == 0) exitCode = 6;
                }
                std::string shotBuf = g_selftestScript == 1   ? "build\\ui-shot-select.bmp"
                                      : g_selftestScript == 2 ? "build\\ui-shot-edit.bmp"
                                      : g_selftestScript == 3 ? "build\\ui-shot-settings.bmp"
                                      : g_selftestScript == 4 ? "build\\ui-shot-view.bmp"
                                      : g_selftestSubs ? "build\\ui-shot-subs.bmp"
                                      : !g_selftestTheme.empty()
                                          ? ("build\\ui-shot-" + g_selftestTheme + ".bmp")
                                          : "build\\ui-shot.bmp";
                const char* shot = shotBuf.c_str();
                if (!captureBmp(shot)) exitCode = 5;
                printf("%s%s\n", exitCode == 5 ? "selftest: capture failed " : "selftest ok: ",
                       shot);
                break;
            }
        }
        g_swap->Present(g_selftest ? 0 : 1, 0);
    }

    g_app.shutdown();
    tray::remove();
    UnregisterHotKey(g_hWnd, HOTKEY_SHOW);
    UnregisterHotKey(g_hWnd, HOTKEY_QUIT);
    country_flags::release();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    destroyDevice();
    DestroyWindow(g_hWnd);
    UnregisterClassW(kWindowClass, hInstance);
    if (once) CloseHandle(once);
    return exitCode;
}
