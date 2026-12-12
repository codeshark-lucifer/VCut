#pragma once

#include <algorithm>
#include <cmath>
#include <string>

#include "core/Project.hpp"

namespace vcut {

enum class AppTheme {
    StudioDark = 0,
    MidnightBlue = 1,
    WarmObsidian = 2,
    LightStudio = 3,
    HighContrast = 4,
};

enum class UiFontFamily {
    SegoeUI = 0,
    Calibri = 1,
    Arial = 2,
    Verdana = 3,
    Tahoma = 4,
    Consolas = 5,
    KhmerUI = 6,
    ImGuiDefault = 7,
    Custom = 8,
};

// Persistent application preferences (UI-free so vcut_core owns serialization & defaults).
struct UserSettings {
    // Appearance & Theme
    AppTheme theme = AppTheme::StudioDark;
    bool useCustomAccent = false;
    float accentColor[3] = {0.0f, 0.80f, 0.855f};
    float uiRounding = 6.0f;  // 0.0 .. 12.0 px
    float uiScale = 1.0f;     // 0.75 .. 1.75 multiplier

    // Typography (UI Text Fonts & Regular / Bold Sizes)
    UiFontFamily uiRegularFont = UiFontFamily::SegoeUI;
    std::string customRegularFontPath;
    UiFontFamily uiBoldFont = UiFontFamily::SegoeUI;
    std::string customBoldFontPath;
    float uiRegularFontSize = 16.0f;  // 11.0 .. 26.0 px
    float uiBoldFontSize = 18.0f;     // 11.0 .. 32.0 px
    bool mergeKhmerFallback = true;

    // Project & Timeline Defaults
    int defaultProjectWidth = 1920;
    int defaultProjectHeight = 1080;
    int defaultProjectFps = 30;
    int defaultTextFontSize = 64;
    TextFontStyle defaultTextFontStyle = TextFontStyle::Auto;
    double defaultOverlayDurationSec = 4.0;
    bool timelineSnapByDefault = true;
    bool showWaveforms = true;

    // Export & Auto-Save
    int defaultExportPreset = 2;         // 1080p FHD
    int defaultExportFpsPreset = 1;      // 30 fps
    int defaultExportQualityPreset = 1;  // Balanced (CRF 21)
    int defaultExportEncoderPreset = 0;  // Auto GPU
    std::string defaultExportDir;
    bool autoSaveEnabled = true;
    int autoSaveIntervalSec = 120;

    // Auto Transcription / Captions (Whisper)
    std::string whisperModelPath;
    int whisperModelPreset = 1;  // 0=tiny, 1=base, 2=small, 3=medium, 4=large-v3-turbo-q5_0
    std::string whisperLanguage = "auto";
    bool whisperUseGpu = true;
    int captionStylePreset = 1;  // 0=Classic, 1=CapCut Pop, 2=Neon, 3=Minimal Shadow
    int captionMaxChars = 32;

    bool operator==(const UserSettings&) const = default;
};

inline void clampSettings(UserSettings& s) {
    const int themeIdx = static_cast<int>(s.theme);
    if (themeIdx < 0 || themeIdx > static_cast<int>(AppTheme::HighContrast)) {
        s.theme = AppTheme::StudioDark;
    }
    auto clampFamily = [](UiFontFamily& f) {
        const int idx = static_cast<int>(f);
        if (idx < 0 || idx > static_cast<int>(UiFontFamily::Custom)) {
            f = UiFontFamily::SegoeUI;
        }
    };
    clampFamily(s.uiRegularFont);
    clampFamily(s.uiBoldFont);

    for (float& ch : s.accentColor) {
        if (!std::isfinite(ch)) ch = 0.5f;
        ch = std::clamp(ch, 0.0f, 1.0f);
    }
    if (!std::isfinite(s.uiRounding)) s.uiRounding = 6.0f;
    s.uiRounding = std::clamp(s.uiRounding, 0.0f, 12.0f);
    if (!std::isfinite(s.uiScale)) s.uiScale = 1.0f;
    s.uiScale = std::clamp(s.uiScale, 0.75f, 1.75f);

    if (!std::isfinite(s.uiRegularFontSize)) s.uiRegularFontSize = 16.0f;
    s.uiRegularFontSize = std::clamp(s.uiRegularFontSize, 11.0f, 26.0f);
    if (!std::isfinite(s.uiBoldFontSize)) s.uiBoldFontSize = 18.0f;
    s.uiBoldFontSize = std::clamp(s.uiBoldFontSize, 11.0f, 32.0f);

    s.defaultProjectWidth = std::clamp(s.defaultProjectWidth, 240, 7680);
    s.defaultProjectHeight = std::clamp(s.defaultProjectHeight, 240, 7680);
    s.defaultProjectFps = std::clamp(s.defaultProjectFps, 12, 120);
    s.defaultTextFontSize = std::clamp(s.defaultTextFontSize, 16, 220);
    const int styleIdx = static_cast<int>(s.defaultTextFontStyle);
    if (styleIdx < 0 || styleIdx > static_cast<int>(TextFontStyle::LeelawadeeUI)) {
        s.defaultTextFontStyle = TextFontStyle::Auto;
    }
    if (!std::isfinite(s.defaultOverlayDurationSec)) s.defaultOverlayDurationSec = 4.0;
    s.defaultOverlayDurationSec = std::clamp(s.defaultOverlayDurationSec, 0.5, 30.0);

    s.defaultExportPreset = std::clamp(s.defaultExportPreset, 0, 7);
    s.defaultExportFpsPreset = std::clamp(s.defaultExportFpsPreset, 0, 2);
    s.defaultExportQualityPreset = std::clamp(s.defaultExportQualityPreset, 0, 2);
    s.defaultExportEncoderPreset = std::clamp(s.defaultExportEncoderPreset, 0, 4);
    s.autoSaveIntervalSec = std::clamp(s.autoSaveIntervalSec, 15, 1800);

    s.whisperModelPreset = std::clamp(s.whisperModelPreset, 0, 4);
    if (s.whisperLanguage.empty()) s.whisperLanguage = "auto";
    s.captionStylePreset = std::clamp(s.captionStylePreset, 0, 4);
    s.captionMaxChars = std::clamp(s.captionMaxChars, 12, 80);
}

}  // namespace vcut
