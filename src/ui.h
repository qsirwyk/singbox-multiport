#pragma once

namespace ui {

/** 设置样式和字体，窗口创建后调一次 */
void setup(float dpiScale);

/** 帧前同步主题、字体与字号设置（支持运行时实时切换） */
void syncAppearance();

/** 当前主题的窗口背景色 RGBA（DX11 清屏用） */
void clearColor(float rgba[4]);

/** 自检用：请求打开设置弹窗 */
void openSettingsDialog();

/** 每帧绘制 */
void draw(void* hwnd);

/** 请求把焦点给搜索框之类的（预留） */
void focusSearch();

/** 自绘标题栏的高度（像素，已乘 DPI 缩放） */
float titleBarHeight();
int initialWindowHeight();

void setAlwaysOnTop(void* hwnd, bool on);

/** WM_NCHITTEST 用：客户区坐标 (x, y) 是否落在标题栏的可拖动区域（不含右侧按钮） */
bool isCaptionArea(int x, int y);

/** 自检脚本用：上一帧第 i 个可见行的中心点（客户区坐标），没有这一行返回 false */
bool debugRowCenter(int i, float& x, float& y);
bool debugEditCenter(int i, float& x, float& y);
bool debugViewCenter(int i, float& x, float& y);

}  // namespace ui
