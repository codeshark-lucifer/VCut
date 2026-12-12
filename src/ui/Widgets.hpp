#pragma once

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "core/UserSettings.hpp"

namespace vcut::ui {

struct ThemePalette {
    bool isLight = false;
    float rounding = 6.0f;

    ImU32 accent = IM_COL32(0, 204, 218, 255);
    ImU32 accentHover = IM_COL32(32, 224, 238, 255);
    ImU32 accentActive = IM_COL32(0, 170, 185, 255);
    ImU32 accentDim = IM_COL32(0, 204, 218, 55);
    ImU32 accentTintBg = IM_COL32(0, 155, 175, 95);

    ImU32 surface = IM_COL32(34, 38, 50, 255);
    ImU32 surfaceHover = IM_COL32(46, 52, 68, 255);
    ImU32 surfaceActive = IM_COL32(28, 32, 42, 255);
    ImU32 surfaceAlt = IM_COL32(22, 24, 30, 255);
    ImU32 surfaceSubtle = IM_COL32(36, 40, 52, 255);
    ImU32 border = IM_COL32(58, 65, 84, 255);
    ImU32 borderHover = IM_COL32(88, 100, 128, 255);

    ImU32 disabledBg = IM_COL32(26, 29, 38, 160);
    ImU32 disabledBorder = IM_COL32(42, 46, 58, 140);
    ImU32 disabledText = IM_COL32(105, 112, 128, 160);

    ImU32 toggleOff = IM_COL32(42, 47, 60, 255);
    ImU32 toggleOffHover = IM_COL32(58, 64, 82, 255);
    ImU32 trackBg = IM_COL32(36, 40, 52, 255);
    ImU32 knobInner = IM_COL32(250, 252, 255, 255);

    ImU32 text = IM_COL32(240, 244, 250, 255);
    ImU32 textOnAccent = IM_COL32(12, 16, 22, 255);
    ImU32 textMuted = IM_COL32(148, 158, 178, 255);

    ImU32 cardBg = IM_COL32(23, 26, 33, 255);
    ImU32 cardHover = IM_COL32(32, 36, 46, 255);
    ImU32 cardSelected = IM_COL32(38, 58, 88, 255);
    ImU32 cardBorder = IM_COL32(45, 50, 62, 255);
    ImU32 cardBorderSel = IM_COL32(82, 138, 215, 255);

    ImU32 timelineBg = IM_COL32(20, 22, 28, 255);
    ImU32 rulerBg = IM_COL32(24, 26, 32, 255);
    ImU32 rulerTick = IM_COL32(125, 134, 152, 255);
    ImU32 rulerText = IM_COL32(180, 188, 205, 255);
    ImU32 trackLaneSep = IM_COL32(36, 40, 50, 255);
    ImU32 trackHdrVideo = IM_COL32(34, 40, 52, 255);
    ImU32 trackHdrAudio = IM_COL32(30, 48, 42, 255);
    ImU32 scrollTrackBg = IM_COL32(16, 18, 23, 255);
    ImU32 scrollThumb = IM_COL32(75, 85, 105, 255);
    ImU32 scrollThumbHover = IM_COL32(110, 145, 195, 255);

    ImU32 dangerHover = IM_COL32(235, 70, 80, 255);
    ImU32 playhead = IM_COL32(255, 76, 88, 255);
    ImVec4 clearColor = ImVec4(0.08f, 0.09f, 0.11f, 1.0f);

    // Bold font & live font sizes configured by App
    ImFont* boldFont = nullptr;
    float regularFontSize = 16.0f;
    float boldFontSize = 18.0f;
};

inline ThemePalette& theme() {
    static ThemePalette p;
    return p;
}

inline ImU32 vec4ToU32(const ImVec4& c) {
    return ImGui::ColorConvertFloat4ToU32(c);
}

inline ImVec4 scaleRgb(const ImVec4& c, float mul, float alpha = -1.0f) {
    return ImVec4(std::clamp(c.x * mul, 0.0f, 1.0f), std::clamp(c.y * mul, 0.0f, 1.0f),
                  std::clamp(c.z * mul, 0.0f, 1.0f), alpha >= 0.0f ? alpha : c.w);
}

inline ImVec4 blendRgb(const ImVec4& a, const ImVec4& b, float t, float alpha = -1.0f) {
    return ImVec4(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                  alpha >= 0.0f ? alpha : (a.w + (b.w - a.w) * t));
}

inline void applyUserTheme(const UserSettings& settings, float dpiScale) {
    ImGuiStyle s;
    ThemePalette& pal = theme();
    ImFont* keepBold = pal.boldFont;
    pal = ThemePalette{};
    pal.boldFont = keepBold;
    pal.rounding = settings.uiRounding;
    pal.regularFontSize = settings.uiRegularFontSize;
    pal.boldFontSize = settings.uiBoldFontSize;

    ImVec4 defaultAccent(0.000f, 0.800f, 0.855f, 1.00f);

    switch (settings.theme) {
        case AppTheme::LightStudio: {
            ImGui::StyleColorsLight(&s);
            pal.isLight = true;
            defaultAccent = ImVec4(0.000f, 0.545f, 0.610f, 1.00f);
            ImVec4* c = s.Colors;
            c[ImGuiCol_Text] = ImVec4(0.095f, 0.114f, 0.153f, 1.00f);
            c[ImGuiCol_TextDisabled] = ImVec4(0.420f, 0.460f, 0.530f, 1.00f);
            c[ImGuiCol_WindowBg] = ImVec4(0.953f, 0.961f, 0.976f, 1.00f);
            c[ImGuiCol_ChildBg] = ImVec4(0.922f, 0.933f, 0.953f, 1.00f);
            c[ImGuiCol_PopupBg] = ImVec4(0.985f, 0.988f, 0.996f, 0.98f);
            c[ImGuiCol_Border] = ImVec4(0.765f, 0.800f, 0.860f, 1.00f);
            c[ImGuiCol_FrameBg] = ImVec4(1.000f, 1.000f, 1.000f, 1.00f);
            c[ImGuiCol_FrameBgHovered] = ImVec4(0.935f, 0.950f, 0.975f, 1.00f);
            c[ImGuiCol_FrameBgActive] = ImVec4(0.890f, 0.915f, 0.955f, 1.00f);
            c[ImGuiCol_TitleBg] = ImVec4(0.886f, 0.906f, 0.937f, 1.00f);
            c[ImGuiCol_TitleBgActive] = ImVec4(0.835f, 0.863f, 0.910f, 1.00f);
            c[ImGuiCol_MenuBarBg] = ImVec4(0.902f, 0.918f, 0.945f, 1.00f);
            c[ImGuiCol_Button] = ImVec4(0.875f, 0.898f, 0.935f, 1.00f);
            c[ImGuiCol_ButtonHovered] = ImVec4(0.815f, 0.848f, 0.905f, 1.00f);
            c[ImGuiCol_Tab] = ImVec4(0.880f, 0.900f, 0.935f, 1.00f);
            c[ImGuiCol_TabSelected] = ImVec4(0.970f, 0.976f, 0.990f, 1.00f);
            c[ImGuiCol_TabHovered] = ImVec4(0.820f, 0.855f, 0.915f, 1.00f);

            pal.surface = IM_COL32(226, 232, 241, 255);
            pal.surfaceHover = IM_COL32(210, 219, 233, 255);
            pal.surfaceActive = IM_COL32(194, 206, 224, 255);
            pal.surfaceAlt = IM_COL32(229, 234, 242, 255);
            pal.surfaceSubtle = IM_COL32(216, 223, 234, 255);
            pal.border = IM_COL32(188, 198, 214, 255);
            pal.borderHover = IM_COL32(132, 148, 174, 255);
            pal.disabledBg = IM_COL32(232, 236, 242, 180);
            pal.disabledBorder = IM_COL32(204, 210, 222, 160);
            pal.disabledText = IM_COL32(142, 150, 166, 200);
            pal.toggleOff = IM_COL32(196, 205, 220, 255);
            pal.toggleOffHover = IM_COL32(174, 185, 204, 255);
            pal.trackBg = IM_COL32(210, 217, 229, 255);
            pal.knobInner = IM_COL32(255, 255, 255, 255);
            pal.text = IM_COL32(24, 29, 39, 255);
            pal.textMuted = IM_COL32(100, 110, 128, 255);
            pal.cardBg = IM_COL32(252, 253, 255, 255);
            pal.cardHover = IM_COL32(238, 243, 250, 255);
            pal.cardSelected = IM_COL32(216, 236, 248, 255);
            pal.cardBorder = IM_COL32(206, 214, 226, 255);
            pal.cardBorderSel = IM_COL32(0, 138, 156, 255);
            pal.timelineBg = IM_COL32(233, 237, 244, 255);
            pal.rulerBg = IM_COL32(222, 228, 238, 255);
            pal.rulerTick = IM_COL32(124, 136, 156, 255);
            pal.rulerText = IM_COL32(72, 82, 100, 255);
            pal.trackLaneSep = IM_COL32(206, 214, 226, 255);
            pal.trackHdrVideo = IM_COL32(218, 226, 238, 255);
            pal.trackHdrAudio = IM_COL32(212, 232, 225, 255);
            pal.scrollTrackBg = IM_COL32(224, 229, 238, 255);
            pal.scrollThumb = IM_COL32(172, 182, 200, 255);
            pal.scrollThumbHover = IM_COL32(120, 146, 178, 255);
            pal.playhead = IM_COL32(228, 48, 66, 255);
            pal.clearColor = ImVec4(0.92f, 0.94f, 0.96f, 1.0f);
            break;
        }
        case AppTheme::MidnightBlue: {
            ImGui::StyleColorsDark(&s);
            defaultAccent = ImVec4(0.306f, 0.604f, 0.961f, 1.00f);
            ImVec4* c = s.Colors;
            c[ImGuiCol_WindowBg] = ImVec4(0.067f, 0.082f, 0.141f, 1.00f);
            c[ImGuiCol_ChildBg] = ImVec4(0.051f, 0.063f, 0.110f, 1.00f);
            c[ImGuiCol_PopupBg] = ImVec4(0.086f, 0.106f, 0.176f, 0.98f);
            c[ImGuiCol_Border] = ImVec4(0.180f, 0.220f, 0.340f, 1.00f);
            c[ImGuiCol_FrameBg] = ImVec4(0.106f, 0.133f, 0.220f, 1.00f);
            c[ImGuiCol_FrameBgHovered] = ImVec4(0.149f, 0.184f, 0.298f, 1.00f);
            c[ImGuiCol_FrameBgActive] = ImVec4(0.184f, 0.227f, 0.365f, 1.00f);
            c[ImGuiCol_TitleBg] = ImVec4(0.043f, 0.055f, 0.098f, 1.00f);
            c[ImGuiCol_TitleBgActive] = ImVec4(0.078f, 0.098f, 0.169f, 1.00f);
            c[ImGuiCol_MenuBarBg] = ImVec4(0.051f, 0.063f, 0.110f, 1.00f);
            c[ImGuiCol_Button] = ImVec4(0.118f, 0.149f, 0.243f, 1.00f);
            c[ImGuiCol_ButtonHovered] = ImVec4(0.165f, 0.208f, 0.333f, 1.00f);
            c[ImGuiCol_Tab] = ImVec4(0.075f, 0.094f, 0.161f, 1.00f);
            c[ImGuiCol_TabSelected] = ImVec4(0.125f, 0.161f, 0.267f, 1.00f);
            c[ImGuiCol_TabHovered] = ImVec4(0.165f, 0.212f, 0.345f, 1.00f);

            pal.surface = IM_COL32(28, 36, 58, 255);
            pal.surfaceHover = IM_COL32(40, 52, 84, 255);
            pal.surfaceActive = IM_COL32(22, 28, 46, 255);
            pal.surfaceAlt = IM_COL32(16, 20, 34, 255);
            pal.surfaceSubtle = IM_COL32(28, 36, 56, 255);
            pal.border = IM_COL32(52, 66, 102, 255);
            pal.borderHover = IM_COL32(82, 104, 156, 255);
            pal.cardBg = IM_COL32(18, 23, 38, 255);
            pal.cardHover = IM_COL32(26, 33, 54, 255);
            pal.cardSelected = IM_COL32(36, 56, 98, 255);
            pal.timelineBg = IM_COL32(14, 18, 30, 255);
            pal.rulerBg = IM_COL32(19, 24, 40, 255);
            pal.trackLaneSep = IM_COL32(32, 40, 62, 255);
            pal.clearColor = ImVec4(0.06f, 0.07f, 0.12f, 1.0f);
            break;
        }
        case AppTheme::WarmObsidian: {
            ImGui::StyleColorsDark(&s);
            defaultAccent = ImVec4(0.961f, 0.651f, 0.137f, 1.00f);
            ImVec4* c = s.Colors;
            c[ImGuiCol_WindowBg] = ImVec4(0.094f, 0.088f, 0.092f, 1.00f);
            c[ImGuiCol_ChildBg] = ImVec4(0.075f, 0.070f, 0.073f, 1.00f);
            c[ImGuiCol_PopupBg] = ImVec4(0.122f, 0.114f, 0.118f, 0.98f);
            c[ImGuiCol_Border] = ImVec4(0.240f, 0.220f, 0.212f, 1.00f);
            c[ImGuiCol_FrameBg] = ImVec4(0.145f, 0.135f, 0.137f, 1.00f);
            c[ImGuiCol_FrameBgHovered] = ImVec4(0.200f, 0.185f, 0.180f, 1.00f);
            c[ImGuiCol_FrameBgActive] = ImVec4(0.235f, 0.215f, 0.205f, 1.00f);
            c[ImGuiCol_TitleBg] = ImVec4(0.067f, 0.063f, 0.065f, 1.00f);
            c[ImGuiCol_TitleBgActive] = ImVec4(0.110f, 0.102f, 0.106f, 1.00f);
            c[ImGuiCol_MenuBarBg] = ImVec4(0.075f, 0.071f, 0.073f, 1.00f);
            c[ImGuiCol_Button] = ImVec4(0.165f, 0.153f, 0.150f, 1.00f);
            c[ImGuiCol_ButtonHovered] = ImVec4(0.225f, 0.208f, 0.198f, 1.00f);
            c[ImGuiCol_Tab] = ImVec4(0.110f, 0.102f, 0.105f, 1.00f);
            c[ImGuiCol_TabSelected] = ImVec4(0.175f, 0.162f, 0.158f, 1.00f);
            c[ImGuiCol_TabHovered] = ImVec4(0.220f, 0.205f, 0.195f, 1.00f);

            pal.surface = IM_COL32(42, 39, 38, 255);
            pal.surfaceHover = IM_COL32(58, 53, 50, 255);
            pal.surfaceActive = IM_COL32(34, 31, 30, 255);
            pal.surfaceAlt = IM_COL32(25, 23, 24, 255);
            pal.surfaceSubtle = IM_COL32(42, 39, 38, 255);
            pal.border = IM_COL32(72, 66, 62, 255);
            pal.borderHover = IM_COL32(108, 98, 90, 255);
            pal.cardBg = IM_COL32(28, 26, 26, 255);
            pal.cardHover = IM_COL32(40, 36, 36, 255);
            pal.cardSelected = IM_COL32(74, 56, 32, 255);
            pal.timelineBg = IM_COL32(22, 20, 21, 255);
            pal.rulerBg = IM_COL32(28, 26, 27, 255);
            pal.trackLaneSep = IM_COL32(48, 44, 43, 255);
            pal.clearColor = ImVec4(0.085f, 0.080f, 0.082f, 1.0f);
            break;
        }
        case AppTheme::HighContrast: {
            ImGui::StyleColorsDark(&s);
            defaultAccent = ImVec4(0.000f, 0.900f, 1.000f, 1.00f);
            ImVec4* c = s.Colors;
            c[ImGuiCol_Text] = ImVec4(1.00f, 1.00f, 1.00f, 1.00f);
            c[ImGuiCol_TextDisabled] = ImVec4(0.72f, 0.75f, 0.80f, 1.00f);
            c[ImGuiCol_WindowBg] = ImVec4(0.031f, 0.031f, 0.043f, 1.00f);
            c[ImGuiCol_ChildBg] = ImVec4(0.020f, 0.020f, 0.030f, 1.00f);
            c[ImGuiCol_PopupBg] = ImVec4(0.050f, 0.050f, 0.070f, 0.99f);
            c[ImGuiCol_Border] = ImVec4(0.45f, 0.50f, 0.62f, 1.00f);
            c[ImGuiCol_FrameBg] = ImVec4(0.075f, 0.082f, 0.110f, 1.00f);
            c[ImGuiCol_FrameBgHovered] = ImVec4(0.130f, 0.145f, 0.195f, 1.00f);
            c[ImGuiCol_FrameBgActive] = ImVec4(0.165f, 0.185f, 0.250f, 1.00f);
            c[ImGuiCol_TitleBg] = ImVec4(0.02f, 0.02f, 0.03f, 1.00f);
            c[ImGuiCol_TitleBgActive] = ImVec4(0.07f, 0.08f, 0.12f, 1.00f);
            c[ImGuiCol_MenuBarBg] = ImVec4(0.025f, 0.025f, 0.035f, 1.00f);
            c[ImGuiCol_Button] = ImVec4(0.10f, 0.11f, 0.15f, 1.00f);
            c[ImGuiCol_ButtonHovered] = ImVec4(0.16f, 0.18f, 0.25f, 1.00f);
            c[ImGuiCol_Tab] = ImVec4(0.06f, 0.07f, 0.10f, 1.00f);
            c[ImGuiCol_TabSelected] = ImVec4(0.13f, 0.15f, 0.22f, 1.00f);
            c[ImGuiCol_TabHovered] = ImVec4(0.18f, 0.21f, 0.30f, 1.00f);

            pal.surface = IM_COL32(24, 27, 38, 255);
            pal.surfaceHover = IM_COL32(42, 48, 66, 255);
            pal.surfaceActive = IM_COL32(18, 20, 28, 255);
            pal.surfaceAlt = IM_COL32(10, 12, 18, 255);
            pal.surfaceSubtle = IM_COL32(24, 28, 38, 255);
            pal.border = IM_COL32(115, 130, 165, 255);
            pal.borderHover = IM_COL32(175, 195, 235, 255);
            pal.text = IM_COL32(255, 255, 255, 255);
            pal.textMuted = IM_COL32(190, 200, 218, 255);
            pal.cardBg = IM_COL32(14, 16, 22, 255);
            pal.cardHover = IM_COL32(28, 32, 44, 255);
            pal.timelineBg = IM_COL32(8, 10, 14, 255);
            pal.rulerBg = IM_COL32(14, 16, 24, 255);
            pal.trackLaneSep = IM_COL32(66, 74, 96, 255);
            pal.clearColor = ImVec4(0.03f, 0.03f, 0.04f, 1.0f);
            break;
        }
        case AppTheme::StudioDark:
        default: {
            ImGui::StyleColorsDark(&s);
            defaultAccent = ImVec4(0.000f, 0.800f, 0.855f, 1.00f);
            ImVec4* c = s.Colors;
            c[ImGuiCol_WindowBg] = ImVec4(0.086f, 0.094f, 0.122f, 1.00f);
            c[ImGuiCol_ChildBg] = ImVec4(0.067f, 0.075f, 0.098f, 1.00f);
            c[ImGuiCol_PopupBg] = ImVec4(0.110f, 0.122f, 0.157f, 0.98f);
            c[ImGuiCol_Border] = ImVec4(0.196f, 0.220f, 0.282f, 1.00f);
            c[ImGuiCol_FrameBg] = ImVec4(0.133f, 0.149f, 0.196f, 1.00f);
            c[ImGuiCol_FrameBgHovered] = ImVec4(0.180f, 0.204f, 0.267f, 1.00f);
            c[ImGuiCol_FrameBgActive] = ImVec4(0.212f, 0.243f, 0.318f, 1.00f);
            c[ImGuiCol_TitleBg] = ImVec4(0.059f, 0.067f, 0.086f, 1.00f);
            c[ImGuiCol_TitleBgActive] = ImVec4(0.094f, 0.106f, 0.137f, 1.00f);
            c[ImGuiCol_MenuBarBg] = ImVec4(0.067f, 0.075f, 0.098f, 1.00f);
            c[ImGuiCol_Button] = ImVec4(0.145f, 0.165f, 0.216f, 1.00f);
            c[ImGuiCol_ButtonHovered] = ImVec4(0.200f, 0.231f, 0.302f, 1.00f);
            c[ImGuiCol_Tab] = ImVec4(0.094f, 0.106f, 0.137f, 1.00f);
            c[ImGuiCol_TabSelected] = ImVec4(0.153f, 0.176f, 0.231f, 1.00f);
            c[ImGuiCol_TabHovered] = ImVec4(0.200f, 0.235f, 0.310f, 1.00f);
            break;
        }
    }

    const ImVec4 accentVec =
        settings.useCustomAccent
            ? ImVec4(settings.accentColor[0], settings.accentColor[1], settings.accentColor[2], 1.0f)
            : defaultAccent;
    const ImVec4 whiteVec(1.0f, 1.0f, 1.0f, 1.0f);
    const ImVec4 accentHoverVec =
        pal.isLight ? scaleRgb(accentVec, 1.12f, 1.0f) : blendRgb(accentVec, whiteVec, 0.20f, 1.0f);
    const ImVec4 accentActiveVec = scaleRgb(accentVec, 0.80f, 1.0f);
    const ImVec4 accentDimVec(accentVec.x, accentVec.y, accentVec.z, 0.22f);
    const ImVec4 accentTintVec(accentVec.x, accentVec.y, accentVec.z, pal.isLight ? 0.18f : 0.35f);

    pal.accent = vec4ToU32(accentVec);
    pal.accentHover = vec4ToU32(accentHoverVec);
    pal.accentActive = vec4ToU32(accentActiveVec);
    pal.accentDim = vec4ToU32(accentDimVec);
    pal.accentTintBg = vec4ToU32(accentTintVec);

    const float lum = accentVec.x * 0.299f + accentVec.y * 0.587f + accentVec.z * 0.114f;
    pal.textOnAccent = lum > 0.56f ? IM_COL32(14, 18, 24, 255) : IM_COL32(250, 252, 255, 255);

    if (settings.useCustomAccent && !pal.isLight) {
        pal.cardSelected = vec4ToU32(ImVec4(accentVec.x * 0.28f + 0.08f, accentVec.y * 0.28f + 0.09f,
                                            accentVec.z * 0.28f + 0.12f, 1.0f));
        pal.cardBorderSel = pal.accent;
    }

    ImVec4* c = s.Colors;
    c[ImGuiCol_ButtonActive] = accentActiveVec;
    c[ImGuiCol_Header] = ImVec4(accentVec.x, accentVec.y, accentVec.z, pal.isLight ? 0.22f : 0.35f);
    c[ImGuiCol_HeaderHovered] =
        ImVec4(accentVec.x, accentVec.y, accentVec.z, pal.isLight ? 0.34f : 0.55f);
    c[ImGuiCol_HeaderActive] =
        ImVec4(accentVec.x, accentVec.y, accentVec.z, pal.isLight ? 0.48f : 0.80f);
    c[ImGuiCol_SliderGrab] = accentVec;
    c[ImGuiCol_SliderGrabActive] = accentHoverVec;
    c[ImGuiCol_CheckMark] = accentHoverVec;
    c[ImGuiCol_PlotHistogram] = accentVec;
    c[ImGuiCol_TextSelectedBg] =
        ImVec4(accentVec.x, accentVec.y, accentVec.z, pal.isLight ? 0.28f : 0.35f);
    c[ImGuiCol_SeparatorHovered] = accentVec;
    c[ImGuiCol_SeparatorActive] = accentHoverVec;
    c[ImGuiCol_DockingPreview] = ImVec4(accentVec.x, accentVec.y, accentVec.z, 0.55f);

    const float r = settings.uiRounding;
    s.WindowRounding = std::min(12.0f, r + 1.0f);
    s.ChildRounding = r;
    s.FrameRounding = r;
    s.PopupRounding = r;
    s.ScrollbarRounding = std::min(12.0f, r + 2.0f);
    s.GrabRounding = r;
    s.TabRounding = r;
    s.WindowBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.FramePadding = ImVec2(9.0f, 5.0f);
    s.ItemSpacing = ImVec2(8.0f, 6.0f);

    const float effectiveScale = dpiScale * settings.uiScale;
    s.ScaleAllSizes(effectiveScale);
    s.FontScaleDpi = dpiScale;
    s.FontScaleMain = settings.uiScale;
    s.FontSizeBase = settings.uiRegularFontSize;
    s._NextFrameFontSizeBase = settings.uiRegularFontSize;

    ImGui::GetStyle() = s;
}

inline void PushBoldFont() {
    const ThemePalette& t = theme();
    ImGui::PushFont(t.boldFont, t.boldFontSize);
}

inline void PopBoldFont() {
    ImGui::PopFont();
}

inline void SectionTitle(const char* label) {
    PushBoldFont();
    ImGui::SeparatorText(label);
    PopBoldFont();
}

// Primary accent button (rounded rectangle with Bold typography)
inline bool PrimaryButton(const char* label, ImVec2 size = ImVec2(0, 30)) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const ThemePalette& t = theme();
    PushBoldFont();

    const ImGuiID id = window->GetID(label);
    const ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);
    if (size.x <= 0.0f)
        size.x = labelSize.x + 24.0f;
    else
        size.x = std::max(size.x, labelSize.x + 14.0f);
    if (size.y <= 0.0f)
        size.y = labelSize.y + 12.0f;
    else
        size.y = std::max(size.y, labelSize.y + 8.0f);

    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    ImGui::ItemSize(size);
    if (!ImGui::ItemAdd(bb, id)) {
        PopBoldFont();
        return false;
    }

    bool hovered = false, held = false;
    const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

    ImDrawList* dl = window->DrawList;
    const float rounding = std::min(size.y * 0.35f, t.rounding * 1.15f);
    const ImU32 bg = held ? t.accentActive : (hovered ? t.accentHover : t.accent);
    dl->AddRectFilled(bb.Min, bb.Max, bg, rounding);
    dl->AddRect(bb.Min, bb.Max, IM_COL32(255, 255, 255, hovered ? 70 : 35), rounding);

    const ImVec2 textPos(bb.Min.x + (size.x - labelSize.x) * 0.5f,
                         bb.Min.y + (size.y - labelSize.y) * 0.5f);
    dl->AddText(textPos, t.textOnAccent, label, ImGui::FindRenderedTextEnd(label));
    PopBoldFont();
    return pressed;
}

// Secondary surface button with subtle border and optional active highlight
inline bool Button(const char* label, ImVec2 size = ImVec2(0, 28), bool active = false) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const ThemePalette& t = theme();
    const ImGuiID id = window->GetID(label);
    const ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);
    if (size.x <= 0.0f)
        size.x = labelSize.x + 20.0f;
    else
        size.x = std::max(size.x, labelSize.x + 12.0f);
    if (size.y <= 0.0f)
        size.y = labelSize.y + 10.0f;
    else
        size.y = std::max(size.y, labelSize.y + 6.0f);

    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + size.x, pos.y + size.y));
    ImGui::ItemSize(size);
    if (!ImGui::ItemAdd(bb, id)) return false;

    bool hovered = false, held = false;
    const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);
    const bool disabled =
        (ImGui::GetCurrentContext()->CurrentItemFlags & ImGuiItemFlags_Disabled) != 0;

    ImDrawList* dl = window->DrawList;
    const float rounding = std::min(size.y * 0.35f, t.rounding);
    ImU32 bg = active ? t.accentTintBg
                      : (held ? t.surfaceActive : (hovered ? t.surfaceHover : t.surface));
    ImU32 border = active ? t.accent : (hovered ? t.borderHover : t.border);
    ImU32 txtCol = active ? (t.isLight ? t.accentActive : t.accentHover) : t.text;
    if (disabled) {
        bg = t.disabledBg;
        border = t.disabledBorder;
        txtCol = t.disabledText;
    }

    dl->AddRectFilled(bb.Min, bb.Max, bg, rounding);
    dl->AddRect(bb.Min, bb.Max, border, rounding);

    const ImVec2 textPos(bb.Min.x + (size.x - labelSize.x) * 0.5f,
                         bb.Min.y + (size.y - labelSize.y) * 0.5f);
    dl->AddText(textPos, txtCol, label, ImGui::FindRenderedTextEnd(label));
    return pressed;
}

// Modern pill toggle switch (replaces standard square checkbox)
inline bool ToggleSwitch(const char* label, bool* v) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const ThemePalette& t = theme();
    const ImGuiID id = window->GetID(label);
    const ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);
    const float switchW = 34.0f;
    const float switchH = 18.0f;
    const float totalW = switchW + (labelSize.x > 0.0f ? 8.0f + labelSize.x : 0.0f);
    const float totalH = std::max(switchH, labelSize.y + 4.0f);

    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + totalW, pos.y + totalH));
    ImGui::ItemSize(ImVec2(totalW, totalH));
    if (!ImGui::ItemAdd(bb, id)) return false;

    bool hovered = false, held = false;
    const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);
    if (pressed) *v = !*v;

    ImDrawList* dl = window->DrawList;
    const float swY = pos.y + (totalH - switchH) * 0.5f;
    const ImRect swRect(ImVec2(pos.x, swY), ImVec2(pos.x + switchW, swY + switchH));
    const float radius = switchH * 0.5f;

    const ImU32 trackCol = *v ? (hovered ? t.accentHover : t.accent)
                              : (hovered ? t.toggleOffHover : t.toggleOff);
    dl->AddRectFilled(swRect.Min, swRect.Max, trackCol, radius);
    dl->AddRect(swRect.Min, swRect.Max, *v ? IM_COL32(255, 255, 255, 45) : t.border, radius);

    const float knobX = *v ? (swRect.Max.x - radius) : (swRect.Min.x + radius);
    const float knobY = swRect.Min.y + radius;
    dl->AddCircleFilled(ImVec2(knobX, knobY), radius - 2.5f, t.knobInner);

    if (labelSize.x > 0.0f) {
        dl->AddText(ImVec2(swRect.Max.x + 8.0f, pos.y + (totalH - labelSize.y) * 0.5f), t.text,
                    label, ImGui::FindRenderedTextEnd(label));
    }
    return pressed;
}

// Sleek filled-track slider with circular thumb knob
inline bool SliderFloat(const char* label, float* v, float vMin, float vMax,
                        const char* format = "%.1f", float width = 0.0f) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const ThemePalette& t = theme();
    const ImGuiID id = window->GetID(label);
    const ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);
    const bool showLabel = (label[0] != '#' || label[1] != '#') && labelSize.x > 0.0f;

    char valBuf[64] = {};
    if (format && format[0] != '\0') {
        std::snprintf(valBuf, sizeof valBuf, format, *v);
    }

    const float availW = ImGui::GetContentRegionAvail().x;
    const float trackW =
        width > 0.0f   ? width
        : width < 0.0f ? std::max(60.0f, availW)
                       : std::max(80.0f, availW - (showLabel ? labelSize.x + 12.0f : 0.0f));
    const float h = std::max(24.0f, labelSize.y + 6.0f);
    const float totalW = trackW + (showLabel ? labelSize.x + 10.0f : 0.0f);

    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + totalW, pos.y + h));
    const ImRect trackBB(pos, ImVec2(pos.x + trackW, pos.y + h));

    ImGui::ItemSize(ImVec2(totalW, h));
    if (!ImGui::ItemAdd(bb, id)) return false;

    bool hovered = false, held = false;
    ImGui::ButtonBehavior(trackBB, id, &hovered, &held);

    bool changed = false;
    const float pad = 8.0f;
    const float usableW = std::max(1.0f, trackW - pad * 2.0f);
    if (held) {
        const float mouseX = ImGui::GetIO().MousePos.x;
        const float frac = std::clamp((mouseX - (trackBB.Min.x + pad)) / usableW, 0.0f, 1.0f);
        const float newVal = vMin + frac * (vMax - vMin);
        if (std::fabs(newVal - *v) > 1e-6f) {
            *v = newVal;
            changed = true;
        }
    }

    const float frac = (vMax > vMin) ? std::clamp((*v - vMin) / (vMax - vMin), 0.0f, 1.0f) : 0.0f;
    const float cy = pos.y + h * 0.5f;
    const float grooveH = (hovered || held) ? 6.0f : 5.0f;
    const float x0 = trackBB.Min.x + pad;
    const float x1 = trackBB.Max.x - pad;
    const float xFill = x0 + frac * usableW;

    ImDrawList* dl = window->DrawList;
    dl->AddRectFilled(ImVec2(x0, cy - grooveH * 0.5f), ImVec2(x1, cy + grooveH * 0.5f), t.trackBg,
                      grooveH * 0.5f);
    if (xFill > x0 + 1.0f) {
        dl->AddRectFilled(ImVec2(x0, cy - grooveH * 0.5f), ImVec2(xFill, cy + grooveH * 0.5f),
                          held ? t.accentHover : t.accent, grooveH * 0.5f);
    }
    const float knobR = (hovered || held) ? 7.5f : 6.0f;
    if (hovered || held) {
        dl->AddCircleFilled(ImVec2(xFill, cy), knobR + 3.0f, t.accentDim);
    }
    dl->AddCircleFilled(ImVec2(xFill, cy), knobR, t.accent);
    dl->AddCircleFilled(ImVec2(xFill, cy), knobR - 2.2f, t.knobInner);

    if (valBuf[0] != '\0') {
        if (showLabel) {
            dl->AddText(ImVec2(trackBB.Max.x + 8.0f, pos.y + (h - labelSize.y) * 0.5f), t.text,
                        label, ImGui::FindRenderedTextEnd(label));
            if (hovered || held) {
                ImGui::SetTooltip("%s: %s", label, valBuf);
            }
        } else if (hovered || held) {
            ImGui::SetTooltip("%s", valBuf);
        }
    } else if (showLabel) {
        dl->AddText(ImVec2(trackBB.Max.x + 8.0f, pos.y + (h - labelSize.y) * 0.5f), t.text, label,
                    ImGui::FindRenderedTextEnd(label));
    }
    return changed;
}

// Video player progress scrubber bar
inline bool ScrubberBar(const char* strId, float* sec, float maxSec) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const ThemePalette& t = theme();
    const ImGuiID id = window->GetID(strId);
    const float w = std::max(60.0f, ImGui::GetContentRegionAvail().x);
    const float h = 18.0f;
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + w, pos.y + h));

    ImGui::ItemSize(ImVec2(w, h));
    if (!ImGui::ItemAdd(bb, id)) return false;

    bool hovered = false, held = false;
    ImGui::ButtonBehavior(bb, id, &hovered, &held);

    const float pad = 7.0f;
    const float usableW = std::max(1.0f, w - pad * 2.0f);
    bool changed = false;
    if (held) {
        const float frac =
            std::clamp((ImGui::GetIO().MousePos.x - (bb.Min.x + pad)) / usableW, 0.0f, 1.0f);
        *sec = frac * maxSec;
        changed = true;
    }

    const float frac = maxSec > 0.0f ? std::clamp(*sec / maxSec, 0.0f, 1.0f) : 0.0f;
    const float cy = pos.y + h * 0.5f;
    const float barH = (hovered || held) ? 6.0f : 4.0f;
    const float x0 = bb.Min.x + pad;
    const float x1 = bb.Max.x - pad;
    const float xFill = x0 + frac * usableW;

    ImDrawList* dl = window->DrawList;
    dl->AddRectFilled(ImVec2(x0, cy - barH * 0.5f), ImVec2(x1, cy + barH * 0.5f), t.trackBg,
                      barH * 0.5f);
    if (xFill > x0 + 1.0f) {
        dl->AddRectFilled(ImVec2(x0, cy - barH * 0.5f), ImVec2(xFill, cy + barH * 0.5f),
                          t.playhead, barH * 0.5f);
    }
    const float knobR = (hovered || held) ? 7.0f : 5.0f;
    dl->AddCircleFilled(ImVec2(xFill, cy), knobR, t.playhead);
    dl->AddCircleFilled(ImVec2(xFill, cy), knobR - 2.0f, t.knobInner);
    return changed;
}

enum class TransportIcon { SkipStart, StepBack, Play, Pause, StepFwd, SkipEnd };

// Vector-drawn circular/rounded transport icon button
inline bool TransportButton(const char* strId, TransportIcon icon, bool primary = false) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const ThemePalette& t = theme();
    const ImGuiID id = window->GetID(strId);
    const float sz = primary ? 34.0f : 28.0f;
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + sz, pos.y + sz));

    ImGui::ItemSize(ImVec2(sz, sz));
    if (!ImGui::ItemAdd(bb, id)) return false;

    bool hovered = false, held = false;
    const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

    ImDrawList* dl = window->DrawList;
    const ImVec2 c(pos.x + sz * 0.5f, pos.y + sz * 0.5f);

    if (primary) {
        const ImU32 bg = held ? t.accentActive : (hovered ? t.accentHover : t.accent);
        dl->AddCircleFilled(c, sz * 0.5f, bg);
    } else {
        const ImU32 bg = held ? t.surfaceActive : (hovered ? t.surfaceHover : t.surface);
        dl->AddRectFilled(bb.Min, bb.Max, bg, std::min(8.0f, t.rounding + 1.0f));
        dl->AddRect(bb.Min, bb.Max, hovered ? t.borderHover : t.border,
                    std::min(8.0f, t.rounding + 1.0f));
    }

    const ImU32 fg = primary ? t.textOnAccent : t.text;
    switch (icon) {
        case TransportIcon::Play:
            dl->AddTriangleFilled(ImVec2(c.x - 4.0f, c.y - 6.0f), ImVec2(c.x - 4.0f, c.y + 6.0f),
                                  ImVec2(c.x + 6.5f, c.y), fg);
            break;
        case TransportIcon::Pause:
            dl->AddRectFilled(ImVec2(c.x - 5.0f, c.y - 6.0f), ImVec2(c.x - 1.5f, c.y + 6.0f), fg,
                              1.0f);
            dl->AddRectFilled(ImVec2(c.x + 1.5f, c.y - 6.0f), ImVec2(c.x + 5.0f, c.y + 6.0f), fg,
                              1.0f);
            break;
        case TransportIcon::StepBack:
            dl->AddTriangleFilled(ImVec2(c.x + 4.0f, c.y - 5.0f), ImVec2(c.x + 4.0f, c.y + 5.0f),
                                  ImVec2(c.x - 4.5f, c.y), fg);
            break;
        case TransportIcon::StepFwd:
            dl->AddTriangleFilled(ImVec2(c.x - 4.0f, c.y - 5.0f), ImVec2(c.x - 4.0f, c.y + 5.0f),
                                  ImVec2(c.x + 4.5f, c.y), fg);
            break;
        case TransportIcon::SkipStart:
            dl->AddRectFilled(ImVec2(c.x - 5.5f, c.y - 5.0f), ImVec2(c.x - 3.5f, c.y + 5.0f), fg);
            dl->AddTriangleFilled(ImVec2(c.x + 5.0f, c.y - 5.0f), ImVec2(c.x + 5.0f, c.y + 5.0f),
                                  ImVec2(c.x - 2.5f, c.y), fg);
            break;
        case TransportIcon::SkipEnd:
            dl->AddTriangleFilled(ImVec2(c.x - 5.0f, c.y - 5.0f), ImVec2(c.x - 5.0f, c.y + 5.0f),
                                  ImVec2(c.x + 2.5f, c.y), fg);
            dl->AddRectFilled(ImVec2(c.x + 3.5f, c.y - 5.0f), ImVec2(c.x + 5.5f, c.y + 5.0f), fg);
            break;
    }
    return pressed;
}

// Vector-drawn "+" or "x" icon button for Media Bin / Track headers
inline bool CircleActionButton(const char* strId, bool isDelete, float size = 26.0f) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const ThemePalette& t = theme();
    const ImGuiID id = window->GetID(strId);
    const ImVec2 pos = window->DC.CursorPos;
    const ImRect bb(pos, ImVec2(pos.x + size, pos.y + size));

    ImGui::ItemSize(ImVec2(size, size));
    if (!ImGui::ItemAdd(bb, id)) return false;

    bool hovered = false, held = false;
    const bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

    ImDrawList* dl = window->DrawList;
    const ImVec2 c(pos.x + size * 0.5f, pos.y + size * 0.5f);
    const ImU32 bg = hovered ? (isDelete ? t.dangerHover : t.accent) : t.surfaceSubtle;
    const ImU32 fg = hovered ? (isDelete ? IM_COL32(255, 255, 255, 255) : t.textOnAccent) : t.text;

    dl->AddRectFilled(bb.Min, bb.Max, bg, t.rounding);
    dl->AddRect(bb.Min, bb.Max, hovered ? bg : t.border, t.rounding);

    if (isDelete) {
        const float r = 4.2f;
        dl->AddLine(ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), fg, 1.8f);
        dl->AddLine(ImVec2(c.x + r, c.y - r), ImVec2(c.x - r, c.y + r), fg, 1.8f);
    } else {
        const float r = 4.8f;
        dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), fg, 1.8f);
        dl->AddLine(ImVec2(c.x, c.y - r), ImVec2(c.x, c.y + r), fg, 1.8f);
    }
    return pressed;
}

}  // namespace vcut::ui
