// 界面配色主题系统（纯数据结构，不依赖 ImGui，便于持久化与单测复用）
#pragma once
#include <string>
#include <vector>

namespace theme {

struct Color {
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

constexpr Color rgb(int r, int g, int b, float a = 1.0f) {
    return Color{r / 255.0f, g / 255.0f, b / 255.0f, a};
}

constexpr Color rgba(int r, int g, int b, int a255) {
    return Color{r / 255.0f, g / 255.0f, b / 255.0f, a255 / 255.0f};
}

struct Palette {
    const char* id;
    const char* name;
    const char* desc;
    bool isLight;

    // 预览色卡（画布、卡片、强调色、主文字）
    Color preview[4];

    // 表面层级
    Color windowBg;      // 主画布底色（同时用于 DX11 清屏）
    Color surfaceBg;     // 卡片 / 表格主底色
    Color headerBg;      // 表头 / 日志标题条底色
    Color titleBgTop;    // 窗口标题栏渐变上沿
    Color titleBgBot;    // 窗口标题栏渐变下沿
    Color recessedBg;    // 凹槽区（输入框 / 日志内容 / 只读参数框）
    Color popupBg;       // 弹窗 / 右键菜单底色
    Color modalTitleBg;  // 弹窗标题栏底色
    Color modalDimBg;    // 弹窗背景遮罩

    // 边框与分割线
    Color borderSubtle;
    Color borderStrong;
    Color windowBorder;
    Color tableDivider;

    // 文字层级
    Color text;          // 主文本
    Color subText;       // 次级文本（表头、标签、协议传输、状态详情）
    Color dimText;       // 辅助文本（服务器地址、时间戳、底部提示）
    Color disabledText;  // 禁用态文字
    Color onSolidText;   // 实心强调按钮上的前景色

    // 语义色
    Color accent;
    Color defaultNodeText;  // 默认代理节点名称强调色（粉红系，加粗加大高区分度）
    Color portActive;       // 已启用独立端口徽章与左条强调色（青蓝系，与默认绿色错开）
    Color accentBtn;
    Color accentBtnHover;
    Color accentBtnActive;
    Color ok;
    Color okBtn;
    Color okBtnHover;
    Color okBtnActive;
    Color warn;
    Color err;
    Color errBtn;
    Color errBtnHover;
    Color errBtnActive;

    // 控件交互色
    Color frameHover;
    Color frameActive;
    Color btnBg;
    Color btnHover;
    Color btnActive;
    Color btnDisabledBg;
    Color btnDisabledBorder;
    Color miniBtnBg;
    Color miniBtnHover;
    Color miniBtnActive;
    Color miniBtnBorder;
    Color miniBtnFg;
    Color miniBtnHoverFg;
    Color miniBtnDangerHoverBg;
    Color miniBtnDangerActiveBg;
    Color miniBtnDangerFg;

    // 拨动开关
    Color switchOffTrack;
    Color switchOffHoverTrack;
    Color switchOffBorder;
    Color switchOffHoverBorder;
    Color switchOffKnob;
    Color switchOffHoverKnob;
    Color switchOnTrack;
    Color switchOnHoverTrack;
    Color switchOnBorder;
    Color switchOnKnob;
    Color switchDisabledTrack;
    Color switchDisabledBorder;
    Color switchDisabledKnob;

    // 徽标 / 键帽 / 滚动条 / 标题栏按钮
    Color keycapBg;
    Color keycapBorder;
    Color chipBg;
    Color chipBorder;
    Color helpBg;
    Color helpHoverBg;
    Color helpBorder;
    Color scrollBg;
    Color scrollGrab;
    Color scrollGrabHover;
    Color titleIcon;
    Color titleIconHover;
    Color titleHoverBg;
    Color titlePinActiveBg;
    Color titleDivider;

    // 表格行状态
    Color rowAltBg;
    Color rowEnabledBg;
    Color rowEnabledBar;
    Color rowDefaultBg;
    Color rowSelectedBg;
    Color rowSelectedActiveBg;
    Color rowHoveredBg;
    Color textSelectedBg;

    // 协议标签色
    Color protoVless;
    Color protoVmess;
    Color protoTrojan;
    Color protoHy2;
    Color protoSs;
    Color protoOther;

    // 应用图标色
    Color logoIdle;
    Color logoRunning;
};

constexpr const char* kDefaultThemeId = "graphite";

/** 所有内置主题（按界面展示顺序） */
const std::vector<Palette>& all();

/** 规范化主题 id，未知值回退到 kDefaultThemeId */
std::string normalizeId(const std::string& id);

/** 按 id 获取主题色板，未知值回退默认主题 */
const Palette& byId(const std::string& id);

}  // namespace theme
