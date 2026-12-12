#pragma once

#include <functional>
#include <optional>
#include <string>

#include "core/Editor.hpp"
#include "core/UserSettings.hpp"
#include "engine/Compositor.hpp"
#include "engine/PlaybackEngine.hpp"
#include "export/Exporter.hpp"
#include "media/Transcriber.hpp"
#include "media/Waveform.hpp"
#include "ui/Texture.hpp"

namespace vcut {

struct UiCallbacks {
    std::function<void()> onImportMedia;
    std::function<void()> onImportSubtitles;
    std::function<void()> onOpenExportDialog;
    std::function<void()> onBrowseExportPath;
    std::function<void()> onOpenSettingsDialog;
    std::function<void(bool isBold)> onBrowseUiFont;
    std::function<void()> onBrowseDefaultExportDir;
    std::function<void(int preferredClipId)> onOpenAutoCaptions;
    std::function<void()> onBrowseWhisperModel;
    std::function<void()> onBrowseSaveSrt;
};

enum class TimelineTool { Select, Razor, Hand };

struct TimelineViewState {
    float pixelsPerSecond = 80.0f;
    float scrollX = 0.0f;  // horizontal pan offset in pixels
    float scrollY = 0.0f;  // vertical pan offset in pixels
    bool snapEnabled = true;
    TimelineTool tool = TimelineTool::Select;
    bool autoFollow = true;  // auto-pan to keep playhead in view while playing

    enum class DragKind { None, MoveClip, TrimLeft, TrimRight, Scrub, Pan, Scrollbar, BoxSelect };
    DragKind dragKind = DragKind::None;
    int dragClipId = 0;
    std::vector<int> dragClipIds;
    int dragOriginTrackId = 0;
    Time dragOriginStart = 0;
    Time dragOriginEnd = 0;
    Time dragGrabOffset = 0;  // pointer time minus clip start when grab began
    float dragStartMouseX = 0.0f;
    float dragStartMouseY = 0.0f;
    float dragStartScrollX = 0.0f;
    float dragStartScrollY = 0.0f;
    bool panMoved = false;
    bool clipDragMoved = false;
    bool boxMoved = false;
    bool boxAdditive = false;
    std::vector<int> boxBaseSelection;
    Time snapLineTime = -1;

    // Interactive Preview canvas transform drag state
    enum class PreviewDragKind { None, Move, Scale };
    PreviewDragKind previewDragKind = PreviewDragKind::None;
    int previewDragClipId = 0;
    float previewStartMouseX = 0.0f;
    float previewStartMouseY = 0.0f;
    float previewOrigPosX = 0.0f;
    float previewOrigPosY = 0.0f;
    float previewOrigScale = 1.0f;

    struct ClipboardItem {
        int trackId = 0;
        Clip clip;
    };
    std::vector<ClipboardItem> clipboard;

    struct ShapedTextInputState {
        int clipId = 0;
        std::size_t cursor = 0;
        std::size_t selAnchor = 0;
        float preferredX = -1.0f;
        float scrollX = 0.0f;
        float scrollY = 0.0f;
        float cursorAnim = 0.0f;
        bool dragging = false;
    };
    ShapedTextInputState textInput;
};

struct ExportDialogState {
    bool open = false;
    // Aspect: 0=Match Project, 1=16:9, 2=9:16, 3=1:1, 4=4:5, 5=4:3, 6=3:4, 7=21:9, 8=Custom
    int aspectPreset = 0;
    // Resolution tier (when aspectPreset != Custom):
    // 0=4K (2160p), 1=1440p QHD, 2=1080p FHD, 3=720p HD, 4=480p SD, 5=Project Native Size
    int resolutionPreset = 2;
    // Cross-aspect framing (used when export aspect != project aspect):
    // 0=FitCanvas (Letterbox), 1=FillCanvas (Crop/Cover), 2=ReflowLayers
    int framingPreset = 0;
    float framingPanX = 0.0f;
    float framingPanY = 0.0f;
    int customWidth = 1920;
    int customHeight = 1080;
    int fpsPreset = 1;      // 0 = 24, 1 = 30, 2 = 60
    int qualityPreset = 1;  // 0 = High (CRF 18), 1 = Balanced (CRF 21), 2 = Compact (CRF 25)
    int encoderPreset = 0;  // 0 = Auto GPU (-> CPU fallback), 1 = CPU libx264, 2 = NVENC, 3 = AMF, 4 = QSV
    char outputPath[512] = "output.mp4";
};

struct SettingsDialogState {
    bool open = false;
    bool initializedDraft = false;
    UserSettings draft;
    UserSettings backup;
};

struct AutoCaptionsDialogState {
    bool open = false;
    bool initialized = false;
    int preferredClipId = 0;
    int scope = 0;  // 0 = Entire Timeline, 1 = Selected Clip
    int targetClipId = 0;
    int modelPreset = 1;
    char customModelPath[512] = "";
    int langIdx = 0;
    bool translateToEnglish = false;
    bool useGpu = true;
    int stylePreset = 1;
    TextOverlay captionStyle;
    float posY = 0.34f;
    int maxCharsPerCaption = 32;
    bool replaceExistingTrack = true;
    bool autoApplyWhenDone = true;
    bool appliedCurrentResult = true;
    bool previewUseVideoFrame = true;
    bool draggingPreviewPosY = false;
    std::string previewSampleText = "Welcome to VCut!  Auto Captions";
    TimelineViewState::ShapedTextInputState sampleEditState;
    std::vector<std::uint8_t> previewRgba;
    std::uint64_t lastPreviewHash = 0;
    int previewW = 0;
    int previewH = 0;
    int selectedSegIdx = -1;
    TimelineViewState::ShapedTextInputState segEditState;
    std::string statusBanner;
    std::vector<CaptionSegment> reviewedSegments;
};

void drawMediaBinPanel(Editor& editor, PlaybackEngine& playback, ThumbnailCache& thumbs,
                       ShapedTextCache& shapedText, const UserSettings& settings,
                       const UiCallbacks& cb);
void drawPreviewPanel(Editor& editor, PlaybackEngine& playback, TimelineViewState& view,
                      GlTexture& previewTex);
void drawInspectorPanel(Editor& editor, PlaybackEngine& playback, TimelineViewState& view,
                        ShapedTextCache& shapedText, const UiCallbacks& cb);
void drawTimelinePanel(Editor& editor, PlaybackEngine& playback, TimelineViewState& view,
                       WaveformCache& waveforms, ShapedTextCache& shapedText,
                       const UserSettings& settings, const UiCallbacks& cb);
void drawExportDialog(const Project& project, ExportDialogState& state, ExportJob& job,
                      const UiCallbacks& cb);
void drawSettingsDialog(SettingsDialogState& state, UserSettings& activeSettings,
                        const std::string& settingsPath, const UiCallbacks& cb, bool& outChanged,
                        bool& outSaveRequested);
void drawAutoCaptionsDialog(Editor& editor, PlaybackEngine& playback, ShapedTextCache& shapedText,
                            Compositor& captionComp, GlTexture& captionTex,
                            AutoCaptionsDialogState& state, TranscribeJob& job,
                            ModelDownloadJob& downloader, UserSettings& settings,
                            const std::string& modelsDir, const UiCallbacks& cb,
                            bool& outSaveSettingsRequested);

// Shared multi-clip editing helpers used by menus, shortcuts, Inspector, and Timeline.
void selectAllClips(Editor& editor);
int copySelectedClips(const Editor& editor, TimelineViewState& view);
int pasteClipboardClips(Editor& editor, const TimelineViewState& view, Time at);
int duplicateSelectedClips(Editor& editor);
int deleteSelectedClips(Editor& editor, bool ripple);
int splitSelectedClipsAt(Editor& editor, Time t);

}  // namespace vcut
