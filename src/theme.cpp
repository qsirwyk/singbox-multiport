#include "theme.h"

namespace theme {

namespace {

Palette makeGraphite() {
    Palette p{};
    p.id = "graphite";
    p.name = "石墨暖灰";
    p.desc = "中性护眼暗色 · 层次清晰柔和";
    p.isLight = false;

    p.preview[0] = rgb(22, 24, 29);
    p.preview[1] = rgb(30, 33, 40);
    p.preview[2] = rgb(90, 167, 255);
    p.preview[3] = rgb(242, 245, 250);

    // 表面层级（告别死黑冷蓝，改用中性暖炭灰阶梯）
    p.windowBg = rgb(22, 24, 29);       // #16181D
    p.surfaceBg = rgb(30, 33, 40);      // #1E2128
    p.headerBg = rgb(36, 40, 50);       // #242832
    p.titleBgTop = rgb(37, 41, 51);     // #252933
    p.titleBgBot = rgb(30, 33, 40);     // #1E2128
    p.recessedBg = rgb(20, 22, 27);     // #14161B
    p.popupBg = rgb(33, 37, 45, 0.98f); // #21252D
    p.modalTitleBg = rgb(38, 42, 52);   // #262A34
    p.modalDimBg = rgba(8, 10, 14, 155);

    // 边框与分割线
    p.borderSubtle = rgb(46, 51, 63);   // #2E333F
    p.borderStrong = rgb(62, 69, 84);   // #3E4554
    p.windowBorder = rgb(72, 80, 98);   // #485062
    p.tableDivider = rgb(43, 48, 59);   // #2B303B

    // 文字层级（高对比可读性：主 ≥ 14:1，次 ≥ 9:1，辅助 ≥ 5.8:1）
    p.text = rgb(242, 245, 250);        // #F2F5FA
    p.subText = rgb(194, 203, 216);     // #C2CBD8
    p.dimText = rgb(148, 160, 180);     // #94A0B4
    p.disabledText = rgb(110, 120, 138);
    p.onSolidText = rgb(255, 255, 255);

    // 语义色
    p.accent = rgb(90, 167, 255);          // #5AA7FF
    p.defaultNodeText = rgb(255, 160, 204); // #FFA0CC
    p.portActive = rgb(104, 178, 255);     // #68B2FF 清透天蓝（独立端口色）
    p.accentBtn = rgb(46, 124, 246);       // #2E7CF6
    p.accentBtnHover = rgb(66, 140, 255);
    p.accentBtnActive = rgb(36, 104, 218);
    p.ok = rgb(60, 208, 129);           // #3CD081
    p.okBtn = rgb(34, 154, 94);
    p.okBtnHover = rgb(42, 174, 108);
    p.okBtnActive = rgb(28, 134, 80);
    p.warn = rgb(246, 185, 68);         // #F6B944
    p.err = rgb(248, 107, 125);         // #F86B7D
    p.errBtn = rgb(200, 52, 72);
    p.errBtnHover = rgb(222, 66, 86);
    p.errBtnActive = rgb(176, 42, 60);

    // 控件交互
    p.frameHover = rgb(34, 38, 47);
    p.frameActive = rgb(40, 45, 56);
    p.btnBg = rgb(41, 46, 57);
    p.btnHover = rgb(53, 59, 74);
    p.btnActive = rgb(63, 71, 88);
    p.btnDisabledBg = rgb(29, 32, 39);
    p.btnDisabledBorder = rgb(46, 51, 62);
    p.miniBtnBg = rgba(43, 48, 60, 220);
    p.miniBtnHover = rgba(58, 66, 82, 245);
    p.miniBtnActive = rgba(70, 130, 232, 85);
    p.miniBtnBorder = rgba(68, 76, 94, 210);
    p.miniBtnFg = rgb(212, 220, 232);
    p.miniBtnHoverFg = rgb(248, 251, 255);
    p.miniBtnDangerHoverBg = rgba(232, 66, 88, 56);
    p.miniBtnDangerActiveBg = rgba(232, 66, 88, 96);
    p.miniBtnDangerFg = rgb(255, 152, 166);

    // 开关
    p.switchOffTrack = rgb(45, 50, 62);
    p.switchOffHoverTrack = rgb(58, 65, 80);
    p.switchOffBorder = rgb(72, 80, 98);
    p.switchOffHoverBorder = rgb(94, 105, 128);
    p.switchOffKnob = rgb(186, 196, 212);
    p.switchOffHoverKnob = rgb(228, 234, 244);
    p.switchOnTrack = rgb(52, 124, 226);
    p.switchOnHoverTrack = rgb(68, 142, 246);
    p.switchOnBorder = rgba(120, 184, 255, 140);
    p.switchOnKnob = rgb(252, 254, 255);
    p.switchDisabledTrack = rgba(36, 40, 50, 200);
    p.switchDisabledBorder = rgba(56, 62, 76, 180);
    p.switchDisabledKnob = rgba(104, 114, 132, 200);

    // 徽标 / 键帽 / 滚动条 / 标题栏
    p.keycapBg = rgb(42, 47, 58);
    p.keycapBorder = rgb(70, 78, 96);
    p.chipBg = rgba(44, 50, 63, 230);
    p.chipBorder = rgba(68, 76, 95, 210);
    p.helpBg = rgba(255, 255, 255, 18);
    p.helpHoverBg = rgba(90, 167, 255, 48);
    p.helpBorder = rgba(154, 166, 188, 150);
    p.scrollBg = rgba(20, 22, 27, 110);
    p.scrollGrab = rgba(76, 85, 104, 215);
    p.scrollGrabHover = rgba(102, 114, 138, 240);
    p.titleIcon = rgb(194, 203, 218);
    p.titleIconHover = rgb(255, 255, 255);
    p.titleHoverBg = rgba(255, 255, 255, 24);
    p.titlePinActiveBg = rgba(90, 167, 255, 44);
    p.titleDivider = rgba(76, 84, 102, 180);

    // 表格行状态（默认行＝翡翠绿主导，独立端口行＝极淡天蓝，选中＝紫蓝细框）
    p.rowAltBg = rgba(255, 255, 255, 6);
    p.rowEnabledBg = rgba(90, 167, 255, 13);
    p.rowEnabledBar = rgba(104, 178, 255, 210);
    p.rowDefaultBg = rgba(44, 224, 130, 48);
    p.rowSelectedBg = rgba(154, 134, 255, 48);
    p.rowSelectedActiveBg = rgba(154, 134, 255, 70);
    p.rowHoveredBg = rgba(255, 255, 255, 13);
    p.textSelectedBg = rgba(90, 167, 255, 88);

    // 协议标签
    p.protoVless = rgb(88, 198, 252);
    p.protoVmess = rgb(184, 154, 252);
    p.protoTrojan = rgb(250, 190, 74);
    p.protoHy2 = rgb(58, 218, 198);
    p.protoSs = rgb(86, 218, 146);
    p.protoOther = rgb(172, 184, 204);

    p.logoIdle = rgb(48, 120, 236);
    p.logoRunning = rgb(34, 170, 118);
    return p;
}

Palette makeCatppuccin() {
    Palette p{};
    p.id = "catppuccin";
    p.name = "摩卡夜色";
    p.desc = "Catppuccin Mocha · 柔和低蓝光";
    p.isLight = false;

    p.preview[0] = rgb(30, 30, 46);
    p.preview[1] = rgb(37, 38, 57);
    p.preview[2] = rgb(137, 180, 250);
    p.preview[3] = rgb(228, 234, 255);

    p.windowBg = rgb(30, 30, 46);       // #1E1E2E Base
    p.surfaceBg = rgb(37, 38, 57);      // #252639 Elevated
    p.headerBg = rgb(43, 45, 66);       // #2B2D42
    p.titleBgTop = rgb(45, 47, 68);
    p.titleBgBot = rgb(37, 38, 57);
    p.recessedBg = rgb(24, 24, 37);     // #181825 Mantle
    p.popupBg = rgb(40, 42, 62, 0.98f);
    p.modalTitleBg = rgb(47, 49, 72);
    p.modalDimBg = rgba(12, 12, 22, 155);

    p.borderSubtle = rgb(55, 58, 82);
    p.borderStrong = rgb(72, 76, 106);
    p.windowBorder = rgb(82, 86, 118);
    p.tableDivider = rgb(51, 54, 76);

    p.text = rgb(228, 234, 255);        // #E4EAFF
    p.subText = rgb(188, 197, 227);     // #BCC5E3
    p.dimText = rgb(151, 160, 194);     // #97A0C2
    p.disabledText = rgb(114, 121, 152);
    p.onSolidText = rgb(255, 255, 255);

    p.accent = rgb(137, 180, 250);          // #89B4FA Blue
    p.defaultNodeText = rgb(250, 173, 213); // #FAADD5
    p.portActive = rgb(137, 180, 250);      // #89B4FA
    p.accentBtn = rgb(86, 134, 238);
    p.accentBtnHover = rgb(108, 152, 248);
    p.accentBtnActive = rgb(70, 116, 214);
    p.ok = rgb(142, 224, 156);          // #8EE09C Green
    p.okBtn = rgb(52, 158, 104);
    p.okBtnHover = rgb(64, 178, 118);
    p.okBtnActive = rgb(42, 136, 88);
    p.warn = rgb(247, 206, 118);        // #F7CE76 Yellow
    p.err = rgb(243, 139, 168);         // #F38BA8 Red
    p.errBtn = rgb(198, 66, 98);
    p.errBtnHover = rgb(218, 82, 114);
    p.errBtnActive = rgb(174, 52, 82);

    p.frameHover = rgb(43, 45, 66);
    p.frameActive = rgb(51, 54, 78);
    p.btnBg = rgb(49, 51, 74);
    p.btnHover = rgb(62, 65, 92);
    p.btnActive = rgb(74, 78, 110);
    p.btnDisabledBg = rgb(34, 35, 52);
    p.btnDisabledBorder = rgb(52, 54, 76);
    p.miniBtnBg = rgba(52, 55, 80, 225);
    p.miniBtnHover = rgba(68, 72, 104, 245);
    p.miniBtnActive = rgba(137, 180, 250, 75);
    p.miniBtnBorder = rgba(80, 85, 118, 210);
    p.miniBtnFg = rgb(208, 216, 244);
    p.miniBtnHoverFg = rgb(242, 246, 255);
    p.miniBtnDangerHoverBg = rgba(243, 139, 168, 52);
    p.miniBtnDangerActiveBg = rgba(243, 139, 168, 88);
    p.miniBtnDangerFg = rgb(252, 168, 192);

    p.switchOffTrack = rgb(54, 57, 82);
    p.switchOffHoverTrack = rgb(68, 72, 102);
    p.switchOffBorder = rgb(82, 87, 120);
    p.switchOffHoverBorder = rgb(108, 114, 152);
    p.switchOffKnob = rgb(192, 200, 230);
    p.switchOffHoverKnob = rgb(230, 236, 255);
    p.switchOnTrack = rgb(92, 138, 232);
    p.switchOnHoverTrack = rgb(112, 158, 246);
    p.switchOnBorder = rgba(162, 198, 255, 150);
    p.switchOnKnob = rgb(252, 254, 255);
    p.switchDisabledTrack = rgba(42, 44, 64, 200);
    p.switchDisabledBorder = rgba(64, 68, 94, 180);
    p.switchDisabledKnob = rgba(114, 120, 150, 200);

    p.keycapBg = rgb(50, 52, 76);
    p.keycapBorder = rgb(82, 86, 120);
    p.chipBg = rgba(52, 55, 80, 230);
    p.chipBorder = rgba(78, 83, 116, 210);
    p.helpBg = rgba(205, 214, 244, 20);
    p.helpHoverBg = rgba(137, 180, 250, 50);
    p.helpBorder = rgba(166, 173, 200, 150);
    p.scrollBg = rgba(24, 24, 37, 110);
    p.scrollGrab = rgba(88, 91, 112, 215);
    p.scrollGrabHover = rgba(116, 120, 148, 240);
    p.titleIcon = rgb(194, 202, 232);
    p.titleIconHover = rgb(255, 255, 255);
    p.titleHoverBg = rgba(255, 255, 255, 24);
    p.titlePinActiveBg = rgba(137, 180, 250, 44);
    p.titleDivider = rgba(84, 88, 120, 180);

    p.rowAltBg = rgba(255, 255, 255, 6);
    p.rowEnabledBg = rgba(137, 180, 250, 14);
    p.rowEnabledBar = rgba(137, 180, 250, 210);
    p.rowDefaultBg = rgba(118, 226, 146, 46);
    p.rowSelectedBg = rgba(203, 166, 247, 50);
    p.rowSelectedActiveBg = rgba(203, 166, 247, 72);
    p.rowHoveredBg = rgba(255, 255, 255, 13);
    p.textSelectedBg = rgba(137, 180, 250, 86);

    p.protoVless = rgb(137, 220, 235);  // Sky
    p.protoVmess = rgb(203, 166, 247);  // Mauve
    p.protoTrojan = rgb(250, 179, 135); // Peach
    p.protoHy2 = rgb(148, 226, 213);    // Teal
    p.protoSs = rgb(166, 227, 161);     // Green
    p.protoOther = rgb(186, 194, 222);

    p.logoIdle = rgb(104, 144, 236);
    p.logoRunning = rgb(62, 178, 130);
    return p;
}

Palette makeNord() {
    Palette p{};
    p.id = "nord";
    p.name = "北欧极光";
    p.desc = "Nord Frost · 清冽克制冷调";
    p.isLight = false;

    p.preview[0] = rgb(35, 40, 50);
    p.preview[1] = rgb(43, 49, 62);
    p.preview[2] = rgb(127, 196, 216);
    p.preview[3] = rgb(239, 243, 248);

    p.windowBg = rgb(35, 40, 50);       // #232832
    p.surfaceBg = rgb(43, 49, 62);      // #2B313E
    p.headerBg = rgb(50, 58, 73);       // #323A49
    p.titleBgTop = rgb(52, 60, 76);
    p.titleBgBot = rgb(43, 49, 62);
    p.recessedBg = rgb(29, 34, 43);     // #1D222B
    p.popupBg = rgb(46, 53, 67, 0.98f);
    p.modalTitleBg = rgb(54, 62, 78);
    p.modalDimBg = rgba(14, 18, 26, 155);

    p.borderSubtle = rgb(62, 70, 88);
    p.borderStrong = rgb(79, 90, 112);
    p.windowBorder = rgb(88, 100, 124);
    p.tableDivider = rgb(56, 64, 80);

    p.text = rgb(239, 243, 248);        // #EFF3F8
    p.subText = rgb(207, 215, 229);     // #CFD7E5
    p.dimText = rgb(159, 174, 196);     // #9FAEC4
    p.disabledText = rgb(118, 132, 154);
    p.onSolidText = rgb(255, 255, 255);

    p.accent = rgb(127, 196, 216);          // #7FC4D8 Frost
    p.defaultNodeText = rgb(248, 166, 198); // #F8A6C6
    p.portActive = rgb(136, 192, 208);      // #88C0D0 冰川蓝
    p.accentBtn = rgb(78, 128, 176);        // Nord10
    p.accentBtnHover = rgb(94, 146, 196);
    p.accentBtnActive = rgb(64, 110, 154);
    p.ok = rgb(155, 200, 137);          // #9BC889 Aurora Green
    p.okBtn = rgb(86, 148, 96);
    p.okBtnHover = rgb(100, 166, 110);
    p.okBtnActive = rgb(72, 128, 82);
    p.warn = rgb(236, 201, 124);        // #ECC97C Aurora Yellow
    p.err = rgb(229, 115, 128);         // #E57380 Aurora Red
    p.errBtn = rgb(186, 74, 88);
    p.errBtnHover = rgb(206, 88, 102);
    p.errBtnActive = rgb(162, 60, 74);

    p.frameHover = rgb(48, 56, 70);
    p.frameActive = rgb(56, 65, 82);
    p.btnBg = rgb(54, 62, 78);
    p.btnHover = rgb(67, 77, 96);
    p.btnActive = rgb(79, 91, 114);
    p.btnDisabledBg = rgb(38, 44, 56);
    p.btnDisabledBorder = rgb(58, 66, 82);
    p.miniBtnBg = rgba(56, 65, 82, 225);
    p.miniBtnHover = rgba(72, 83, 104, 245);
    p.miniBtnActive = rgba(127, 196, 216, 75);
    p.miniBtnBorder = rgba(84, 96, 120, 210);
    p.miniBtnFg = rgb(216, 224, 236);
    p.miniBtnHoverFg = rgb(245, 249, 255);
    p.miniBtnDangerHoverBg = rgba(229, 115, 128, 54);
    p.miniBtnDangerActiveBg = rgba(229, 115, 128, 90);
    p.miniBtnDangerFg = rgb(248, 162, 172);

    p.switchOffTrack = rgb(58, 67, 84);
    p.switchOffHoverTrack = rgb(72, 83, 104);
    p.switchOffBorder = rgb(86, 98, 122);
    p.switchOffHoverBorder = rgb(110, 124, 152);
    p.switchOffKnob = rgb(200, 210, 226);
    p.switchOffHoverKnob = rgb(236, 242, 250);
    p.switchOnTrack = rgb(86, 140, 186);
    p.switchOnHoverTrack = rgb(104, 160, 206);
    p.switchOnBorder = rgba(148, 204, 224, 150);
    p.switchOnKnob = rgb(250, 254, 255);
    p.switchDisabledTrack = rgba(46, 53, 66, 200);
    p.switchDisabledBorder = rgba(68, 78, 96, 180);
    p.switchDisabledKnob = rgba(120, 134, 156, 200);

    p.keycapBg = rgb(54, 62, 78);
    p.keycapBorder = rgb(86, 98, 122);
    p.chipBg = rgba(56, 65, 82, 230);
    p.chipBorder = rgba(82, 94, 118, 210);
    p.helpBg = rgba(236, 239, 244, 20);
    p.helpHoverBg = rgba(127, 196, 216, 48);
    p.helpBorder = rgba(168, 180, 202, 150);
    p.scrollBg = rgba(29, 34, 43, 110);
    p.scrollGrab = rgba(88, 100, 122, 215);
    p.scrollGrabHover = rgba(114, 128, 154, 240);
    p.titleIcon = rgb(204, 214, 228);
    p.titleIconHover = rgb(255, 255, 255);
    p.titleHoverBg = rgba(255, 255, 255, 24);
    p.titlePinActiveBg = rgba(127, 196, 216, 44);
    p.titleDivider = rgba(88, 100, 124, 180);

    p.rowAltBg = rgba(255, 255, 255, 6);
    p.rowEnabledBg = rgba(127, 196, 216, 14);
    p.rowEnabledBar = rgba(136, 192, 208, 210);
    p.rowDefaultBg = rgba(142, 212, 126, 46);
    p.rowSelectedBg = rgba(180, 142, 173, 56);
    p.rowSelectedActiveBg = rgba(180, 142, 173, 78);
    p.rowHoveredBg = rgba(255, 255, 255, 13);
    p.textSelectedBg = rgba(127, 196, 216, 86);

    p.protoVless = rgb(136, 192, 208);
    p.protoVmess = rgb(192, 158, 208);
    p.protoTrojan = rgb(224, 164, 122);
    p.protoHy2 = rgb(143, 188, 187);
    p.protoSs = rgb(163, 190, 140);
    p.protoOther = rgb(186, 198, 216);

    p.logoIdle = rgb(88, 138, 186);
    p.logoRunning = rgb(88, 160, 124);
    return p;
}

Palette makeMidnight() {
    Palette p{};
    p.id = "midnight";
    p.name = "经典深海";
    p.desc = "午夜深蓝精修版 · 提亮文字对比";
    p.isLight = false;

    p.preview[0] = rgb(14, 19, 29);
    p.preview[1] = rgb(20, 27, 41);
    p.preview[2] = rgb(84, 166, 255);
    p.preview[3] = rgb(238, 243, 250);

    p.windowBg = rgb(14, 19, 29);       // #0E131D
    p.surfaceBg = rgb(20, 27, 41);      // #141B29
    p.headerBg = rgb(26, 35, 52);       // #1A2334
    p.titleBgTop = rgb(27, 36, 54);
    p.titleBgBot = rgb(20, 27, 41);
    p.recessedBg = rgb(11, 15, 23);     // #0B0F17
    p.popupBg = rgb(22, 30, 45, 0.98f);
    p.modalTitleBg = rgb(28, 38, 56);
    p.modalDimBg = rgba(4, 7, 13, 160);

    p.borderSubtle = rgb(36, 47, 68);
    p.borderStrong = rgb(52, 67, 94);
    p.windowBorder = rgb(58, 74, 104);
    p.tableDivider = rgb(32, 42, 62);

    p.text = rgb(238, 243, 250);        // #EEF3FA
    p.subText = rgb(186, 199, 218);     // #BAC7DA
    p.dimText = rgb(141, 157, 181);     // #8D9DB5
    p.disabledText = rgb(100, 114, 136);
    p.onSolidText = rgb(255, 255, 255);

    p.accent = rgb(84, 166, 255);
    p.defaultNodeText = rgb(255, 153, 199); // #FF99C7
    p.portActive = rgb(94, 174, 255);      // #5EAEFF 天蓝
    p.accentBtn = rgb(44, 120, 238);
    p.accentBtnHover = rgb(62, 138, 252);
    p.accentBtnActive = rgb(34, 100, 206);
    p.ok = rgb(56, 206, 124);
    p.okBtn = rgb(30, 148, 88);
    p.okBtnHover = rgb(38, 168, 102);
    p.okBtnActive = rgb(24, 126, 74);
    p.warn = rgb(245, 176, 51);
    p.err = rgb(248, 96, 115);
    p.errBtn = rgb(196, 46, 66);
    p.errBtnHover = rgb(218, 60, 82);
    p.errBtnActive = rgb(170, 36, 54);

    p.frameHover = rgb(24, 32, 48);
    p.frameActive = rgb(30, 40, 58);
    p.btnBg = rgb(31, 41, 59);
    p.btnHover = rgb(43, 55, 79);
    p.btnActive = rgb(53, 68, 96);
    p.btnDisabledBg = rgb(22, 29, 42);
    p.btnDisabledBorder = rgb(38, 49, 69);
    p.miniBtnBg = rgba(32, 42, 60, 220);
    p.miniBtnHover = rgba(48, 62, 88, 245);
    p.miniBtnActive = rgba(64, 134, 242, 82);
    p.miniBtnBorder = rgba(54, 69, 98, 210);
    p.miniBtnFg = rgb(202, 214, 232);
    p.miniBtnHoverFg = rgb(242, 248, 255);
    p.miniBtnDangerHoverBg = rgba(232, 58, 80, 56);
    p.miniBtnDangerActiveBg = rgba(232, 58, 80, 96);
    p.miniBtnDangerFg = rgb(255, 148, 164);

    p.switchOffTrack = rgb(34, 44, 62);
    p.switchOffHoverTrack = rgb(46, 59, 82);
    p.switchOffBorder = rgb(58, 74, 102);
    p.switchOffHoverBorder = rgb(82, 102, 138);
    p.switchOffKnob = rgb(174, 188, 210);
    p.switchOffHoverKnob = rgb(220, 230, 244);
    p.switchOnTrack = rgb(44, 118, 226);
    p.switchOnHoverTrack = rgb(62, 138, 246);
    p.switchOnBorder = rgba(110, 180, 255, 140);
    p.switchOnKnob = rgb(250, 254, 255);
    p.switchDisabledTrack = rgba(26, 33, 47, 200);
    p.switchDisabledBorder = rgba(46, 57, 78, 180);
    p.switchDisabledKnob = rgba(92, 106, 128, 200);

    p.keycapBg = rgb(32, 42, 60);
    p.keycapBorder = rgb(58, 74, 104);
    p.chipBg = rgba(34, 44, 64, 230);
    p.chipBorder = rgba(56, 72, 102, 210);
    p.helpBg = rgba(255, 255, 255, 18);
    p.helpHoverBg = rgba(84, 166, 255, 48);
    p.helpBorder = rgba(138, 156, 184, 150);
    p.scrollBg = rgba(12, 16, 24, 110);
    p.scrollGrab = rgba(58, 72, 100, 215);
    p.scrollGrabHover = rgba(80, 98, 134, 240);
    p.titleIcon = rgb(186, 200, 220);
    p.titleIconHover = rgb(255, 255, 255);
    p.titleHoverBg = rgba(255, 255, 255, 24);
    p.titlePinActiveBg = rgba(84, 166, 255, 44);
    p.titleDivider = rgba(58, 72, 98, 180);

    p.rowAltBg = rgba(255, 255, 255, 5);
    p.rowEnabledBg = rgba(84, 166, 255, 14);
    p.rowEnabledBar = rgba(94, 174, 255, 210);
    p.rowDefaultBg = rgba(44, 220, 126, 48);
    p.rowSelectedBg = rgba(146, 126, 255, 52);
    p.rowSelectedActiveBg = rgba(146, 126, 255, 74);
    p.rowHoveredBg = rgba(255, 255, 255, 12);
    p.textSelectedBg = rgba(84, 166, 255, 88);

    p.protoVless = rgb(74, 190, 250);
    p.protoVmess = rgb(176, 146, 252);
    p.protoTrojan = rgb(249, 184, 64);
    p.protoHy2 = rgb(48, 212, 192);
    p.protoSs = rgb(78, 214, 140);
    p.protoOther = rgb(156, 172, 194);

    p.logoIdle = rgb(42, 108, 218);
    p.logoRunning = rgb(28, 162, 118);
    return p;
}

Palette makeDaylight() {
    Palette p{};
    p.id = "daylight";
    p.name = "晨曦浅色";
    p.desc = "清爽通透明亮 · 日间高可读浅色";
    p.isLight = true;

    p.preview[0] = rgb(242, 244, 248);
    p.preview[1] = rgb(255, 255, 255);
    p.preview[2] = rgb(29, 108, 224);
    p.preview[3] = rgb(22, 27, 38);

    // 表面层级（浅灰画布 + 纯白卡片 + 淡蓝灰顶栏）
    p.windowBg = rgb(241, 244, 249);    // #F1F4F9
    p.surfaceBg = rgb(255, 255, 255);   // #FFFFFF
    p.headerBg = rgb(246, 248, 252);    // #F6F8FC
    p.titleBgTop = rgb(236, 240, 247);  // #ECF0F7
    p.titleBgBot = rgb(229, 235, 244);  // #E5EBF4
    p.recessedBg = rgb(248, 250, 253);  // #F8FAFD
    p.popupBg = rgb(255, 255, 255, 0.99f);
    p.modalTitleBg = rgb(239, 243, 249);
    p.modalDimBg = rgba(15, 23, 42, 82);

    // 边框与分割线
    p.borderSubtle = rgb(224, 230, 240);  // #E0E6F0
    p.borderStrong = rgb(199, 209, 224);  // #C7D1E0
    p.windowBorder = rgb(178, 190, 208);  // #B2BED0
    p.tableDivider = rgb(232, 237, 245);  // #E8EDF5

    // 文字层级（深墨灰，白底极高对比度）
    p.text = rgb(22, 27, 38);           // #161B26 (~16:1)
    p.subText = rgb(67, 80, 102);       // #435066 (~8:1)
    p.dimText = rgb(100, 116, 139);     // #64748B (~4.8:1)
    p.disabledText = rgb(148, 163, 184);
    p.onSolidText = rgb(255, 255, 255);

    // 语义色（针对浅底调深、提饱和，拒绝刺眼发白）
    p.accent = rgb(29, 108, 224);          // #1D6CE0
    p.defaultNodeText = rgb(158, 36, 93); // #9E245D
    p.portActive = rgb(26, 102, 214);      // #1A66D6 清透宝蓝（独立端口）
    p.accentBtn = rgb(29, 108, 224);
    p.accentBtnHover = rgb(20, 92, 202);
    p.accentBtnActive = rgb(15, 76, 174);
    p.ok = rgb(18, 134, 74);            // #12864A
    p.okBtn = rgb(22, 146, 82);
    p.okBtnHover = rgb(18, 128, 70);
    p.okBtnActive = rgb(14, 110, 60);
    p.warn = rgb(180, 104, 4);          // #B46804
    p.err = rgb(214, 42, 68);           // #D62A44
    p.errBtn = rgb(214, 42, 68);
    p.errBtnHover = rgb(192, 32, 56);
    p.errBtnActive = rgb(166, 24, 46);

    // 控件交互
    p.frameHover = rgb(241, 245, 251);
    p.frameActive = rgb(233, 239, 248);
    p.btnBg = rgb(255, 255, 255);
    p.btnHover = rgb(241, 245, 251);
    p.btnActive = rgb(228, 235, 246);
    p.btnDisabledBg = rgb(244, 246, 250);
    p.btnDisabledBorder = rgb(222, 228, 238);
    p.miniBtnBg = rgb(247, 249, 252);
    p.miniBtnHover = rgb(235, 242, 252);
    p.miniBtnActive = rgba(29, 108, 224, 38);
    p.miniBtnBorder = rgb(206, 215, 229);
    p.miniBtnFg = rgb(51, 65, 85);
    p.miniBtnHoverFg = rgb(20, 88, 196);
    p.miniBtnDangerHoverBg = rgba(214, 42, 68, 24);
    p.miniBtnDangerActiveBg = rgba(214, 42, 68, 44);
    p.miniBtnDangerFg = rgb(196, 30, 56);

    // 开关
    p.switchOffTrack = rgb(206, 215, 228);
    p.switchOffHoverTrack = rgb(186, 198, 216);
    p.switchOffBorder = rgb(184, 195, 212);
    p.switchOffHoverBorder = rgb(154, 168, 190);
    p.switchOffKnob = rgb(255, 255, 255);
    p.switchOffHoverKnob = rgb(255, 255, 255);
    p.switchOnTrack = rgb(36, 118, 232);
    p.switchOnHoverTrack = rgb(26, 100, 210);
    p.switchOnBorder = rgba(29, 108, 224, 145);
    p.switchOnKnob = rgb(255, 255, 255);
    p.switchDisabledTrack = rgb(226, 231, 240);
    p.switchDisabledBorder = rgb(208, 215, 226);
    p.switchDisabledKnob = rgb(245, 247, 251);

    // 徽标 / 键帽 / 滚动条 / 标题栏
    p.keycapBg = rgb(255, 255, 255);
    p.keycapBorder = rgb(198, 208, 222);
    p.chipBg = rgb(241, 245, 250);
    p.chipBorder = rgb(204, 214, 228);
    p.helpBg = rgba(15, 23, 42, 12);
    p.helpHoverBg = rgba(29, 108, 224, 28);
    p.helpBorder = rgba(100, 116, 139, 130);
    p.scrollBg = rgba(226, 232, 240, 130);
    p.scrollGrab = rgba(160, 174, 194, 215);
    p.scrollGrabHover = rgba(124, 140, 164, 240);
    p.titleIcon = rgb(67, 80, 102);
    p.titleIconHover = rgb(18, 24, 36);
    p.titleHoverBg = rgba(15, 23, 42, 20);
    p.titlePinActiveBg = rgba(29, 108, 224, 28);
    p.titleDivider = rgba(164, 178, 198, 180);

    // 表格行状态（默认行＝柔和浅翠绿，独立端口行＝极淡晴空蓝，选中＝清爽紫蓝细框）
    p.rowAltBg = rgba(15, 23, 42, 5);
    p.rowEnabledBg = rgba(29, 108, 224, 11);
    p.rowEnabledBar = rgba(29, 108, 224, 210);
    p.rowDefaultBg = rgba(16, 148, 78, 42);
    p.rowSelectedBg = rgba(108, 82, 230, 34);
    p.rowSelectedActiveBg = rgba(108, 82, 230, 52);
    p.rowHoveredBg = rgba(15, 23, 42, 11);
    p.textSelectedBg = rgba(29, 108, 224, 52);

    // 协议标签（深饱和，白底极清晰）
    p.protoVless = rgb(2, 118, 184);
    p.protoVmess = rgb(109, 63, 214);
    p.protoTrojan = rgb(180, 98, 4);
    p.protoHy2 = rgb(13, 133, 120);
    p.protoSs = rgb(20, 130, 74);
    p.protoOther = rgb(71, 85, 105);

    p.logoIdle = rgb(29, 108, 224);
    p.logoRunning = rgb(20, 148, 86);
    return p;
}

}  // namespace

const std::vector<Palette>& all() {
    static const std::vector<Palette> kThemes = {
        makeGraphite(),
        makeCatppuccin(),
        makeNord(),
        makeMidnight(),
        makeDaylight(),
    };
    return kThemes;
}

std::string normalizeId(const std::string& id) {
    for (const Palette& p : all())
        if (id == p.id) return id;
    return kDefaultThemeId;
}

const Palette& byId(const std::string& id) {
    for (const Palette& p : all())
        if (id == p.id) return p;
    return all().front();
}

}  // namespace theme
