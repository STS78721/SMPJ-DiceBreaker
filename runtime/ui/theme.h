// Universal NS2-to-PC menu theme. Tennis Court (default): Wimbledon turf green, chalk white, and optic yellow-green.
// Light (Switch 2 system settings): light grey panels with cyan selection. Dark: near-black panels with red accents.
// Every colour the menu draws comes from here (ui/menu.cpp, ui/option_rows.cpp).
#pragma once
#include "imgui.h"

namespace mkw_theme {
enum {
    THEME_TENNIS = 0,
    THEME_LIGHT = 1,
    THEME_DARK = 2,
    THEME_STORYBOOK = 3,
    THEME_JAMBOREE = 4,
    THEME_ISLAND = 5,
    THEME_SHOWTIME = 6,
};

inline ImU32 kBackdrop, kPanel, kHeader, kSidebar, kDivider;
inline ImU32 kText, kTextSoft, kTextDim, kTextOff;
inline ImU32 kAccent, kAccentSoft, kAccentText;   // selection outline and arrows; changed values, selected category
inline ImU32 kRowSel, kRowHover, kWarn, kHelp;
inline ImU32 kButtonHover, kButtonActive, kScroll;

inline void apply(int theme) {
    if (theme == THEME_JAMBOREE) {
        // Jamboree TV (Switch 2 Edition broadcast studio): midnight studio indigo, neon cyan & Super Star gold, live coral accents
        kBackdrop = IM_COL32(6, 8, 22, 180);
        kPanel = IM_COL32(20, 24, 46, 255);
        kHeader = IM_COL32(14, 17, 36, 255);
        kSidebar = IM_COL32(16, 20, 40, 255);
        kDivider = IM_COL32(58, 72, 124, 255);
        kText = IM_COL32(246, 249, 255, 255);
        kTextSoft = IM_COL32(194, 212, 242, 255);
        kTextDim = IM_COL32(138, 158, 198, 255);
        kTextOff = IM_COL32(88, 102, 138, 255);
        kAccent = IM_COL32(34, 230, 255, 255);
        kAccentSoft = IM_COL32(34, 230, 255, 82);
        kAccentText = IM_COL32(255, 212, 62, 255);
        kRowSel = IM_COL32(32, 42, 78, 255);
        kRowHover = IM_COL32(26, 34, 64, 220);
        kWarn = IM_COL32(255, 92, 118, 255);
        kHelp = IM_COL32(13, 16, 34, 255);
        kButtonHover = IM_COL32(36, 54, 96, 255);
        kButtonActive = IM_COL32(48, 76, 128, 255);
        kScroll = IM_COL32(74, 94, 152, 255);
    } else if (theme == THEME_ISLAND) {
        // Island Resort (Party Plaza / Goomba Lagoon): deep tropical ocean teal, bright turquoise & sunlit gold star accents
        kBackdrop = IM_COL32(4, 16, 24, 178);
        kPanel = IM_COL32(14, 46, 64, 255);
        kHeader = IM_COL32(10, 34, 48, 255);
        kSidebar = IM_COL32(11, 39, 55, 255);
        kDivider = IM_COL32(44, 108, 134, 255);
        kText = IM_COL32(244, 252, 255, 255);
        kTextSoft = IM_COL32(188, 228, 238, 255);
        kTextDim = IM_COL32(132, 182, 198, 255);
        kTextOff = IM_COL32(82, 126, 142, 255);
        kAccent = IM_COL32(28, 232, 214, 255);
        kAccentSoft = IM_COL32(28, 232, 214, 80);
        kAccentText = IM_COL32(255, 216, 68, 255);
        kRowSel = IM_COL32(22, 68, 92, 255);
        kRowHover = IM_COL32(18, 56, 76, 220);
        kWarn = IM_COL32(255, 124, 86, 255);
        kHelp = IM_COL32(9, 31, 44, 255);
        kButtonHover = IM_COL32(28, 86, 112, 255);
        kButtonActive = IM_COL32(38, 110, 140, 255);
        kScroll = IM_COL32(58, 132, 156, 255);
    } else if (theme == THEME_SHOWTIME) {
        // Showtime Stage (Jamboree TV Theater): rich velvet curtain crimson, stage-trim gold, warm spotlight ivory
        kBackdrop = IM_COL32(16, 4, 8, 182);
        kPanel = IM_COL32(48, 14, 24, 255);
        kHeader = IM_COL32(34, 9, 17, 255);
        kSidebar = IM_COL32(40, 11, 20, 255);
        kDivider = IM_COL32(124, 54, 62, 255);
        kText = IM_COL32(255, 248, 235, 255);
        kTextSoft = IM_COL32(236, 208, 192, 255);
        kTextDim = IM_COL32(188, 146, 142, 255);
        kTextOff = IM_COL32(132, 88, 92, 255);
        kAccent = IM_COL32(255, 202, 58, 255);
        kAccentSoft = IM_COL32(255, 202, 58, 84);
        kAccentText = IM_COL32(255, 222, 108, 255);
        kRowSel = IM_COL32(74, 22, 34, 255);
        kRowHover = IM_COL32(60, 18, 29, 220);
        kWarn = IM_COL32(255, 134, 72, 255);
        kHelp = IM_COL32(31, 8, 15, 255);
        kButtonHover = IM_COL32(92, 28, 42, 255);
        kButtonActive = IM_COL32(118, 36, 52, 255);
        kScroll = IM_COL32(148, 72, 76, 255);
    } else if (theme == THEME_STORYBOOK) {
        // Storybook Meadow: sunlit deep forest emerald, warm cream parchment text, vibrant leaf-green & golden star accents
        kBackdrop = IM_COL32(8, 20, 12, 176);
        kPanel = IM_COL32(22, 46, 30, 255);
        kHeader = IM_COL32(16, 35, 22, 255);
        kSidebar = IM_COL32(18, 40, 26, 255);
        kDivider = IM_COL32(68, 118, 76, 255);
        kText = IM_COL32(252, 249, 238, 255);
        kTextSoft = IM_COL32(206, 228, 198, 255);
        kTextDim = IM_COL32(150, 182, 148, 255);
        kTextOff = IM_COL32(96, 124, 98, 255);
        kAccent = IM_COL32(96, 226, 68, 255);
        kAccentSoft = IM_COL32(96, 226, 68, 84);
        kAccentText = IM_COL32(255, 224, 96, 255);
        kRowSel = IM_COL32(34, 68, 43, 255);
        kRowHover = IM_COL32(28, 56, 36, 220);
        kWarn = IM_COL32(255, 148, 86, 255);
        kHelp = IM_COL32(15, 33, 21, 255);
        kButtonHover = IM_COL32(44, 88, 54, 255);
        kButtonActive = IM_COL32(58, 114, 68, 255);
        kScroll = IM_COL32(86, 138, 92, 255);
    } else if (theme == THEME_LIGHT) {
        kBackdrop = IM_COL32(0, 0, 0, 150);
        kPanel = IM_COL32(240, 240, 242, 255);
        kHeader = IM_COL32(250, 250, 251, 255);
        kSidebar = IM_COL32(228, 228, 232, 255);
        kDivider = IM_COL32(206, 206, 212, 255);
        kText = IM_COL32(38, 38, 44, 255);
        kTextSoft = IM_COL32(88, 88, 96, 255);
        kTextDim = IM_COL32(138, 138, 146, 255);
        kTextOff = IM_COL32(176, 176, 182, 255);
        kAccent = IM_COL32(0, 176, 214, 255);
        kAccentSoft = IM_COL32(0, 176, 214, 70);
        kAccentText = IM_COL32(0, 128, 168, 255);
        kRowSel = IM_COL32(255, 255, 255, 255);
        kRowHover = IM_COL32(255, 255, 255, 150);
        kWarn = IM_COL32(206, 92, 20, 255);
        kHelp = IM_COL32(250, 250, 251, 255);
        kButtonHover = IM_COL32(230, 247, 252, 255);
        kButtonActive = IM_COL32(199, 237, 247, 255);
        kScroll = IM_COL32(184, 184, 191, 255);
    } else if (theme == THEME_DARK) {
        kBackdrop = IM_COL32(0, 0, 0, 175);
        kPanel = IM_COL32(24, 24, 28, 255);
        kHeader = IM_COL32(32, 32, 38, 255);
        kSidebar = IM_COL32(17, 17, 21, 255);
        kDivider = IM_COL32(56, 56, 64, 255);
        kText = IM_COL32(236, 236, 240, 255);
        kTextSoft = IM_COL32(182, 182, 192, 255);
        kTextDim = IM_COL32(128, 128, 140, 255);
        kTextOff = IM_COL32(86, 86, 96, 255);
        kAccent = IM_COL32(232, 36, 48, 255);
        kAccentSoft = IM_COL32(232, 36, 48, 80);
        kAccentText = IM_COL32(255, 92, 98, 255);
        kRowSel = IM_COL32(44, 44, 52, 255);
        kRowHover = IM_COL32(40, 40, 47, 200);
        kWarn = IM_COL32(255, 156, 64, 255);
        kHelp = IM_COL32(30, 30, 36, 255);
        kButtonHover = IM_COL32(70, 34, 40, 255);
        kButtonActive = IM_COL32(104, 30, 38, 255);
        kScroll = IM_COL32(78, 78, 90, 255);
    } else {
        // Tennis Court (default): Championship turf green + court-chalk white + optic tennis ball yellow-green
        kBackdrop = IM_COL32(5, 14, 8, 172);
        kPanel = IM_COL32(18, 36, 24, 255);
        kHeader = IM_COL32(12, 26, 17, 255);
        kSidebar = IM_COL32(14, 30, 20, 255);
        kDivider = IM_COL32(58, 102, 72, 255);
        kText = IM_COL32(246, 250, 244, 255);
        kTextSoft = IM_COL32(190, 218, 196, 255);
        kTextDim = IM_COL32(134, 168, 144, 255);
        kTextOff = IM_COL32(88, 114, 96, 255);
        kAccent = IM_COL32(204, 242, 42, 255);
        kAccentSoft = IM_COL32(204, 242, 42, 74);
        kAccentText = IM_COL32(218, 250, 72, 255);
        kRowSel = IM_COL32(30, 62, 41, 255);
        kRowHover = IM_COL32(24, 48, 33, 210);
        kWarn = IM_COL32(255, 168, 60, 255);
        kHelp = IM_COL32(13, 27, 18, 255);
        kButtonHover = IM_COL32(38, 76, 50, 255);
        kButtonActive = IM_COL32(52, 102, 68, 255);
        kScroll = IM_COL32(74, 118, 88, 255);
    }
}

inline ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
}  // namespace mkw_theme
