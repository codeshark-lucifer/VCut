#pragma once

#include <mutex>
#include <string>
#include <vector>

#include "core/Editor.hpp"
#include "core/UserSettings.hpp"
#include "engine/Compositor.hpp"
#include "engine/PlaybackEngine.hpp"
#include "export/Exporter.hpp"
#include "media/Transcriber.hpp"
#include "media/Waveform.hpp"
#include "ui/Panels.hpp"
#include "ui/Texture.hpp"

struct SDL_Window;

namespace vcut {

class App {
public:
    App() = default;
    ~App() = default;

    // If maxFrames > 0, runs that many frames and exits (used for smoke tests).
    int run(int maxFrames = 0);

    bool importFile(const std::string& path);
    bool importSubtitlesFile(const std::string& path);
    bool openProjectFile(const std::string& path);
    bool saveProjectFile(const std::string& path);

private:
    enum class PendingDiscardAction { None, ExitApp, NewProject, OpenProjectDialog, OpenProjectPath };

    void applyTheme();
    void reloadFonts();
    void applyExportDefaultsFromSettings();
    Project makeConfiguredProject() const;
    void requestWithUnsavedCheck(PendingDiscardAction action, std::string openPath = {});
    void executePendingDiscardAction();
    void drawUnsavedChangesDialog();
    void buildDefaultDockLayout(unsigned int dockspaceId);
    void drawMainMenuBar();
    void handleShortcuts();
    void processPendingDialogResults();

    void showImportDialog();
    void showImportSubtitlesDialog();
    void showOpenProjectDialog();
    void showSaveProjectDialog();
    void showBrowseExportDialog();
    void showBrowseUiFontDialog(bool isBold);
    void showBrowseDefaultExportDirDialog();
    void showBrowseWhisperModelDialog();
    void showBrowseSaveSrtDialog();

    SDL_Window* window_ = nullptr;
    Editor editor_;
    PlaybackEngine playback_;
    GlTexture previewTex_;
    ThumbnailCache thumbs_;
    ShapedTextCache shapedText_;
    WaveformCache waveforms_;
    TimelineViewState timelineView_;
    ExportDialogState exportDialog_;
    ExportJob exportJob_;
    SettingsDialogState settingsDialog_;
    AutoCaptionsDialogState autoCaptionsDialog_;
    Compositor captionPreviewComp_;
    GlTexture captionPreviewTex_;
    TranscribeJob transcribeJob_;
    ModelDownloadJob modelDownloadJob_;

    UserSettings settings_;
    UserSettings appliedSettings_;
    bool uiDirty_ = false;
    bool fontsDirty_ = false;
    float displayScale_ = 1.0f;
    double autoSaveTimerSec_ = 0.0;

    bool layoutInitialized_ = false;
    bool quitRequested_ = false;
    bool unsavedPromptOpen_ = false;
    bool continueAfterSave_ = false;
    bool pendingSaveCanceled_ = false;
    PendingDiscardAction pendingDiscardAction_ = PendingDiscardAction::None;
    std::string pendingDiscardPath_;
    std::string lastWindowTitle_;
    std::string statusMessage_ = "Ready";

    std::mutex dialogMutex_;
    std::vector<std::string> pendingImports_;
    std::vector<std::string> pendingSubtitles_;
    std::string pendingOpenProject_;
    std::string pendingSaveProject_;
    std::string pendingExportPath_;
    std::string pendingRegularFontPath_;
    std::string pendingBoldFontPath_;
    std::string pendingDefaultExportDir_;
    std::string pendingWhisperModelPath_;
    std::string pendingSaveSrtPath_;
};

}  // namespace vcut
