#include "io/SettingsSerializer.hpp"

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>

#include "core/PathUtil.hpp"

namespace vcut {

namespace {

using json = nlohmann::json;

std::filesystem::path configDirectory() {
#ifdef _WIN32
    if (const wchar_t* appdata = _wgetenv(L"APPDATA")) {
        if (appdata[0] != L'\0') {
            return std::filesystem::path(appdata) / "VCut";
        }
    }
    if (const wchar_t* profile = _wgetenv(L"USERPROFILE")) {
        if (profile[0] != L'\0') {
            return std::filesystem::path(profile) / ".vcut";
        }
    }
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME")) {
        if (xdg[0] != '\0') {
            return pathFromUtf8(xdg) / "vcut";
        }
    }
    if (const char* home = std::getenv("HOME")) {
        if (home[0] != '\0') {
            return pathFromUtf8(home) / ".config" / "vcut";
        }
    }
#endif
    return std::filesystem::current_path();
}

const char* themeToStr(AppTheme t) {
    switch (t) {
        case AppTheme::StudioDark:
            return "studio_dark";
        case AppTheme::MidnightBlue:
            return "midnight_blue";
        case AppTheme::WarmObsidian:
            return "warm_obsidian";
        case AppTheme::LightStudio:
            return "light_studio";
        case AppTheme::HighContrast:
            return "high_contrast";
    }
    return "studio_dark";
}

AppTheme strToTheme(const std::string& s) {
    if (s == "midnight_blue") return AppTheme::MidnightBlue;
    if (s == "warm_obsidian") return AppTheme::WarmObsidian;
    if (s == "light_studio") return AppTheme::LightStudio;
    if (s == "high_contrast") return AppTheme::HighContrast;
    return AppTheme::StudioDark;
}

const char* fontFamilyToStr(UiFontFamily f) {
    switch (f) {
        case UiFontFamily::SegoeUI:
            return "segoe_ui";
        case UiFontFamily::Calibri:
            return "calibri";
        case UiFontFamily::Arial:
            return "arial";
        case UiFontFamily::Verdana:
            return "verdana";
        case UiFontFamily::Tahoma:
            return "tahoma";
        case UiFontFamily::Consolas:
            return "consolas";
        case UiFontFamily::KhmerUI:
            return "khmer_ui";
        case UiFontFamily::ImGuiDefault:
            return "imgui_default";
        case UiFontFamily::Custom:
            return "custom";
    }
    return "segoe_ui";
}

UiFontFamily strToFontFamily(const std::string& s) {
    if (s == "calibri") return UiFontFamily::Calibri;
    if (s == "arial") return UiFontFamily::Arial;
    if (s == "verdana") return UiFontFamily::Verdana;
    if (s == "tahoma") return UiFontFamily::Tahoma;
    if (s == "consolas") return UiFontFamily::Consolas;
    if (s == "khmer_ui") return UiFontFamily::KhmerUI;
    if (s == "imgui_default") return UiFontFamily::ImGuiDefault;
    if (s == "custom") return UiFontFamily::Custom;
    return UiFontFamily::SegoeUI;
}

}  // namespace

std::string defaultSettingsPath() {
    return pathToUtf8(configDirectory() / "settings.json");
}

std::string autoSaveProjectPath() {
    return pathToUtf8(configDirectory() / "autosave.vcut");
}

std::string defaultModelsDir() {
    return pathToUtf8(configDirectory() / "models");
}

std::string serializeSettingsJson(const UserSettings& settings) {
    UserSettings s = settings;
    clampSettings(s);

    json j;
    j["version"] = 1;
    j["appearance"] = {
        {"theme", themeToStr(s.theme)},
        {"useCustomAccent", s.useCustomAccent},
        {"accentColor", {s.accentColor[0], s.accentColor[1], s.accentColor[2]}},
        {"uiRounding", s.uiRounding},
        {"uiScale", s.uiScale},
    };
    j["typography"] = {
        {"regularFont", fontFamilyToStr(s.uiRegularFont)},
        {"customRegularFontPath", s.customRegularFontPath},
        {"boldFont", fontFamilyToStr(s.uiBoldFont)},
        {"customBoldFontPath", s.customBoldFontPath},
        {"regularFontSize", s.uiRegularFontSize},
        {"boldFontSize", s.uiBoldFontSize},
        {"mergeKhmerFallback", s.mergeKhmerFallback},
    };
    j["defaults"] = {
        {"projectWidth", s.defaultProjectWidth},
        {"projectHeight", s.defaultProjectHeight},
        {"projectFps", s.defaultProjectFps},
        {"textFontSize", s.defaultTextFontSize},
        {"textFontStyle", static_cast<int>(s.defaultTextFontStyle)},
        {"overlayDurationSec", s.defaultOverlayDurationSec},
        {"timelineSnapByDefault", s.timelineSnapByDefault},
        {"showWaveforms", s.showWaveforms},
    };
    j["export"] = {
        {"preset", s.defaultExportPreset},
        {"fpsPreset", s.defaultExportFpsPreset},
        {"qualityPreset", s.defaultExportQualityPreset},
        {"encoderPreset", s.defaultExportEncoderPreset},
        {"outputDir", s.defaultExportDir},
        {"autoSaveEnabled", s.autoSaveEnabled},
        {"autoSaveIntervalSec", s.autoSaveIntervalSec},
    };
    j["transcribe"] = {
        {"modelPath", s.whisperModelPath},
        {"modelPreset", s.whisperModelPreset},
        {"language", s.whisperLanguage},
        {"useGpu", s.whisperUseGpu},
        {"captionStylePreset", s.captionStylePreset},
        {"captionMaxChars", s.captionMaxChars},
    };
    return j.dump(2);
}

bool deserializeSettingsJson(const std::string& jsonText, UserSettings& outSettings,
                             std::string* error) {
    try {
        const json j = json::parse(jsonText);
        if (!j.is_object()) {
            if (error) *error = "Settings root must be a JSON object";
            return false;
        }
        UserSettings s;

        if (j.contains("appearance") && j["appearance"].is_object()) {
            const json& a = j["appearance"];
            if (a.contains("theme") && a["theme"].is_string()) {
                s.theme = strToTheme(a["theme"].get<std::string>());
            }
            if (a.contains("useCustomAccent") && a["useCustomAccent"].is_boolean()) {
                s.useCustomAccent = a["useCustomAccent"].get<bool>();
            }
            if (a.contains("accentColor") && a["accentColor"].is_array() &&
                a["accentColor"].size() == 3) {
                for (int i = 0; i < 3; ++i) {
                    if (a["accentColor"][i].is_number()) {
                        s.accentColor[i] = a["accentColor"][i].get<float>();
                    }
                }
            }
            if (a.contains("uiRounding") && a["uiRounding"].is_number()) {
                s.uiRounding = a["uiRounding"].get<float>();
            }
            if (a.contains("uiScale") && a["uiScale"].is_number()) {
                s.uiScale = a["uiScale"].get<float>();
            }
        }

        if (j.contains("typography") && j["typography"].is_object()) {
            const json& t = j["typography"];
            if (t.contains("regularFont") && t["regularFont"].is_string()) {
                s.uiRegularFont = strToFontFamily(t["regularFont"].get<std::string>());
            }
            if (t.contains("customRegularFontPath") && t["customRegularFontPath"].is_string()) {
                s.customRegularFontPath = t["customRegularFontPath"].get<std::string>();
            }
            if (t.contains("boldFont") && t["boldFont"].is_string()) {
                s.uiBoldFont = strToFontFamily(t["boldFont"].get<std::string>());
            }
            if (t.contains("customBoldFontPath") && t["customBoldFontPath"].is_string()) {
                s.customBoldFontPath = t["customBoldFontPath"].get<std::string>();
            }
            if (t.contains("regularFontSize") && t["regularFontSize"].is_number()) {
                s.uiRegularFontSize = t["regularFontSize"].get<float>();
            }
            if (t.contains("boldFontSize") && t["boldFontSize"].is_number()) {
                s.uiBoldFontSize = t["boldFontSize"].get<float>();
            }
            if (t.contains("mergeKhmerFallback") && t["mergeKhmerFallback"].is_boolean()) {
                s.mergeKhmerFallback = t["mergeKhmerFallback"].get<bool>();
            }
        }

        if (j.contains("defaults") && j["defaults"].is_object()) {
            const json& d = j["defaults"];
            if (d.contains("projectWidth") && d["projectWidth"].is_number_integer()) {
                s.defaultProjectWidth = d["projectWidth"].get<int>();
            }
            if (d.contains("projectHeight") && d["projectHeight"].is_number_integer()) {
                s.defaultProjectHeight = d["projectHeight"].get<int>();
            }
            if (d.contains("projectFps") && d["projectFps"].is_number_integer()) {
                s.defaultProjectFps = d["projectFps"].get<int>();
            }
            if (d.contains("textFontSize") && d["textFontSize"].is_number_integer()) {
                s.defaultTextFontSize = d["textFontSize"].get<int>();
            }
            if (d.contains("textFontStyle") && d["textFontStyle"].is_number_integer()) {
                s.defaultTextFontStyle = static_cast<TextFontStyle>(d["textFontStyle"].get<int>());
            }
            if (d.contains("overlayDurationSec") && d["overlayDurationSec"].is_number()) {
                s.defaultOverlayDurationSec = d["overlayDurationSec"].get<double>();
            }
            if (d.contains("timelineSnapByDefault") && d["timelineSnapByDefault"].is_boolean()) {
                s.timelineSnapByDefault = d["timelineSnapByDefault"].get<bool>();
            }
            if (d.contains("showWaveforms") && d["showWaveforms"].is_boolean()) {
                s.showWaveforms = d["showWaveforms"].get<bool>();
            }
        }

        if (j.contains("export") && j["export"].is_object()) {
            const json& e = j["export"];
            if (e.contains("preset") && e["preset"].is_number_integer()) {
                s.defaultExportPreset = e["preset"].get<int>();
            }
            if (e.contains("fpsPreset") && e["fpsPreset"].is_number_integer()) {
                s.defaultExportFpsPreset = e["fpsPreset"].get<int>();
            }
            if (e.contains("qualityPreset") && e["qualityPreset"].is_number_integer()) {
                s.defaultExportQualityPreset = e["qualityPreset"].get<int>();
            }
            if (e.contains("encoderPreset") && e["encoderPreset"].is_number_integer()) {
                s.defaultExportEncoderPreset = e["encoderPreset"].get<int>();
            }
            if (e.contains("outputDir") && e["outputDir"].is_string()) {
                s.defaultExportDir = e["outputDir"].get<std::string>();
            }
            if (e.contains("autoSaveEnabled") && e["autoSaveEnabled"].is_boolean()) {
                s.autoSaveEnabled = e["autoSaveEnabled"].get<bool>();
            }
            if (e.contains("autoSaveIntervalSec") && e["autoSaveIntervalSec"].is_number_integer()) {
                s.autoSaveIntervalSec = e["autoSaveIntervalSec"].get<int>();
            }
        }

        if (j.contains("transcribe") && j["transcribe"].is_object()) {
            const json& tr = j["transcribe"];
            if (tr.contains("modelPath") && tr["modelPath"].is_string()) {
                s.whisperModelPath = tr["modelPath"].get<std::string>();
            }
            if (tr.contains("modelPreset") && tr["modelPreset"].is_number_integer()) {
                s.whisperModelPreset = tr["modelPreset"].get<int>();
            }
            if (tr.contains("language") && tr["language"].is_string()) {
                s.whisperLanguage = tr["language"].get<std::string>();
            }
            if (tr.contains("useGpu") && tr["useGpu"].is_boolean()) {
                s.whisperUseGpu = tr["useGpu"].get<bool>();
            }
            if (tr.contains("captionStylePreset") && tr["captionStylePreset"].is_number_integer()) {
                s.captionStylePreset = tr["captionStylePreset"].get<int>();
            }
            if (tr.contains("captionMaxChars") && tr["captionMaxChars"].is_number_integer()) {
                s.captionMaxChars = tr["captionMaxChars"].get<int>();
            }
        }

        clampSettings(s);
        outSettings = std::move(s);
        return true;
    } catch (const std::exception& ex) {
        if (error) *error = ex.what();
        return false;
    }
}

bool saveUserSettings(const UserSettings& settings, const std::string& path, std::string* error) {
    try {
        const std::filesystem::path fsPath = pathFromUtf8(path);
        if (fsPath.has_parent_path()) {
            std::filesystem::create_directories(fsPath.parent_path());
        }
        std::ofstream out(fsPath, std::ios::binary);
        if (!out) {
            if (error) *error = "Could not open settings file for writing: " + path;
            return false;
        }
        const std::string payload = serializeSettingsJson(settings);
        out.write(payload.data(), static_cast<std::streamsize>(payload.size()));
        if (!out.good()) {
            if (error) *error = "Failed writing settings file: " + path;
            return false;
        }
        return true;
    } catch (const std::exception& ex) {
        if (error) *error = ex.what();
        return false;
    }
}

UserSettings loadUserSettings(const std::string& path, std::string* error) {
    UserSettings defaults;
    try {
        const std::filesystem::path fsPath = pathFromUtf8(path);
        if (!std::filesystem::exists(fsPath)) {
            return defaults;
        }
        std::ifstream in(fsPath, std::ios::binary);
        if (!in) {
            if (error) *error = "Could not open settings file: " + path;
            return defaults;
        }
        std::string content((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        UserSettings parsed;
        if (deserializeSettingsJson(content, parsed, error)) {
            return parsed;
        }
        return defaults;
    } catch (const std::exception& ex) {
        if (error) *error = ex.what();
        return defaults;
    }
}

}  // namespace vcut
