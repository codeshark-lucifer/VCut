#include "app/App.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_dialog.h>
#include <SDL3/SDL_opengl.h>
#include <imgui.h>
#include <imgui_impl_opengl3.h>
#include <imgui_impl_sdl3.h>
#include <imgui_internal.h>

#include <cstdio>
#include <cstring>
#include <filesystem>

#include "core/PathUtil.hpp"
#include "core/TimelineOps.hpp"
#include "io/ProjectSerializer.hpp"
#include "io/SettingsSerializer.hpp"
#include "media/FrameBlit.hpp"
#include "media/MediaProbe.hpp"
#include "ui/Widgets.hpp"

namespace vcut {

namespace {

std::string resolveFontPath(UiFontFamily fam, bool bold, const std::string& customPath) {
    auto existing = [](const std::string& p) -> std::string {
        if (!p.empty() && std::filesystem::exists(pathFromUtf8(p))) return p;
        return {};
    };
    if (fam == UiFontFamily::Custom) {
        if (auto p = existing(customPath); !p.empty()) return p;
    }
    if (fam == UiFontFamily::ImGuiDefault) return {};

#ifdef _WIN32
    const char* winReg = "C:\\Windows\\Fonts\\segoeui.ttf";
    const char* winBold = "C:\\Windows\\Fonts\\segoeuib.ttf";
    switch (fam) {
        case UiFontFamily::Calibri:
            winReg = "C:\\Windows\\Fonts\\calibri.ttf";
            winBold = "C:\\Windows\\Fonts\\calibrib.ttf";
            break;
        case UiFontFamily::Arial:
            winReg = "C:\\Windows\\Fonts\\arial.ttf";
            winBold = "C:\\Windows\\Fonts\\arialbd.ttf";
            break;
        case UiFontFamily::Verdana:
            winReg = "C:\\Windows\\Fonts\\verdana.ttf";
            winBold = "C:\\Windows\\Fonts\\verdanab.ttf";
            break;
        case UiFontFamily::Tahoma:
            winReg = "C:\\Windows\\Fonts\\tahoma.ttf";
            winBold = "C:\\Windows\\Fonts\\tahomabd.ttf";
            break;
        case UiFontFamily::Consolas:
            winReg = "C:\\Windows\\Fonts\\consola.ttf";
            winBold = "C:\\Windows\\Fonts\\consolab.ttf";
            break;
        case UiFontFamily::KhmerUI:
            winReg = "C:\\Windows\\Fonts\\KhmerUI.ttf";
            winBold = "C:\\Windows\\Fonts\\KhmerUIb.ttf";
            break;
        case UiFontFamily::SegoeUI:
        case UiFontFamily::Custom:
        case UiFontFamily::ImGuiDefault:
            break;
    }
    if (bold) {
        if (auto p = existing(winBold); !p.empty()) return p;
    }
    if (auto p = existing(winReg); !p.empty()) return p;
    if (auto p = existing("C:\\Windows\\Fonts\\segoeui.ttf"); !p.empty()) return p;
#else
    const char* candidates[] = {
        bold ? "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
             : "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        bold ? "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf"
             : "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    };
    for (const char* c : candidates) {
        if (auto p = existing(c); !p.empty()) return p;
    }
#endif
    return {};
}

bool fontNeedsAtlasRebuild(const UserSettings& a, const UserSettings& b) {
    return a.uiRegularFont != b.uiRegularFont ||
           a.customRegularFontPath != b.customRegularFontPath ||
           a.uiBoldFont != b.uiBoldFont ||
           a.customBoldFontPath != b.customBoldFontPath ||
           a.mergeKhmerFallback != b.mergeKhmerFallback;
}

}  // namespace

void App::applyTheme() {
    ui::applyUserTheme(settings_, displayScale_);
}

void App::reloadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.Fonts->ClearFonts();

    auto loadWithSeaFallback = [&](UiFontFamily fam, bool bold, const std::string& customPath,
                                   float basePx) -> ImFont* {
        const std::string path = resolveFontPath(fam, bold, customPath);
        ImFontConfig baseCfg;
        baseCfg.SizePixels = basePx;
        ImFont* f = nullptr;
        if (!path.empty()) {
            f = io.Fonts->AddFontFromFileTTF(path.c_str(), basePx, &baseCfg);
        }
        if (!f) {
            f = io.Fonts->AddFontDefaultVector(&baseCfg);
        }

        if (settings_.mergeKhmerFallback) {
            ImFontConfig mergeCfg;
            mergeCfg.MergeMode = true;
            const char* khmerPath =
                bold && std::filesystem::exists("C:\\Windows\\Fonts\\KhmerUIb.ttf")
                    ? "C:\\Windows\\Fonts\\KhmerUIb.ttf"
                    : "C:\\Windows\\Fonts\\KhmerUI.ttf";
            if (std::filesystem::exists(khmerPath) && path != khmerPath) {
                io.Fonts->AddFontFromFileTTF(khmerPath, basePx, &mergeCfg);
            }
            const char* seaPath =
                bold && std::filesystem::exists("C:\\Windows\\Fonts\\LEELAWDB.TTF")
                    ? "C:\\Windows\\Fonts\\LEELAWDB.TTF"
                    : "C:\\Windows\\Fonts\\LeelawUI.ttf";
            if (std::filesystem::exists(seaPath) && path != seaPath) {
                io.Fonts->AddFontFromFileTTF(seaPath, basePx, &mergeCfg);
            }
        }
        return f;
    };

    ImFont* regFont = loadWithSeaFallback(settings_.uiRegularFont, false,
                                          settings_.customRegularFontPath,
                                          settings_.uiRegularFontSize);
    ImFont* boldFont = loadWithSeaFallback(settings_.uiBoldFont, true,
                                           settings_.customBoldFontPath,
                                           settings_.uiBoldFontSize);
    io.FontDefault = regFont;
    ui::theme().boldFont = boldFont ? boldFont : regFont;
    shapedText_.clear();
}

void App::applyExportDefaultsFromSettings() {
    const int p = std::clamp(settings_.defaultExportPreset, 0, 7);
    if (p == 5) {
        exportDialog_.aspectPreset = 2;  // Legacy 9:16 Vertical
        exportDialog_.resolutionPreset = 0;  // 4K 2160p
    } else if (p >= 6) {
        exportDialog_.aspectPreset = 0;  // Match Project
        exportDialog_.resolutionPreset = 5;  // Native size
    } else {
        exportDialog_.aspectPreset = 0;  // Match Project aspect
        exportDialog_.resolutionPreset = p;  // 4K / 1440p / 1080p / 720p / 480p
    }
    exportDialog_.fpsPreset = std::clamp(settings_.defaultExportFpsPreset, 0, 2);
    exportDialog_.qualityPreset = std::clamp(settings_.defaultExportQualityPreset, 0, 2);
    exportDialog_.encoderPreset = std::clamp(settings_.defaultExportEncoderPreset, 0, 4);
    if (!settings_.defaultExportDir.empty()) {
        std::string currentName = "output.mp4";
        const std::filesystem::path cur(pathFromUtf8(exportDialog_.outputPath));
        if (!cur.filename().empty()) currentName = pathToUtf8(cur.filename());
        const std::string joined =
            pathToUtf8(pathFromUtf8(settings_.defaultExportDir) / pathFromUtf8(currentName));
        std::snprintf(exportDialog_.outputPath, sizeof exportDialog_.outputPath, "%s",
                      joined.c_str());
    }
}

Project App::makeConfiguredProject() const {
    Project p = Project::createDefault();
    p.settings.width = settings_.defaultProjectWidth;
    p.settings.height = settings_.defaultProjectHeight;
    p.settings.fps = settings_.defaultProjectFps;
    return p;
}

void App::buildDefaultDockLayout(unsigned int dockspaceId) {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImGui::DockBuilderRemoveNode(dockspaceId);
    ImGui::DockBuilderAddNode(dockspaceId, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(dockspaceId, vp->WorkSize);

    ImGuiID dockTop = 0;
    ImGuiID dockBottom = 0;
    ImGui::DockBuilderSplitNode(dockspaceId, ImGuiDir_Down, 0.42f, &dockBottom, &dockTop);

    ImGuiID dockLeft = 0;
    ImGuiID dockCenterRight = 0;
    ImGui::DockBuilderSplitNode(dockTop, ImGuiDir_Left, 0.24f, &dockLeft, &dockCenterRight);

    ImGuiID dockRight = 0;
    ImGuiID dockCenter = 0;
    ImGui::DockBuilderSplitNode(dockCenterRight, ImGuiDir_Right, 0.31f, &dockRight, &dockCenter);

    ImGui::DockBuilderDockWindow("Media Bin", dockLeft);
    ImGui::DockBuilderDockWindow("Preview", dockCenter);
    ImGui::DockBuilderDockWindow("Inspector", dockRight);
    ImGui::DockBuilderDockWindow("Timeline", dockBottom);
    ImGui::DockBuilderFinish(dockspaceId);
}

bool App::importFile(const std::string& path) {
    std::string err;
    auto assetOpt = probeMedia(path, &err);
    if (!assetOpt) {
        statusMessage_ = "Import failed: " + err;
        return false;
    }
    MediaAsset asset = std::move(*assetOpt);
    int newAssetId = 0;
    int newClipId = 0;
    const bool wasEmpty = editor_.project().assets.empty() && editor_.project().duration() == 0;
    editor_.edit([&](Project& p) {
        asset.id = p.newId();
        newAssetId = asset.id;
        p.assets.push_back(asset);
        if (wasEmpty) newClipId = ops::appendClip(p, newAssetId);
        return true;
    });
    editor_.selectedAsset = newAssetId;
    if (newClipId != 0) editor_.selectSingleClip(newClipId);
    statusMessage_ = "Imported " + asset.name;
    return true;
}

bool App::importSubtitlesFile(const std::string& path) {
    std::string err;
    int count = 0;
    editor_.edit([&](Project& p) {
        count = ops::importSrtSubtitles(p, path, &err);
        return count > 0;
    });
    if (count <= 0) {
        statusMessage_ = err.empty() ? "Subtitle import failed" : ("Subtitles failed: " + err);
        return false;
    }
    statusMessage_ = "Imported " + std::to_string(count) + " subtitles";
    return true;
}

bool App::openProjectFile(const std::string& path) {
    std::string err;
    auto proj = loadProject(path, &err);
    if (!proj) {
        statusMessage_ = "Open failed: " + err;
        return false;
    }
    playback_.stop();
    thumbs_.clear();
    waveforms_.clear();
    editor_.reset(std::move(*proj), path);
    statusMessage_ = "Opened " + path;
    return true;
}

bool App::saveProjectFile(const std::string& path) {
    if (editor_.inGesture()) editor_.endGesture();
    std::string err;
    if (!saveProject(editor_.project(), path, &err)) {
        statusMessage_ = "Save failed: " + err;
        return false;
    }
    editor_.setPath(path);
    editor_.markClean();
    statusMessage_ = "Saved " + path;
    return true;
}

void App::requestWithUnsavedCheck(PendingDiscardAction action, std::string openPath) {
    if (!editor_.dirty()) {
        pendingDiscardAction_ = action;
        pendingDiscardPath_ = std::move(openPath);
        executePendingDiscardAction();
        return;
    }
    playback_.pause();
    pendingDiscardAction_ = action;
    pendingDiscardPath_ = std::move(openPath);
    continueAfterSave_ = false;
    unsavedPromptOpen_ = true;
}

void App::executePendingDiscardAction() {
    const PendingDiscardAction act = pendingDiscardAction_;
    std::string targetPath = std::move(pendingDiscardPath_);
    pendingDiscardAction_ = PendingDiscardAction::None;
    pendingDiscardPath_.clear();
    continueAfterSave_ = false;

    switch (act) {
        case PendingDiscardAction::ExitApp:
            quitRequested_ = true;
            break;
        case PendingDiscardAction::NewProject:
            playback_.stop();
            thumbs_.clear();
            waveforms_.clear();
            editor_.reset(makeConfiguredProject(), "");
            statusMessage_ = "Created new project";
            break;
        case PendingDiscardAction::OpenProjectDialog:
            showOpenProjectDialog();
            break;
        case PendingDiscardAction::OpenProjectPath:
            if (!targetPath.empty()) openProjectFile(targetPath);
            break;
        case PendingDiscardAction::None:
            break;
    }
}

void App::drawUnsavedChangesDialog() {
    if (unsavedPromptOpen_) {
        ImGui::OpenPopup("Unsaved Changes");
        unsavedPromptOpen_ = false;
    }

    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(390, 0), ImVec2(540, 260));

    if (!ImGui::BeginPopupModal("Unsaved Changes", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
        return;
    }

    const std::string docName =
        editor_.path().empty()
            ? "Untitled.vcut"
            : pathToUtf8(pathFromUtf8(editor_.path()).filename());

    ui::PushBoldFont();
    ImGui::Text("Save changes to \"%s\"?", docName.c_str());
    ui::PopBoldFont();
    ImGui::Spacing();

    const char* nextDesc =
        pendingDiscardAction_ == PendingDiscardAction::ExitApp ? "closing VCut"
        : pendingDiscardAction_ == PendingDiscardAction::NewProject
            ? "creating a new project"
            : "opening another project";
    ImGui::TextWrapped("Your project has unsaved changes. Would you like to save before %s?",
                       nextDesc);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ui::PrimaryButton("Save", ImVec2(110, 32))) {
        if (!editor_.path().empty()) {
            if (saveProjectFile(editor_.path())) {
                ImGui::CloseCurrentPopup();
                executePendingDiscardAction();
            }
        } else {
            continueAfterSave_ = true;
            showSaveProjectDialog();
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::SameLine();
    if (ui::Button("Don't Save", ImVec2(118, 32))) {
        ImGui::CloseCurrentPopup();
        executePendingDiscardAction();
    }
    ImGui::SameLine();
    if (ui::Button("Cancel", ImVec2(96, 32)) || ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        pendingDiscardAction_ = PendingDiscardAction::None;
        pendingDiscardPath_.clear();
        continueAfterSave_ = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void App::showImportDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"Media files", "mp4;mov;mkv;webm;avi;mp3;wav;aac;flac;ogg;png;jpg;jpeg;bmp"},
        {"All files", "*"},
    };
    SDL_ShowOpenFileDialog(
        [](void* userdata, const char* const* filelist, int /*filter*/) {
            if (!filelist) return;
            auto* self = static_cast<App*>(userdata);
            std::lock_guard<std::mutex> lock(self->dialogMutex_);
            for (const char* const* p = filelist; *p; ++p) {
                self->pendingImports_.emplace_back(*p);
            }
        },
        this, window_, filters, 2, nullptr, true);
}

void App::showImportSubtitlesDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"SubRip Subtitles (*.srt)", "srt"},
        {"All files", "*"},
    };
    SDL_ShowOpenFileDialog(
        [](void* userdata, const char* const* filelist, int /*filter*/) {
            if (!filelist) return;
            auto* self = static_cast<App*>(userdata);
            std::lock_guard<std::mutex> lock(self->dialogMutex_);
            for (const char* const* p = filelist; *p; ++p) {
                self->pendingSubtitles_.emplace_back(*p);
            }
        },
        this, window_, filters, 2, nullptr, false);
}

void App::showOpenProjectDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"VCut Project (*.vcut)", "vcut"},
        {"All files", "*"},
    };
    SDL_ShowOpenFileDialog(
        [](void* userdata, const char* const* filelist, int /*filter*/) {
            if (!filelist || !filelist[0]) return;
            auto* self = static_cast<App*>(userdata);
            std::lock_guard<std::mutex> lock(self->dialogMutex_);
            self->pendingOpenProject_ = filelist[0];
        },
        this, window_, filters, 2, nullptr, false);
}

void App::showSaveProjectDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"VCut Project (*.vcut)", "vcut"},
    };
    SDL_ShowSaveFileDialog(
        [](void* userdata, const char* const* filelist, int /*filter*/) {
            auto* self = static_cast<App*>(userdata);
            if (!filelist || !filelist[0]) {
                std::lock_guard<std::mutex> lock(self->dialogMutex_);
                self->pendingSaveCanceled_ = true;
                return;
            }
            std::string p = filelist[0];
            if (pathFromUtf8(p).extension().empty()) p += ".vcut";
            std::lock_guard<std::mutex> lock(self->dialogMutex_);
            self->pendingSaveProject_ = std::move(p);
        },
        this, window_, filters, 1, "project.vcut");
}

void App::showBrowseExportDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"MP4 Video (*.mp4)", "mp4"},
    };
    SDL_ShowSaveFileDialog(
        [](void* userdata, const char* const* filelist, int /*filter*/) {
            if (!filelist || !filelist[0]) return;
            auto* self = static_cast<App*>(userdata);
            std::string p = filelist[0];
            if (pathFromUtf8(p).extension().empty()) p += ".mp4";
            std::lock_guard<std::mutex> lock(self->dialogMutex_);
            self->pendingExportPath_ = std::move(p);
        },
        this, window_, filters, 1, exportDialog_.outputPath);
}

void App::showBrowseUiFontDialog(bool isBold) {
    static const SDL_DialogFileFilter filters[] = {
        {"Font files (*.ttf, *.otf, *.ttc)", "ttf;otf;ttc"},
        {"All files", "*"},
    };
    if (isBold) {
        SDL_ShowOpenFileDialog(
            [](void* userdata, const char* const* filelist, int /*filter*/) {
                if (!filelist || !filelist[0]) return;
                auto* self = static_cast<App*>(userdata);
                std::lock_guard<std::mutex> lock(self->dialogMutex_);
                self->pendingBoldFontPath_ = filelist[0];
            },
            this, window_, filters, 2, nullptr, false);
    } else {
        SDL_ShowOpenFileDialog(
            [](void* userdata, const char* const* filelist, int /*filter*/) {
                if (!filelist || !filelist[0]) return;
                auto* self = static_cast<App*>(userdata);
                std::lock_guard<std::mutex> lock(self->dialogMutex_);
                self->pendingRegularFontPath_ = filelist[0];
            },
            this, window_, filters, 2, nullptr, false);
    }
}

void App::showBrowseDefaultExportDirDialog() {
    SDL_ShowOpenFolderDialog(
        [](void* userdata, const char* const* filelist, int /*filter*/) {
            if (!filelist || !filelist[0]) return;
            auto* self = static_cast<App*>(userdata);
            std::lock_guard<std::mutex> lock(self->dialogMutex_);
            self->pendingDefaultExportDir_ = filelist[0];
        },
        this, window_, nullptr, false);
}

void App::showBrowseWhisperModelDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"Whisper GGML Model (*.bin)", "bin"},
        {"All files", "*"},
    };
    SDL_ShowOpenFileDialog(
        [](void* userdata, const char* const* filelist, int /*filter*/) {
            if (!filelist || !filelist[0]) return;
            auto* self = static_cast<App*>(userdata);
            std::lock_guard<std::mutex> lock(self->dialogMutex_);
            self->pendingWhisperModelPath_ = filelist[0];
        },
        this, window_, filters, 2, nullptr, false);
}

void App::showBrowseSaveSrtDialog() {
    static const SDL_DialogFileFilter filters[] = {
        {"SubRip Subtitles (*.srt)", "srt"},
    };
    SDL_ShowSaveFileDialog(
        [](void* userdata, const char* const* filelist, int /*filter*/) {
            if (!filelist || !filelist[0]) return;
            auto* self = static_cast<App*>(userdata);
            std::string p = filelist[0];
            if (pathFromUtf8(p).extension().empty()) p += ".srt";
            std::lock_guard<std::mutex> lock(self->dialogMutex_);
            self->pendingSaveSrtPath_ = std::move(p);
        },
        this, window_, filters, 1, "captions.srt");
}

void App::processPendingDialogResults() {
    std::vector<std::string> imports;
    std::vector<std::string> subtitles;
    std::string openPath;
    std::string savePath;
    bool saveCanceled = false;
    std::string exportPath;
    std::string regFontPath;
    std::string boldFontPath;
    std::string exportDir;
    std::string whisperModel;
    std::string saveSrtPath;
    {
        std::lock_guard<std::mutex> lock(dialogMutex_);
        imports.swap(pendingImports_);
        subtitles.swap(pendingSubtitles_);
        openPath.swap(pendingOpenProject_);
        savePath.swap(pendingSaveProject_);
        saveCanceled = pendingSaveCanceled_;
        pendingSaveCanceled_ = false;
        exportPath.swap(pendingExportPath_);
        regFontPath.swap(pendingRegularFontPath_);
        boldFontPath.swap(pendingBoldFontPath_);
        exportDir.swap(pendingDefaultExportDir_);
        whisperModel.swap(pendingWhisperModelPath_);
        saveSrtPath.swap(pendingSaveSrtPath_);
    }
    for (const auto& f : imports) {
        if (pathFromUtf8(f).extension() == ".srt")
            importSubtitlesFile(f);
        else
            importFile(f);
    }
    for (const auto& s : subtitles) importSubtitlesFile(s);
    if (!openPath.empty()) openProjectFile(openPath);
    if (!savePath.empty()) {
        if (saveProjectFile(savePath) && continueAfterSave_) {
            executePendingDiscardAction();
        } else if (continueAfterSave_) {
            continueAfterSave_ = false;
        }
    }
    if (saveCanceled) {
        pendingDiscardAction_ = PendingDiscardAction::None;
        pendingDiscardPath_.clear();
        continueAfterSave_ = false;
    }
    if (!exportPath.empty()) {
        std::snprintf(exportDialog_.outputPath, sizeof exportDialog_.outputPath, "%s",
                      exportPath.c_str());
    }
    if (!regFontPath.empty()) {
        settings_.uiRegularFont = UiFontFamily::Custom;
        settings_.customRegularFontPath = regFontPath;
        settingsDialog_.draft.uiRegularFont = UiFontFamily::Custom;
        settingsDialog_.draft.customRegularFontPath = regFontPath;
        fontsDirty_ = true;
    }
    if (!boldFontPath.empty()) {
        settings_.uiBoldFont = UiFontFamily::Custom;
        settings_.customBoldFontPath = boldFontPath;
        settingsDialog_.draft.uiBoldFont = UiFontFamily::Custom;
        settingsDialog_.draft.customBoldFontPath = boldFontPath;
        fontsDirty_ = true;
    }
    if (!exportDir.empty()) {
        settings_.defaultExportDir = exportDir;
        settingsDialog_.draft.defaultExportDir = exportDir;
    }
    if (!whisperModel.empty()) {
        std::snprintf(autoCaptionsDialog_.customModelPath,
                      sizeof autoCaptionsDialog_.customModelPath, "%s", whisperModel.c_str());
        settings_.whisperModelPath = whisperModel;
    }
    if (!saveSrtPath.empty()) {
        std::string srtErr;
        if (ops::exportCaptionsToSrt(autoCaptionsDialog_.reviewedSegments, saveSrtPath, &srtErr)) {
            autoCaptionsDialog_.statusBanner = "Exported captions: " + saveSrtPath;
            statusMessage_ = "Saved " + saveSrtPath;
        } else {
            autoCaptionsDialog_.statusBanner = "SRT export failed: " + srtErr;
        }
    }
}

void App::drawMainMenuBar() {
    if (!ImGui::BeginMainMenuBar()) return;

    if (ImGui::BeginMenu("File")) {
        if (ImGui::MenuItem("New Project", "Ctrl+N")) {
            requestWithUnsavedCheck(PendingDiscardAction::NewProject);
        }
        if (ImGui::MenuItem("Open Project...", "Ctrl+O")) {
            requestWithUnsavedCheck(PendingDiscardAction::OpenProjectDialog);
        }
        if (ImGui::MenuItem("Save Project", "Ctrl+S")) {
            if (editor_.path().empty())
                showSaveProjectDialog();
            else
                saveProjectFile(editor_.path());
        }
        if (ImGui::MenuItem("Save Project As...")) showSaveProjectDialog();
        ImGui::Separator();
        if (ImGui::MenuItem("Import Media...", "Ctrl+I")) showImportDialog();
        if (ImGui::MenuItem("Import Subtitles (.srt)...")) showImportSubtitlesDialog();
        if (ImGui::MenuItem("Export MP4...", "Ctrl+E")) {
            playback_.pause();
            exportDialog_.open = true;
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Exit")) {
            requestWithUnsavedCheck(PendingDiscardAction::ExitApp);
        }
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Edit")) {
        if (ImGui::MenuItem("Undo", "Ctrl+Z", false, editor_.canUndo())) editor_.undo();
        if (ImGui::MenuItem("Redo", "Ctrl+Y", false, editor_.canRedo())) editor_.redo();
        ImGui::Separator();
        if (ImGui::MenuItem("Select All Clips", "Ctrl+A", false,
                            editor_.project().duration() > 0 ||
                                !editor_.project().tracks.empty())) {
            selectAllClips(editor_);
        }
        const bool hasSel = !editor_.selectedClips().empty();
        if (ImGui::MenuItem("Copy Selected", "Ctrl+C", false, hasSel)) {
            const int n = copySelectedClips(editor_, timelineView_);
            if (n > 0) {
                statusMessage_ = n == 1 ? "Copied clip" : ("Copied " + std::to_string(n) + " clips");
            }
        }
        if (ImGui::MenuItem("Paste Clips", "Ctrl+V", false, !timelineView_.clipboard.empty())) {
            pasteClipboardClips(editor_, timelineView_, playback_.playhead());
        }
        if (ImGui::MenuItem("Duplicate Selected", "Ctrl+D", false, hasSel)) {
            duplicateSelectedClips(editor_);
        }
        if (ImGui::MenuItem("Split at Playhead", "S")) {
            splitSelectedClipsAt(editor_, playback_.playhead());
        }
        if (ImGui::MenuItem("Delete Selected", "Del", false, hasSel)) {
            deleteSelectedClips(editor_, false);
        }
        if (ImGui::MenuItem("Ripple Delete Selected", "Shift+Del", false, hasSel)) {
            deleteSelectedClips(editor_, true);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Auto Captions (Whisper AI)...")) {
            autoCaptionsDialog_.preferredClipId = editor_.selectedClip();
            autoCaptionsDialog_.open = true;
        }
        if (ImGui::MenuItem("Settings...", "Ctrl+,")) settingsDialog_.open = true;
        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("Playback")) {
        if (ImGui::MenuItem(playback_.isPlaying() ? "Pause" : "Play", "Space"))
            playback_.togglePlay();
        if (ImGui::MenuItem("Shuttle Reverse (-1x/-2x/-4x)", "J")) playback_.shuttleBackward();
        if (ImGui::MenuItem("Pause / Stop Shuttle", "K")) playback_.pause();
        if (ImGui::MenuItem("Shuttle Forward (1x/2x/4x)", "L")) playback_.shuttleForward();
        ImGui::Separator();
        if (ImGui::MenuItem("Step Back 1 Frame", "Left"))
            playback_.stepFrames(editor_.project(), -1);
        if (ImGui::MenuItem("Step Forward 1 Frame", "Right"))
            playback_.stepFrames(editor_.project(), 1);
        if (ImGui::MenuItem("Jump to Start", "Home")) playback_.seek(0);
        ImGui::EndMenu();
    }

    ImGui::Separator();
    if (ui::PrimaryButton("Export MP4", ImVec2(102, 22))) {
        playback_.pause();
        exportDialog_.open = true;
    }
    ImGui::SameLine();
    if (ui::Button("Settings", ImVec2(76, 22))) {
        settingsDialog_.open = true;
    }
    ImGui::SameLine();
    ImGui::TextDisabled("|  %s%s  |  %s",
                        editor_.path().empty() ? "Untitled.vcut" : editor_.path().c_str(),
                        editor_.dirty() ? " *" : "", statusMessage_.c_str());

    ImGui::EndMainMenuBar();
}

void App::handleShortcuts() {
    ImGuiIO& io = ImGui::GetIO();
    if (io.WantTextInput) return;

    const bool ctrl = io.KeyCtrl;
    const bool shift = io.KeyShift;
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Comma)) settingsDialog_.open = true;
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_N)) {
        requestWithUnsavedCheck(PendingDiscardAction::NewProject);
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Z)) editor_.undo();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Y)) editor_.redo();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_O)) {
        requestWithUnsavedCheck(PendingDiscardAction::OpenProjectDialog);
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S)) {
        if (editor_.path().empty())
            showSaveProjectDialog();
        else
            saveProjectFile(editor_.path());
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_I)) showImportDialog();
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_E)) {
        playback_.pause();
        exportDialog_.open = true;
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_A)) {
        selectAllClips(editor_);
    }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Escape) && !editor_.selectedClips().empty()) {
        editor_.clearSelection();
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_C) && !editor_.selectedClips().empty()) {
        const int n = copySelectedClips(editor_, timelineView_);
        if (n > 0) {
            statusMessage_ = n == 1 ? "Copied clip" : ("Copied " + std::to_string(n) + " clips");
        }
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_V) && !timelineView_.clipboard.empty()) {
        pasteClipboardClips(editor_, timelineView_, playback_.playhead());
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_D) && !editor_.selectedClips().empty()) {
        duplicateSelectedClips(editor_);
    }

    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Space)) playback_.togglePlay();
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_J)) playback_.shuttleBackward();
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_K)) playback_.pause();
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_L)) playback_.shuttleForward();
    if ((!ctrl && ImGui::IsKeyPressed(ImGuiKey_S)) || (ctrl && ImGui::IsKeyPressed(ImGuiKey_B))) {
        splitSelectedClipsAt(editor_, playback_.playhead());
    }
    if (!ctrl &&
        (ImGui::IsKeyPressed(ImGuiKey_Delete) || ImGui::IsKeyPressed(ImGuiKey_Backspace)) &&
        !editor_.selectedClips().empty()) {
        deleteSelectedClips(editor_, shift);
    }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_LeftArrow))
        playback_.stepFrames(editor_.project(), -1);
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_RightArrow))
        playback_.stepFrames(editor_.project(), 1);
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_Home)) {
        playback_.seek(0);
        timelineView_.scrollX = 0.0f;
    }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_H)) {
        timelineView_.tool =
            timelineView_.tool == TimelineTool::Hand ? TimelineTool::Select : TimelineTool::Hand;
    }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_C)) {
        timelineView_.tool =
            timelineView_.tool == TimelineTool::Razor ? TimelineTool::Select : TimelineTool::Razor;
    }
    if (!ctrl && ImGui::IsKeyPressed(ImGuiKey_V)) {
        timelineView_.tool = TimelineTool::Select;
    }
}

int App::run(int maxFrames) {
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO)) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, 0);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

    const SDL_DisplayID displayId = SDL_GetPrimaryDisplay();
    float scale = SDL_GetDisplayContentScale(displayId);
    if (scale <= 0.0f) scale = 1.0f;
    displayScale_ = scale;

    settings_ = loadUserSettings();
    appliedSettings_ = settings_;
    if (editor_.path().empty() && editor_.project().assets.empty() &&
        editor_.project().duration() == 0) {
        editor_.reset(makeConfiguredProject(), "");
    }
    timelineView_.snapEnabled = settings_.timelineSnapByDefault;
    applyExportDefaultsFromSettings();

    int winW = 1280;
    int winH = 720;
    SDL_Rect usable{};
    if (SDL_GetDisplayUsableBounds(displayId, &usable) && usable.w > 0 && usable.h > 0) {
        winW = std::min(winW, static_cast<int>(usable.w * 0.88f));
        winH = std::min(winH, static_cast<int>(usable.h * 0.82f));
    }

    const SDL_WindowFlags winFlags =
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    window_ = SDL_CreateWindow("VCut - Video Editor", winW, winH, winFlags);
    if (!window_) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);

    // Set runtime window icon from icon.ico if available
    {
        std::vector<std::uint8_t> iconRgba;
        if (makeThumbnail("icon.ico", 0, 64, 64, iconRgba)) {
            if (SDL_Surface* surf = SDL_CreateSurfaceFrom(
                    64, 64, SDL_PIXELFORMAT_RGBA32, iconRgba.data(), 64 * 4)) {
                SDL_SetWindowIcon(window_, surf);
                SDL_DestroySurface(surf);
            }
        }
    }

    SDL_GLContext glCtx = SDL_GL_CreateContext(window_);
    if (!glCtx) {
        std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(window_);
        SDL_Quit();
        return 1;
    }
    SDL_GL_MakeCurrent(window_, glCtx);
    SDL_GL_SetSwapInterval(1);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;

    reloadFonts();
    applyTheme();

    ImGui_ImplSDL3_InitForOpenGL(window_, glCtx);
    ImGui_ImplOpenGL3_Init("#version 150");

    playback_.initAudio(editor_.project().settings.sampleRate);

    UiCallbacks callbacks;
    callbacks.onImportMedia = [this]() { showImportDialog(); };
    callbacks.onImportSubtitles = [this]() { showImportSubtitlesDialog(); };
    callbacks.onOpenExportDialog = [this]() {
        playback_.pause();
        exportDialog_.open = true;
    };
    callbacks.onBrowseExportPath = [this]() { showBrowseExportDialog(); };
    callbacks.onOpenSettingsDialog = [this]() { settingsDialog_.open = true; };
    callbacks.onBrowseUiFont = [this](bool isBold) { showBrowseUiFontDialog(isBold); };
    callbacks.onBrowseDefaultExportDir = [this]() { showBrowseDefaultExportDirDialog(); };
    callbacks.onOpenAutoCaptions = [this](int preferredClipId) {
        playback_.pause();
        autoCaptionsDialog_.preferredClipId = preferredClipId;
        autoCaptionsDialog_.open = true;
    };
    callbacks.onBrowseWhisperModel = [this]() { showBrowseWhisperModelDialog(); };
    callbacks.onBrowseSaveSrt = [this]() { showBrowseSaveSrtDialog(); };

    const std::string settingsPath = defaultSettingsPath();
    const std::string modelsDir = defaultModelsDir();
    int frameCount = 0;
    while (!quitRequested_) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            ImGui_ImplSDL3_ProcessEvent(&ev);
            if (ev.type == SDL_EVENT_QUIT ||
                (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                 ev.window.windowID == SDL_GetWindowID(window_))) {
                if (maxFrames > 0)
                    quitRequested_ = true;
                else
                    requestWithUnsavedCheck(PendingDiscardAction::ExitApp);
            }
            if (ev.type == SDL_EVENT_DROP_FILE && ev.drop.data) {
                const std::string dropped = ev.drop.data;
                const auto ext = pathFromUtf8(dropped).extension();
                if (ext == ".vcut")
                    requestWithUnsavedCheck(PendingDiscardAction::OpenProjectPath, dropped);
                else if (ext == ".srt")
                    importSubtitlesFile(dropped);
                else
                    importFile(dropped);
            }
        }

        {
            const std::string projLabel =
                editor_.path().empty()
                    ? "Untitled.vcut"
                    : pathToUtf8(pathFromUtf8(editor_.path()).filename());
            const std::string title =
                "VCut - " + projLabel + (editor_.dirty() ? " *" : "");
            if (title != lastWindowTitle_) {
                SDL_SetWindowTitle(window_, title.c_str());
                lastWindowTitle_ = title;
            }
        }

        processPendingDialogResults();

        if (fontsDirty_) {
            reloadFonts();
            fontsDirty_ = false;
            uiDirty_ = true;
        }
        if (uiDirty_) {
            applyTheme();
            uiDirty_ = false;
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplSDL3_NewFrame();
        ImGui::NewFrame();

        handleShortcuts();
        drawMainMenuBar();

        const ImGuiID dockspaceId = ImGui::DockSpaceOverViewport(0, ImGui::GetMainViewport());
        if (!layoutInitialized_) {
            layoutInitialized_ = true;
            buildDefaultDockLayout(dockspaceId);
        }

        const ProjectSettings& ps = editor_.project().settings;
        const auto [previewW, previewH] = computePreviewRenderSize(ps.width, ps.height);
        if (playback_.updateFrame(editor_.project(), editor_.version(), previewW, previewH,
                                  io.DeltaTime)) {
            previewTex_.upload(playback_.frameWidth(), playback_.frameHeight(),
                               playback_.frameRgba().data());
        }

        drawMediaBinPanel(editor_, playback_, thumbs_, shapedText_, settings_, callbacks);
        drawPreviewPanel(editor_, playback_, timelineView_, previewTex_);
        drawInspectorPanel(editor_, playback_, timelineView_, shapedText_, callbacks);
        drawTimelinePanel(editor_, playback_, timelineView_, waveforms_, shapedText_, settings_,
                          callbacks);
        drawExportDialog(editor_.project(), exportDialog_, exportJob_, callbacks);
        drawUnsavedChangesDialog();

        bool captionsSaveSettings = false;
        drawAutoCaptionsDialog(editor_, playback_, shapedText_, captionPreviewComp_,
                               captionPreviewTex_, autoCaptionsDialog_, transcribeJob_,
                               modelDownloadJob_, settings_, modelsDir, callbacks,
                               captionsSaveSettings);
        if (captionsSaveSettings) {
            appliedSettings_ = settings_;
            std::string err;
            saveUserSettings(settings_, settingsPath, &err);
        }

        bool settingsChanged = false;
        bool settingsSaveRequested = false;
        drawSettingsDialog(settingsDialog_, settings_, settingsPath, callbacks, settingsChanged,
                           settingsSaveRequested);
        if (settingsChanged) {
            if (fontNeedsAtlasRebuild(appliedSettings_, settings_)) fontsDirty_ = true;
            uiDirty_ = true;
            appliedSettings_ = settings_;
        }
        if (settingsSaveRequested) {
            std::string err;
            if (saveUserSettings(settings_, settingsPath, &err)) {
                applyExportDefaultsFromSettings();
                statusMessage_ = "Saved user settings";
            } else {
                statusMessage_ = "Settings save failed: " + err;
            }
        }

        if (maxFrames == 0 && settings_.autoSaveEnabled && editor_.dirty()) {
            autoSaveTimerSec_ += static_cast<double>(io.DeltaTime);
            if (autoSaveTimerSec_ >= static_cast<double>(settings_.autoSaveIntervalSec)) {
                autoSaveTimerSec_ = 0.0;
                std::string autoErr;
                if (saveProject(editor_.project(), autoSaveProjectPath(), &autoErr)) {
                    statusMessage_ = "Auto-saved backup";
                }
            }
        } else if (!editor_.dirty()) {
            autoSaveTimerSec_ = 0.0;
        }

        ImGui::Render();
        glViewport(0, 0, static_cast<int>(io.DisplaySize.x), static_cast<int>(io.DisplaySize.y));
        const ImVec4 bg = ui::theme().clearColor;
        glClearColor(bg.x, bg.y, bg.z, bg.w);
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
        SDL_GL_SwapWindow(window_);

        if (maxFrames > 0 && ++frameCount >= maxFrames) {
            quitRequested_ = true;
        }
    }

    exportJob_.cancel();
    exportJob_.wait();
    transcribeJob_.cancel();
    transcribeJob_.wait();
    modelDownloadJob_.cancel();
    modelDownloadJob_.wait();
    playback_.shutdownAudio();
    thumbs_.clear();
    shapedText_.clear();
    previewTex_.reset();
    captionPreviewTex_.reset();
    captionPreviewComp_.clear();

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplSDL3_Shutdown();
    ImGui::DestroyContext();

    SDL_GL_DestroyContext(glCtx);
    SDL_DestroyWindow(window_);
    SDL_Quit();
    return 0;
}

}  // namespace vcut
