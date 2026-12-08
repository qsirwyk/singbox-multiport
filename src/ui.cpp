#include "ui.h"

#include <windows.h>
#include <commdlg.h>

#include <algorithm>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "app.h"
#include "country_flags.h"
#include "embedded_fonts.h"
#include "imgui.h"
#include "links.h"
#include "outbound.h"
#include "qrcodegen.hpp"
#include "startup.h"
#include "subscription.h"
#include "theme.h"
#include "util.h"

namespace ui {

namespace {

float g_scale = 1.0f;
char g_search[128] = "";
bool g_showSettings = false;
int g_logTab = 0;  // 0=面板 1=内核
bool g_logFollow = true;
constexpr float kDefaultLogHeight = 190.0f;
float g_logHeight = kDefaultLogHeight;
float g_logLineSpacing = 6.0f;

// 字体族（setup 中按系统字体加载，支持运行时切换自定义字体与字号）
ImFont* g_fontUi = nullptr;
ImFont* g_fontBold = nullptr;
ImFont* g_fontMono = nullptr;
ImFont* g_fontUiDefault = nullptr;
ImFont* g_fontBoldDefault = nullptr;
ImFont* g_fontMonoDefault = nullptr;

constexpr float kBaseFontSize = 15.5f;
float g_fontScale = 18.0f / kBaseFontSize;  // 默认 18px，较 15.5px 更清晰
std::string g_loadedFontKey = "\x01";       // 哨兵值，首次 syncAppearance 时初始化
std::string g_activeFontDesc = "内置默认（Go Mono for Powerline + 微软雅黑）";
bool g_activeFontError = false;
std::map<std::string, ImFont*> g_customUiCache;
std::map<std::string, ImFont*> g_customMonoCache;

inline float fscale() { return std::max(1.0f, g_fontScale); }

// 自绘标题栏
float g_titleH = 44.0f;
float g_captionRight = 0.0f;  // 可拖动区域的右边界，右侧是标题栏按钮

// 表格行高（两行文字 + 上下留白），每帧内按当前字体算
float g_rowH = 54.0f;

float nodeRowHeight(float textHeight) {
    const ImGuiStyle& style = ImGui::GetStyle();
    return std::floor(textHeight * 2.15f + style.ItemSpacing.y +
                      style.CellPadding.y * 2.0f + 14.0f * g_scale);
}

float nodeHeaderHeight(float textHeight) {
    return std::max(32.0f * g_scale, textHeight + 14.0f * g_scale);
}

// 行多选：存的是节点 id 的哈希，筛选/增删节点后选择状态不会错位
ImGuiSelectionBasicStorage g_sel;
std::vector<ImGuiID> g_visibleKeys;   // 本帧可见行（按显示顺序），给多选的下标→id 适配器用
int g_selCount = 0;                   // 可见行里被选中的数量（工具条显示用，取上一帧的值）
std::vector<ImVec2> g_dbgRowCenters;  // 自检脚本用：各可见行的中心点
std::vector<ImVec2> g_dbgEditCenters;
std::vector<ImVec2> g_dbgViewCenters;

// 编辑弹窗
struct EditState {
    bool requestOpen = false;
    std::string id;
    std::string remark;
    int port = 0;
    std::string listen;
    std::string user, pass;
};
EditState g_edit;

// 查看节点配置 JSON 弹窗
struct ViewState {
    bool requestOpen = false;
    std::string name;
    std::string type;
    std::string endpoint;
    bool supported = true;
    std::string reason;
    std::string json;
    std::optional<qrcodegen::QrCode> shareQr;
    const char* shareQrError = nullptr;
};
ViewState g_view;

// 删除确认
bool g_requestDelete = false;
std::vector<std::string> g_deleteIds;
std::vector<std::string> g_deleteNames;

// 分组筛选："*"＝全部，""＝本地，其他＝订阅 id
std::string g_group = "*";
std::string g_subMenuId;  // 右键菜单针对的订阅

struct SubEditState {
    bool requestOpen = false;
    std::string id;  // 空＝新建
    std::string name, url;
    bool viaProxy = false;
    std::string error;
};
SubEditState g_subEdit;

struct SubDeleteState {
    bool requestOpen = false;
    std::string id, name;
    int nodeCount = 0;
};
SubDeleteState g_subDelete;

/* ---------------- 主题色板（由 theme.cpp 驱动，支持运行时一键切换） ---------------- */

const theme::Palette* g_theme = &theme::byId(theme::kDefaultThemeId);
std::string g_loadedThemeId;

ImVec4 v4(const theme::Color& c) { return ImVec4(c.r, c.g, c.b, c.a); }
ImU32 u32(const ImVec4& c) { return ImGui::ColorConvertFloat4ToU32(c); }
ImU32 u32(const theme::Color& c) { return ImGui::ColorConvertFloat4ToU32(v4(c)); }

// 当前主题语义色缓存（applyTheme 时同步刷新）
ImVec4 kColText;
ImVec4 kColSubText;
ImVec4 kColDim;
ImVec4 kColAccent;
ImVec4 kColAccentBtn;
ImVec4 kColOk;
ImVec4 kColWarn;
ImVec4 kColErr;

// 协议标签色缓存
ImVec4 kColProtoVless;
ImVec4 kColProtoVmess;
ImVec4 kColProtoTrojan;
ImVec4 kColProtoHy2;
ImVec4 kColProtoSs;
ImVec4 kColProtoOther;

// 表面 & 边框 U32 缓存
ImU32 kTitleBgTop = 0;
ImU32 kTitleBgBot = 0;
ImU32 kCardHeaderBg = 0;
ImU32 kRecessedBg = 0;
ImU32 kBorderSubtle = 0;
ImU32 kBorderStrong = 0;
ImU32 kWindowBorder = 0;
ImU32 kRowEnabledBg = 0;
ImU32 kRowDefaultBg = 0;
ImU32 kRowEnabledBar = 0;

void applyTheme(const theme::Palette& t) {
    g_theme = &t;
    g_loadedThemeId = t.id;

    kColText = v4(t.text);
    kColSubText = v4(t.subText);
    kColDim = v4(t.dimText);
    kColAccent = v4(t.accent);
    kColAccentBtn = v4(t.accentBtn);
    kColOk = v4(t.ok);
    kColWarn = v4(t.warn);
    kColErr = v4(t.err);

    kColProtoVless = v4(t.protoVless);
    kColProtoVmess = v4(t.protoVmess);
    kColProtoTrojan = v4(t.protoTrojan);
    kColProtoHy2 = v4(t.protoHy2);
    kColProtoSs = v4(t.protoSs);
    kColProtoOther = v4(t.protoOther);

    kTitleBgTop = u32(t.titleBgTop);
    kTitleBgBot = u32(t.titleBgBot);
    kCardHeaderBg = u32(t.headerBg);
    kRecessedBg = u32(t.recessedBg);
    kBorderSubtle = u32(t.borderSubtle);
    kBorderStrong = u32(t.borderStrong);
    kWindowBorder = u32(t.windowBorder);
    kRowEnabledBg = u32(t.rowEnabledBg);
    kRowDefaultBg = u32(t.rowDefaultBg);
    kRowEnabledBar = u32(t.rowEnabledBar);

    ImGuiStyle& st = ImGui::GetStyle();
    st.Colors[ImGuiCol_Text] = kColText;
    st.Colors[ImGuiCol_TextDisabled] = v4(t.disabledText);
    st.Colors[ImGuiCol_WindowBg] = v4(t.windowBg);
    st.Colors[ImGuiCol_ChildBg] = v4(t.surfaceBg);
    st.Colors[ImGuiCol_PopupBg] = v4(t.popupBg);
    st.Colors[ImGuiCol_Border] = v4(t.borderStrong);
    st.Colors[ImGuiCol_BorderShadow] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    st.Colors[ImGuiCol_FrameBg] = v4(t.recessedBg);
    st.Colors[ImGuiCol_FrameBgHovered] = v4(t.frameHover);
    st.Colors[ImGuiCol_FrameBgActive] = v4(t.frameActive);
    st.Colors[ImGuiCol_TitleBg] = v4(t.modalTitleBg);
    st.Colors[ImGuiCol_TitleBgActive] = v4(t.modalTitleBg);
    st.Colors[ImGuiCol_TitleBgCollapsed] = v4(t.modalTitleBg);
    st.Colors[ImGuiCol_MenuBarBg] = v4(t.headerBg);
    st.Colors[ImGuiCol_ScrollbarBg] = v4(t.scrollBg);
    st.Colors[ImGuiCol_ScrollbarGrab] = v4(t.scrollGrab);
    st.Colors[ImGuiCol_ScrollbarGrabHovered] = v4(t.scrollGrabHover);
    st.Colors[ImGuiCol_ScrollbarGrabActive] = kColAccent;
    st.Colors[ImGuiCol_CheckMark] = kColAccent;
    st.Colors[ImGuiCol_SliderGrab] =
        ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, t.isLight ? 0.28f : 0.42f);
    st.Colors[ImGuiCol_SliderGrabActive] =
        ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, t.isLight ? 0.42f : 0.62f);
    st.Colors[ImGuiCol_Button] = v4(t.btnBg);
    st.Colors[ImGuiCol_ButtonHovered] = v4(t.btnHover);
    st.Colors[ImGuiCol_ButtonActive] = v4(t.btnActive);
    st.Colors[ImGuiCol_Header] = v4(t.btnBg);
    st.Colors[ImGuiCol_HeaderHovered] = v4(t.btnHover);
    st.Colors[ImGuiCol_HeaderActive] = v4(t.btnActive);
    st.Colors[ImGuiCol_Separator] = v4(t.borderSubtle);
    st.Colors[ImGuiCol_SeparatorHovered] = kColAccent;
    st.Colors[ImGuiCol_SeparatorActive] = kColAccent;
    st.Colors[ImGuiCol_TableHeaderBg] = v4(t.headerBg);
    st.Colors[ImGuiCol_TableBorderStrong] = v4(t.borderSubtle);
    st.Colors[ImGuiCol_TableBorderLight] = v4(t.tableDivider);
    st.Colors[ImGuiCol_TableRowBg] = ImVec4(0.0f, 0.0f, 0.0f, 0.0f);
    st.Colors[ImGuiCol_TableRowBgAlt] = v4(t.rowAltBg);
    st.Colors[ImGuiCol_InputTextCursor] = kColText;
    st.Colors[ImGuiCol_TextLink] = kColAccent;
    st.Colors[ImGuiCol_TextSelectedBg] = v4(t.textSelectedBg);
    st.Colors[ImGuiCol_NavCursor] = kColAccent;
    st.Colors[ImGuiCol_ModalWindowDimBg] = v4(t.modalDimBg);
}

ImU32 withAlpha(const ImVec4& c, float a) {
    return ImGui::ColorConvertFloat4ToU32(ImVec4(c.x, c.y, c.z, a));
}

ImVec4 colorFor(int kind) {
    switch (kind) {
        case LOG_OK: return kColOk;
        case LOG_WARN: return kColWarn;
        case LOG_ERR: return kColErr;
        case LOG_DIM: return kColDim;
        default: return kColText;
    }
}

void pushBold(float baseSize = 0.0f) {
    ImGui::PushFont(g_fontBold ? g_fontBold : g_fontUi,
                    baseSize > 0.0f ? baseSize * g_scale : 0.0f);
}

void pushMono(float baseSize = 0.0f) {
    ImGui::PushFont(g_fontMono ? g_fontMono : g_fontUi,
                    baseSize > 0.0f ? baseSize * g_scale : 0.0f);
}

void pushUi(float baseSize) { ImGui::PushFont(g_fontUi, baseSize * g_scale); }

/** 节点 id → 多选存储用的键（FNV-1a） */
ImGuiID keyOf(const std::string& id) {
    ImGuiID h = 2166136261u;
    for (unsigned char c : id) {
        h ^= c;
        h *= 16777619u;
    }
    return h ? h : 1;
}

/** 文本超宽时从尾部截断并补「…」（按 UTF-8 字符边界） */
std::string fitText(const std::string& s, float maxW) {
    if (maxW <= 0.0f) return "…";
    if (ImGui::CalcTextSize(s.c_str()).x <= maxW) return s;
    const float ell = ImGui::CalcTextSize("…").x;
    size_t end = s.size();
    while (end > 0) {
        do {
            --end;
        } while (end > 0 && ((unsigned char)s[end] & 0xC0) == 0x80);
        std::string t = s.substr(0, end);
        if (ImGui::CalcTextSize(t.c_str()).x + ell <= maxW) return t + "…";
    }
    return "…";
}

/** 输入框聚焦/悬停外框强调 */
void drawInputFocusRing() {
    const bool active = ImGui::IsItemActive();
    const bool hovered = ImGui::IsItemHovered();
    if (!active && !hovered) return;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 mn = ImGui::GetItemRectMin();
    const ImVec2 mx = ImGui::GetItemRectMax();
    const float rnd = ImGui::GetStyle().FrameRounding;
    if (active) {
        dl->AddRect(ImVec2(mn.x - 1.0f, mn.y - 1.0f), ImVec2(mx.x + 1.0f, mx.y + 1.0f),
                    withAlpha(kColAccent, g_theme->isLight ? 0.22f : 0.28f), rnd + 1.0f, 0,
                    2.2f * g_scale);
        dl->AddRect(mn, mx, u32(kColAccent), rnd, 0, 1.35f);
    } else {
        dl->AddRect(mn, mx, withAlpha(kColAccent, 0.45f), rnd, 0, 1.0f);
    }
}

/** std::string 版 InputText：每帧把当前值填进缓冲区，改动后写回 */
bool inputString(const char* id, std::string& value, float width, const char* hint = nullptr,
                 ImGuiInputTextFlags flags = 0) {
    char buf[2048];
    strncpy(buf, value.c_str(), sizeof(buf) - 1);
    buf[sizeof(buf) - 1] = '\0';
    ImGui::SetNextItemWidth(width);
    bool changed;
    if (hint)
        changed = ImGui::InputTextWithHint(id, hint, buf, sizeof(buf), flags);
    else
        changed = ImGui::InputText(id, buf, sizeof(buf), flags);
    drawInputFocusRing();
    if (changed) value = buf;
    return changed;
}

bool inputPort(const char* id, int& value, float width) {
    int v = value;
    ImGui::SetNextItemWidth(width);
    pushMono(14.5f);
    bool changed = ImGui::InputInt(id, &v, 0, 0);
    drawInputFocusRing();
    ImGui::PopFont();
    if (changed) {
        if (v < 1) v = 1;
        if (v > 65535) v = 65535;
        value = v;
        return true;
    }
    return false;
}

/** 监听地址下拉 */
bool comboListen(const char* id, std::string& value, float width) {
    const auto& opts = g_app.listenOptions;
    std::string label = value;
    for (const auto& o : opts)
        if (o.value == value) label = o.label;

    bool changed = false;
    ImGui::SetNextItemWidth(width);
    if (ImGui::BeginCombo(id, label.c_str())) {
        for (const auto& o : opts) {
            bool sel = o.value == value;
            if (ImGui::Selectable(o.label.c_str(), sel)) {
                if (!sel) {
                    value = o.value;
                    changed = true;
                }
            }
        }
        bool known = false;
        for (const auto& o : opts)
            if (o.value == value) known = true;
        if (!known && !value.empty()) {
            std::string extra = value + "（当前网卡上没有）";
            ImGui::Selectable(extra.c_str(), true);
        }
        ImGui::EndCombo();
    }
    return changed;
}

/* ---------------- 矢量图标 & 微型组件 ---------------- */

/** 圆形问号提示徽标（调用方传唯一 id，避免 ImGui 1.93 报重复 ID 冲突） */
void helpMarker(const char* id, const char* text) {
    ImGui::PushID(id);
    const float sz = 18.0f * g_scale;
    const float fh = ImGui::GetFrameHeight();
    const ImVec2 start = ImGui::GetCursorScreenPos();
    const ImVec2 p(start.x, start.y + (fh - sz) * 0.5f);
    ImGui::InvisibleButton("##help", ImVec2(sz, fh));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 c(p.x + sz * 0.5f, p.y + sz * 0.5f);
    const float r = sz * 0.45f;
    dl->AddCircleFilled(c, r, hov ? u32(g_theme->helpHoverBg) : u32(g_theme->helpBg), 20);
    dl->AddCircle(c, r, hov ? u32(kColAccent) : u32(g_theme->helpBorder), 20, 1.0f * g_scale);
    pushBold(11.5f);
    const ImVec2 ts = ImGui::CalcTextSize("?");
    dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f),
                hov ? u32(kColAccent) : u32(kColSubText), "?");
    ImGui::PopFont();

    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        if (ImGui::BeginTooltip()) {
            ImGui::PushTextWrapPos(420.0f * g_scale);
            ImGui::TextUnformatted(text);
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }
    }
    ImGui::PopID();
}

/** 绘制圆角徽标（并返回占用宽度） */
float drawPillAt(ImDrawList* dl, ImVec2 pos, const char* text, ImU32 textCol, ImU32 bgCol,
                 ImU32 borderCol, float padX, float padY, float rounding, bool withDot = false,
                 ImU32 dotCol = 0) {
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float dotSpace = withDot ? (11.0f * g_scale) : 0.0f;
    const float w = ts.x + padX * 2.0f + dotSpace;
    const float h = ts.y + padY * 2.0f;
    const ImVec2 b(pos.x + w, pos.y + h);
    dl->AddRectFilled(pos, b, bgCol, rounding);
    if ((borderCol >> 24) > 0) dl->AddRect(pos, b, borderCol, rounding, 0, 1.0f);
    if (withDot) {
        const float r = 3.2f * g_scale;
        dl->AddCircleFilled(ImVec2(pos.x + padX + r, pos.y + h * 0.5f), r, dotCol, 14);
    }
    dl->AddText(ImVec2(pos.x + padX + dotSpace, pos.y + padY), textCol, text);
    return w;
}

/** 在当前 ImGui 光标位置绘制徽标并推进光标 */
void pillBadge(const char* text, const ImVec4& accent, float bgAlpha = 0.14f,
               float borderAlpha = 0.30f, bool withDot = false, float fontSize = 12.5f) {
    pushUi(fontSize);
    const float padX = 8.0f * g_scale;
    const float padY = 2.5f * g_scale;
    const ImVec2 ts = ImGui::CalcTextSize(text);
    const float dotSpace = withDot ? (11.0f * g_scale) : 0.0f;
    const float w = ts.x + padX * 2.0f + dotSpace;
    const float h = ts.y + padY * 2.0f;
    const float fh = ImGui::GetFrameHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float yOff = std::max(0.0f, (fh - h) * 0.5f);
    drawPillAt(ImGui::GetWindowDrawList(), ImVec2(p.x, p.y + yOff), text, u32(accent),
               withAlpha(accent, bgAlpha), withAlpha(accent, borderAlpha), padX, padY,
               h * 0.5f, withDot, u32(accent));
    ImGui::Dummy(ImVec2(w, std::max(fh, h)));
    ImGui::PopFont();
}

/** 绘制小键帽（底部快捷键提示用） */
void keyCap(const char* key) {
    pushMono(12.0f);
    const float padX = 5.5f * g_scale;
    const float padY = 1.5f * g_scale;
    const ImVec2 ts = ImGui::CalcTextSize(key);
    const float w = ts.x + padX * 2.0f;
    const float h = ts.y + padY * 2.0f;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), u32(g_theme->keycapBg), 4.0f * g_scale);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), u32(g_theme->keycapBorder), 4.0f * g_scale, 0, 1.0f);
    dl->AddText(ImVec2(p.x + padX, p.y + padY), u32(kColSubText), key);
    ImGui::Dummy(ImVec2(w, h));
    ImGui::PopFont();
}

/** 标题栏左侧矢量应用图标（多端口路由拓扑） */
void drawAppLogo(ImDrawList* dl, ImVec2 pos, float size, bool running) {
    const float s = size / 22.0f;
    const ImVec2 b(pos.x + size, pos.y + size);
    const float r = 6.0f * s;
    const ImU32 fillCol = running ? u32(g_theme->logoRunning) : u32(g_theme->logoIdle);
    const ImU32 glowCol = running ? withAlpha(kColOk, 0.25f) : withAlpha(kColAccent, 0.25f);
    dl->AddRectFilled(pos, b, fillCol, r);
    // 顶部柔和光泽高光
    dl->AddRectFilled(ImVec2(pos.x + 1.0f, pos.y + 1.0f), ImVec2(b.x - 1.0f, pos.y + size * 0.45f),
                      IM_COL32(255, 255, 255, 22), r, ImDrawFlags_RoundCornersTop);
    dl->AddRect(pos, b, glowCol, r, 0, 1.0f);

    // 内部路由分支图形：左 1 入口 -> 右 3 端口
    const ImU32 fg = IM_COL32(245, 250, 255, 240);
    const ImVec2 inPt(pos.x + 5.5f * s, pos.y + 11.0f * s);
    const ImVec2 midPt(pos.x + 10.5f * s, pos.y + 11.0f * s);
    const ImVec2 out1(pos.x + 16.5f * s, pos.y + 6.0f * s);
    const ImVec2 out2(pos.x + 16.5f * s, pos.y + 11.0f * s);
    const ImVec2 out3(pos.x + 16.5f * s, pos.y + 16.0f * s);
    const float lw = 1.4f * s;
    dl->AddLine(inPt, midPt, fg, lw);
    dl->AddLine(midPt, out1, fg, lw);
    dl->AddLine(midPt, out2, fg, lw);
    dl->AddLine(midPt, out3, fg, lw);
    dl->AddCircleFilled(inPt, 2.0f * s, fg, 12);
    dl->AddCircleFilled(out1, 1.8f * s, fg, 12);
    dl->AddCircleFilled(out2, 1.8f * s, fg, 12);
    dl->AddCircleFilled(out3, 1.8f * s, fg, 12);
}

enum ActionIcon { ACT_PLAY, ACT_RESTART, ACT_STOP, ACT_SPEED, ACT_PROBE, ACT_SETTINGS };

void drawActionIcon(ImDrawList* dl, ActionIcon icon, ImVec2 c, float r, ImU32 col) {
    const float lw = 1.45f * g_scale;
    switch (icon) {
        case ACT_PLAY: {
            dl->AddTriangleFilled(ImVec2(c.x - r * 0.55f, c.y - r * 0.80f),
                                  ImVec2(c.x - r * 0.55f, c.y + r * 0.80f),
                                  ImVec2(c.x + r * 0.85f, c.y), col);
            break;
        }
        case ACT_STOP: {
            const float hs = r * 0.70f;
            dl->AddRectFilled(ImVec2(c.x - hs, c.y - hs), ImVec2(c.x + hs, c.y + hs), col,
                              1.5f * g_scale);
            break;
        }
        case ACT_RESTART: {
            dl->PathClear();
            dl->PathArcTo(c, r * 0.78f, -2.35f, 2.15f, 16);
            dl->PathStroke(col, ImDrawFlags_None, lw);
            // 箭头
            const ImVec2 tip(c.x + r * 0.78f * std::cos(-2.35f),
                             c.y + r * 0.78f * std::sin(-2.35f));
            dl->AddTriangleFilled(ImVec2(tip.x - r * 0.15f, tip.y - r * 0.35f),
                                  ImVec2(tip.x + r * 0.52f, tip.y + r * 0.05f),
                                  ImVec2(tip.x - r * 0.10f, tip.y + r * 0.38f), col);
            break;
        }
        case ACT_SPEED: {
            // 闪电图标（延迟测速）
            const ImVec2 p0(c.x + r * 0.18f, c.y - r * 0.95f);
            const ImVec2 p1(c.x - r * 0.68f, c.y + r * 0.08f);
            const ImVec2 p2(c.x - r * 0.05f, c.y + r * 0.08f);
            const ImVec2 p3(c.x - r * 0.22f, c.y + r * 0.95f);
            const ImVec2 p4(c.x + r * 0.68f, c.y - r * 0.10f);
            const ImVec2 p5(c.x + r * 0.04f, c.y - r * 0.10f);
            dl->AddTriangleFilled(p0, p1, p2, col);
            dl->AddTriangleFilled(p0, p2, p5, col);
            dl->AddTriangleFilled(p5, p4, p3, col);
            dl->AddTriangleFilled(p2, p5, p3, col);
            break;
        }
        case ACT_PROBE: {
            // 信号波 / 脉冲折线
            const ImVec2 pts[6] = {
                ImVec2(c.x - r, c.y + r * 0.05f),
                ImVec2(c.x - r * 0.45f, c.y + r * 0.05f),
                ImVec2(c.x - r * 0.15f, c.y - r * 0.78f),
                ImVec2(c.x + r * 0.20f, c.y + r * 0.78f),
                ImVec2(c.x + r * 0.50f, c.y + r * 0.05f),
                ImVec2(c.x + r, c.y + r * 0.05f),
            };
            dl->AddPolyline(pts, 6, col, ImDrawFlags_None, lw);
            break;
        }
        case ACT_SETTINGS: {
            // 简洁调节滑块图标（三条横线 + 三个圆点）
            const float y1 = c.y - r * 0.62f;
            const float y2 = c.y;
            const float y3 = c.y + r * 0.62f;
            dl->AddLine(ImVec2(c.x - r * 0.90f, y1), ImVec2(c.x + r * 0.90f, y1), col, lw * 0.9f);
            dl->AddLine(ImVec2(c.x - r * 0.90f, y2), ImVec2(c.x + r * 0.90f, y2), col, lw * 0.9f);
            dl->AddLine(ImVec2(c.x - r * 0.90f, y3), ImVec2(c.x + r * 0.90f, y3), col, lw * 0.9f);
            dl->AddCircleFilled(ImVec2(c.x - r * 0.35f, y1), r * 0.28f, col, 10);
            dl->AddCircleFilled(ImVec2(c.x + r * 0.38f, y2), r * 0.28f, col, 10);
            dl->AddCircleFilled(ImVec2(c.x - r * 0.18f, y3), r * 0.28f, col, 10);
            break;
        }
    }
}

enum ButtonTone {
    TONE_NEUTRAL,
    TONE_PRIMARY_OK,
    TONE_PRIMARY_ACCENT,
    TONE_PRIMARY_DANGER,
    TONE_INFO,
    TONE_SPEED,
    TONE_WARN,
    TONE_DANGER
};

/** 精致质感按钮底板：底部柔和投影 + 顶部柔光层次 + 细腻描边 */
void drawButtonChrome(ImDrawList* dl, ImVec2 p, ImVec2 b, float rnd, const ImVec4& fill,
                      const ImVec4& border, bool solid, bool hov, bool act, bool disabled) {
    // 1. 轻微底部悬浮投影（禁用/按下时收起）
    if (!disabled && !act) {
        const ImU32 shCol = g_theme->isLight
                                ? (solid ? IM_COL32(15, 35, 75, 28) : IM_COL32(15, 23, 42, 16))
                                : (solid ? IM_COL32(0, 0, 0, 72) : IM_COL32(0, 0, 0, 48));
        dl->AddRectFilled(ImVec2(p.x, p.y + 1.5f * g_scale), ImVec2(b.x, b.y + 1.5f * g_scale),
                          shCol, rnd);
    }

    // 2. 主底色
    dl->AddRectFilled(p, b, u32(fill), rnd);

    // 3. 上半部柔和光泽高光（打破单调纯色块，营造立体微玻璃感）
    if (!disabled) {
        const float midY = p.y + (b.y - p.y) * 0.48f;
        const int sheenA = solid ? (act ? 12 : (hov ? 36 : 28))
                                 : (g_theme->isLight ? (act ? 0 : 120) : (act ? 6 : (hov ? 18 : 13)));
        if (sheenA > 0) {
            dl->AddRectFilled(ImVec2(p.x + 1.0f, p.y + 1.0f), ImVec2(b.x - 1.0f, midY),
                              IM_COL32(255, 255, 255, sheenA), std::max(1.0f, rnd - 1.0f),
                              ImDrawFlags_RoundCornersTop);
        }
        // 顶部内沿 1px 精致高光线
        const int rimA = solid ? 64 : (g_theme->isLight ? 180 : 28);
        dl->AddLine(ImVec2(p.x + rnd * 0.75f, p.y + 1.0f), ImVec2(b.x - rnd * 0.75f, p.y + 1.0f),
                    IM_COL32(255, 255, 255, rimA), 1.0f);
    }

    // 4. 外边框
    dl->AddRect(p, b, u32(border), rnd, 0, 1.0f);
}

void resolveButtonColors(ButtonTone tone, bool hov, bool act, bool disabled, ImVec4& fill,
                         ImVec4& border, ImVec4& fg, ImVec4& iconFg, bool& solid) {
    solid = false;
    ImVec4 bg, bgHov, bgAct, brd, brdHov;
    switch (tone) {
        case TONE_PRIMARY_OK:
            solid = true;
            bg = v4(g_theme->okBtn);
            bgHov = v4(g_theme->okBtnHover);
            bgAct = v4(g_theme->okBtnActive);
            brd = ImVec4(kColOk.x, kColOk.y, kColOk.z, 0.65f);
            brdHov = ImVec4(kColOk.x, kColOk.y, kColOk.z, 0.90f);
            fg = iconFg = v4(g_theme->onSolidText);
            break;
        case TONE_PRIMARY_ACCENT:
            solid = true;
            bg = v4(g_theme->accentBtn);
            bgHov = v4(g_theme->accentBtnHover);
            bgAct = v4(g_theme->accentBtnActive);
            brd = ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, 0.65f);
            brdHov = ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, 0.90f);
            fg = iconFg = v4(g_theme->onSolidText);
            break;
        case TONE_PRIMARY_DANGER:
            solid = true;
            bg = v4(g_theme->errBtn);
            bgHov = v4(g_theme->errBtnHover);
            bgAct = v4(g_theme->errBtnActive);
            brd = ImVec4(kColErr.x, kColErr.y, kColErr.z, 0.65f);
            brdHov = ImVec4(kColErr.x, kColErr.y, kColErr.z, 0.90f);
            fg = iconFg = v4(g_theme->onSolidText);
            break;
        case TONE_INFO:
            bg = ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, g_theme->isLight ? 0.09f : 0.13f);
            bgHov = ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, g_theme->isLight ? 0.16f : 0.22f);
            bgAct = ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, g_theme->isLight ? 0.24f : 0.30f);
            brd = ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, g_theme->isLight ? 0.36f : 0.42f);
            brdHov = ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, 0.72f);
            fg = iconFg = kColAccent;
            break;
        case TONE_SPEED:
            bg = ImVec4(kColOk.x, kColOk.y, kColOk.z, g_theme->isLight ? 0.09f : 0.13f);
            bgHov = ImVec4(kColOk.x, kColOk.y, kColOk.z, g_theme->isLight ? 0.16f : 0.22f);
            bgAct = ImVec4(kColOk.x, kColOk.y, kColOk.z, g_theme->isLight ? 0.24f : 0.30f);
            brd = ImVec4(kColOk.x, kColOk.y, kColOk.z, g_theme->isLight ? 0.36f : 0.42f);
            brdHov = ImVec4(kColOk.x, kColOk.y, kColOk.z, 0.74f);
            fg = iconFg = kColOk;
            break;
        case TONE_WARN:
            bg = ImVec4(kColWarn.x, kColWarn.y, kColWarn.z, g_theme->isLight ? 0.12f : 0.16f);
            bgHov = ImVec4(kColWarn.x, kColWarn.y, kColWarn.z, g_theme->isLight ? 0.20f : 0.26f);
            bgAct = ImVec4(kColWarn.x, kColWarn.y, kColWarn.z, g_theme->isLight ? 0.28f : 0.34f);
            brd = ImVec4(kColWarn.x, kColWarn.y, kColWarn.z, 0.48f);
            brdHov = ImVec4(kColWarn.x, kColWarn.y, kColWarn.z, 0.78f);
            fg = iconFg = kColWarn;
            break;
        case TONE_DANGER:
            bg = ImVec4(kColErr.x, kColErr.y, kColErr.z, g_theme->isLight ? 0.09f : 0.14f);
            bgHov = ImVec4(kColErr.x, kColErr.y, kColErr.z, g_theme->isLight ? 0.17f : 0.24f);
            bgAct = ImVec4(kColErr.x, kColErr.y, kColErr.z, g_theme->isLight ? 0.25f : 0.33f);
            brd = ImVec4(kColErr.x, kColErr.y, kColErr.z, g_theme->isLight ? 0.38f : 0.44f);
            brdHov = ImVec4(kColErr.x, kColErr.y, kColErr.z, 0.76f);
            fg = iconFg = kColErr;
            break;
        default:
            bg = v4(g_theme->btnBg);
            bgHov = v4(g_theme->btnHover);
            bgAct = v4(g_theme->btnActive);
            brd = v4(g_theme->borderStrong);
            brdHov = ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, 0.58f);
            fg = kColText;
            iconFg = hov ? kColAccent : kColSubText;
            break;
    }

    if (disabled) {
        solid = false;
        fill = v4(g_theme->btnDisabledBg);
        border = v4(g_theme->btnDisabledBorder);
        fg = iconFg = v4(g_theme->disabledText);
    } else {
        fill = act ? bgAct : (hov ? bgHov : bg);
        border = hov ? brdHov : brd;
    }
}

/** 带矢量图标的语义按钮 */
float actionButtonWidth(const char* label) {
    const float iconR = 5.2f * g_scale;
    const float gap = 6.0f * g_scale;
    const float padX = 12.0f * g_scale;
    return std::max(72.0f * g_scale,
                    ImGui::CalcTextSize(label).x + iconR * 2.0f + gap + padX * 2.0f);
}

bool actionButton(const char* id, const char* label, ActionIcon icon, float width, ButtonTone tone,
                  bool disabled = false) {
    ImGui::BeginDisabled(disabled);
    const float h = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, h));
    const bool hov = !disabled && ImGui::IsItemHovered();
    const bool act = !disabled && ImGui::IsItemActive();

    ImVec4 fill, border, fg, iconFg;
    bool solid = false;
    resolveButtonColors(tone, hov, act, disabled, fill, border, fg, iconFg, solid);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b(p.x + width, p.y + h);
    const float rnd = 7.0f * g_scale;
    drawButtonChrome(dl, p, b, rnd, fill, border, solid, hov, act, disabled);

    const float pressOff = act ? 0.5f * g_scale : 0.0f;
    const float iconR = 5.2f * g_scale;
    const float gap = 6.0f * g_scale;
    const ImVec2 ts = ImGui::CalcTextSize(label);
    const float contentW = iconR * 2.0f + gap + ts.x;
    const float startX = p.x + (width - contentW) * 0.5f;
    const float cy = p.y + h * 0.5f + pressOff;

    drawActionIcon(dl, icon, ImVec2(startX + iconR, cy), iconR, u32(iconFg));
    dl->AddText(ImVec2(startX + iconR * 2.0f + gap, cy - ts.y * 0.5f), u32(fg), label);

    ImGui::EndDisabled();
    return clicked;
}

/** 弹窗用精致质感按钮（取消 / 保存 / 完成 / 确认删除） */
bool modalButton(const char* id, const char* label, float width, float height, ButtonTone tone,
                 bool disabled = false) {
    ImGui::BeginDisabled(disabled);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(width, height));
    const bool hov = !disabled && ImGui::IsItemHovered();
    const bool act = !disabled && ImGui::IsItemActive();

    ImVec4 fill, border, fg, iconFg;
    bool solid = false;
    resolveButtonColors(tone, hov, act, disabled, fill, border, fg, iconFg, solid);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b(p.x + width, p.y + height);
    drawButtonChrome(dl, p, b, 7.0f * g_scale, fill, border, solid, hov, act, disabled);

    const float pressOff = act ? 0.5f * g_scale : 0.0f;
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2(p.x + (width - ts.x) * 0.5f, p.y + (height - ts.y) * 0.5f + pressOff),
                u32(fg), label);

    ImGui::EndDisabled();
    return clicked;
}

/** 独立端口开关 */
bool toggleSwitch(const char* id, bool* v, bool disabled = false) {
    const float w = 32.0f * g_scale;
    const float h = 18.0f * g_scale;
    const ImVec2 p = ImGui::GetCursorScreenPos();
    ImGui::BeginDisabled(disabled);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = !disabled && ImGui::IsItemHovered();
    if (clicked) *v = !*v;
    ImGui::EndDisabled();

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float r = h * 0.5f;
    ImU32 trackCol, borderCol, knobCol;
    if (disabled) {
        trackCol = u32(g_theme->switchDisabledTrack);
        borderCol = u32(g_theme->switchDisabledBorder);
        knobCol = u32(g_theme->switchDisabledKnob);
    } else if (*v) {
        trackCol = hov ? u32(g_theme->switchOnHoverTrack) : u32(g_theme->switchOnTrack);
        borderCol = u32(g_theme->switchOnBorder);
        knobCol = u32(g_theme->switchOnKnob);
    } else {
        trackCol = hov ? u32(g_theme->switchOffHoverTrack) : u32(g_theme->switchOffTrack);
        borderCol = hov ? u32(g_theme->switchOffHoverBorder) : u32(g_theme->switchOffBorder);
        knobCol = hov ? u32(g_theme->switchOffHoverKnob) : u32(g_theme->switchOffKnob);
    }
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), trackCol, r);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), borderCol, r, 0, 1.0f);

    const float pad = 2.6f * g_scale;
    const float kr = r - pad;
    const float kx = *v ? (p.x + w - r) : (p.x + r);
    dl->AddCircleFilled(ImVec2(kx, p.y + r), kr, knobCol, 18);
    return clicked;
}

enum MiniBtnTone { MINI_NEUTRAL, MINI_ACCENT, MINI_SPEED, MINI_OK, MINI_DANGER };

/** 表格内微型操作按钮 */
float miniActionBtnHeight() {
    pushUi(13.0f);
    const float h = std::max(24.0f * g_scale, ImGui::GetTextLineHeight() + 8.0f * g_scale);
    ImGui::PopFont();
    return h;
}

float miniActionBtnWidth(const char* label) {
    pushUi(13.0f);
    const float w = std::max(38.0f * g_scale, ImGui::CalcTextSize(label).x + 12.0f * g_scale);
    ImGui::PopFont();
    return w;
}

bool miniActionBtn(const char* label, float w, MiniBtnTone tone = MINI_NEUTRAL,
                   bool disabled = false) {
    ImGui::BeginDisabled(disabled);
    const float h = miniActionBtnHeight();
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(label, ImVec2(w, h));
    const bool hov = !disabled && ImGui::IsItemHovered();
    const bool act = !disabled && ImGui::IsItemActive();

    ImVec4 fill, border, fg;
    if (disabled) {
        fill = v4(g_theme->btnDisabledBg);
        border = v4(g_theme->btnDisabledBorder);
        fg = v4(g_theme->disabledText);
    } else {
        switch (tone) {
            case MINI_ACCENT:
                fill = act ? ImVec4(kColAccent.x, kColAccent.y, kColAccent.z,
                                    g_theme->isLight ? 0.20f : 0.26f)
                           : (hov ? ImVec4(kColAccent.x, kColAccent.y, kColAccent.z,
                                           g_theme->isLight ? 0.12f : 0.17f)
                                  : ImVec4(kColAccent.x, kColAccent.y, kColAccent.z,
                                           g_theme->isLight ? 0.05f : 0.07f));
                border = hov ? ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, 0.68f)
                             : ImVec4(kColAccent.x, kColAccent.y, kColAccent.z,
                                      g_theme->isLight ? 0.26f : 0.28f);
                fg = hov ? kColAccent : (g_theme->isLight ? kColAccent : v4(g_theme->portActive));
                break;
            case MINI_SPEED:
                fill = act ? ImVec4(kColProtoHy2.x, kColProtoHy2.y, kColProtoHy2.z,
                                    g_theme->isLight ? 0.20f : 0.26f)
                           : (hov ? ImVec4(kColProtoHy2.x, kColProtoHy2.y, kColProtoHy2.z,
                                           g_theme->isLight ? 0.13f : 0.18f)
                                  : ImVec4(kColProtoHy2.x, kColProtoHy2.y, kColProtoHy2.z,
                                           g_theme->isLight ? 0.06f : 0.08f));
                border = hov ? ImVec4(kColProtoHy2.x, kColProtoHy2.y, kColProtoHy2.z, 0.70f)
                             : ImVec4(kColProtoHy2.x, kColProtoHy2.y, kColProtoHy2.z,
                                      g_theme->isLight ? 0.30f : 0.32f);
                fg = kColProtoHy2;
                break;
            case MINI_OK:
                fill = act ? ImVec4(kColOk.x, kColOk.y, kColOk.z, g_theme->isLight ? 0.20f : 0.26f)
                           : (hov ? ImVec4(kColOk.x, kColOk.y, kColOk.z,
                                           g_theme->isLight ? 0.12f : 0.17f)
                                  : ImVec4(kColOk.x, kColOk.y, kColOk.z,
                                           g_theme->isLight ? 0.05f : 0.07f));
                border = hov ? ImVec4(kColOk.x, kColOk.y, kColOk.z, 0.68f)
                             : ImVec4(kColOk.x, kColOk.y, kColOk.z,
                                      g_theme->isLight ? 0.26f : 0.28f);
                fg = kColOk;
                break;
            case MINI_DANGER:
                fill = act ? v4(g_theme->miniBtnDangerActiveBg)
                           : (hov ? v4(g_theme->miniBtnDangerHoverBg)
                                  : ImVec4(kColErr.x, kColErr.y, kColErr.z,
                                           g_theme->isLight ? 0.04f : 0.06f));
                border = hov ? ImVec4(kColErr.x, kColErr.y, kColErr.z, 0.68f)
                             : ImVec4(kColErr.x, kColErr.y, kColErr.z,
                                      g_theme->isLight ? 0.24f : 0.26f);
                fg = hov ? v4(g_theme->miniBtnDangerFg)
                         : ImVec4(kColErr.x, kColErr.y, kColErr.z, g_theme->isLight ? 0.88f : 0.86f);
                break;
            default:
                fill = act ? v4(g_theme->miniBtnActive)
                           : (hov ? v4(g_theme->miniBtnHover) : v4(g_theme->miniBtnBg));
                border = hov ? ImVec4(kColAccent.x, kColAccent.y, kColAccent.z, 0.55f)
                             : v4(g_theme->miniBtnBorder);
                fg = hov ? v4(g_theme->miniBtnHoverFg) : v4(g_theme->miniBtnFg);
                break;
        }
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    drawButtonChrome(dl, p, ImVec2(p.x + w, p.y + h), 5.5f * g_scale, fill, border, false, hov,
                     act, disabled);

    const float pressOff = act ? 0.5f * g_scale : 0.0f;
    pushUi(13.0f);
    const ImVec2 ts = ImGui::CalcTextSize(label);
    dl->AddText(ImVec2(p.x + (w - ts.x) * 0.5f, p.y + (h - ts.y) * 0.5f + pressOff), u32(fg),
                label);
    ImGui::PopFont();

    ImGui::EndDisabled();
    return clicked;
}

/** 带放大镜和清空按钮的搜索框 */
void drawSearchInput(float width) {
    const float h = std::max(28.0f * g_scale, ImGui::GetTextLineHeight() + 10.0f * g_scale);
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float iconPadL = 26.0f * g_scale;
    const bool hasText = g_search[0] != '\0';
    const float clearW = hasText ? 22.0f * g_scale : 0.0f;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = 6.0f * g_scale;
    dl->AddRectFilled(p, ImVec2(p.x + width, p.y + h), kRecessedBg, rnd);

    // 内部透明背景输入框
    ImGui::SetCursorScreenPos(ImVec2(p.x + iconPadL, p.y));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0, 0, 0, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
                        ImVec2(2.0f * g_scale, (h - ImGui::GetTextLineHeight()) * 0.5f));
    ImGui::SetNextItemWidth(width - iconPadL - clearW - 4.0f * g_scale);
    ImGui::InputTextWithHint("##search", "搜索节点 / 备注 / 端口…", g_search, sizeof(g_search));
    const bool focused = ImGui::IsItemActive();
    const bool hovered = ImGui::IsItemHovered();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);

    // 外框描边（聚焦高亮）
    const ImU32 bCol =
        focused ? u32(kColAccent) : (hovered ? withAlpha(kColAccent, 0.55f) : kBorderStrong);
    dl->AddRect(p, ImVec2(p.x + width, p.y + h), bCol, rnd, 0, focused ? 1.3f : 1.0f);

    // 左侧放大镜矢量图标
    const ImVec2 ic(p.x + 13.0f * g_scale, p.y + h * 0.5f - 1.0f * g_scale);
    const float ir = 4.3f * g_scale;
    const ImU32 iCol = focused ? u32(kColAccent) : u32(kColDim);
    dl->AddCircle(ic, ir, iCol, 16, 1.35f * g_scale);
    dl->AddLine(ImVec2(ic.x + ir * 0.72f, ic.y + ir * 0.72f),
                ImVec2(ic.x + ir * 1.48f, ic.y + ir * 1.48f), iCol, 1.55f * g_scale);

    // 右侧清空 × 按钮
    if (hasText) {
        const ImVec2 cp(p.x + width - clearW - 2.0f * g_scale, p.y + 3.0f * g_scale);
        const ImVec2 cs(clearW, h - 6.0f * g_scale);
        ImGui::SetCursorScreenPos(cp);
        if (ImGui::InvisibleButton("##clearsearch", cs)) g_search[0] = '\0';
        const bool chov = ImGui::IsItemHovered();
        const ImVec2 cc(cp.x + cs.x * 0.5f, cp.y + cs.y * 0.5f);
        const float xr = 3.5f * g_scale;
        if (chov) dl->AddCircleFilled(cc, 7.5f * g_scale, u32(g_theme->titleHoverBg), 16);
        const ImU32 xcol = chov ? u32(kColText) : u32(kColDim);
        dl->AddLine(ImVec2(cc.x - xr, cc.y - xr), ImVec2(cc.x + xr, cc.y + xr), xcol, 1.3f * g_scale);
        dl->AddLine(ImVec2(cc.x - xr, cc.y + xr), ImVec2(cc.x + xr, cc.y - xr), xcol, 1.3f * g_scale);
    }

    ImGui::SetCursorScreenPos(p);
    ImGui::Dummy(ImVec2(width, h));
}

/* ---------------- 单元格居中 ---------------- */

/** 把下一个尺寸为 (w, h) 的控件放到当前单元格正中（行高固定为 g_rowH） */
void cellCenter(float w, float h) {
    const ImVec2 p = ImGui::GetCursorPos();
    const float availW = ImGui::GetContentRegionAvail().x;
    const float innerH = g_rowH - ImGui::GetStyle().CellPadding.y * 2;
    ImGui::SetCursorPos(ImVec2(p.x + std::max(0.0f, (availW - w) * 0.5f),
                               p.y + std::max(0.0f, (innerH - h) * 0.5f)));
}

void cellText(const ImVec4& col, const std::string& s) {
    std::string t = fitText(s, ImGui::GetContentRegionAvail().x);
    cellCenter(ImGui::CalcTextSize(t.c_str()).x, ImGui::GetTextLineHeight());
    ImGui::TextColored(col, "%s", t.c_str());
    if (t != s && ImGui::IsItemHovered()) ImGui::SetTooltip("%s", s.c_str());
}

/** 协议色彩与简写 */
void protoStyle(const std::string& type, std::string& tag, ImVec4& col) {
    std::string low = util::lower(type);
    if (low == "vless") {
        tag = "VLESS";
        col = kColProtoVless;
    } else if (low == "vmess") {
        tag = "VMESS";
        col = kColProtoVmess;
    } else if (low == "trojan") {
        tag = "TROJAN";
        col = kColProtoTrojan;
    } else if (low == "hysteria2" || low == "hy2") {
        tag = "HY2";
        col = kColProtoHy2;
    } else if (low == "shadowsocks" || low == "ss") {
        tag = "SS";
        col = kColProtoSs;
    } else {
        tag = type;
        for (char& c : tag)
            if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
        col = kColProtoOther;
    }
}

/* ---------------- 自绘分段控件 & 标题栏按钮 ---------------- */

enum TitleIcon { ICON_PIN, ICON_MIN, ICON_MAX, ICON_RESTORE, ICON_CLOSE };

/** 标题栏右侧按钮：矢量绘制图标 + 细腻悬停反馈 */
bool titleButton(const char* id, TitleIcon icon, ImVec2 pos, ImVec2 size, bool active,
                 ImU32 hoverBg, const char* tip, bool whiteOnHover = false) {
    ImGui::SetCursorScreenPos(pos);
    const bool clicked = ImGui::InvisibleButton(id, size);
    const bool hovered = ImGui::IsItemHovered();
    const bool held = ImGui::IsItemActive();
    if (hovered && tip) ImGui::SetTooltip("%s", tip);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 b(pos.x + size.x, pos.y + size.y);
    if (active) dl->AddRectFilled(pos, b, u32(g_theme->titlePinActiveBg));
    if (hovered) dl->AddRectFilled(pos, b, held ? (hoverBg & 0x00FFFFFF) | 0xD0000000 : hoverBg);

    const float s = g_scale;
    const ImVec2 c(pos.x + size.x * 0.5f, pos.y + size.y * 0.5f);
    const ImU32 hovCol = whiteOnHover ? IM_COL32(255, 255, 255, 255) : u32(g_theme->titleIconHover);
    const ImU32 col = active ? u32(kColAccent) : (hovered ? hovCol : u32(g_theme->titleIcon));
    const float t = 1.15f * s;
    const float r = 4.8f * s;
    switch (icon) {
        case ICON_MIN:
            dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), col, t);
            break;
        case ICON_MAX:
            dl->AddRect(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col, 1.0f * s, 0, t);
            break;
        case ICON_RESTORE: {
            const float o = 2.2f * s;
            dl->AddRect(ImVec2(c.x - r, c.y - r + o), ImVec2(c.x + r - o, c.y + r), col, 1.0f * s,
                        0, t);
            dl->AddLine(ImVec2(c.x - r + o, c.y - r + o), ImVec2(c.x - r + o, c.y - r), col, t);
            dl->AddLine(ImVec2(c.x - r + o, c.y - r), ImVec2(c.x + r, c.y - r), col, t);
            dl->AddLine(ImVec2(c.x + r, c.y - r), ImVec2(c.x + r, c.y + r - o), col, t);
            dl->AddLine(ImVec2(c.x + r, c.y + r - o), ImVec2(c.x + r - o, c.y + r - o), col, t);
            break;
        }
        case ICON_CLOSE:
            dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), col, t * 1.05f);
            dl->AddLine(ImVec2(c.x - r, c.y + r), ImVec2(c.x + r, c.y - r), col, t * 1.05f);
            break;
        case ICON_PIN: {
            const ImVec2 capA(c.x - 3.6f * s, c.y - 6.2f * s), capB(c.x + 3.6f * s, c.y - 4.4f * s);
            const ImVec2 bodyA(c.x - 2.3f * s, c.y - 4.4f * s), bodyB(c.x + 2.3f * s, c.y + 0.6f * s);
            const ImVec2 baseA(c.x - 5.4f * s, c.y + 0.6f * s), baseB(c.x + 5.4f * s, c.y + 2.1f * s);
            if (active) {
                dl->AddRectFilled(capA, capB, col, 1.0f * s);
                dl->AddRectFilled(bodyA, bodyB, col);
                dl->AddRectFilled(baseA, baseB, col, 1.0f * s);
            } else {
                dl->AddRect(capA, capB, col, 1.0f * s, 0, t);
                dl->AddRect(bodyA, bodyB, col, 0, 0, t);
                dl->AddRect(baseA, baseB, col, 1.0f * s, 0, t);
            }
            dl->AddLine(ImVec2(c.x, c.y + 2.1f * s), ImVec2(c.x, c.y + 7.2f * s), col, t * 1.25f);
            break;
        }
    }
    return clicked;
}

/* ---------------- 动作队列 ---------------- */

// 绘制时持着 g_app.mu，而 App 的动作和 log() 内部也要锁它 —— 所以一律先记下来，解锁后再执行
struct Actions {
    bool configureSystemProxy = false, clearSystemProxy = false;
    bool start = false, stop = false, restart = false, probe = false;
    bool downloadSpeedAll = false, stopDownloadSpeed = false;
    bool togglePin = false;
    bool browseFont = false;
    std::vector<std::string> probeIds, downloadSpeedIds;
    std::vector<std::string> enableIds, disableIds, copyIds, deleteIds;
    std::string copyProbeId;
    std::string copyJsonText;
    std::string copyText;  // 任意文本（订阅地址等）
    // 订阅
    bool updateAllSubs = false;
    std::vector<std::string> updateSubIds;
    std::string deleteSubId;
    bool subSave = false, subSaveViaProxy = false, subSaveUpdate = false;
    std::string subSaveId, subSaveName, subSaveUrl;
    std::vector<std::pair<std::string, int>> logs;
};

void requestDelete(const std::vector<const Node*>& nodes) {
    if (nodes.empty()) return;
    g_deleteIds.clear();
    g_deleteNames.clear();
    for (const Node* n : nodes) {
        g_deleteIds.push_back(n->id);
        g_deleteNames.push_back(n->remark.empty() ? n->name : n->remark + " / " + n->name);
    }
    g_requestDelete = true;
}

void requestEdit(const Node& n) {
    g_edit.requestOpen = true;
    g_edit.id = n.id;
    g_edit.remark = n.remark;
    g_edit.port = n.localPort;
    g_edit.listen = n.localListen;
    g_edit.user = n.localAuth.username;
    g_edit.pass = n.localAuth.password;
}

void requestView(const Node& n) {
    g_view.requestOpen = true;
    g_view.name = n.name;
    g_view.type = n.type;
    g_view.endpoint = n.server + ":" + std::to_string(n.port);
    g_view.shareQr.reset();
    g_view.shareQrError = nullptr;
    const std::string shareLink = links::toShareLink(n);
    if (shareLink.empty()) {
        g_view.shareQrError = "该节点类型暂不支持扫码分享";
    } else {
        try {
            g_view.shareQr = qrcodegen::QrCode::encodeText(shareLink.c_str(),
                                                         qrcodegen::QrCode::Ecc::LOW);
        } catch (const qrcodegen::data_too_long&) {
            g_view.shareQrError = "节点分享链接过长，无法生成二维码";
        }
    }
    js::Value out;
    std::string reason;
    if (outbound::build(n, out, reason)) {
        g_view.supported = true;
        g_view.reason.clear();
        g_view.json = out.dump(2) + "\n";
    } else {
        g_view.supported = false;
        g_view.reason = reason;
        js::Value raw = js::Value::object();
        raw.set("name", n.name);
        raw.set("type", n.type);
        raw.set("server", n.server);
        raw.set("server_port", n.port);
        if (!n.network.empty()) raw.set("network", n.network);
        if (!n.tls.empty() && n.tls != "none") raw.set("tls", n.tls);
        raw.set("local_listen", n.localListen);
        raw.set("local_port", n.localPort);
        raw.set("unsupported_reason", reason);
        g_view.json = raw.dump(2) + "\n";
    }
}

/* ---------------- 标题栏 ---------------- */

void drawTitleBar(HWND hwnd, Actions& act) {
    const ImGuiIO& io = ImGui::GetIO();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float W = io.DisplaySize.x, H = g_titleH;

    // 渐变标题栏底 + 底部细分割线
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ImVec2(W, H), kTitleBgTop, kTitleBgTop, kTitleBgBot,
                                kTitleBgBot);
    dl->AddLine(ImVec2(0, H - 1), ImVec2(W, H - 1), kBorderSubtle, 1.0f);

    const bool running = g_app.proc.running();
    bool hasCore, topmost;
    std::string coreVersion, coreFrom;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        hasCore = !g_app.coreExe.empty() || !g_app.profile.settings.corePath.empty();
        topmost = g_app.profile.settings.alwaysOnTop;
        coreVersion = g_app.coreVersion;
        coreFrom = g_app.coreFrom;
    }
    const float bw = 46.0f * g_scale;
    float bx = W - bw * 4;
    g_captionRight = bx;
    const float cy = H * 0.5f;
    float x = 14.0f * g_scale;

    // 应用图标
    const float logoSz = 22.0f * g_scale;
    drawAppLogo(dl, ImVec2(x, cy - logoSz * 0.5f), logoSz, running);
    x += logoSz + 10.0f * g_scale;

    // 标题
    pushBold(15.5f);
    const char* title = "sing-box 多端口分流";
    const ImVec2 ts = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(x, cy - ts.y * 0.5f), u32(kColText), title);
    ImGui::PopFont();
    x += ts.x + 12.0f * g_scale;

    const int exitCode = g_app.proc.lastExitCode();
    const char* status = running ? "核心运行中" : "已停止";
    ImVec4 statusColor = running ? kColOk : kColSubText;
    std::string details;
    if (running) {
        const auto elapsed = std::max(0LL, (util::nowMs() - g_app.proc.startedAtMs()) / 1000);
        char buf[96];
        snprintf(buf, sizeof(buf), "PID %lu · 已运行 %lld:%02lld:%02lld", g_app.proc.pid(),
                 elapsed / 3600, elapsed / 60 % 60, elapsed % 60);
        details = buf;
    } else if (!hasCore) {
        status = "未找到内核";
        statusColor = kColErr;
        details = "请将 sing-box.exe 放到程序同目录，或在设置中指定路径";
    } else if (exitCode > 0) {
        status = "异常退出";
        statusColor = kColWarn;
        details = "上次退出码 " + std::to_string(exitCode);
    }
    const char* configStatus = g_app.busy ? "正在应用配置" :
                               g_app.coreConfigPending() ? "等待自动应用配置" :
                               g_app.coreConfigFailed ? "配置应用失败 · 查看日志" : "";
    const std::string version = coreVersion.empty() ? "" : "sing-box " + coreVersion +
        (coreFrom.empty() ? "" : " · " + coreFrom);
    const float textRight = bx - 10.0f * g_scale;
    dl->PushClipRect(ImVec2(x, 0), ImVec2(textRight, H), true);
    pushUi(12.5f);
    const float gap = 9.0f * g_scale;
    const float statusPadding = 25.0f * g_scale;
    const float textWidth = ImGui::CalcTextSize(status).x + ImGui::CalcTextSize(details.c_str()).x +
                            ImGui::CalcTextSize(configStatus).x + ImGui::CalcTextSize(version.c_str()).x;
    const int detailCount = (details.empty() ? 0 : 1) + (*configStatus ? 1 : 0) +
                            (version.empty() ? 0 : 1);
    const float available = textRight - x - statusPadding - gap * detailCount;
    if (textWidth > available) {
        ImGui::PopFont();
        pushUi(std::max(11.0f, 12.5f * available / textWidth));
    }
    const float lineH = ImGui::GetTextLineHeight();
    const float textY = cy - lineH * 0.5f;
    const float padY = 1.5f * g_scale;
    const float statusW = drawPillAt(dl, ImVec2(x, textY - padY), status, u32(statusColor),
                                    withAlpha(statusColor, 0.14f), withAlpha(statusColor, 0.36f),
                                    7.0f * g_scale, padY, 5.0f * g_scale, true, u32(statusColor));
    x += statusW;
    const auto addDetail = [&](const std::string& text, const ImVec4& color) {
        if (text.empty() || x + gap >= textRight) return;
        x += gap;
        const std::string fitted = fitText(text, textRight - x);
        dl->AddText(ImVec2(x, textY), u32(color), fitted.c_str());
        x += ImGui::CalcTextSize(fitted.c_str()).x;
    };
    addDetail(details, !running && !hasCore ? kColErr : kColSubText);
    addDetail(configStatus, kColWarn);
    addDetail(version, kColSubText);
    ImGui::PopFont();
    dl->PopClipRect();

    // 右侧：置顶 | 最小化 / 最大化 / 关闭
    const ImVec2 bs(bw, H - 1);
    const ImU32 hover = u32(g_theme->titleHoverBg);

    if (titleButton("##pin", ICON_PIN, ImVec2(bx, 0), bs, topmost, hover,
                    topmost ? "取消置顶" : "窗口置顶"))
        act.togglePin = true;
    // 置顶和系统按钮之间的极细分割线
    dl->AddLine(ImVec2(bx + bw, 11.0f * g_scale), ImVec2(bx + bw, H - 11.0f * g_scale),
                u32(g_theme->titleDivider), 1.0f);
    bx += bw;
    if (titleButton("##min", ICON_MIN, ImVec2(bx, 0), bs, false, hover, nullptr))
        ShowWindow(hwnd, SW_MINIMIZE);
    bx += bw;
    const bool zoomed = IsZoomed(hwnd);
    if (titleButton("##max", zoomed ? ICON_RESTORE : ICON_MAX, ImVec2(bx, 0), bs, false, hover,
                    nullptr))
        ShowWindow(hwnd, zoomed ? SW_RESTORE : SW_MAXIMIZE);
    bx += bw;
    if (titleButton("##close", ICON_CLOSE, ImVec2(bx, 0), bs, false, IM_COL32(226, 44, 62, 235),
                    "收进托盘（退出请用托盘菜单）", true))
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

/* ---------------- 工具条 ---------------- */

void drawToolbar(Actions& act, int nodeCount, int activeCount) {
    const bool running = g_app.proc.running();
    const bool busy = g_app.busy.load();
    const bool probing = g_app.probing.load();
    const bool dlSpeedTesting = g_app.downloadSpeedTesting.load();
    const bool pending = g_app.coreConfigPending();
    const bool applyFailed = g_app.coreConfigFailed.load();

    bool hasCore;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        hasCore = !g_app.coreExe.empty() || !g_app.profile.settings.corePath.empty();
    }
    const char* speedLabel = dlSpeedTesting ? "停止测速" : "测速";
    const char* probeLabel = probing ? "测试中…" : "测出口";
    const float wStart = actionButtonWidth("启动");
    const float wRestart = actionButtonWidth("重启");
    const float wStop = actionButtonWidth("停止");
    const float wSpeed = std::max(actionButtonWidth("测速"), actionButtonWidth("停止测速"));
    const float wProbe = std::max(actionButtonWidth("测出口"), actionButtonWidth("测试中…"));
    const float wSet = actionButtonWidth("设置");
    const float gap = 6.0f * g_scale;
    const float actionHeight = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    const char* proxyLabel = "系统代理";
    pushUi(12.5f);
    const ImVec2 proxyLabelSize = ImGui::CalcTextSize(proxyLabel);
    ImGui::PopFont();
    const float proxyWidth = proxyLabelSize.x + gap + 32.0f * g_scale;
    const float rightW = wStart + wRestart + wStop + wSpeed + wProbe + proxyWidth + wSet + gap * 6;
    const float actionsX = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - rightW;

    char statBuf[64];
    snprintf(statBuf, sizeof(statBuf), "节点 %d", nodeCount);
    pillBadge(statBuf, kColSubText, 0.10f, 0.22f);
    ImGui::SameLine(0, gap);
    snprintf(statBuf, sizeof(statBuf), "生效端口 %d", activeCount);
    pillBadge(statBuf, activeCount > 0 ? kColOk : kColDim, 0.12f, 0.28f);
    if (g_selCount > 0) {
        ImGui::SameLine(0, gap);
        snprintf(statBuf, sizeof(statBuf), "已选 %d", g_selCount);
        pillBadge(statBuf, kColAccent, 0.16f, 0.38f);
    }
    ImGui::SameLine(0, 10.0f * g_scale);
    const float searchWidth = std::min(248.0f * fscale() * g_scale,
                                       actionsX - ImGui::GetCursorPosX() - 10.0f * g_scale);
    drawSearchInput(std::max(80.0f * g_scale, searchWidth));

    ImGui::SameLine(actionsX);

    const bool canStart = !busy && !running && hasCore;
    if (actionButton("##start", "启动", ACT_PLAY, wStart,
                     canStart ? TONE_PRIMARY_OK : TONE_NEUTRAL, !canStart))
        act.start = true;
    ImGui::SameLine(0, gap);

    const bool canRestart = !busy && hasCore;
    if (actionButton("##restart", "重启", ACT_RESTART, wRestart,
                     (canRestart && applyFailed) ? TONE_WARN : TONE_NEUTRAL, !canRestart))
        act.restart = true;
    ImGui::SameLine(0, gap);

    const bool canStop = !busy && running;
    if (actionButton("##stop", "停止", ACT_STOP, wStop, canStop ? TONE_DANGER : TONE_NEUTRAL,
                     !canStop))
        act.stop = true;
    ImGui::SameLine(0, gap);

    const bool canStartSpeed = running && !dlSpeedTesting && !busy && !pending && !applyFailed;
    const bool speedClickable = dlSpeedTesting || canStartSpeed;
    if (actionButton("##speed", speedLabel, dlSpeedTesting ? ACT_STOP : ACT_SPEED, wSpeed,
                     dlSpeedTesting ? TONE_WARN : (canStartSpeed ? TONE_SPEED : TONE_NEUTRAL),
                     !speedClickable)) {
        if (dlSpeedTesting) act.stopDownloadSpeed = true;
        else act.downloadSpeedAll = true;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", dlSpeedTesting
                                    ? "点击停止当前峰值下载测速"
                                    : (canStartSpeed ? "逐个测试所有生效节点的峰值下载速度 (MB/s)"
                                                     : "启动内核后可执行测速"));
    ImGui::SameLine(0, gap);

    const bool canProbe = running && !probing && !busy && !pending && !applyFailed;
    if (actionButton("##probe", probeLabel, ACT_PROBE, wProbe,
                     probing ? TONE_WARN : (canProbe ? TONE_INFO : TONE_NEUTRAL), !canProbe))
        act.probe = true;
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort | ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", canProbe ? "探测所有生效节点的出口 IP、归属地与 IP 质量"
                                         : (probing ? "正在探测出口中…" : "启动内核后可测出口"));
    ImGui::SameLine(0, gap);

    const ImVec2 proxyPos = ImGui::GetCursorScreenPos();
    bool proxyEnabled = g_app.systemProxyEnabled();
    const bool canSwitchProxy = proxyEnabled || (running && !busy);
    pushUi(12.5f);
    ImGui::GetWindowDrawList()->AddText(
        ImVec2(proxyPos.x, proxyPos.y + (actionHeight - proxyLabelSize.y) * 0.5f),
        u32(canSwitchProxy ? kColSubText : kColDim), proxyLabel);
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(proxyPos.x + proxyLabelSize.x + gap,
                                     proxyPos.y + (actionHeight - 18.0f * g_scale) * 0.5f));
    if (toggleSwitch("##system-proxy", &proxyEnabled, !canSwitchProxy)) {
        act.configureSystemProxy = proxyEnabled;
        act.clearSystemProxy = !proxyEnabled;
    }
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
        ImGui::SetTooltip("%s", canSwitchProxy ? "切换默认入口 10808 的 Windows 系统代理"
                                                : "启动内核后可启用系统代理");
    ImGui::SetCursorScreenPos(proxyPos);
    ImGui::Dummy(ImVec2(proxyWidth, actionHeight));
    ImGui::SameLine(0, gap);
    if (actionButton("##settings", "设置", ACT_SETTINGS, wSet, TONE_NEUTRAL))
        g_showSettings = true;
}

/* ---------------- 分组栏：全部 / 本地 / 订阅… ---------------- */

/** 一个分组标签。返回是否被左键点击 */
bool groupChip(const char* id, const std::string& text, int count, bool selected, bool error,
               bool updating, float& outW, bool measureOnly = false) {
    pushUi(13.0f);
    char countBuf[24];
    snprintf(countBuf, sizeof(countBuf), "%d", count);
    const std::string label = updating ? text + " …" : text;
    const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
    pushMono(12.0f);
    const ImVec2 cs = ImGui::CalcTextSize(countBuf);
    ImGui::PopFont();
    const float padX = 11.0f * g_scale;
    const float gap = 6.0f * g_scale;
    const float dotW = error ? 10.0f * g_scale : 0.0f;
    const float h = std::max(26.0f * g_scale, ts.y + 10.0f * g_scale);
    const float w = padX * 2 + dotW + ts.x + gap + cs.x;
    outW = w;
    if (measureOnly) {
        ImGui::PopFont();
        return false;
    }

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    const bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float rnd = h * 0.5f;
    ImU32 fill, border, fg;
    if (selected) {
        fill = withAlpha(kColAccent, g_theme->isLight ? 0.14f : 0.20f);
        border = withAlpha(kColAccent, 0.60f);
        fg = u32(kColAccent);
    } else {
        fill = hov ? u32(g_theme->miniBtnHover) : u32(g_theme->chipBg);
        border = hov ? withAlpha(kColAccent, 0.45f) : u32(g_theme->chipBorder);
        fg = hov ? u32(kColText) : u32(kColSubText);
    }
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), fill, rnd);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), border, rnd, 0, 1.0f);
    float x = p.x + padX;
    if (error) {
        dl->AddCircleFilled(ImVec2(x + 3.0f * g_scale, p.y + h * 0.5f), 3.2f * g_scale, u32(kColErr),
                            12);
        x += dotW;
    }
    dl->AddText(ImVec2(x, p.y + (h - ts.y) * 0.5f), fg, label.c_str());
    x += ts.x + gap;
    pushMono(12.0f);
    dl->AddText(ImVec2(x, p.y + (h - cs.y) * 0.5f),
                selected ? withAlpha(kColAccent, 0.85f) : u32(kColDim), countBuf);
    ImGui::PopFont();
    ImGui::PopFont();
    return clicked;
}

std::string subLabel(const Subscription& s) {
    return s.name.empty() ? subscription::nameFromUrl(s.url) : s.name;
}

void requestSubEdit(const Subscription* s) {
    g_subEdit = SubEditState();
    g_subEdit.requestOpen = true;
    if (s) {
        g_subEdit.id = s->id;
        g_subEdit.name = s->name;
        g_subEdit.url = s->url;
        g_subEdit.viaProxy = s->viaProxy;
    }
}

void requestSubDelete(const Subscription& s, int nodeCount) {
    g_subDelete.requestOpen = true;
    g_subDelete.id = s.id;
    g_subDelete.name = subLabel(s);
    g_subDelete.nodeCount = nodeCount;
}

void drawSubTooltip(const Subscription& s) {
    ImGui::BeginTooltip();
    pushBold(13.5f);
    ImGui::TextColored(kColText, "%s", subLabel(s).c_str());
    ImGui::PopFont();
    pushMono(12.0f);
    ImGui::TextColored(kColDim, "%s", fitText(s.url, 420.0f * g_scale).c_str());
    ImGui::PopFont();
    if (s.updating) ImGui::TextColored(kColAccent, "正在更新…");
    if (s.updatedAt)
        ImGui::TextColored(kColSubText, "上次更新：%s", subscription::formatTime(s.updatedAt).c_str());
    else
        ImGui::TextColored(kColSubText, "还没有成功更新过");
    if (s.total > 0) {
        const long long used = s.upload + s.download;
        ImGui::TextColored(kColSubText, "流量：已用 %s / 共 %s",
                           subscription::formatBytes(used).c_str(),
                           subscription::formatBytes(s.total).c_str());
    }
    if (s.expire > 0)
        ImGui::TextColored(kColSubText, "到期：%s", subscription::formatTime(s.expire).c_str());
    if (s.viaProxy) ImGui::TextColored(kColDim, "经默认代理 10808 更新");
    if (!s.lastError.empty()) ImGui::TextColored(kColErr, "上次更新失败：%s", s.lastError.c_str());
    ImGui::TextColored(kColDim, "右键：更新 / 编辑 / 删除");
    ImGui::EndTooltip();
}

void drawGroupBar(Actions& act) {
    std::lock_guard<std::mutex> lk(g_app.mu);
    const auto& subs = g_app.profile.subscriptions;
    const auto& nodes = g_app.profile.nodes;

    // 当前分组被删了就回到「全部」
    if (g_group != "*" && !g_group.empty() &&
        std::none_of(subs.begin(), subs.end(), [](const Subscription& s) { return s.id == g_group; }))
        g_group = "*";

    std::map<std::string, int> counts;
    int localCount = 0;
    for (const Node& n : nodes) {
        if (n.subId.empty()) ++localCount;
        else ++counts[n.subId];
    }
    const bool anyUpdating = g_app.subUpdating.load();

    const float gap = 6.0f * g_scale;
    const char* addLabel = "＋ 添加订阅";
    const char* updLabel = anyUpdating ? "更新中…" : "更新全部订阅";
    const float addW = miniActionBtnWidth(addLabel);
    const float updW = std::max(miniActionBtnWidth("更新全部订阅"), miniActionBtnWidth("更新中…"));
    const float rightW = addW + (subs.empty() ? 0.0f : updW + gap);
    const float startX = ImGui::GetCursorPosX();
    const float rowStartY = ImGui::GetCursorPosY();
    const float availW = ImGui::GetContentRegionAvail().x;
    const float chipsMaxX = startX + availW - rightW - 12.0f * g_scale;

    bool first = true;
    float lineX = startX;
    const auto place = [&](float w) {
        if (first) {
            first = false;
            lineX = startX + w;
            return;
        }
        if (lineX + gap + w > chipsMaxX) {
            lineX = startX + w;  // 换行
        } else {
            ImGui::SameLine(0, gap);
            lineX += gap + w;
        }
    };
    const auto select = [&](const std::string& g) {
        if (g_group != g) {
            g_group = g;
            g_sel.Clear();
        }
    };

    float w = 0;
    groupChip("##g_all", "全部", (int)nodes.size(), false, false, false, w, true);
    place(w);
    if (groupChip("##g_all", "全部", (int)nodes.size(), g_group == "*", false, false, w)) select("*");
    groupChip("##g_local", "本地", localCount, false, false, false, w, true);
    place(w);
    if (groupChip("##g_local", "本地", localCount, g_group.empty(), false, false, w)) select("");
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
        ImGui::SetTooltip("手动导入（Ctrl+V 粘贴）的节点");

    for (const Subscription& s : subs) {
        const std::string label = fitText(subLabel(s), 180.0f * g_scale);
        const int c = counts.count(s.id) ? counts[s.id] : 0;
        const bool err = !s.lastError.empty();
        const std::string cid = "##g_" + s.id;
        groupChip(cid.c_str(), label, c, false, err, s.updating, w, true);
        place(w);
        if (groupChip(cid.c_str(), label, c, g_group == s.id, err, s.updating, w)) select(s.id);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) drawSubTooltip(s);
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
            g_subMenuId = s.id;
            ImGui::OpenPopup("##submenu");
        }
    }
    const float endY = ImGui::GetCursorPosY();

    // 右侧按钮放在第一行
    const float chipH = std::max(26.0f * g_scale, ImGui::GetTextLineHeight() + 10.0f * g_scale);
    ImGui::SetCursorPos(ImVec2(startX + availW - rightW,
                               rowStartY + (chipH - miniActionBtnHeight()) * 0.5f));
    if (!subs.empty()) {
        if (miniActionBtn(updLabel, updW, MINI_NEUTRAL, anyUpdating)) act.updateAllSubs = true;
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("重新拉取所有订阅：新增节点、更新参数、移除已下架的节点");
        ImGui::SameLine(0, gap);
    }
    if (miniActionBtn(addLabel, addW, MINI_ACCENT)) requestSubEdit(nullptr);
    ImGui::SetCursorPos(ImVec2(startX, std::max(endY, rowStartY + chipH + ImGui::GetStyle().ItemSpacing.y)));

    // 订阅右键菜单
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * g_scale, 8.0f * g_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * g_scale, 6.0f * g_scale));
    if (ImGui::BeginPopup("##submenu")) {
        const Subscription* sub = nullptr;
        for (const Subscription& s : subs)
            if (s.id == g_subMenuId) sub = &s;
        if (!sub) {
            ImGui::CloseCurrentPopup();
        } else {
            pushBold(13.0f);
            ImGui::TextColored(kColSubText, "%s", fitText(subLabel(*sub), 260.0f * g_scale).c_str());
            ImGui::PopFont();
            ImGui::Separator();
            if (ImGui::MenuItem("更新此订阅", nullptr, false, !anyUpdating))
                act.updateSubIds = {sub->id};
            if (ImGui::MenuItem("编辑订阅…")) requestSubEdit(sub);
            if (ImGui::MenuItem("复制订阅地址")) act.copyText = sub->url;
            ImGui::Separator();
            ImGui::PushStyleColor(ImGuiCol_Text, kColErr);
            ImGui::PushStyleColor(ImGuiCol_HeaderHovered, v4(g_theme->miniBtnDangerHoverBg));
            if (ImGui::MenuItem("删除订阅…", nullptr, false, !sub->updating))
                requestSubDelete(*sub, counts.count(sub->id) ? counts[sub->id] : 0);
            ImGui::PopStyleColor(2);
        }
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(2);
}

/* ---------------- 订阅编辑 / 删除弹窗 ---------------- */

void drawSubEditDialog(Actions& act) {
    const char* title = "订阅##subedit";
    if (g_subEdit.requestOpen) {
        ImGui::OpenPopup(title);
        g_subEdit.requestOpen = false;
        g_subEdit.error.clear();
    }
    const ImGuiIO& io = ImGui::GetIO();
    const float cs = fscale();
    const float maxModalW = std::max(460.0f * g_scale, io.DisplaySize.x - 40.0f * g_scale);
    const float modalW = std::min(580.0f * cs * g_scale, maxModalW);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0), ImVec2(maxModalW, FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * g_scale, 16.0f * g_scale));
    if (!ImGui::BeginPopupModal(title, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove |
                                    ImGuiWindowFlags_NoTitleBar)) {
        ImGui::PopStyleVar(3);
        return;
    }
    const bool isNew = g_subEdit.id.empty();
    pushBold(15.5f);
    ImGui::TextColored(kColText, "%s", isNew ? "添加订阅" : "编辑订阅");
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 6.0f * g_scale));

    const float labelW = 84.0f * cs * g_scale;
    const float fieldW = std::max(300.0f * g_scale, modalW - labelW - 54.0f * g_scale);
    auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kColSubText, "%s", text);
        ImGui::SameLine(labelW + 18.0f * g_scale);
    };

    label("订阅地址");
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    inputString("##suburl", g_subEdit.url, fieldW, "https://…");
    label("名称");
    inputString("##subname", g_subEdit.name, fieldW, "留空则自动命名");
    label("经代理更新");
    {
        const float fh = ImGui::GetFrameHeight();
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(rp.x, rp.y + (fh - 18.0f * g_scale) * 0.5f));
        toggleSwitch("##subproxy", &g_subEdit.viaProxy);
        ImGui::SameLine(0, 8.0f * g_scale);
        ImGui::SetCursorScreenPos(ImVec2(ImGui::GetCursorScreenPos().x, rp.y));
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kColDim, "内核运行时通过默认代理 10808 拉取（订阅地址被墙时打开）");
    }
    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
    ImGui::TextColored(kColDim, "支持明文或 base64 的分享链接列表（v2rayN / 通用格式），暂不支持 Clash YAML");
    if (!g_subEdit.error.empty()) ImGui::TextColored(kColErr, "%s", g_subEdit.error.c_str());

    ImGui::Dummy(ImVec2(0, 8.0f * g_scale));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
    const char* okLabel = isNew ? "添加并更新" : "保存并更新";
    const float bw = std::max(92.0f * g_scale, ImGui::CalcTextSize(okLabel).x + 28.0f * g_scale);
    const float bh = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    const float sp = ImGui::GetStyle().ItemSpacing.x;
    const float totalW = isNew ? bw * 2 + sp : bw * 3 + sp * 2;
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 18.0f * g_scale - totalW);
    if (modalButton("##subcancel", "取消", bw, bh, TONE_NEUTRAL) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    bool save = false, update = false;
    if (!isNew) {
        ImGui::SameLine();
        save = modalButton("##subsave", "仅保存", bw, bh, TONE_NEUTRAL);
    }
    ImGui::SameLine();
    if (modalButton("##subok", okLabel, bw, bh, TONE_PRIMARY_OK) ||
        ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
        save = update = true;
    if (save) {
        const std::string url = util::trim(g_subEdit.url);
        const std::string low = util::lower(url);
        if (!util::startsWith(low, "http://") && !util::startsWith(low, "https://")) {
            g_subEdit.error = "订阅地址需要以 http:// 或 https:// 开头";
        } else if (update && g_app.subUpdating) {
            g_subEdit.error = "已有订阅正在更新，请稍候再试";
        } else {
            act.subSave = true;
            act.subSaveId = g_subEdit.id;
            act.subSaveName = g_subEdit.name;
            act.subSaveUrl = url;
            act.subSaveViaProxy = g_subEdit.viaProxy;
            act.subSaveUpdate = update;
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
    ImGui::PopStyleVar(3);
}

void drawSubDeleteConfirm(Actions& act) {
    const char* title = "删除订阅";
    if (g_subDelete.requestOpen) {
        ImGui::OpenPopup(title);
        g_subDelete.requestOpen = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(440 * fscale() * g_scale, 0), ImGuiCond_Appearing);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * g_scale, 16.0f * g_scale));
    if (!ImGui::BeginPopupModal(title, nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PopStyleVar(3);
        return;
    }
    pushBold(15.5f);
    ImGui::TextColored(kColText, "确定删除订阅「%s」？", g_subDelete.name.c_str());
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
    ImGui::TextColored(kColSubText, "该订阅下的 %d 个节点会一并删除（含本地端口和备注设置）。",
                       g_subDelete.nodeCount);
    ImGui::Dummy(ImVec2(0, 8.0f * g_scale));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
    const float bw = std::max(92.0f * g_scale, ImGui::CalcTextSize("确认删除").x + 28.0f * g_scale);
    const float bh = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 18.0f * g_scale - bw * 2 -
                         ImGui::GetStyle().ItemSpacing.x);
    if (modalButton("##subdelcancel", "取消", bw, bh, TONE_NEUTRAL) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (modalButton("##subdelok", "确认删除", bw, bh, TONE_PRIMARY_DANGER)) {
        act.deleteSubId = g_subDelete.id;
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
    ImGui::PopStyleVar(3);
}

/* ---------------- 节点表格 ---------------- */

/** 列表为空时的引导卡片 */
void drawEmptyState(float height) {
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(g_theme->surfaceBg));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(g_theme->borderSubtle));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f * g_scale);
    ImGui::BeginChild("##empty", ImVec2(0, height), ImGuiChildFlags_Borders);
    const float textH = ImGui::GetTextLineHeightWithSpacing() * 4.5f;
    ImGui::Dummy(ImVec2(0, std::max(0.0f, (height - textH) * 0.5f)));

    auto centered = [](const char* text, ImVec4 col, bool bold = false) {
        if (bold) pushBold(16.0f);
        float w = ImGui::CalcTextSize(text).x;
        float avail = ImGui::GetContentRegionAvail().x;
        if (avail > w) ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - w) * 0.5f);
        ImGui::TextColored(col, "%s", text);
        if (bold) ImGui::PopFont();
    };
    centered("暂无节点 · 复制分享链接后按 Ctrl + V 导入，或点右上「＋ 添加订阅」", kColText, true);
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
    centered("支持 vmess://  vless://  trojan://  hysteria2://  hy2://  ss://，支持多行批量导入",
             kColSubText);
    centered("也可以在系统托盘图标右键菜单中选择「从剪贴板导入节点」", kColDim);
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
}

/** IPPure 欺诈分等级与配色（0-100，越低越干净：<=20 纯净，<=50 一般，>50 较差） */
void fraudScoreStyle(int score, const char*& level, ImVec4& col) {
    if (score <= 20) {
        level = "纯净";
        col = kColOk;
    } else if (score <= 50) {
        level = "一般";
        col = kColWarn;
    } else {
        level = "较差";
        col = kColErr;
    }
}

void drawProbeTooltip(const ProbeResult& result, const std::string& location,
                      const std::string& latency, const ImVec4& latencyColor) {
    const IpQuality& q = result.quality;
    std::string attr;
    if (q.type == IpQuality::Type::Residential) attr = "住宅 IP";
    else if (q.type == IpQuality::Type::Datacenter) attr = "机房 IP";
    else if (q.type == IpQuality::Type::Mobile) attr = "移动网络 IP";
    if (q.broadcast) attr += (attr.empty() ? "" : " · ") + std::string(*q.broadcast ? "广播" : "原生");
    if (attr.empty()) attr = "未知";

    std::string scoreText = "未知";
    ImVec4 scoreCol = kColSubText;
    if (q.fraudScore) {
        const char* lvl = "";
        fraudScoreStyle(*q.fraudScore, lvl, scoreCol);
        scoreText = std::string(lvl) + " " + std::to_string(*q.fraudScore);
    }

    ImGui::SetNextWindowSize(ImVec2(328.0f * g_scale, 0));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16.0f * g_scale, 14.0f * g_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(9.0f * g_scale, 5.0f * g_scale));
    if (ImGui::BeginTooltip()) {
        pushUi(12.0f);
        ImGui::TextColored(kColSubText, "出口 IP");
        ImGui::PopFont();
        pushMono(16.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, kColOk);
        ImGui::TextWrapped("%s", result.ip.empty() ? "未知" : result.ip.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
        ImGui::Separator();
        ImGui::Dummy(ImVec2(0, 3.0f * g_scale));

        if (ImGui::BeginTable("##probeDetails", 2, ImGuiTableFlags_SizingStretchSame |
                                                   ImGuiTableFlags_NoPadOuterX)) {
            const auto field = [](const char* label, const char* value, const ImVec4& color) {
                ImGui::TableNextColumn();
                pushUi(12.0f);
                ImGui::TextColored(kColSubText, "%s", label);
                ImGui::PopFont();
                pushBold(14.0f);
                ImGui::PushStyleColor(ImGuiCol_Text, color);
                ImGui::TextWrapped("%s", value);
                ImGui::PopStyleColor();
                ImGui::PopFont();
            };
            field("地区", location.empty() ? "未知" : location.c_str(), kColText);
            field(result.tcpLatency ? "TCP 延迟" : "真连接延迟", latency.c_str(), latencyColor);
            field("IP 属性", attr.c_str(), kColText);
            field("信任分", scoreText.c_str(), scoreCol);
            ImGui::EndTable();
        }

        if (!q.org.empty() || q.asn > 0) {
            ImGui::Dummy(ImVec2(0, 3.0f * g_scale));
            ImGui::Separator();
            ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
            pushUi(12.0f);
            std::string asnLine;
            if (q.asn > 0) asnLine += "AS" + std::to_string(q.asn);
            if (!q.org.empty()) asnLine += (asnLine.empty() ? "" : " · ") + q.org;
            ImGui::TextColored(kColSubText, "%s", asnLine.c_str());
            ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
        pushUi(11.5f);
        if (q.source == "ippure")
            ImGui::TextColored(kColDim, "IPPure 欺诈分 0–100（越低越干净：≤20 纯净 / ≤50 一般 / >50 较差）");
        else if (q.source == "ip-api")
            ImGui::TextColored(kColDim, "数据来源 · ip-api.com（IPPure 不可用时的回退结果）");
        else
            ImGui::TextColored(kColDim, "数据来源 · IPPure");
        ImGui::PopFont();
        ImGui::EndTooltip();
    }
    ImGui::PopStyleVar(3);
}

/** 测速单元格（优先展示峰值下载速度 MB/s，同时兼容显示延迟 ms） */
void drawSpeedCell(const std::string& nodeId) {
    auto dit = g_app.downloadSpeeds.find(nodeId);
    auto lit = g_app.speeds.find(nodeId);
    const bool hasDl = dit != g_app.downloadSpeeds.end();
    const bool hasLat = lit != g_app.speeds.end();

    if (!hasDl && !hasLat) {
        cellText(kColDim, "—");
        return;
    }

    auto formatMBps = [](double v, char* buf, size_t n) {
        if (v >= 10.0) snprintf(buf, n, "%.1f MB/s", v);
        else snprintf(buf, n, "%.2f MB/s", v);
    };

    if (hasDl) {
        const DownloadSpeedResult& d = dit->second;
        const bool showSubLat = hasLat && lit->second.done && lit->second.ok;
        ImDrawList* dl = ImGui::GetWindowDrawList();

        if (!d.done) {
            char buf[32];
            if (d.currentMBps > 0.005) formatMBps(d.currentMBps, buf, sizeof(buf));
            else snprintf(buf, sizeof(buf), "测速中…");
            pushMono(12.0f);
            const ImVec2 ts = ImGui::CalcTextSize(buf);
            const float padX = 7.0f * g_scale;
            const float padY = 2.5f * g_scale;
            const float pw = ts.x + padX * 2.0f;
            const float ph = ts.y + padY * 2.0f;
            cellCenter(pw, ph);
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            drawPillAt(dl, sp, buf, u32(kColWarn), withAlpha(kColWarn, 0.14f),
                       withAlpha(kColWarn, 0.38f), padX, padY, ph * 0.5f);
            ImGui::Dummy(ImVec2(pw, ph));
            ImGui::PopFont();
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("正在测速…\n实时：%.2f MB/s  峰值：%.2f MB/s", d.currentMBps,
                                  d.peakMBps);
            return;
        }
        if (!d.ok) {
            pushUi(12.0f);
            const std::string label =
                fitText(d.error.empty() ? "测速失败" : d.error,
                        std::max(36.0f * g_scale, ImGui::GetContentRegionAvail().x - 14.0f * g_scale));
            const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
            const float pw = ts.x + 14.0f * g_scale;
            const float ph = ts.y + 5.0f * g_scale;
            cellCenter(pw, ph);
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            drawPillAt(dl, sp, label.c_str(), u32(kColErr), withAlpha(kColErr, 0.13f),
                       withAlpha(kColErr, 0.34f), 7.0f * g_scale, 2.5f * g_scale, 5.0f * g_scale);
            ImGui::Dummy(ImVec2(pw, ph));
            ImGui::PopFont();
            if (ImGui::IsItemHovered() && !d.error.empty())
                ImGui::SetTooltip("峰值测速失败：%s", d.error.c_str());
            return;
        }

        const ImVec4 col = d.peakMBps >= 5.0 ? kColOk
                           : (d.peakMBps >= 1.0 ? kColAccent
                                                : (d.peakMBps >= 0.2 ? kColWarn : kColErr));
        char spBuf[32];
        formatMBps(d.peakMBps, spBuf, sizeof(spBuf));
        pushMono(12.2f);
        const ImVec2 ts = ImGui::CalcTextSize(spBuf);
        const float padX = 7.0f * g_scale;
        const float padY = 2.2f * g_scale;
        const float pillW = ts.x + padX * 2.0f;
        const float pillH = ts.y + padY * 2.0f;

        char latBuf[24] = "";
        float latW = 0.0f, latH = 0.0f;
        if (showSubLat) {
            snprintf(latBuf, sizeof(latBuf), "%d ms", lit->second.ms);
            ImGui::PopFont();
            pushMono(11.0f);
            const ImVec2 lts = ImGui::CalcTextSize(latBuf);
            latW = lts.x;
            latH = lts.y;
            ImGui::PopFont();
            pushMono(12.2f);
        }
        const float gapY = showSubLat ? 2.0f * g_scale : 0.0f;
        const float totalW = std::max(pillW, latW);
        const float totalH = pillH + (showSubLat ? gapY + latH : 0.0f);
        cellCenter(totalW, totalH);
        const ImVec2 base = ImGui::GetCursorScreenPos();
        drawPillAt(dl, ImVec2(base.x + (totalW - pillW) * 0.5f, base.y), spBuf, u32(col),
                   withAlpha(col, 0.14f), withAlpha(col, 0.36f), padX, padY, pillH * 0.5f);
        ImGui::PopFont();
        if (showSubLat) {
            pushMono(11.0f);
            const ImVec4 lcol =
                lit->second.ms < 150 ? kColOk : (lit->second.ms < 350 ? kColWarn : kColErr);
            dl->AddText(ImVec2(base.x + (totalW - latW) * 0.5f, base.y + pillH + gapY),
                        u32(lcol), latBuf);
            ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(totalW, totalH));
        if (ImGui::IsItemHovered()) {
            const double mb = (double)d.bytes / (1024.0 * 1024.0);
            if (showSubLat)
                ImGui::SetTooltip("峰值下载：%.2f MB/s\n平均下载：%.2f MB/s\n已下载：%.2f MB（%.1fs）\n真连接延迟：%d ms",
                                  d.peakMBps, d.avgMBps, mb, d.ms / 1000.0, lit->second.ms);
            else
                ImGui::SetTooltip("峰值下载：%.2f MB/s\n平均下载：%.2f MB/s\n已下载：%.2f MB（%.1fs）",
                                  d.peakMBps, d.avgMBps, mb, d.ms / 1000.0);
        }
        return;
    }

    const SpeedResult& r = lit->second;
    if (!r.done) {
        pushUi(12.0f);
        const char* txt = "测速中";
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        const float pw = ts.x + 14.0f * g_scale;
        const float ph = ts.y + 5.0f * g_scale;
        cellCenter(pw, ph);
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        drawPillAt(ImGui::GetWindowDrawList(), sp, txt, u32(kColWarn), withAlpha(kColWarn, 0.14f),
                   withAlpha(kColWarn, 0.36f), 7.0f * g_scale, 2.5f * g_scale, ph * 0.5f);
        ImGui::Dummy(ImVec2(pw, ph));
        ImGui::PopFont();
        return;
    }
    if (!r.ok) {
        pushUi(12.0f);
        const std::string label =
            fitText(r.error.empty() ? "失败" : r.error,
                    std::max(36.0f * g_scale, ImGui::GetContentRegionAvail().x - 14.0f * g_scale));
        const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
        const float pw = ts.x + 14.0f * g_scale;
        const float ph = ts.y + 5.0f * g_scale;
        cellCenter(pw, ph);
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        drawPillAt(ImGui::GetWindowDrawList(), sp, label.c_str(), u32(kColErr),
                   withAlpha(kColErr, 0.13f), withAlpha(kColErr, 0.34f), 7.0f * g_scale,
                   2.5f * g_scale, 5.0f * g_scale);
        ImGui::Dummy(ImVec2(pw, ph));
        ImGui::PopFont();
        if (ImGui::IsItemHovered() && !r.error.empty())
            ImGui::SetTooltip("测速失败：%s", r.error.c_str());
        return;
    }

    const ImVec4 col = r.ms < 150 ? kColOk : (r.ms < 350 ? kColWarn : kColErr);
    char buf[32];
    snprintf(buf, sizeof(buf), "%d ms", r.ms);
    pushMono(12.5f);
    const ImVec2 ts = ImGui::CalcTextSize(buf);
    const float padX = 7.0f * g_scale;
    const float padY = 2.5f * g_scale;
    const float pw = ts.x + padX * 2.0f + 11.0f * g_scale;
    const float ph = ts.y + padY * 2.0f;
    cellCenter(pw, ph);
    const ImVec2 sp = ImGui::GetCursorScreenPos();
    drawPillAt(ImGui::GetWindowDrawList(), sp, buf, u32(col), withAlpha(col, 0.13f),
               withAlpha(col, 0.34f), padX, padY, ph * 0.5f, true, u32(col));
    ImGui::Dummy(ImVec2(pw, ph));
    ImGui::PopFont();
    if (ImGui::IsItemHovered())
        ImGui::SetTooltip("真连接延迟：%d ms\n接口：%s", r.ms,
                          g_app.profile.settings.speedTestUrl.c_str());
}

/** 出口测试单元格 */
void drawProbeCell(const std::string& nodeId) {
    auto it = g_app.probes.find(nodeId);
    if (it == g_app.probes.end()) {
        cellText(kColDim, "—");
        return;
    }
    const ProbeResult& r = it->second;
    if (!r.done) {
        pushUi(12.5f);
        const char* txt = "测试中…";
        const ImVec2 ts = ImGui::CalcTextSize(txt);
        const float pw = ts.x + 18.0f * g_scale;
        const float ph = ts.y + 5.0f * g_scale;
        cellCenter(pw, ph);
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        drawPillAt(ImGui::GetWindowDrawList(), sp, txt, u32(kColWarn), withAlpha(kColWarn, 0.14f),
                   withAlpha(kColWarn, 0.36f), 9.0f * g_scale, 2.5f * g_scale, ph * 0.5f);
        ImGui::Dummy(ImVec2(pw, ph));
        ImGui::PopFont();
        return;
    }
    if (!r.ok) {
        pushUi(12.5f);
        const float avail = ImGui::GetContentRegionAvail().x;
        std::string t = fitText(r.error.substr(0, r.error.find_first_of("\r\n")),
                                std::max(40.0f * g_scale, avail - 18.0f * g_scale));
        const ImVec2 ts = ImGui::CalcTextSize(t.c_str());
        const float pw = ts.x + 16.0f * g_scale;
        const float ph = ts.y + 5.0f * g_scale;
        cellCenter(pw, ph);
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        drawPillAt(ImGui::GetWindowDrawList(), sp, t.c_str(), u32(kColErr),
                   withAlpha(kColErr, 0.13f), withAlpha(kColErr, 0.32f), 8.0f * g_scale,
                   2.5f * g_scale, 5.0f * g_scale);
        ImGui::Dummy(ImVec2(pw, ph));
        ImGui::PopFont();
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", r.error.c_str());
        return;
    }
    const float avail = ImGui::GetContentRegionAvail().x;
    const ImVec4 msCol = r.ms < 180 ? kColOk : (r.ms < 400 ? kColWarn : kColErr);
    const std::string msStr = std::to_string(r.ms) + "ms";
    std::string country = r.countryCode;
    for (char& c : country)
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (country.size() != 2 || country.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZ") !=
                                   std::string::npos)
        country.clear();
    const std::string loc = country.empty() ? r.city :
        country + (r.city.empty() ? "" : " " + r.city);
    const IpQuality& quality = r.quality;
    struct TagChip {
        std::string text;
        ImVec4 col;
        bool solid = false;
    };
    std::vector<TagChip> line2Chips;
    if (quality.type == IpQuality::Type::Residential)
        line2Chips.push_back({"住宅 IP", kColOk, false});
    else if (quality.type == IpQuality::Type::Datacenter)
        line2Chips.push_back({"机房 IP", kColWarn, false});
    else if (quality.type == IpQuality::Type::Mobile)
        line2Chips.push_back({"移动 IP", kColAccent, false});
    if (quality.broadcast)
        line2Chips.push_back({*quality.broadcast ? "广播" : "原生",
                              *quality.broadcast ? kColWarn : kColOk, false});
    if (quality.fraudScore) {
        const char* lvl = "";
        ImVec4 scCol = kColOk;
        fraudScoreStyle(*quality.fraudScore, lvl, scCol);
        line2Chips.push_back({std::string(lvl) + " " + std::to_string(*quality.fraudScore), scCol,
                              true});
    }

    const float gapX = 5.0f * g_scale;
    const float gapY = 4.0f * g_scale;
    const float badgePadX = 5.5f * g_scale;
    const float badgePadY = 1.5f * g_scale;
    pushBold(11.8f);
    const auto badgeWidth = [badgePadX](const char* text) {
        return ImGui::CalcTextSize(text).x + badgePadX * 2.0f;
    };
    const float latencyW = badgeWidth(msStr.c_str());
    ImTextureID flagTexture = ImTextureID_Invalid;
    ImVec2 flagUvMin, flagUvMax;
    const bool hasFlag = country_flags::find(country, flagTexture, flagUvMin, flagUvMax);
    const bool showCountryCode = !hasFlag && !country.empty();
    const float flagW = 16.0f * g_scale, flagH = 12.0f * g_scale;
    const float countryW = hasFlag ? (flagW + gapX)
                                   : (showCountryCode ? badgeWidth(country.c_str()) + gapX : 0.0f);
    const float textH = ImGui::GetTextLineHeight();
    const float badgeH = textH + badgePadY * 2.0f;

    float line2W = 0.0f;
    std::vector<float> chipWidths;
    for (const auto& c : line2Chips) {
        const float w = badgeWidth(c.text.c_str());
        chipWidths.push_back(w);
        if (line2W > 0.0f) line2W += gapX;
        line2W += w;
    }
    ImGui::PopFont();

    pushMono(13.0f);
    const float ipMaxW = avail - countryW - latencyW - gapX;
    const std::string ip = r.ip.substr(0, r.ip.find_first_of("\r\n"));
    const std::string ipFit = ipMaxW >= ImGui::CalcTextSize("…").x
        ? fitText(ip, ipMaxW) : "";
    const float ipW = ImGui::CalcTextSize(ipFit.c_str()).x;
    const float ipH = ImGui::GetTextLineHeight();
    ImGui::PopFont();

    const float latencyOffset = countryW + (ipFit.empty() ? 0.0f : ipW + gapX);
    const float firstLineW = latencyOffset + latencyW;
    const float firstLineH = std::max(ipH, badgeH);
    const float blockW = std::max(firstLineW, line2W);
    const float totalH = firstLineH + (line2Chips.empty() ? 0.0f : gapY + badgeH);

    cellCenter(blockW, totalH);
    const ImVec2 base = ImGui::GetCursorScreenPos();
    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float firstLineX = base.x + (blockW - firstLineW) * 0.5f;
    pushMono(13.0f);
    dl->AddText(ImVec2(firstLineX + countryW, base.y + (firstLineH - ipH) * 0.5f),
                u32(kColOk), ipFit.c_str());
    ImGui::PopFont();

    pushBold(11.8f);
    const auto badge = [&](float x, float y, const char* label, const ImVec4& color,
                           float background, float border, bool round = false) {
        drawPillAt(dl, ImVec2(x, y), label, u32(color), withAlpha(color, background),
                   withAlpha(color, border), badgePadX, badgePadY,
                   round ? badgeH * 0.5f : 4.0f * g_scale);
    };
    const float firstLineY = base.y + (firstLineH - badgeH) * 0.5f;
    if (hasFlag) {
        const float flagY = firstLineY + (badgeH - flagH) * 0.5f;
        dl->AddImage(flagTexture, ImVec2(firstLineX, flagY),
                     ImVec2(firstLineX + flagW, flagY + flagH), flagUvMin, flagUvMax);
    } else if (showCountryCode) {
        badge(firstLineX, firstLineY, country.c_str(), kColAccent, 0.23f, 0.60f);
    }
    badge(firstLineX + latencyOffset, firstLineY, msStr.c_str(), msCol, 0.10f, 0.24f);

    if (!line2Chips.empty()) {
        float cx = base.x + (blockW - line2W) * 0.5f;
        const float cy = base.y + firstLineH + gapY;
        for (size_t i = 0; i < line2Chips.size(); ++i) {
            const auto& c = line2Chips[i];
            if (c.solid) {
                badge(cx, cy, c.text.c_str(), c.col, g_theme->isLight ? 0.16f : 0.22f, 0.58f, true);
            } else {
                badge(cx, cy, c.text.c_str(), c.col, g_theme->isLight ? 0.08f : 0.11f, 0.36f, false);
            }
            cx += chipWidths[i] + gapX;
        }
    }
    ImGui::PopFont();

    ImGui::Dummy(ImVec2(blockW, totalH));
    if (ImGui::IsItemHovered())
        drawProbeTooltip(r, loc, msStr, msCol);
}

/** 右键菜单 + 批量操作 */
void drawRowMenu(const std::vector<Node*>& selected, Actions& act) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f * g_scale, 8.0f * g_scale));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8.0f * g_scale, 6.0f * g_scale));
    if (!ImGui::BeginPopup("##rowmenu")) {
        ImGui::PopStyleVar(2);
        return;
    }
    const int n = (int)selected.size();
    const bool running = g_app.proc.running();
    std::vector<std::string> ids;
    for (const Node* p : selected) ids.push_back(p->id);

    pushBold(13.0f);
    ImGui::TextColored(kColSubText, "已选 %d 项", n);
    ImGui::PopFont();
    ImGui::Separator();

    if (ImGui::MenuItem("设为默认节点", "双击", false, n == 1 && selected[0]->supported &&
                        selected[0]->id != g_app.profile.settings.defaultNodeId)) {
        g_app.profile.settings.defaultNodeId = selected[0]->id;
        g_app.markDirty();
    }
    if (ImGui::MenuItem("启用所选独立端口", nullptr, false, n > 0)) act.enableIds = ids;
    if (ImGui::MenuItem("停用所选独立端口", nullptr, false, n > 0)) act.disableIds = ids;
    if (ImGui::MenuItem("峰值下载测速 (MB/s)", nullptr, false,
                        n > 0 && running && !g_app.busy && !g_app.downloadSpeedTesting))
        act.downloadSpeedIds = ids;
    if (ImGui::MenuItem("测试所选出口", nullptr, false, n > 0 && running && !g_app.busy &&
                                                         !g_app.probing))
        act.probeIds = ids;
    if (ImGui::MenuItem("复制分享链接", "Ctrl+C", false, n > 0)) act.copyIds = ids;
    if (ImGui::MenuItem("查看节点配置 JSON…", nullptr, false, n == 1))
        requestView(*selected[0]);
    if (ImGui::MenuItem("编辑节点…", nullptr, false, n == 1))
        requestEdit(*selected[0]);
    ImGui::Separator();
    ImGui::PushStyleColor(ImGuiCol_Text, n > 0 ? kColErr : kColDim);
    ImGui::PushStyleColor(ImGuiCol_HeaderHovered, v4(g_theme->miniBtnDangerHoverBg));
    if (ImGui::MenuItem("删除所选", "Delete", false, n > 0))
        requestDelete(std::vector<const Node*>(selected.begin(), selected.end()));
    ImGui::PopStyleColor(2);
    ImGui::EndPopup();
    ImGui::PopStyleVar(2);
}

/** 节点名称比较：忽略大小写，连续数字按数值比较（「香港 2」排在「香港 10」前面） */
bool nameLess(const std::string& x, const std::string& y) {
    const std::string a = util::lower(x), b = util::lower(y);
    size_t i = 0, j = 0;
    const auto isDigit = [](char c) { return c >= '0' && c <= '9'; };
    while (i < a.size() && j < b.size()) {
        if (isDigit(a[i]) && isDigit(b[j])) {
            size_t i2 = i, j2 = j;
            while (i2 < a.size() && a[i2] == '0') ++i2;  // 去前导 0
            while (j2 < b.size() && b[j2] == '0') ++j2;
            size_t ie = i2, je = j2;
            while (ie < a.size() && isDigit(a[ie])) ++ie;
            while (je < b.size() && isDigit(b[je])) ++je;
            if (ie - i2 != je - j2) return ie - i2 < je - j2;  // 位数少的数值小
            const int c = a.compare(i2, ie - i2, b, j2, je - j2);
            if (c != 0) return c < 0;
            i = ie;
            j = je;
            continue;
        }
        if (a[i] != b[j]) return (unsigned char)a[i] < (unsigned char)b[j];
        ++i;
        ++j;
    }
    if (a.size() - i != b.size() - j) return a.size() - i < b.size() - j;
    return x < y;  // 完全相同时保持稳定的确定顺序
}

void drawTable(float height, Actions& act) {
    std::lock_guard<std::mutex> lk(g_app.mu);
    Settings& s = g_app.profile.settings;
    std::vector<Node>& nodes = g_app.profile.nodes;
    const bool running = g_app.proc.running();
    const bool probing = g_app.probing.load();

    // 行高需容纳出口测试的两行结果（随字号动态适配）
    const ImGuiStyle& st = ImGui::GetStyle();
    g_rowH = nodeRowHeight(ImGui::GetTextLineHeight());

    // 筛选可见行
    const std::string kw = util::lower(g_search);
    const auto displayedPort = [&](const Node& node) {
        return node.id == s.defaultNodeId ? kDefaultProxyPort : node.localPort;
    };
    std::vector<Node*> visible;
    for (Node& n : nodes) {
        if (g_group != "*" && n.subId != g_group) continue;  // 分组筛选
        if (!kw.empty()) {
            std::string hay = util::lower(n.name + " " + n.remark + " " + n.server + " " +
                                          n.type + " " + n.network + " " +
                                          std::to_string(n.localPort) + " " +
                                          std::to_string(displayedPort(n)));
            if (hay.find(kw) == std::string::npos) continue;
        }
        visible.push_back(&n);
    }
    // 端口冲突统计
    std::vector<int> enabledPorts;
    for (const Node& n : nodes)
        if (n.enabled) enabledPorts.push_back(n.localPort);

    // 圆角外框容器包裹表格（无竖线，仅柔和水平分割线）
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(g_theme->surfaceBg));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(g_theme->borderSubtle));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##tablecard", ImVec2(0, height), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    const bool showRemark = s.showRemarkColumn;
    const int cols = showRemark ? 7 : 6;
    ImGuiTableFlags flags = ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_RowBg |
                            ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit |
                            ImGuiTableFlags_PadOuterX | ImGuiTableFlags_Sortable |
                            ImGuiTableFlags_SortTristate;

    bool tableOpen = ImGui::BeginTable(showRemark ? "nodes" : "nodes_noremark", cols, flags,
                                       ImVec2(0, 0));
    bool openMenu = false;

    if (tableOpen) {
        const float cs = fscale();
        const float opBtnW = miniActionBtnWidth("编辑");
        const float opGap = 4.0f * g_scale;
        ImGui::TableSetupScrollFreeze(0, 1);
        constexpr int enabledColumn = 0;
        constexpr int portColumn = 1;
        constexpr int nameColumn = 2;
        const int speedColumn = showRemark ? 5 : 4;
        constexpr auto fixed = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort;
        ImGui::TableSetupColumn("启用", ImGuiTableColumnFlags_WidthFixed, 48 * cs * g_scale);
        ImGui::TableSetupColumn("监听地址", ImGuiTableColumnFlags_WidthFixed, 158 * cs * g_scale);
        ImGui::TableSetupColumn("节点", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableSetupColumn("出口", fixed, 196 * cs * g_scale);
        if (showRemark) ImGui::TableSetupColumn("备注", fixed, 86 * cs * g_scale);
        ImGui::TableSetupColumn("测速", ImGuiTableColumnFlags_WidthFixed, 94 * cs * g_scale);
        ImGui::TableSetupColumn("操作", fixed,
                                opBtnW * 6 + opGap * 5 + 6 * g_scale);

        // 表头：柔和次级色
        ImGui::PushStyleColor(ImGuiCol_Text, kColSubText);
        pushUi(13.0f);
        ImGui::TableNextRow(ImGuiTableRowFlags_Headers, nodeHeaderHeight(ImGui::GetTextLineHeight()));
        for (int c = 0; c < cols; ++c) {
            if (!ImGui::TableSetColumnIndex(c)) continue;
            const char* name = ImGui::TableGetColumnName(c);
            const bool sortable = c == enabledColumn || c == portColumn || c == nameColumn ||
                                  c == speedColumn;
            if (c != nameColumn) {
                const float w = ImGui::CalcTextSize(name).x;
                ImGui::SetCursorPosX(ImGui::GetCursorPosX() +
                                     std::max(0.0f, (ImGui::GetContentRegionAvail().x - w) * 0.5f));
            }
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f * g_scale);
            ImGui::TableHeader(name);
            if (sortable) {
                const char* tip = c == enabledColumn ? "启用状态（同组内按名称）"
                                  : c == portColumn  ? "端口"
                                  : c == speedColumn ? "测速结果"
                                                     : "节点名称";
                ImGui::SetItemTooltip("点击按%s排序，右键可隐藏备注列", tip);
            }
            if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) ImGui::OpenPopup("##headermenu");
        }
        if (ImGui::BeginPopup("##headermenu")) {
            if (ImGui::MenuItem("显示备注列", nullptr, s.showRemarkColumn)) {
                s.showRemarkColumn = !s.showRemarkColumn;
                g_app.markDirty(false);
            }
            ImGui::EndPopup();
        }
        ImGui::PopFont();
        ImGui::PopStyleColor();

        ImGuiTableSortSpecs* specs = ImGui::TableGetSortSpecs();
        const bool sortChanged = specs && specs->SpecsDirty;
        if (specs && specs->SpecsCount > 0) {
            const auto column = specs->Specs[0];
            bool anyDlSpeed = false;
            if (column.ColumnIndex == speedColumn) {
                for (const Node* node : visible) {
                    auto it = g_app.downloadSpeeds.find(node->id);
                    if (it != g_app.downloadSpeeds.end() && it->second.done && it->second.ok) {
                        anyDlSpeed = true;
                        break;
                    }
                }
            }
            std::stable_sort(visible.begin(), visible.end(), [&](const Node* a, const Node* b) {
                if (column.ColumnIndex == speedColumn) {
                    if (anyDlSpeed) {
                        const auto dlKey = [&](const Node* node) {
                            auto it = g_app.downloadSpeeds.find(node->id);
                            if (it != g_app.downloadSpeeds.end() && it->second.done && it->second.ok)
                                return std::pair<int, double>{0, it->second.peakMBps};
                            return std::pair<int, double>{1, -1.0};
                        };
                        const auto ka = dlKey(a), kb = dlKey(b);
                        if (ka.first != kb.first) return ka.first < kb.first;
                        return column.SortDirection == ImGuiSortDirection_Descending
                                   ? ka.second < kb.second
                                   : ka.second > kb.second;  // 默认先排峰值速度最高
                    }
                    const auto speedKey = [&](const Node* node) {
                        auto it = g_app.speeds.find(node->id);
                        if (it != g_app.speeds.end() && it->second.done && it->second.ok)
                            return std::pair<int, int>{0, it->second.ms};
                        return std::pair<int, int>{1, INT_MAX};
                    };
                    const auto ka = speedKey(a);
                    const auto kb = speedKey(b);
                    if (ka.first != kb.first) return ka.first < kb.first;  // 未测/失败始终垫底
                    return column.SortDirection == ImGuiSortDirection_Descending
                               ? ka.second > kb.second
                               : ka.second < kb.second;
                }
                if (column.ColumnIndex == enabledColumn) {
                    // 升序＝已启用在前，降序＝未启用在前；同组内始终按名称升序
                    if (a->enabled != b->enabled)
                        return column.SortDirection == ImGuiSortDirection_Descending ? !a->enabled
                                                                                     : a->enabled;
                    return nameLess(a->name, b->name);
                }
                if (column.SortDirection == ImGuiSortDirection_Descending) std::swap(a, b);
                if (column.ColumnIndex == portColumn) return displayedPort(*a) < displayedPort(*b);
                return nameLess(a->name, b->name);
            });
        } else {
            // 默认顺序：默认节点 → 已启用 → 未启用，同组内按名称（数字按数值比较）
            const auto rank = [&](const Node* node) {
                return node->id == s.defaultNodeId ? 0 : (node->enabled ? 1 : 2);
            };
            std::stable_sort(visible.begin(), visible.end(), [&](const Node* a, const Node* b) {
                const int ra = rank(a), rb = rank(b);
                if (ra != rb) return ra < rb;
                return nameLess(a->name, b->name);
            });
        }
        if (specs) specs->SpecsDirty = false;

        g_visibleKeys.clear();
        for (const Node* n : visible) g_visibleKeys.push_back(keyOf(n->id));
        g_sel.UserData = &g_visibleKeys;
        g_sel.AdapterIndexToStorageId = [](ImGuiSelectionBasicStorage* self, int idx) {
            return (*(std::vector<ImGuiID>*)self->UserData)[idx];
        };

        // 选中色 + 柔和悬停反馈（屏蔽 ImGui 默认 2px 粗焦点框，改用自绘 1px 细边框）
        ImGui::PushStyleColor(ImGuiCol_Header, v4(g_theme->rowSelectedBg));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, v4(g_theme->rowHoveredBg));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, v4(g_theme->rowSelectedActiveBg));
        ImGui::PushStyleColor(ImGuiCol_NavCursor, ImVec4(0.0f, 0.0f, 0.0f, 0.0f));

        ImGuiMultiSelectFlags msFlags = ImGuiMultiSelectFlags_ClearOnEscape |
                                        ImGuiMultiSelectFlags_ClearOnClickVoid;
        ImGuiMultiSelectIO* ms = ImGui::BeginMultiSelect(msFlags, g_sel.Size, (int)visible.size());
        if (sortChanged) ms->RangeSrcReset = true;
        g_sel.ApplyRequests(ms);

        const float innerH = g_rowH - st.CellPadding.y * 2;
        g_dbgRowCenters.clear();
        g_dbgEditCenters.clear();
        g_dbgViewCenters.clear();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float winLeft = ImGui::GetWindowPos().x;
        const float scrollW = ImGui::GetScrollMaxY() > 0.0f ? st.ScrollbarSize : 0.0f;
        const float rowRight = winLeft + ImGui::GetWindowWidth() - scrollW - 0.5f;
        const float headerH = nodeHeaderHeight(ImGui::GetTextLineHeight());
        const ImVec2 tableClipMin(winLeft, ImGui::GetWindowPos().y + headerH);
        const ImVec2 tableClipMax(winLeft + ImGui::GetWindowWidth() - scrollW,
                                  ImGui::GetWindowPos().y + ImGui::GetWindowHeight());

        for (int i = 0; i < (int)visible.size(); ++i) {
            Node& n = *visible[i];
            ImGui::PushID(n.id.c_str());
            ImGui::TableNextRow(0, g_rowH);

            const bool on = n.enabled;
            bool isDefault = n.id == s.defaultNodeId;
            if (isDefault || on)
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0,
                                       isDefault ? kRowDefaultBg : kRowEnabledBg);
            const bool selected = g_sel.Contains(g_visibleKeys[i]);

            // 第 0 列：整行 Selectable + 左侧启用指示条
            ImGui::TableNextColumn();
            const ImVec2 cellPos = ImGui::GetCursorPos();
            const ImVec2 cellScreen = ImGui::GetCursorScreenPos();
            {
                g_dbgRowCenters.push_back(ImVec2(winLeft + ImGui::GetWindowWidth() * 0.45f,
                                                 cellScreen.y + innerH * 0.5f));
            }
            ImGui::SetNextItemSelectionUserData(i);
            ImGui::Selectable("##row", selected,
                              ImGuiSelectableFlags_SpanAllColumns |
                                  ImGuiSelectableFlags_AllowOverlap |
                                  ImGuiSelectableFlags_AllowDoubleClick,
                              ImVec2(0, innerH));
            const bool doubleClicked = ImGui::IsItemHovered() &&
                                       ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left);
            if (doubleClicked && n.supported && !isDefault) {
                s.defaultNodeId = n.id;
                isDefault = true;
                ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, kRowDefaultBg);
                g_app.markDirty();
            }
            if (isDefault || on) {
                const float barInset = (isDefault ? 3.0f : 5.0f) * g_scale;
                const float barW = (isDefault ? 3.8f : 2.2f) * g_scale;
                const float barTop = cellScreen.y - st.CellPadding.y + barInset;
                const float barBot = cellScreen.y - st.CellPadding.y + g_rowH - barInset;
                const ImU32 defBarCol =
                    g_theme->isLight ? IM_COL32(228, 42, 64, 255) : IM_COL32(255, 74, 94, 255);
                dl->AddRectFilled(ImVec2(winLeft + 1.0f, barTop),
                                  ImVec2(winLeft + 1.0f + barW, barBot),
                                  isDefault ? defBarCol : kRowEnabledBar,
                                  (isDefault ? 1.8f : 1.0f) * g_scale);
            }
            if (selected) {
                const float rowTop = cellScreen.y - st.CellPadding.y + 0.5f;
                const float rowBot = cellScreen.y - st.CellPadding.y + g_rowH - 0.5f;
                dl->PushClipRect(tableClipMin, tableClipMax, false);
                dl->AddRect(ImVec2(winLeft + 0.5f, rowTop), ImVec2(rowRight, rowBot),
                            withAlpha(kColAccent, g_theme->isLight ? 0.55f : 0.65f), 0.0f, 0,
                            1.0f);
                dl->PopClipRect();
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenOverlappedByItem) &&
                ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
                if (!g_sel.Contains(g_visibleKeys[i])) {
                    g_sel.Clear();
                    g_sel.SetItemSelected(g_visibleKeys[i], true);
                }
                openMenu = true;
            }

            ImGui::SetCursorPos(cellPos);
            const float sw = 32.0f * g_scale, sh = 18.0f * g_scale;
            cellCenter(sw, sh);
            if (toggleSwitch("##en", &n.enabled, !n.supported)) g_app.markDirty();
            if (n.supported && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                ImGui::SetTooltip("启用或停用该节点的独立端口");
            if (!n.supported && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("用不了：%s", n.reason.c_str());

            {
                // 监听地址 + 端口合并列（等宽胶囊，默认节点同时开独立端口时双行展示）
                ImGui::TableNextColumn();
                int dupCount = 0;
                if (n.enabled)
                    for (int p : enabledPorts)
                        if (p == n.localPort) ++dupCount;

                const auto formatEndpoint = [](const std::string& host, int port) {
                    const bool v6 = host.find(':') != std::string::npos;
                    return (v6 ? "[" + host + "]" : host) + ":" + std::to_string(port);
                };
                const auto drawMiniLock = [&](float lx, float ly, ImU32 lkCol) {
                    dl->AddRectFilled(ImVec2(lx, ly - 0.5f * g_scale),
                                      ImVec2(lx + 7.0f * g_scale, ly + 4.8f * g_scale), lkCol,
                                      1.2f * g_scale);
                    dl->PathClear();
                    dl->PathArcTo(ImVec2(lx + 3.5f * g_scale, ly - 0.8f * g_scale), 2.3f * g_scale,
                                  3.14159f, 6.28318f, 10);
                    dl->PathStroke(lkCol, ImDrawFlags_None, 1.2f * g_scale);
                };

                const std::string& mainListen = isDefault ? s.defaultProxyListen : n.localListen;
                const int mainPort = displayedPort(n);
                const bool mainAuth = !(isDefault ? s.defaultProxyAuth : n.localAuth).empty();
                const bool mainExposed = mainListen != "127.0.0.1" && mainListen != "::1";
                const std::string mainEp = formatEndpoint(mainListen, mainPort);

                const bool showIndependent = isDefault && n.enabled;
                const bool indAuth = !n.localAuth.empty();
                const std::string indEp =
                    showIndependent ? formatEndpoint(n.localListen, n.localPort) : "";

                pushMono(13.0f);
                const float availW = ImGui::GetContentRegionAvail().x;
                const float padX = 7.0f * g_scale;
                const float padY = 2.5f * g_scale;
                const float lockW = mainAuth ? 12.0f * g_scale : 0.0f;
                const std::string mainFit =
                    fitText(mainEp, std::max(40.0f * g_scale, availW - padX * 2.0f - lockW));
                const ImVec2 mts = ImGui::CalcTextSize(mainFit.c_str());
                const float pillW = mts.x + padX * 2.0f;
                const float pillH = mts.y + padY * 2.0f;
                const float line1W = pillW + lockW;

                std::string indFit;
                float indW = 0.0f;
                float indLockW = (showIndependent && indAuth) ? 12.0f * g_scale : 0.0f;
                if (showIndependent) {
                    indFit = fitText(indEp, std::max(40.0f * g_scale, availW - indLockW));
                    indW = ImGui::CalcTextSize(indFit.c_str()).x + indLockW;
                }
                const float gapY = showIndependent ? 2.5f * g_scale : 0.0f;
                const float totalW = std::max(line1W, indW);
                const float totalH = pillH + (showIndependent ? gapY + mts.y : 0.0f);

                cellCenter(totalW, totalH);
                const ImVec2 base = ImGui::GetCursorScreenPos();
                const ImVec2 psp(base.x + (totalW - line1W) * 0.5f, base.y);

                if (isDefault) {
                    const ImVec4 defCol = v4(g_theme->defaultNodeText);
                    drawPillAt(dl, psp, mainFit.c_str(), u32(defCol), withAlpha(defCol, 0.16f),
                               withAlpha(defCol, 0.44f), padX, padY, 5.0f * g_scale);
                } else if (dupCount > 1) {
                    drawPillAt(dl, psp, mainFit.c_str(), u32(kColErr), withAlpha(kColErr, 0.16f),
                               withAlpha(kColErr, 0.45f), padX, padY, 5.0f * g_scale);
                } else if (on) {
                    const ImVec4 pCol = v4(g_theme->portActive);
                    drawPillAt(dl, psp, mainFit.c_str(), u32(pCol), withAlpha(pCol, 0.12f),
                               withAlpha(pCol, 0.32f), padX, padY, 5.0f * g_scale);
                } else {
                    drawPillAt(dl, psp, mainFit.c_str(), u32(kColSubText), u32(g_theme->chipBg),
                               u32(g_theme->chipBorder), padX, padY, 5.0f * g_scale);
                }
                if (mainAuth)
                    drawMiniLock(psp.x + pillW + 4.0f * g_scale, psp.y + pillH * 0.5f, u32(kColOk));

                if (showIndependent) {
                    const float ix = base.x + (totalW - indW) * 0.5f;
                    const float iy = base.y + pillH + gapY;
                    const ImU32 indCol = dupCount > 1 ? u32(kColErr) : u32(g_theme->portActive);
                    dl->AddText(ImVec2(ix, iy), indCol, indFit.c_str());
                    if (indAuth) {
                        const float tw = ImGui::CalcTextSize(indFit.c_str()).x;
                        drawMiniLock(ix + tw + 4.0f * g_scale, iy + mts.y * 0.5f, u32(kColOk));
                    }
                }
                ImGui::Dummy(ImVec2(totalW, totalH));
                ImGui::PopFont();

                if (ImGui::IsItemHovered()) {
                    if (isDefault) {
                        ImGui::SetTooltip("默认代理 %s%s\n独立端口 %s（%s%s）", mainEp.c_str(),
                                          mainAuth ? " · 已认证" : "",
                                          formatEndpoint(n.localListen, n.localPort).c_str(),
                                          dupCount > 1 ? "端口冲突"
                                                       : (n.enabled ? "已启用" : "未启用"),
                                          indAuth ? " · 已认证" : "");
                    } else if (dupCount > 1) {
                        ImGui::SetTooltip("%s\n这个端口号被多个启用的节点占用了，启动会被拒绝",
                                          mainEp.c_str());
                    } else if (mainExposed || mainAuth || mainFit != mainEp) {
                        ImGui::SetTooltip("%s%s", mainEp.c_str(),
                                          mainAuth ? "（已启用认证）"
                                                   : (mainExposed
                                                          ? "（监听在非回环地址，建议设置认证）"
                                                          : ""));
                    }
                }
            }

            // 节点：第 1 行主名称（默认节点用更大粗体 + 粉红区分），第 2 行服务器地址与传输信息（不显示协议 tag）
            ImGui::TableNextColumn();
            {
                const float availW = ImGui::GetContentRegionAvail().x;
                if (isDefault) pushBold(16.6f);
                else pushUi(14.6f);
                const float line1H = ImGui::GetTextLineHeight();
                ImGui::PopFont();
                pushMono(12.2f);
                const float line2H = ImGui::GetTextLineHeight();
                ImGui::PopFont();

                const float gapY = 3.5f * g_scale;
                const float blockH = line1H + gapY + line2H;
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() +
                                     std::max(0.0f, (innerH - blockH) * 0.5f));
                const ImVec2 np = ImGui::GetCursorScreenPos();

                // 第 1 行：节点名称
                if (isDefault) pushBold(16.6f);
                else pushUi(14.6f);
                const std::string fitName = fitText(n.name, availW);
                const ImU32 nameCol =
                    isDefault ? u32(g_theme->defaultNodeText) : u32(n.supported ? kColText : kColSubText);
                dl->AddText(np, nameCol, fitName.c_str());
                if (isDefault) {
                    // 轻微二次描粗，让默认节点在等宽字体下字重更饱满醒目
                    dl->AddText(ImVec2(np.x + 0.45f * g_scale, np.y), nameCol, fitName.c_str());
                }
                ImGui::PopFont();

                // 第 2 行：干净的服务器地址 + 传输方式（无协议 tag）
                const float y2 = np.y + line1H + gapY;
                float x2 = np.x;

                if (!n.supported) {
                    pushUi(12.0f);
                    const float pw = drawPillAt(dl, ImVec2(x2, y2 - 1.0f * g_scale), "不支持",
                                                u32(kColWarn), withAlpha(kColWarn, 0.16f),
                                                withAlpha(kColWarn, 0.38f), 6.0f * g_scale,
                                                1.2f * g_scale, 4.0f * g_scale);
                    x2 += pw + 7.0f * g_scale;
                    std::string rFit = fitText(n.reason, std::max(20.0f * g_scale, np.x + availW - x2));
                    dl->AddText(ImVec2(x2, y2), u32(kColWarn), rFit.c_str());
                    ImGui::PopFont();
                } else {
                    std::string proto = util::lower(n.type);
                    if (proto == "shadowsocks") proto = "ss";
                    else if (proto == "hysteria2") proto = "hy2";
                    std::string spec = proto;
                    if (!n.network.empty()) spec += (spec.empty() ? "" : "+") + util::lower(n.network);
                    if (!n.tls.empty() && n.tls != "none") spec += "+" + util::lower(n.tls);

                    const std::string ep = n.server + ":" + std::to_string(n.port);
                    pushMono(11.6f);
                    if (!spec.empty()) {
                        const std::string specFit = fitText(spec, availW);
                        dl->AddText(ImVec2(x2, y2), u32(kColSubText), specFit.c_str());
                        x2 += ImGui::CalcTextSize(specFit.c_str()).x;
                        const float rem = np.x + availW - x2;
                        if (rem > 32.0f * g_scale) {
                            const std::string tail = fitText(" · " + ep, rem);
                            dl->AddText(ImVec2(x2, y2), u32(kColDim), tail.c_str());
                        }
                    } else {
                        const std::string epFit = fitText(ep, availW);
                        dl->AddText(ImVec2(x2, y2), u32(kColDim), epFit.c_str());
                    }
                    ImGui::PopFont();
                }

                ImGui::Dummy(ImVec2(availW, blockH));
                if (fitName != n.name && ImGui::IsItemHovered())
                    ImGui::SetTooltip("%s", n.name.c_str());
            }

            // 出口（紧跟节点列）
            ImGui::TableNextColumn();
            drawProbeCell(n.id);

            // 备注（可按设置显示/隐藏）
            if (showRemark) {
                ImGui::TableNextColumn();
                if (n.remark.empty()) {
                    cellText(kColDim, "—");
                } else {
                    pushUi(12.5f);
                    const float avail = ImGui::GetContentRegionAvail().x;
                    std::string rFit =
                        fitText(n.remark, std::max(30.0f * g_scale, avail - 18.0f * g_scale));
                    const ImVec2 rts = ImGui::CalcTextSize(rFit.c_str());
                    const float pw = rts.x + 14.0f * g_scale;
                    const float ph = rts.y + 5.0f * g_scale;
                    cellCenter(pw, ph);
                    const ImVec2 rsp = ImGui::GetCursorScreenPos();
                    drawPillAt(dl, rsp, rFit.c_str(), u32(kColText), u32(g_theme->chipBg),
                               u32(g_theme->chipBorder), 7.0f * g_scale, 2.5f * g_scale,
                               5.0f * g_scale);
                    ImGui::Dummy(ImVec2(pw, ph));
                    ImGui::PopFont();
                    if (rFit != n.remark && ImGui::IsItemHovered())
                        ImGui::SetTooltip("%s", n.remark.c_str());
                }
            }

            // 测速
            ImGui::TableNextColumn();
            drawSpeedCell(n.id);

            // 操作
            ImGui::TableNextColumn();
            {
                const float btnH = miniActionBtnHeight();
                cellCenter(opBtnW * 6 + opGap * 5, btnH);
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(opGap, st.ItemSpacing.y));
                if (miniActionBtn("查看", opBtnW, MINI_NEUTRAL)) requestView(n);
                const ImVec2 viewMin = ImGui::GetItemRectMin();
                g_dbgViewCenters.emplace_back(viewMin.x + opBtnW * 0.5f, viewMin.y + btnH * 0.5f);
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                    ImGui::SetTooltip("查看该节点的 sing-box 出站配置 JSON");
                ImGui::SameLine();
                if (miniActionBtn("编辑", opBtnW, MINI_ACCENT)) requestEdit(n);
                const ImVec2 editMin = ImGui::GetItemRectMin();
                g_dbgEditCenters.emplace_back(editMin.x + opBtnW * 0.5f, editMin.y + btnH * 0.5f);
                ImGui::SameLine();
                const bool hasPort = (n.enabled || isDefault) && n.supported;
                const bool configPending = g_app.busy || g_app.coreConfigPending();
                const bool dlBusy = g_app.downloadSpeedTesting.load();
                const bool canDlSpeed = running && hasPort && !dlBusy && !configPending &&
                                        !g_app.coreConfigFailed;
                if (miniActionBtn("测速", opBtnW, MINI_SPEED, !canDlSpeed))
                    act.downloadSpeedIds = {n.id};
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort |
                                         ImGuiHoveredFlags_AllowWhenDisabled)) {
                    ImGui::SetTooltip("%s", canDlSpeed
                                                ? "通过该节点测试峰值下载速度 (MB/s)"
                                                : (!running ? "内核没在运行"
                                                   : !hasPort ? "该节点没有可测速的本地端口"
                                                   : configPending ? "正在应用内核配置"
                                                   : g_app.coreConfigFailed ? "内核配置应用失败"
                                                   : dlBusy ? "已有峰值测速正在进行"
                                                            : "这个节点用不了"));
                }
                ImGui::SameLine();
                const bool canTest = running && hasPort && !probing && !configPending &&
                                     !g_app.coreConfigFailed;
                if (miniActionBtn("出口", opBtnW, MINI_OK, !canTest)) act.probeIds = {n.id};
                if (!canTest && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    ImGui::SetTooltip("%s", !running  ? "内核没在运行"
                                            : !hasPort ? "该节点没有可测试的本地端口"
                                            : configPending ? "正在应用内核配置"
                                            : g_app.coreConfigFailed ? "内核配置应用失败"
                                            : probing ? "正在测试中"
                                                      : "这个节点用不了");
                }
                ImGui::SameLine();
                const bool canCopyProbe = hasPort;
                if (miniActionBtn("复制", opBtnW, MINI_NEUTRAL, !canCopyProbe))
                    act.copyProbeId = n.id;
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort |
                                         ImGuiHoveredFlags_AllowWhenDisabled))
                    ImGui::SetTooltip("%s", canCopyProbe ? "复制出口测试 curl 命令（PowerShell）"
                                                        : "该节点没有可测试的本地代理端口");
                ImGui::SameLine();
                if (miniActionBtn("删除", opBtnW, MINI_DANGER)) requestDelete({&n});
                ImGui::PopStyleVar();
            }

            ImGui::PopID();
        }

        ms = ImGui::EndMultiSelect();
        g_sel.ApplyRequests(ms);
        ImGui::PopStyleColor(4);
        ImGui::EndTable();
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();  // ChildRounding
    ImGui::PopStyleColor(2);

    // 可见行里被选中的节点
    std::vector<Node*> selected;
    for (Node* node : visible)
        if (g_sel.Contains(keyOf(node->id))) selected.push_back(node);
    g_selCount = (int)selected.size();

    // 键盘快捷键（焦点不在输入框、没有弹窗时）
    const ImGuiIO& io = ImGui::GetIO();
    if (!io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId) &&
        !selected.empty()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
            requestDelete(std::vector<const Node*>(selected.begin(), selected.end()));
        if (ImGui::IsKeyDown(ImGuiMod_Ctrl) && ImGui::IsKeyPressed(ImGuiKey_C, false))
            for (const Node* p : selected) act.copyIds.push_back(p->id);
    }

    if (openMenu) ImGui::OpenPopup("##rowmenu");
    drawRowMenu(selected, act);
}

/* ---------------- 底部快捷键提示条 ---------------- */

void drawHintStrip() {
    std::string hkShow, hkQuit;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        hkShow = g_app.profile.settings.hotkeyShow;
        hkQuit = g_app.profile.settings.hotkeyQuit;
    }

    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
    keyCap("Ctrl+V");
    ImGui::SameLine(0, 6.0f * g_scale);
    pushUi(12.5f);
    ImGui::TextColored(kColDim, "粘贴分享链接导入并保存");
    ImGui::SameLine(0, 14.0f * g_scale);
    ImGui::TextColored(kColDim, "·  每个端口同时提供 SOCKS5 / HTTP 代理");
    if (!hkShow.empty()) {
        ImGui::SameLine(0, 14.0f * g_scale);
        ImGui::TextColored(kColDim, "·");
        ImGui::SameLine(0, 8.0f * g_scale);
        ImGui::PopFont();
        keyCap(hkShow.c_str());
        pushUi(12.5f);
        ImGui::SameLine(0, 5.0f * g_scale);
        ImGui::TextColored(kColDim, "显隐窗口");
    }
    if (!hkQuit.empty()) {
        ImGui::SameLine(0, 10.0f * g_scale);
        ImGui::PopFont();
        keyCap(hkQuit.c_str());
        pushUi(12.5f);
        ImGui::SameLine(0, 5.0f * g_scale);
        ImGui::TextColored(kColDim, "退出");
    }
    ImGui::SameLine(0, 10.0f * g_scale);
    ImGui::TextColored(kColDim, "·  局域网共享请将监听改为 0.0.0.0 并配置认证");
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
}

/* ---------------- 编辑弹窗 ---------------- */

void drawEditDialog(Actions& act) {
    if (g_edit.requestOpen) {
        ImGui::OpenPopup("编辑节点");
        g_edit.requestOpen = false;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const float cs = fscale();
    const float maxModalW = std::max(460.0f * g_scale, io.DisplaySize.x - 40.0f * g_scale);
    const float maxModalH = std::max(360.0f * g_scale, io.DisplaySize.y - 48.0f * g_scale);
    const float modalW = std::min(560.0f * cs * g_scale, maxModalW);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0), ImVec2(maxModalW, maxModalH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * g_scale, 16.0f * g_scale));
    bool open = ImGui::BeginPopupModal("编辑节点", nullptr,
                                       ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove);
    if (!open) {
        ImGui::PopStyleVar(3);
        return;
    }

    std::lock_guard<std::mutex> lk(g_app.mu);
    Node* node = nullptr;
    for (Node& n : g_app.profile.nodes)
        if (n.id == g_edit.id) node = &n;
    if (!node) {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        ImGui::PopStyleVar(3);
        return;
    }

    const float labelW = 84.0f * cs * g_scale;
    const float fieldW = std::max(260.0f * g_scale, modalW - labelW - 54.0f * g_scale);
    auto label = [&](const char* text) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kColSubText, "%s", text);
        ImGui::SameLine(labelW + 18.0f * g_scale);
    };

    // 顶部：协议徽章 + 节点名
    std::string pTag;
    ImVec4 pCol;
    protoStyle(node->type, pTag, pCol);
    pillBadge(pTag.c_str(), pCol, 0.16f, 0.38f, false, 12.0f);
    ImGui::SameLine(0, 8.0f * g_scale);
    ImGui::AlignTextToFramePadding();
    pushBold(15.5f);
    ImGui::TextColored(kColText, "%s",
                       fitText(node->name, ImGui::GetContentRegionAvail().x).c_str());
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 6.0f * g_scale));

    // 第 1 行：备注 + 显示备注列开关
    label("备注");
    if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
    const char* showColTxt = "显示列";
    pushUi(12.5f);
    const float showColTxtW = ImGui::CalcTextSize(showColTxt).x;
    ImGui::PopFont();
    const float swW = 32.0f * g_scale;
    const float swH = 18.0f * g_scale;
    const float togGap = 6.0f * g_scale;
    const float rightGroupW = showColTxtW + togGap + swW;
    const float remarkGap = 10.0f * g_scale;
    const float remarkW = std::max(120.0f * g_scale, fieldW - rightGroupW - remarkGap);
    inputString("##eremark", g_edit.remark, remarkW, "可留空");
    ImGui::SameLine(0, remarkGap);
    {
        const float fh = ImGui::GetFrameHeight();
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        pushUi(12.5f);
        const ImVec2 ts = ImGui::CalcTextSize(showColTxt);
        ImGui::GetWindowDrawList()->AddText(
            ImVec2(rp.x, rp.y + (fh - ts.y) * 0.5f), u32(kColSubText), showColTxt);
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(ImVec2(rp.x + showColTxtW + togGap, rp.y + (fh - swH) * 0.5f));
        if (toggleSwitch("##showremarkcol", &g_app.profile.settings.showRemarkColumn))
            g_app.markDirty(false);
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
            ImGui::SetTooltip("控制节点列表中是否显示「备注」列");
        ImGui::SetCursorScreenPos(rp);
        ImGui::Dummy(ImVec2(rightGroupW, fh));
    }

    // 第 2 行：入站地址（监听地址 : 本地端口）
    label("入站地址");
    const float portW = std::max(96.0f * g_scale, 88.0f * cs * g_scale);
    const float colonGap = 6.0f * g_scale;
    const float colonW = ImGui::CalcTextSize(":").x;
    const float listenW = std::max(140.0f * g_scale, fieldW - portW - colonW - colonGap * 2.0f);
    comboListen("##elisten", g_edit.listen, listenW);
    ImGui::SameLine(0, colonGap);
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(kColDim, ":");
    ImGui::SameLine(0, colonGap);
    inputPort("##eport", g_edit.port, portW);

    const bool reserved = g_edit.port == kDefaultProxyPort;
    std::string portWarn;
    if (reserved) {
        portWarn = "10808 为默认代理端口，独立端口请改用其他端口";
    } else {
        for (const Node& o : g_app.profile.nodes) {
            if (o.id != node->id && o.enabled && o.localPort == g_edit.port) {
                portWarn = "与「" + (o.remark.empty() ? o.name : o.remark) + "」端口冲突";
                break;
            }
        }
    }
    if (!portWarn.empty()) {
        ImGui::SetCursorPosX(labelW + 18.0f * g_scale);
        pushUi(12.5f);
        ImGui::TextColored(kColWarn, "%s", portWarn.c_str());
        ImGui::PopFont();
    }

    // 第 3 行：访问认证（用户名 + 密码）
    label("访问认证");
    const float half = (fieldW - ImGui::GetStyle().ItemSpacing.x) * 0.5f;
    if (inputString("##euser", g_edit.user, half, "用户名（留空＝不认证）") && g_edit.user.empty())
        g_edit.pass.clear();
    ImGui::SameLine();
    inputString("##epass", g_edit.pass, half, "密码");
    if (g_edit.listen != "127.0.0.1" && g_edit.listen != "::1" && g_edit.user.empty()) {
        ImGui::SetCursorPosX(labelW + 18.0f * g_scale);
        pushUi(12.5f);
        ImGui::TextColored(kColWarn, "监听在非回环地址，局域网设备可直接连接，建议设置认证");
        ImGui::PopFont();
    }

    ImGui::Dummy(ImVec2(0, 8.0f * g_scale));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));

    const float bw = std::max(88.0f * g_scale, ImGui::CalcTextSize("保存").x + 28.0f * g_scale);
    const float bh = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    const float rightButtonsW = bw * 2 + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 18.0f * g_scale - rightButtonsW);
    if (modalButton("##editcancel", "取消", bw, bh, TONE_NEUTRAL) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (modalButton("##editsave", "保存", bw, bh, TONE_PRIMARY_ACCENT, reserved)) {
        const bool coreChanged = node->localPort != g_edit.port ||
                                 node->localListen != g_edit.listen ||
                                 node->localAuth.username != g_edit.user ||
                                 node->localAuth.password != g_edit.pass;
        node->remark = util::trim(g_edit.remark);
        node->localPort = g_edit.port;
        node->localListen = g_edit.listen;
        node->localAuth.username = util::trim(g_edit.user);
        node->localAuth.password = node->localAuth.username.empty() ? "" : g_edit.pass;
        g_app.markDirty(coreChanged && node->enabled);
        act.logs.push_back(
            {"已保存「" + (node->remark.empty() ? node->name : node->remark) + "」", LOG_OK});
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
    ImGui::PopStyleVar(3);
}

/* ---------------- 查看节点配置 JSON 弹窗 ---------------- */

void drawShareQr(const qrcodegen::QrCode& qr, float moduleSize) {
    constexpr int quietZone = 4;
    const int modules = qr.getSize();
    const float side = (modules + 2 * quietZone) * moduleSize;
    const ImVec2 cursor = ImGui::GetCursorScreenPos();
    const ImVec2 origin(std::floor(cursor.x), std::floor(cursor.y));
    ImDrawList* draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(origin, ImVec2(origin.x + side, origin.y + side), IM_COL32_WHITE);
    for (int y = 0; y < modules; ++y) {
        for (int x = 0; x < modules; ++x) {
            if (!qr.getModule(x, y)) continue;
            const ImVec2 min(origin.x + (x + quietZone) * moduleSize,
                             origin.y + (y + quietZone) * moduleSize);
            draw->AddRectFilled(min, ImVec2(min.x + moduleSize, min.y + moduleSize), IM_COL32_BLACK);
        }
    }
    ImGui::Dummy(ImVec2(side, side));
}

void drawViewDialog(Actions& act) {
    if (g_view.requestOpen) {
        ImGui::OpenPopup("节点配置 JSON");
        g_view.requestOpen = false;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const float cs = fscale();
    const float maxModalW = std::max(500.0f * g_scale, io.DisplaySize.x - 48.0f * g_scale);
    const float maxModalH = std::max(400.0f * g_scale, io.DisplaySize.y - 56.0f * g_scale);
    const float modalW = std::min((g_view.shareQr ? 820.0f : 620.0f) * cs * g_scale, maxModalW);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0), ImVec2(maxModalW, maxModalH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * g_scale, 16.0f * g_scale));
    if (!ImGui::BeginPopupModal("节点配置 JSON", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PopStyleVar(3);
        return;
    }

    // 顶部：协议徽章 + 节点名 + 服务器地址
    std::string pTag;
    ImVec4 pCol;
    protoStyle(g_view.type, pTag, pCol);
    pillBadge(pTag.c_str(), pCol, 0.16f, 0.38f, false, 12.0f);
    ImGui::SameLine(0, 8.0f * g_scale);
    ImGui::AlignTextToFramePadding();
    pushBold(15.5f);
    ImGui::TextColored(kColText, "%s",
                       fitText(g_view.name, ImGui::GetContentRegionAvail().x).c_str());
    ImGui::PopFont();

    if (!g_view.supported && !g_view.reason.empty()) {
        pushUi(12.5f);
        ImGui::TextColored(kColWarn, "该节点暂不支持生成 sing-box 出站（%s），以下展示原始解析参数：",
                           g_view.reason.c_str());
        ImGui::PopFont();
    } else if (!g_view.endpoint.empty()) {
        pushMono(12.0f);
        ImGui::TextColored(kColDim, "sing-box outbound · %s", g_view.endpoint.c_str());
        ImGui::PopFont();
    }
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));

    // 只读可复制等宽 JSON 展示框
    const float contentW = modalW - 36.0f * g_scale;
    float codeW = contentW;
    const float qrGap = 16.0f * g_scale;
    float moduleSize = 0.0f;
    if (g_view.shareQr) {
        const int qrModules = g_view.shareQr->getSize() + 8;
        const float targetSide = std::min(300.0f * g_scale, contentW * 0.45f);
        moduleSize = std::max(2.0f, std::floor(targetSide / qrModules));
        codeW -= qrModules * moduleSize + qrGap;
    }
    const float codeH = std::min(380.0f * g_scale, maxModalH - 180.0f * g_scale);
    pushMono(13.0f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, v4(g_theme->recessedBg));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(g_theme->borderSubtle));
    ImGui::InputTextMultiline("##nodejson", const_cast<char*>(g_view.json.c_str()),
                              g_view.json.size() + 1, ImVec2(codeW, codeH),
                              ImGuiInputTextFlags_ReadOnly);
    ImGui::PopStyleColor(2);
    ImGui::PopFont();

    if (g_view.shareQr) {
        ImGui::SameLine(0, qrGap);
        ImGui::BeginGroup();
        pushUi(12.5f);
        ImGui::TextColored(kColDim, "用客户端扫码导入节点");
        ImGui::PopFont();
        drawShareQr(*g_view.shareQr, moduleSize);
        ImGui::EndGroup();
    } else if (g_view.shareQrError) {
        pushUi(12.5f);
        ImGui::TextColored(kColDim, "%s", g_view.shareQrError);
        ImGui::PopFont();
    }

    ImGui::Dummy(ImVec2(0, 8.0f * g_scale));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));

    const float closeW = std::max(84.0f * g_scale, ImGui::CalcTextSize("关闭").x + 28.0f * g_scale);
    const float copyW =
        std::max(108.0f * g_scale, ImGui::CalcTextSize("复制 JSON").x + 28.0f * g_scale);
    const float bh = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    const float rightW = closeW + copyW + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 18.0f * g_scale - rightW);
    if (modalButton("##viewclose", "关闭", closeW, bh, TONE_NEUTRAL) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    if (modalButton("##viewcopy", "复制 JSON", copyW, bh, TONE_PRIMARY_ACCENT))
        act.copyJsonText = g_view.json;

    ImGui::EndPopup();
    ImGui::PopStyleVar(3);
}

/* ---------------- 删除确认 ---------------- */

void drawDeleteConfirm(Actions& act) {
    if (g_requestDelete) {
        ImGui::OpenPopup("删除节点");
        g_requestDelete = false;
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(440 * fscale() * g_scale, 0), ImGuiCond_Appearing);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * g_scale, 16.0f * g_scale));
    if (!ImGui::BeginPopupModal("删除节点", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PopStyleVar(3);
        return;
    }

    pushBold(15.5f);
    ImGui::TextColored(kColText, "确定删除选中的 %d 个节点？", (int)g_deleteIds.size());
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));

    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(g_theme->recessedBg));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(g_theme->borderSubtle));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f * g_scale);
    ImGui::BeginChild("##dellist", ImVec2(-FLT_MIN, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    const size_t kShow = 6;
    for (size_t i = 0; i < g_deleteNames.size() && i < kShow; ++i)
        ImGui::TextColored(kColSubText, "· %s", g_deleteNames[i].c_str());
    if (g_deleteNames.size() > kShow)
        ImGui::TextColored(kColDim, "… 等共 %d 个节点", (int)g_deleteNames.size());
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));
    ImGui::TextColored(kColDim, "删除后可重新粘贴分享链接导入，但本地端口和备注不会恢复。");
    ImGui::Dummy(ImVec2(0, 8.0f * g_scale));
    ImGui::Separator();
    ImGui::Dummy(ImVec2(0, 4.0f * g_scale));

    const float bw = std::max(92.0f * g_scale, ImGui::CalcTextSize("确认删除").x + 28.0f * g_scale);
    const float bh = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    const float rightW = bw * 2 + ImGui::GetStyle().ItemSpacing.x;
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 18.0f * g_scale - rightW);
    if (modalButton("##delcancel", "取消", bw, bh, TONE_NEUTRAL) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();
    ImGui::SameLine();
    const bool confirm = modalButton("##delok", "确认删除", bw, bh, TONE_PRIMARY_DANGER) ||
                         ImGui::IsKeyPressed(ImGuiKey_Enter) ||
                         ImGui::IsKeyPressed(ImGuiKey_KeypadEnter);
    if (confirm) {
        act.deleteIds = g_deleteIds;
        for (const auto& id : g_deleteIds) g_sel.SetItemSelected(keyOf(id), false);
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
    ImGui::PopStyleVar(3);
}

/* ---------------- 日志区 ---------------- */

void drawLogs(float height) {
    int panelCount = 0, coreCount = 0;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        panelCount = (int)g_app.panelLogs.size();
        coreCount = (int)g_app.coreLogs.size();
    }

    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(g_theme->recessedBg));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(g_theme->borderSubtle));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::BeginChild("##logs", ImVec2(0, height), ImGuiChildFlags_Borders,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    // 顶部标题条（自定义下划线标签 + 自动滚动开关）
    const float hdrH = std::max(34.0f * g_scale, ImGui::GetTextLineHeight() + 14.0f * g_scale);
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    const float hw = ImGui::GetContentRegionAvail().x;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(hp, ImVec2(hp.x + hw, hp.y + hdrH), kCardHeaderBg, 8.0f * g_scale,
                      ImDrawFlags_RoundCornersTop);
    dl->AddLine(ImVec2(hp.x, hp.y + hdrH - 1.0f), ImVec2(hp.x + hw, hp.y + hdrH - 1.0f),
                kBorderSubtle, 1.0f);

    auto drawTab = [&](const char* id, const char* label, int count, int idx, float xPos) {
        char buf[64];
        snprintf(buf, sizeof(buf), "%s  %d", label, count);
        const bool active = g_logTab == idx;
        if (active) pushBold(13.0f);
        else pushUi(13.0f);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        const float tw = ts.x + 22.0f * g_scale;
        ImGui::SetCursorScreenPos(ImVec2(xPos, hp.y));
        if (ImGui::InvisibleButton(id, ImVec2(tw, hdrH))) g_logTab = idx;
        const bool hov = ImGui::IsItemHovered();
        const ImU32 col = active ? u32(kColText) : (hov ? u32(kColSubText) : u32(kColDim));
        dl->AddText(ImVec2(xPos + 11.0f * g_scale, hp.y + (hdrH - ts.y) * 0.5f), col, buf);
        if (active) {
            dl->AddRectFilled(ImVec2(xPos + 8.0f * g_scale, hp.y + hdrH - 2.5f * g_scale),
                              ImVec2(xPos + tw - 8.0f * g_scale, hp.y + hdrH), u32(kColAccent),
                              1.5f * g_scale);
        }
        ImGui::PopFont();
        return xPos + tw + 4.0f * g_scale;
    };

    float tx = hp.x + 6.0f * g_scale;
    tx = drawTab("##tabpanel", "面板消息", panelCount, 0, tx);
    drawTab("##tabcore", "sing-box 日志", coreCount, 1, tx);

    // 右侧：清空当前页、行距和自动滚动
    pushUi(12.5f);
    const char* followTxt = "自动滚动";
    const ImVec2 fts = ImGui::CalcTextSize(followTxt);
    const float swW = 32.0f * g_scale;
    const float swH = 18.0f * g_scale;
    const float rightX = hp.x + hw - swW - fts.x - 18.0f * g_scale;
    dl->AddText(ImVec2(rightX, hp.y + (hdrH - fts.y) * 0.5f), u32(kColSubText), followTxt);
    ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(rightX + fts.x + 8.0f * g_scale, hp.y + (hdrH - swH) * 0.5f));
    toggleSwitch("##logfollow", &g_logFollow);

    const float spacingW = std::max(92.0f, 88.0f * fscale()) * g_scale;
    const float controlsGap = 10.0f * g_scale;
    const float spacingX = rightX - spacingW - controlsGap;
    pushUi(12.5f);
    ImGui::SetCursorScreenPos(ImVec2(spacingX, hp.y + (hdrH - ImGui::GetFrameHeight()) * 0.5f));
    ImGui::SetNextItemWidth(spacingW);
    ImGui::SliderFloat("##logspacing", &g_logLineSpacing, 0.0f, 16.0f, "行距 %.0f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::PopFont();

    const float clearW = std::max(58.0f * g_scale, miniActionBtnWidth("清空") + 8.0f * g_scale);
    const float clearH = miniActionBtnHeight();
    ImGui::SetCursorScreenPos(
        ImVec2(spacingX - clearW - controlsGap, hp.y + (hdrH - clearH) * 0.5f));
    const bool cleared = miniActionBtn("清空", clearW, MINI_NEUTRAL,
                                       (g_logTab == 0 ? panelCount : coreCount) == 0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("清空当前日志页");

    // 日志内容区
    ImGui::SetCursorScreenPos(ImVec2(hp.x, hp.y + hdrH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12.0f * g_scale, 7.0f * g_scale));
    ImGui::BeginChild("##loglines", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_HorizontalScrollbar | ImGuiWindowFlags_NoBackground);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
                       ImVec2(ImGui::GetStyle().ItemSpacing.x, g_logLineSpacing * g_scale));
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        auto& lines = g_logTab == 0 ? g_app.panelLogs : g_app.coreLogs;
        if (cleared) lines.clear();
        for (const LogLine& l : lines) {
            ImVec4 col = colorFor(l.kind);
            if (g_logTab == 1 && l.kind == LOG_CORE) {
                std::string low = util::lower(l.text);
                if (low.find("error") != std::string::npos ||
                    low.find("fatal") != std::string::npos)
                    col = kColErr;
                else if (low.find("warn") != std::string::npos)
                    col = kColWarn;
            }
            pushMono(13.0f);
            ImGui::TextColored(kColDim, "%s", l.time.c_str());
            ImGui::PopFont();
            ImGui::SameLine(0, 10.0f * g_scale);
            pushUi(13.5f);
            ImGui::PushStyleColor(ImGuiCol_Text, col);
            ImGui::TextUnformatted(l.text.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
    }
    ImGui::PopStyleVar();
    if (g_logFollow && ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 40 * g_scale)
        ImGui::SetScrollHereY(1.0f);
    ImGui::EndChild();
    ImGui::PopStyleVar();

    ImGui::EndChild();
    ImGui::PopStyleVar();  // ChildRounding
    ImGui::PopStyleColor(2);
}

void drawLogResizeGrip(float logHeight, float minHeight, float maxHeight, float gripHeight) {
    ImGui::InvisibleButton("##log-resize", ImVec2(ImGui::GetContentRegionAvail().x, gripHeight));
    const bool active = ImGui::IsItemActive();
    const bool hovered = ImGui::IsItemHovered();
    if (active || hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    if (active) {
        const float resized = logHeight - ImGui::GetIO().MouseDelta.y;
        g_logHeight = std::clamp(resized, minHeight, maxHeight) / g_scale;
    }
    const ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax();
    const ImVec2 center((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
    const float halfWidth = 22.0f * g_scale;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(center.x - halfWidth, center.y),
                                       ImVec2(center.x + halfWidth, center.y),
                                       active || hovered ? u32(kColAccent) : kBorderStrong,
                                       2.0f * g_scale);
    ImGui::SetItemTooltip("上下拖动调整日志区域高度");
}

/* ---------------- 设置弹窗 ---------------- */

void drawSettings(Actions& act) {
    if (g_showSettings) {
        ImGui::OpenPopup("设置");
        g_showSettings = false;
    }
    const ImGuiIO& io = ImGui::GetIO();
    const float cs = fscale();
    const float maxModalW = std::max(460.0f * g_scale, io.DisplaySize.x - 40.0f * g_scale);
    const float maxModalH = std::max(360.0f * g_scale, io.DisplaySize.y - 48.0f * g_scale);
    const float modalW = std::min(600.0f * cs * g_scale, maxModalW);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Always,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(modalW, 0), ImVec2(maxModalW, maxModalH));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 10.0f * g_scale);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f * g_scale, 16.0f * g_scale));
    if (!ImGui::BeginPopupModal("设置", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove)) {
        ImGui::PopStyleVar(3);
        return;
    }

    std::lock_guard<std::mutex> lk(g_app.mu);
    Settings& s = g_app.profile.settings;
    const float labelW = 152.0f * cs * g_scale;
    const float fieldW = std::max(220.0f * g_scale, modalW - labelW - 54.0f * g_scale);
    auto fieldLabel = [&](const char* title, const char* tip = nullptr) {
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(kColSubText, "%s", title);
        if (tip) {
            ImGui::SameLine(0, 5.0f * g_scale);
            helpMarker(title, tip);
        }
        ImGui::SameLine(labelW + 18.0f * g_scale);
    };

    ImGui::PushStyleColor(ImGuiCol_Text, kColSubText);
    ImGui::SeparatorText("外观与字体");
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));

    fieldLabel("主题配色", "内置 5 套精选深色与浅色主题，点击色卡立即实时切换");
    {
        const auto& themes = theme::all();
        const int count = (int)themes.size();
        const float gap = 6.0f * g_scale;
        const float cardW = std::max(64.0f * g_scale, (fieldW - gap * (count - 1)) / count);
        const float cardH = std::max(50.0f * g_scale, ImGui::GetTextLineHeight() + 30.0f * g_scale);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const std::string curId = theme::normalizeId(s.theme);
        const ImVec2 rowStart = ImGui::GetCursorScreenPos();

        for (int i = 0; i < count; ++i) {
            const theme::Palette& t = themes[i];
            const bool active = (curId == t.id);
            const ImVec2 p(rowStart.x + i * (cardW + gap), rowStart.y);
            const ImVec2 b(p.x + cardW, p.y + cardH);
            ImGui::SetCursorScreenPos(p);
            ImGui::PushID(t.id);
            if (ImGui::InvisibleButton("##themecard", ImVec2(cardW, cardH)) && !active) {
                s.theme = t.id;
                g_app.markDirty(false);
            }
            const bool hov = ImGui::IsItemHovered();
            if (hov) ImGui::SetTooltip("%s\n%s", t.name, t.desc);
            ImGui::PopID();

            const float rnd = 7.0f * g_scale;
            // 上半部分展示该主题画布+卡片双色缩略条，下半部分展示主题名
            dl->AddRectFilled(p, b, u32(t.windowBg), rnd);
            dl->AddRectFilled(ImVec2(p.x + 1.0f, p.y + cardH * 0.44f),
                              ImVec2(b.x - 1.0f, b.y - 1.0f), u32(t.surfaceBg), rnd - 1.0f,
                              ImDrawFlags_RoundCornersBottom);
            // 顶部 3 枚主题特征色点（强调色 / 翠绿 / 主文本）
            const float dotY = p.y + cardH * 0.23f;
            const float dotR = 3.6f * g_scale;
            const float dotGap = 11.0f * g_scale;
            const float dotStartX = p.x + cardW * 0.5f - dotGap;
            dl->AddCircleFilled(ImVec2(dotStartX, dotY), dotR, u32(t.accent), 14);
            dl->AddCircleFilled(ImVec2(dotStartX + dotGap, dotY), dotR, u32(t.ok), 14);
            dl->AddCircleFilled(ImVec2(dotStartX + dotGap * 2.0f, dotY), dotR, u32(t.text), 14);

            // 下半区居中显示主题名称
            if (active) pushBold(12.0f);
            else pushUi(12.0f);
            const ImVec2 ts = ImGui::CalcTextSize(t.name);
            dl->AddText(ImVec2(p.x + (cardW - ts.x) * 0.5f,
                               p.y + cardH * 0.44f + (cardH * 0.56f - ts.y) * 0.5f),
                        u32(t.text), t.name);
            ImGui::PopFont();

            // 选中边框细线高亮
            const ImU32 brd = active ? u32(kColAccent)
                                     : (hov ? withAlpha(kColAccent, 0.65f) : u32(g_theme->borderStrong));
            dl->AddRect(p, b, brd, rnd, 0, active ? 1.25f : 1.0f);
        }
        ImGui::SetCursorScreenPos(rowStart);
        ImGui::Dummy(ImVec2(fieldW, cardH));
    }
    ImGui::Dummy(ImVec2(0, 3.0f * g_scale));

    fieldLabel("界面字号", "调整全局字体大小（13~24 px，默认 18 px），拖动实时生效");
    {
        const float stepBtnW = std::max(28.0f * g_scale, ImGui::GetFrameHeight());
        const float resetW = std::max(54.0f * g_scale, ImGui::CalcTextSize("默认").x + 16.0f * g_scale);
        const float gap = 6.0f * g_scale;
        const float sliderW = std::max(100.0f * g_scale, fieldW - stepBtnW * 2 - resetW - gap * 3);
        int sz = std::clamp(s.fontSize, 13, 24);
        bool szChanged = false;
        ImGui::BeginDisabled(sz <= 13);
        if (ImGui::Button("-##fontdec", ImVec2(stepBtnW, 0))) {
            --sz;
            szChanged = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0, gap);
        ImGui::SetNextItemWidth(sliderW);
        if (ImGui::SliderInt("##fontsize", &sz, 13, 24, "%d px", ImGuiSliderFlags_AlwaysClamp))
            szChanged = true;
        ImGui::SameLine(0, gap);
        ImGui::BeginDisabled(sz >= 24);
        if (ImGui::Button("+##fontinc", ImVec2(stepBtnW, 0))) {
            ++sz;
            szChanged = true;
        }
        ImGui::EndDisabled();
        ImGui::SameLine(0, gap);
        ImGui::BeginDisabled(sz == 18);
        if (ImGui::Button("默认##fontszrst", ImVec2(resetW, 0))) {
            sz = 18;
            szChanged = true;
        }
        ImGui::EndDisabled();
        if (szChanged) {
            s.fontSize = sz;
            g_app.markDirty(false);
        }
    }

    fieldLabel("自定义字体",
               "支持任意 .ttf / .otf / .ttc 字体文件（支持绝对路径或相对程序目录路径），\n"
               "选完立即生效，缺少中文字符时会自动用微软雅黑兜底。\n"
               "留空时若程序同目录或 data\\ 下存在 font.ttf/otf/ttc 会自动加载，否则用系统默认字体。");
    {
        const float browseW =
            std::max(64.0f * g_scale, ImGui::CalcTextSize("浏览…").x + 18.0f * g_scale);
        const float resetW =
            std::max(54.0f * g_scale, ImGui::CalcTextSize("默认").x + 16.0f * g_scale);
        const float gap = 6.0f * g_scale;
        const float pathW = std::max(120.0f * g_scale, fieldW - browseW - resetW - gap * 2);
        if (inputString("##fontpath", s.fontPath, pathW, "留空＝内置默认（Go Mono for Powerline）"))
            g_app.markDirty(false);
        ImGui::SameLine(0, gap);
        if (ImGui::Button("浏览…##browsefont", ImVec2(browseW, 0))) act.browseFont = true;
        ImGui::SameLine(0, gap);
        ImGui::BeginDisabled(s.fontPath.empty());
        if (ImGui::Button("默认##fontpathrst", ImVec2(resetW, 0))) {
            s.fontPath.clear();
            g_app.markDirty(false);
        }
        ImGui::EndDisabled();
    }
    ImGui::SetCursorPosX(labelW + 18.0f * g_scale);
    pushUi(12.5f);
    ImGui::TextColored(g_activeFontError ? kColWarn : kColDim, "当前生效：%s",
                       g_activeFontDesc.c_str());
    ImGui::PopFont();

    ImGui::Dummy(ImVec2(0, 6.0f * g_scale));
    ImGui::PushStyleColor(ImGuiCol_Text, kColSubText);
    ImGui::SeparatorText("内核与网络");
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));

    fieldLabel("出口测试接口",
               "优先使用 IPPure（含住宅/机房、原生/广播与欺诈分）；此处为 IPPure 不可用时的备用接口（默认 ip-api.com）");
    if (inputString("##probe", s.probeUrl, fieldW)) g_app.markDirty(false);

    fieldLabel("测速测试接口",
               "节点峰值下载测速地址（支持 http:// 和 https://），默认 Google CDN 真实安装包（最接近 YouTube 线路，6 秒自动断开）");
    if (inputString("##dlspeedurl", s.downloadSpeedUrl, fieldW,
                    "https://dl.google.com/linux/direct/google-chrome-stable_current_amd64.deb"))
        g_app.markDirty(false);
    {
        struct SpeedPreset {
            const char* label;
            const char* url;
            const char* tip;
        };
        static constexpr SpeedPreset kPresets[] = {
            {"Google CDN",
             "https://dl.google.com/linux/direct/google-chrome-stable_current_amd64.deb",
             "Chrome 官方安装包（约 110MB，Google 全球边缘节点，最贴近 YouTube 线路）"},
            {"CacheFly", "https://cachefly.cachefly.net/100mb.test",
             "CacheFly 100MB 真实测试文件（v2rayN 常用测速源）"},
            {"Cloudflare", "https://speed.cloudflare.com/__down?bytes=50000000",
             "Cloudflare 50MB 测速流"},
        };
        ImGui::SetCursorPosX(labelW + 18.0f * g_scale);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * g_scale, 4.0f * g_scale));
        for (int i = 0; i < 3; ++i) {
            if (i > 0) ImGui::SameLine();
            const bool active = s.downloadSpeedUrl == kPresets[i].url;
            const float pw = miniActionBtnWidth(kPresets[i].label) + 4.0f * g_scale;
            if (miniActionBtn(kPresets[i].label, pw, active ? MINI_ACCENT : MINI_NEUTRAL)) {
                s.downloadSpeedUrl = kPresets[i].url;
                g_app.markDirty(false);
            }
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort))
                ImGui::SetTooltip("%s\n%s", kPresets[i].tip, kPresets[i].url);
        }
        ImGui::PopStyleVar();
    }

    fieldLabel("延迟测试方式",
               "控制「出口」列中毫秒延迟的测量方式：\n"
               "· TCP 延迟（默认）：直连节点服务器测 TCP 三次握手 RTT（纯网络延迟，UDP 节点自动回退真连接）\n"
               "· 真连接延迟：经本地代理请求 generate_204 测端到端代理延迟");
    {
        const bool isTcp = s.latencyMode != "http";
        const float wTcp = miniActionBtnWidth("TCP 延迟") + 10.0f * g_scale;
        const float wHttp = miniActionBtnWidth("真连接延迟") + 10.0f * g_scale;
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(6.0f * g_scale, 4.0f * g_scale));
        if (miniActionBtn("TCP 延迟", wTcp, isTcp ? MINI_ACCENT : MINI_NEUTRAL) && !isTcp) {
            s.latencyMode = "tcp";
            g_app.markDirty(false);
        }
        ImGui::SameLine();
        if (miniActionBtn("真连接延迟", wHttp, !isTcp ? MINI_ACCENT : MINI_NEUTRAL) && isTcp) {
            s.latencyMode = "http";
            g_app.markDirty(false);
        }
        ImGui::PopStyleVar();
    }

    fieldLabel("内核日志级别");
    const char* levels[] = {"trace", "debug", "info", "warn", "error"};
    int cur = 2;
    for (int i = 0; i < 5; ++i)
        if (s.logLevel == levels[i]) cur = i;
    ImGui::SetNextItemWidth(140 * g_scale);
    if (ImGui::Combo("##level", &cur, levels, 5)) {
        s.logLevel = levels[cur];
        g_app.markDirty();
    }

    ImGui::Dummy(ImVec2(0, 6.0f * g_scale));
    ImGui::PushStyleColor(ImGuiCol_Text, kColSubText);
    ImGui::SeparatorText("全局热键与启动");
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));

    const char* hkTip =
        "改完需要重启程序才生效。\n"
        "注意：Home / End 这种不带修饰键的热键会被本程序全局独占，\n"
        "其它程序（记事本、IDE、浏览器）里就按不动这两个键了。\n"
        "想避免就改成带修饰键的写法，例如 Ctrl+Alt+H、Alt+Shift+Q。\n"
        "留空＝不注册这个热键。";
    fieldLabel("显示/隐藏窗口", hkTip);
    if (inputString("##hkshow", s.hotkeyShow, 180 * g_scale, "Home")) g_app.markDirty(false);
    fieldLabel("退出程序", hkTip);
    if (inputString("##hkquit", s.hotkeyQuit, 180 * g_scale, "End")) g_app.markDirty(false);

    ImGui::Dummy(ImVec2(0, 2.0f * g_scale));
    fieldLabel("自动启动内核");
    bool autoStart = s.autoStartCore;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f * g_scale);
    if (toggleSwitch("##autostart", &autoStart)) {
        s.autoStartCore = autoStart;
        g_app.markDirty(false);
    }
    ImGui::SameLine(0, 8.0f * g_scale);
    ImGui::TextColored(kColDim, "程序启动时自动拉起 sing-box");

    fieldLabel("显示备注列");
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f * g_scale);
    if (toggleSwitch("##settings_remarkcol", &s.showRemarkColumn)) g_app.markDirty(false);
    ImGui::SameLine(0, 8.0f * g_scale);
    ImGui::TextColored(kColDim, "节点列表中的「备注」列（也可右键表头切换）");

    static startup::Registration startupRegistration = startup::Registration::None;
    static LSTATUS startupReadError = ERROR_SUCCESS;
    static LSTATUS startupWriteError = ERROR_SUCCESS;
    if (ImGui::IsWindowAppearing()) {
        startupReadError = startup::read(startupRegistration);
        startupWriteError = ERROR_SUCCESS;
    }

    fieldLabel("开机自启", "登录 Windows 后启动到托盘。普通版和便携版共用一个启动项。");
    bool startAtLogon = startupRegistration == startup::Registration::CurrentExe;
    ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 3.0f * g_scale);
    ImGui::BeginDisabled(startupReadError != ERROR_SUCCESS);
    const bool startupChanged = toggleSwitch("##start_at_logon", &startAtLogon);
    ImGui::EndDisabled();
    ImGui::SameLine(0, 8.0f * g_scale);
    ImGui::TextColored(kColDim, "登录 Windows 后启动到托盘");

    bool removeOldStartup = false;
    if (startupReadError == ERROR_SUCCESS &&
        startupRegistration == startup::Registration::OtherCommand) {
        ImGui::SetCursorPosX(labelW + 18.0f * g_scale);
        ImGui::TextColored(kColWarn, "启动项指向其他位置，开启后将替换路径");
        ImGui::SetCursorPosX(labelW + 18.0f * g_scale);
        removeOldStartup = miniActionBtn("移除旧启动项", miniActionBtnWidth("移除旧启动项"),
                                         MINI_NEUTRAL);
    }
    if (startupChanged || removeOldStartup) {
        startupWriteError = startup::setEnabled(startupChanged && startAtLogon);
        startupReadError = startup::read(startupRegistration);
    }
    if (startupReadError != ERROR_SUCCESS || startupWriteError != ERROR_SUCCESS) {
        ImGui::SetCursorPosX(labelW + 18.0f * g_scale);
        ImGui::TextColored(kColWarn, "开机自启设置失败（Windows 错误 %ld）",
                           startupWriteError != ERROR_SUCCESS ? startupWriteError
                                                             : startupReadError);
    }

    ImGui::Dummy(ImVec2(0, 8.0f * g_scale));
    // 路径信息卡片
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(g_theme->recessedBg));
    ImGui::PushStyleColor(ImGuiCol_Border, v4(g_theme->borderSubtle));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 6.0f * g_scale);
    ImGui::BeginChild("##paths", ImVec2(-FLT_MIN, 0),
                      ImGuiChildFlags_Borders | ImGuiChildFlags_AutoResizeY);
    pushUi(12.5f);
    ImGui::TextColored(kColDim, "配置文件：%s", util::toUtf8(g_app.profilesPath).c_str());
    ImGui::TextColored(kColDim, "运行配置：%s", util::toUtf8(g_app.configPath).c_str());
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);

    ImGui::Dummy(ImVec2(0, 8.0f * g_scale));
    const float bw = std::max(96.0f * g_scale, ImGui::CalcTextSize("完成").x + 36.0f * g_scale);
    const float bh = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    ImGui::SetCursorPosX(ImGui::GetWindowWidth() - 18.0f * g_scale - bw);
    if (modalButton("##settingsdone", "完成", bw, bh, TONE_PRIMARY_ACCENT) ||
        ImGui::IsKeyPressed(ImGuiKey_Escape))
        ImGui::CloseCurrentPopup();

    ImGui::EndPopup();
    ImGui::PopStyleVar(3);
}

const char* systemCjkRegular() {
    if (GetFileAttributesA("C:\\Windows\\Fonts\\msyh.ttc") != INVALID_FILE_ATTRIBUTES)
        return "C:\\Windows\\Fonts\\msyh.ttc";
    if (GetFileAttributesA("C:\\Windows\\Fonts\\msyh.ttf") != INVALID_FILE_ATTRIBUTES)
        return "C:\\Windows\\Fonts\\msyh.ttf";
    return "C:\\Windows\\Fonts\\simhei.ttf";
}

const char* systemCjkBold() {
    if (GetFileAttributesA("C:\\Windows\\Fonts\\msyhbd.ttc") != INVALID_FILE_ATTRIBUTES)
        return "C:\\Windows\\Fonts\\msyhbd.ttc";
    return systemCjkRegular();
}

/** 宽路径读取 TTF/OTF/TTC 字节并加载到 ImGui（支持中文路径） */
ImFont* addFontFromWidePath(ImGuiIO& io, const std::wstring& path, float sizePx,
                            const ImFontConfig* baseCfg = nullptr) {
    std::string bytes;
    if (!util::readFile(path, bytes) || bytes.size() < 12) return nullptr;
    void* mem = IM_ALLOC(bytes.size());
    if (!mem) return nullptr;
    memcpy(mem, bytes.data(), bytes.size());
    ImFontConfig cfg = baseCfg ? *baseCfg : ImFontConfig();
    cfg.FontDataOwnedByAtlas = true;
    ImFont* font = io.Fonts->AddFontFromMemoryTTF(mem, (int)bytes.size(), sizePx, &cfg);
    if (!font) IM_FREE(mem);
    return font;
}

/** 加载内嵌字体（免外部字体依赖）+ 合并中文回退字体 */
ImFont* loadEmbeddedMergedFont(ImGuiIO& io, const unsigned char* data, size_t size,
                               const char* fallbackCjk, float sizePx, float cjkOffsetY = 0.0f) {
    ImFontConfig cfg;
    cfg.FontDataOwnedByAtlas = false;
    ImFont* font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char*>(data), (int)size,
                                                  sizePx, &cfg);
    if (fallbackCjk && GetFileAttributesA(fallbackCjk) != INVALID_FILE_ATTRIBUTES) {
        if (font) {
            ImFontConfig mcfg;
            mcfg.MergeMode = true;
            mcfg.GlyphOffset.y = cjkOffsetY;
            io.Fonts->AddFontFromFileTTF(fallbackCjk, sizePx, &mcfg);
        } else {
            font = io.Fonts->AddFontFromFileTTF(fallbackCjk, sizePx);
        }
    }
    return font;
}

/** 从自定义字体文件加载 UI 字体（自动合并微软雅黑作为缺失字形兜底） */
ImFont* loadCustomFont(ImGuiIO& io, const std::wstring& path, float sizePx,
                       bool monoPrimaryFirst) {
    const std::string key = util::toUtf8(path);
    auto& cache = monoPrimaryFirst ? g_customMonoCache : g_customUiCache;
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;

    ImFont* font = nullptr;
    if (monoPrimaryFirst) {
        ImFontConfig ecfg;
        ecfg.FontDataOwnedByAtlas = false;
        font = io.Fonts->AddFontFromMemoryTTF(
            const_cast<unsigned char*>(embedded_fonts::kGoMonoRegular),
            (int)embedded_fonts::kGoMonoRegularSize, sizePx, &ecfg);
        if (font) {
            ImFontConfig cfg;
            cfg.MergeMode = true;
            addFontFromWidePath(io, path, sizePx, &cfg);
        } else {
            font = addFontFromWidePath(io, path, sizePx);
        }
    } else {
        font = addFontFromWidePath(io, path, sizePx);
    }
    if (!font) return nullptr;

    // 合并微软雅黑兜底，保证即使选了纯英文字体也不会出现中文问号
    const char* cjk = systemCjkRegular();
    if (GetFileAttributesA(cjk) != INVALID_FILE_ATTRIBUTES) {
        ImFontConfig cfg;
        cfg.MergeMode = true;
        io.Fonts->AddFontFromFileTTF(cjk, sizePx, &cfg);
    }
    cache[key] = font;
    return font;
}

bool fileExistsW(const std::wstring& p) {
    DWORD a = GetFileAttributesW(p.c_str());
    return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
}

std::wstring resolveCustomFontPath(const std::string& configured, bool& fromAuto) {
    fromAuto = false;
    std::string trimmed = util::trim(configured);
    if (!trimmed.empty()) {
        // 去掉用户可能顺手粘贴进来的首尾双引号
        if (trimmed.size() >= 2 && trimmed.front() == '"' && trimmed.back() == '"')
            trimmed = trimmed.substr(1, trimmed.size() - 2);
        std::wstring w = util::toWide(trimmed);
        if (fileExistsW(w)) return w;
        if (!g_app.appDir.empty()) {
            std::wstring rel = g_app.appDir + L"\\" + w;
            if (fileExistsW(rel)) return rel;
        }
        return L"";
    }
    // 留空时自动检测程序同目录或 data 目录下的 font.ttf / font.otf / font.ttc
    if (!g_app.appDir.empty()) {
        const wchar_t* names[] = {L"font.ttf", L"font.otf", L"font.ttc"};
        for (const wchar_t* n : names) {
            std::wstring p1 = g_app.appDir + L"\\" + n;
            if (fileExistsW(p1)) {
                fromAuto = true;
                return p1;
            }
            if (!g_app.dataDir.empty()) {
                std::wstring p2 = g_app.dataDir + L"\\" + n;
                if (fileExistsW(p2)) {
                    fromAuto = true;
                    return p2;
                }
            }
        }
    }
    return L"";
}

std::string baseNameUtf8(const std::wstring& path) {
    size_t pos = path.find_last_of(L"\\/");
    return util::toUtf8(pos == std::wstring::npos ? path : path.substr(pos + 1));
}

/** 弹出 Windows 原生字体文件选择框 */
bool pickFontFileDialog(HWND hwnd, const std::string& current, std::string& outPath) {
    wchar_t fileBuf[MAX_PATH * 4] = {};
    if (!current.empty()) {
        std::wstring curW = util::toWide(current);
        if (curW.size() < MAX_PATH * 4 - 1) wcscpy(fileBuf, curW.c_str());
    }
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFilter = L"字体文件 (*.ttf;*.otf;*.ttc)\0*.ttf;*.otf;*.ttc\0所有文件 (*.*)\0*.*\0";
    ofn.lpstrFile = fileBuf;
    ofn.nMaxFile = (DWORD)(sizeof(fileBuf) / sizeof(fileBuf[0]));
    ofn.lpstrTitle = L"选择自定义界面字体";
    ofn.lpstrInitialDir = current.empty() ? L"C:\\Windows\\Fonts" : nullptr;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return false;
    outPath = util::toUtf8(fileBuf);
    return true;
}

}  // namespace

void syncAppearance() {
    std::string themeId;
    std::string fontPath;
    int fontSize = 18;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        themeId = g_app.profile.settings.theme;
        fontPath = g_app.profile.settings.fontPath;
        fontSize = g_app.profile.settings.fontSize;
    }
    const std::string normTheme = theme::normalizeId(themeId);
    if (normTheme != g_loadedThemeId) applyTheme(theme::byId(normTheme));

    fontSize = std::clamp(fontSize, 13, 24);
    g_fontScale = (float)fontSize / kBaseFontSize;
    ImGui::GetStyle().FontScaleMain = g_fontScale;
    g_titleH = std::floor(std::max(44.0f, 39.0f * g_fontScale) * g_scale);

    // 路径未变化时无需重复检查/加载字体
    if (fontPath == g_loadedFontKey) return;
    g_loadedFontKey = fontPath;

    ImGuiIO& io = ImGui::GetIO();
    bool fromAuto = false;
    std::wstring resolved = resolveCustomFontPath(fontPath, fromAuto);

    if (!resolved.empty()) {
        ImFont* customUi = loadCustomFont(io, resolved, kBaseFontSize * g_scale, false);
        ImFont* customMono = loadCustomFont(io, resolved, 14.0f * g_scale, true);
        if (customUi) {
            g_fontUi = customUi;
            g_fontBold = customUi;
            g_fontMono = customMono ? customMono : g_fontMonoDefault;
            io.FontDefault = g_fontUi;
            g_activeFontError = false;
            g_activeFontDesc =
                baseNameUtf8(resolved) + (fromAuto ? "（自动发现）" : "（自定义字体）");
            return;
        }
    }

    // 回退内置默认字体
    g_fontUi = g_fontUiDefault;
    g_fontBold = g_fontBoldDefault;
    g_fontMono = g_fontMonoDefault;
    io.FontDefault = g_fontUi;
    if (!util::trim(fontPath).empty()) {
        g_activeFontError = true;
        g_activeFontDesc = "未找到或无法加载该字体，已回退内置默认（Go Mono for Powerline）";
    } else {
        g_activeFontError = false;
        g_activeFontDesc = "内置默认（Go Mono for Powerline + 微软雅黑）";
    }
}

void setup(float dpiScale) {
    g_scale = dpiScale <= 0 ? 1.0f : dpiScale;
    g_titleH = std::floor(std::max(44.0f, 39.0f * g_fontScale) * g_scale);

    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;  // 不写 imgui.ini
    io.ConfigDebugHighlightIdConflicts = false;  // 发布构建不弹 ImGui 调试提示框

    // ImGui 1.93 动态字体：内置打包 Go Mono for Powerline（常规+粗体），中文合并微软雅黑
    const char* cjkReg = systemCjkRegular();
    const char* cjkBold = systemCjkBold();

    g_fontUiDefault =
        loadEmbeddedMergedFont(io, embedded_fonts::kGoMonoRegular,
                               embedded_fonts::kGoMonoRegularSize, cjkReg, kBaseFontSize * g_scale);
    g_fontBoldDefault =
        loadEmbeddedMergedFont(io, embedded_fonts::kGoMonoBold, embedded_fonts::kGoMonoBoldSize,
                               cjkBold, kBaseFontSize * g_scale);
    g_fontMonoDefault =
        loadEmbeddedMergedFont(io, embedded_fonts::kGoMonoRegular,
                               embedded_fonts::kGoMonoRegularSize, cjkReg, 14.5f * g_scale);

    if (!g_fontUiDefault) g_fontUiDefault = io.Fonts->AddFontDefault();
    if (!g_fontBoldDefault) g_fontBoldDefault = g_fontUiDefault;
    if (!g_fontMonoDefault) g_fontMonoDefault = g_fontUiDefault;

    g_fontUi = g_fontUiDefault;
    g_fontBold = g_fontBoldDefault;
    g_fontMono = g_fontMonoDefault;
    io.FontDefault = g_fontUi;

    ImGui::StyleColorsDark();
    ImGuiStyle& st = ImGui::GetStyle();
    st.WindowRounding = 0.0f;
    st.WindowBorderSize = 0.0f;
    st.ChildRounding = 6.0f;
    st.FrameRounding = 6.0f;
    st.FrameBorderSize = 1.0f;
    st.GrabRounding = 6.0f;
    st.PopupRounding = 8.0f;
    st.PopupBorderSize = 1.0f;
    st.ScrollbarRounding = 6.0f;
    st.ScrollbarSize = 10.0f;
    st.TabRounding = 6.0f;
    st.WindowPadding = ImVec2(14, 10);
    st.FramePadding = ImVec2(10, 5);
    st.ItemSpacing = ImVec2(8, 6);
    st.CellPadding = ImVec2(8, 4);
    st.SeparatorTextBorderSize = 1.0f;
    st.SeparatorTextPadding = ImVec2(12, 4);

    applyTheme(theme::byId(theme::kDefaultThemeId));
    st.ScaleAllSizes(g_scale);
    st.InputTextCursorSize = std::max(1.5f, std::round(1.6f * g_scale));
}

void clearColor(float rgba[4]) {
    rgba[0] = g_theme->windowBg.r;
    rgba[1] = g_theme->windowBg.g;
    rgba[2] = g_theme->windowBg.b;
    rgba[3] = 1.0f;
}

void openSettingsDialog() { g_showSettings = true; }

void focusSearch() { ImGui::SetKeyboardFocusHere(); }

float titleBarHeight() { return g_titleH; }

int initialWindowHeight() {
    const ImGuiStyle& style = ImGui::GetStyle();
    const float textHeight = std::round(kBaseFontSize * g_scale * g_fontScale);
    const float toolbarHeight = std::max(30.0f * g_scale, textHeight + 12.0f * g_scale);
    const float headerTextHeight = std::round(13.0f * g_scale * g_fontScale);
    const float tableHeight = nodeHeaderHeight(headerTextHeight) + 8 * nodeRowHeight(textHeight) +
                              2 * style.ChildBorderSize + style.CellPadding.y;
    return static_cast<int>(std::ceil(g_titleH + 2 * style.WindowPadding.y +
        2 * toolbarHeight + tableHeight + (kDefaultLogHeight + 8.0f) * g_scale +
        3 * style.ItemSpacing.y));
}

void setAlwaysOnTop(void* hwnd, bool on) {
    if (!SetWindowPos(static_cast<HWND>(hwnd), on ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0,
                      SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE))
        return;

    std::lock_guard<std::mutex> lk(g_app.mu);
    auto& topmost = g_app.profile.settings.alwaysOnTop;
    if (topmost != on) {
        topmost = on;
        g_app.markDirty(false);
    }
}

bool isCaptionArea(int x, int y) {
    return y >= 0 && (float)y < g_titleH && (float)x < g_captionRight;
}

bool debugRowCenter(int i, float& x, float& y) {
    if (i < 0 || i >= (int)g_dbgRowCenters.size()) return false;
    x = g_dbgRowCenters[i].x;
    y = g_dbgRowCenters[i].y;
    return true;
}

bool debugEditCenter(int i, float& x, float& y) {
    if (i < 0 || i >= (int)g_dbgEditCenters.size()) return false;
    x = g_dbgEditCenters[i].x;
    y = g_dbgEditCenters[i].y;
    return true;
}

bool debugViewCenter(int i, float& x, float& y) {
    if (i < 0 || i >= (int)g_dbgViewCenters.size()) return false;
    x = g_dbgViewCenters[i].x;
    y = g_dbgViewCenters[i].y;
    return true;
}

void draw(void* hwndRaw) {
    HWND hwnd = (HWND)hwndRaw;
    ImGuiIO& io = ImGui::GetIO();
    ImGui::SetNextWindowPos(ImVec2(0, 0));
    ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    ImGui::Begin("##root", nullptr,
                 ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoCollapse |
                     ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleVar();

    Actions act;
    drawTitleBar(hwnd, act);

    // 标题栏以下是正常带内边距的内容区
    ImGui::SetCursorPos(ImVec2(0, g_titleH));
    ImGui::BeginChild("##body", ImVec2(0, 0), ImGuiChildFlags_AlwaysUseWindowPadding,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                          ImGuiWindowFlags_NoScrollWithMouse);

    int nodeCount, activeCount, subCount;
    {
        std::lock_guard<std::mutex> lk(g_app.mu);
        nodeCount = (int)g_app.profile.nodes.size();
        subCount = (int)g_app.profile.subscriptions.size();
        activeCount =
            (int)config::activeEntries(g_app.profile.nodes, g_app.profile.settings).size();
    }

    drawToolbar(act, nodeCount, activeCount);
    drawGroupBar(act);

    // 表格高度 = 剩下的空间 - 单行快捷键提示 - 日志卡片
    const float hintH = std::max(30.0f * g_scale, ImGui::GetTextLineHeight() + 12.0f * g_scale);
    const float gripH = 8.0f * g_scale;
    const float minTableH = 130.0f * g_scale;
    const float minLogH = 80.0f * g_scale;
    const float areaH = ImGui::GetContentRegionAvail().y - hintH - gripH -
                        ImGui::GetStyle().ItemSpacing.y * 2;
    const float maxLogH = std::max(minLogH, areaH - minTableH);
    const float logH = std::clamp(g_logHeight * g_scale, minLogH, maxLogH);
    const float tableH = std::max(minTableH, areaH - logH);
    if (nodeCount == 0 && subCount == 0) {
        drawEmptyState(tableH);
        g_selCount = 0;
    } else {
        drawTable(tableH, act);
    }

    drawHintStrip();
    drawLogResizeGrip(logH, minLogH, maxLogH, gripH);
    drawLogs(logH);
    drawSettings(act);
    drawEditDialog(act);
    drawViewDialog(act);
    drawDeleteConfirm(act);
    drawSubEditDialog(act);
    drawSubDeleteConfirm(act);
    ImGui::EndChild();

    // 无边框窗口画一圈细边（最大化时不画）
    if (!IsZoomed(hwnd))
        ImGui::GetForegroundDrawList()->AddRect(ImVec2(0, 0), io.DisplaySize, kWindowBorder, 0.0f,
                                                0, 1.0f);
    ImGui::End();

    // 动作统一在解锁后执行
    for (const auto& l : act.logs) g_app.log(l.first, l.second);
    if (act.browseFont) {
        std::string curPath;
        {
            std::lock_guard<std::mutex> lk(g_app.mu);
            curPath = g_app.profile.settings.fontPath;
        }
        std::string picked;
        if (pickFontFileDialog(hwnd, curPath, picked)) {
            {
                std::lock_guard<std::mutex> lk(g_app.mu);
                g_app.profile.settings.fontPath = picked;
            }
            g_app.markDirty(false);
        }
    }
    if (act.togglePin) {
        bool on;
        {
            std::lock_guard<std::mutex> lk(g_app.mu);
            on = !g_app.profile.settings.alwaysOnTop;
        }
        setAlwaysOnTop(hwnd, on);
        g_app.log(on ? "窗口已置顶" : "已取消置顶", LOG_DIM);
    }
    if (act.start) g_app.startCore();
    if (act.stop) g_app.stopCore();
    if (act.configureSystemProxy) g_app.configureSystemProxy();
    if (act.clearSystemProxy) g_app.clearSystemProxy();
    if (act.restart) g_app.restartCore();
    if (act.probe) g_app.probeAll();
    if (act.downloadSpeedAll) g_app.downloadSpeedTestAll();
    if (act.stopDownloadSpeed) g_app.stopDownloadSpeedTest();
    if (!act.probeIds.empty()) g_app.probeNodes(act.probeIds);
    if (!act.downloadSpeedIds.empty()) g_app.downloadSpeedTestNodes(act.downloadSpeedIds);
    if (!act.enableIds.empty()) g_app.setEnabledFor(act.enableIds, true);
    if (!act.disableIds.empty()) g_app.setEnabledFor(act.disableIds, false);
    if (!act.copyIds.empty()) g_app.copyLinksToClipboard(act.copyIds, hwnd);
    if (!act.copyProbeId.empty()) g_app.copyProbeCommandToClipboard(act.copyProbeId, hwnd);
    if (!act.copyJsonText.empty())
        g_app.copyTextToClipboard(act.copyJsonText, "已复制节点配置 JSON 到剪贴板", hwnd);
    if (!act.deleteIds.empty()) g_app.deleteNodes(act.deleteIds);
    if (!act.copyText.empty()) g_app.copyTextToClipboard(act.copyText, "已复制到剪贴板", hwnd);
    if (act.subSave) {
        if (act.subSaveId.empty()) {
            const std::string id =
                g_app.addSubscription(act.subSaveName, act.subSaveUrl, act.subSaveViaProxy);
            g_group = id;  // 新订阅直接切过去
            g_sel.Clear();
        } else {
            g_app.editSubscription(act.subSaveId, act.subSaveName, act.subSaveUrl,
                                   act.subSaveViaProxy);
            if (act.subSaveUpdate) g_app.updateSubscriptions({act.subSaveId});
        }
    }
    if (act.updateAllSubs) g_app.updateSubscriptions({});
    if (!act.updateSubIds.empty()) g_app.updateSubscriptions(act.updateSubIds);
    if (!act.deleteSubId.empty()) g_app.deleteSubscription(act.deleteSubId);

    // Ctrl+V 粘贴导入（焦点不在输入框时才接）
    if (!io.WantTextInput && ImGui::IsKeyDown(ImGuiMod_Ctrl) &&
        ImGui::IsKeyPressed(ImGuiKey_V, false)) {
        g_app.importFromClipboard(hwnd);
    }
}

}  // namespace ui
