#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>

#include "core/Editor.hpp"
#include "core/TimelineOps.hpp"
#include "core/UserSettings.hpp"
#include "io/ProjectSerializer.hpp"
#include "io/SettingsSerializer.hpp"

using namespace vcut;

#define VCUT_CHECK(cond)                                                                         \
    do {                                                                                         \
        if (!(cond)) {                                                                           \
            std::fprintf(stderr, "Check failed (%s:%d): %s\n", __FILE__, __LINE__, #cond);       \
            std::abort();                                                                        \
        }                                                                                        \
    } while (0)

int main() {
    Editor ed;
    MediaAsset videoAsset;
    videoAsset.path = "sample.mp4";
    videoAsset.name = "sample.mp4";
    videoAsset.type = MediaType::Video;
    videoAsset.duration = 10 * kSecond;
    videoAsset.width = 1920;
    videoAsset.height = 1080;
    videoAsset.fps = 30.0;
    videoAsset.hasVideo = true;
    videoAsset.hasAudio = true;

    int assetId = 0;
    int clip1 = 0;
    ed.edit([&](Project& p) {
        videoAsset.id = p.newId();
        assetId = videoAsset.id;
        p.assets.push_back(videoAsset);
        clip1 = ops::appendClip(p, assetId);
        return clip1 != 0;
    });
    VCUT_CHECK(clip1 != 0);
    VCUT_CHECK(ed.project().duration() == 10 * kSecond);

    // Split at 4s -> two clips: [0, 4s) and [4s, 10s)
    int clip2 = 0;
    ed.edit([&](Project& p) {
        clip2 = ops::splitClip(p, clip1, 4 * kSecond);
        return clip2 != 0;
    });
    VCUT_CHECK(clip2 != 0);
    const Clip* c1 = ops::findClip(ed.project(), clip1);
    const Clip* c2 = ops::findClip(ed.project(), clip2);
    VCUT_CHECK(c1 && c2);
    VCUT_CHECK(c1->start == 0 && c1->duration() == 4 * kSecond);
    VCUT_CHECK(c2->start == 4 * kSecond && c2->in == 4 * kSecond && c2->out == 10 * kSecond);

    // Trim right of first clip to 3s
    VCUT_CHECK(ed.edit([&](Project& p) { return ops::trimRight(p, clip1, 3 * kSecond); }));
    c1 = ops::findClip(ed.project(), clip1);
    VCUT_CHECK(c1 && c1->duration() == 3 * kSecond);

    // Test snapClipMove (snapping left edge to c1->end() == 3s)
    Time snapLine = -1;
    const Time snappedStart = ops::snapClipMove(ed.project(), 3 * kSecond + 50'000, c2->duration(),
                                                200'000, 0, clip2, &snapLine);
    VCUT_CHECK(snappedStart == 3 * kSecond);
    VCUT_CHECK(snapLine == 3 * kSecond);

    // Move second clip to 3s (snapping gap shut)
    const Track* tr = nullptr;
    ops::findClip(ed.project(), clip2, &tr);
    VCUT_CHECK(tr);
    const int trackId = tr->id;
    VCUT_CHECK(ed.edit([&](Project& p) { return ops::moveClip(p, clip2, trackId, 3 * kSecond); }));
    c2 = ops::findClip(ed.project(), clip2);
    VCUT_CHECK(c2 && c2->start == 3 * kSecond);
    VCUT_CHECK(ed.project().duration() == 9 * kSecond);

    // Test undo / redo
    ed.undo();
    VCUT_CHECK(ed.project().duration() == 10 * kSecond);
    ed.redo();
    VCUT_CHECK(ed.project().duration() == 9 * kSecond);

    // Test extractAudio and audio properties
    int audioClipId = 0;
    ed.edit([&](Project& p) {
        audioClipId = ops::extractAudio(p, clip1);
        if (auto r = ops::findClip(p, audioClipId)) {
            r.clip->volume = 1.5f;
            r.clip->fadeIn = kSecond / 2;
            r.clip->fadeOut = kSecond / 2;
        }
        return audioClipId != 0;
    });
    VCUT_CHECK(audioClipId != 0);
    c1 = ops::findClip(ed.project(), clip1);
    const Track* audioTr = nullptr;
    const Clip* ac = ops::findClip(ed.project(), audioClipId, &audioTr);
    VCUT_CHECK(c1 && c1->muted);
    VCUT_CHECK(ac && audioTr && audioTr->kind == TrackKind::Audio);
    VCUT_CHECK(!ac->muted && std::fabs(ac->volume - 1.5f) < 1e-4f);
    VCUT_CHECK(ac->start == c1->start && ac->duration() == c1->duration());

    // Test playback speed (2.0x halves c2 duration from 6s -> 3s)
    VCUT_CHECK(ed.edit([&](Project& p) { return ops::setClipSpeed(p, clip2, 2.0f); }));
    c2 = ops::findClip(ed.project(), clip2);
    VCUT_CHECK(c2 && std::fabs(c2->speed - 2.0f) < 1e-4f && c2->duration() == 3 * kSecond);
    VCUT_CHECK(ed.project().duration() == 6 * kSecond);

    // Split c2 (3s at 2.0x speed) at midpoint 4.5s -> 1.5s + 1.5s timeline, 3s + 3s source!
    int clip2b = 0;
    VCUT_CHECK(ed.edit([&](Project& p) {
        clip2b = ops::splitClip(p, clip2, 4 * kSecond + kSecond / 2);
        return clip2b != 0;
    }));
    const Clip* c2a = ops::findClip(ed.project(), clip2);
    const Clip* c2bPtr = ops::findClip(ed.project(), clip2b);
    VCUT_CHECK(c2a && c2bPtr);
    VCUT_CHECK(c2a->duration() == 1500'000 && c2bPtr->duration() == 1500'000);
    VCUT_CHECK(c2bPtr->in == 7 * kSecond && c2a->out == 7 * kSecond);

    // Duplicate & Ripple Delete
    int dupId = 0;
    VCUT_CHECK(ed.edit([&](Project& p) {
        dupId = ops::duplicateClip(p, clip2b);
        return dupId != 0;
    }));
    VCUT_CHECK(dupId != 0);
    const Clip* dupPtr = ops::findClip(ed.project(), dupId);
    VCUT_CHECK(dupPtr && dupPtr->start == 6 * kSecond);
    VCUT_CHECK(ed.edit([&](Project& p) { return ops::rippleDeleteClip(p, clip2b); }));
    dupPtr = ops::findClip(ed.project(), dupId);
    VCUT_CHECK(dupPtr && dupPtr->start == 4 * kSecond + kSecond / 2);

    // Add Khmer complex text clip with style effects (outline, glow, bordered box)
    int textClipId = 0;
    VCUT_CHECK(ed.edit([&](Project& p) {
        textClipId = ops::addTextClip(p, 0, kSecond, "សួស្តីកម្ពុជា VCut 4K", 2 * kSecond);
        if (auto r = ops::findClip(p, textClipId)) {
            r.clip->scale = 0.75f;
            r.clip->posX = 0.25f;
            r.clip->posY = -0.25f;
            r.clip->opacity = 0.9f;
            r.clip->text.fontStyle = TextFontStyle::KhmerBattambang;
            r.clip->text.align = TextAlign::Left;
            r.clip->text.outlineWidth = 4.0f;
            r.clip->text.glowAmount = 0.65f;
            r.clip->text.bgBorderWidth = 3.0f;
            r.clip->text.bgRadius = 22.0f;
            r.clip->transitionIn = TransitionKind::Dissolve;
            r.clip->transitionInDur = kSecond / 2;
        }
        return textClipId != 0;
    }));
    VCUT_CHECK(textClipId != 0);
    VCUT_CHECK(ed.edit([&](Project& p) { return ops::trimRight(p, textClipId, 4 * kSecond); }));
    const Clip* tc = ops::findClip(ed.project(), textClipId);
    VCUT_CHECK(tc && tc->isText && tc->duration() == 3 * kSecond);

    // Add Shape overlay clip with fill color & border width
    int shapeClipId = 0;
    VCUT_CHECK(ed.edit([&](Project& p) {
        shapeClipId = ops::addShapeClip(p, 0, 5 * kSecond, ShapeKind::Star, 2 * kSecond);
        if (auto r = ops::findClip(p, shapeClipId)) {
            r.clip->shape.fillColor[0] = 0.9f;
            r.clip->shape.fillOpacity = 0.7f;
            r.clip->shape.borderColor[1] = 0.95f;
            r.clip->shape.borderWidth = 10.0f;
            r.clip->shape.borderOpacity = 1.0f;
            r.clip->shape.shadow = true;
        }
        return shapeClipId != 0;
    }));
    VCUT_CHECK(shapeClipId != 0);
    VCUT_CHECK(ed.edit([&](Project& p) { return ops::trimRight(p, shapeClipId, 8 * kSecond); }));
    const Clip* sc = ops::findClip(ed.project(), shapeClipId);
    VCUT_CHECK(sc && sc->isShape && sc->shape.kind == ShapeKind::Star && sc->duration() == 3 * kSecond);

    // Import .srt subtitle file
    const std::string srtFile = "test_subtitles.srt";
    {
        std::ofstream sf(srtFile);
        sf << "1\n00:00:00,500 --> 00:00:02,000\nFirst line\nSecond line\n\n"
              "2\n00:00:02,500 --> 00:00:04,000\nAnother subtitle\n";
    }
    int subCount = 0;
    std::string err;
    VCUT_CHECK(ed.edit([&](Project& p) {
        subCount = ops::importSrtSubtitles(p, srtFile, &err);
        return subCount == 2;
    }));
    std::filesystem::remove(srtFile);

    // Set visual properties on clip1 for v2 round-trip check
    VCUT_CHECK(ed.edit([&](Project& p) {
        if (auto r = ops::findClip(p, clip1)) {
            r.clip->fitMode = ClipFitMode::Fill;
            r.clip->brightness = 0.15f;
            r.clip->contrast = 1.25f;
            r.clip->saturation = 0.8f;
            r.clip->vignette = 0.4f;
            r.clip->grayscale = true;
            r.clip->chromaKey = true;
            r.clip->chromaColor[1] = 0.9f;
            r.clip->chromaSimilarity = 0.32f;
            return true;
        }
        return false;
    }));

    // Test JSON v2 save & load round-trip
    const std::string tmpFile = "test_roundtrip.vcut";
    VCUT_CHECK(saveProject(ed.project(), tmpFile, &err));
    auto loaded = loadProject(tmpFile, &err);
    VCUT_CHECK(loaded.has_value());
    VCUT_CHECK(loaded->assets.size() == 1);
    const Clip* loadedAc = ops::findClip(*loaded, audioClipId).clip;
    VCUT_CHECK(loadedAc && std::fabs(loadedAc->volume - 1.5f) < 1e-4f);
    VCUT_CHECK(loadedAc->fadeIn == kSecond / 2 && loadedAc->fadeOut == kSecond / 2);

    const Clip* loadedC1 = ops::findClip(*loaded, clip1).clip;
    VCUT_CHECK(loadedC1 && loadedC1->fitMode == ClipFitMode::Fill && loadedC1->grayscale &&
               loadedC1->chromaKey);
    VCUT_CHECK(std::fabs(loadedC1->brightness - 0.15f) < 1e-4f);
    VCUT_CHECK(std::fabs(loadedC1->vignette - 0.4f) < 1e-4f);

    const Clip* loadedText = ops::findClip(*loaded, textClipId).clip;
    VCUT_CHECK(loadedText && loadedText->isText &&
               loadedText->text.content == "សួស្តីកម្ពុជា VCut 4K");
    VCUT_CHECK(loadedText->text.fontStyle == TextFontStyle::KhmerBattambang);
    VCUT_CHECK(loadedText->text.align == TextAlign::Left);
    VCUT_CHECK(std::fabs(loadedText->text.outlineWidth - 4.0f) < 1e-4f);
    VCUT_CHECK(std::fabs(loadedText->text.glowAmount - 0.65f) < 1e-4f);
    VCUT_CHECK(std::fabs(loadedText->text.bgBorderWidth - 3.0f) < 1e-4f);
    VCUT_CHECK(loadedText->transitionIn == TransitionKind::Dissolve);
    VCUT_CHECK(std::fabs(loadedText->posX - 0.25f) < 1e-4f);

    const Clip* loadedShape = ops::findClip(*loaded, shapeClipId).clip;
    VCUT_CHECK(loadedShape && loadedShape->isShape &&
               loadedShape->shape.kind == ShapeKind::Star);
    VCUT_CHECK(std::fabs(loadedShape->shape.fillColor[0] - 0.9f) < 1e-4f);
    VCUT_CHECK(std::fabs(loadedShape->shape.borderWidth - 10.0f) < 1e-4f);
    VCUT_CHECK(loadedShape->shape.shadow);
    std::filesystem::remove(tmpFile);

    // UserSettings load/save round-trip & clamping tests
    const std::string tmpSettings = "test_user_settings.json";
    std::filesystem::remove(tmpSettings);
    const UserSettings missingDefaults = loadUserSettings(tmpSettings);
    VCUT_CHECK(missingDefaults == UserSettings{});

    UserSettings cfg;
    cfg.theme = AppTheme::LightStudio;
    cfg.useCustomAccent = true;
    cfg.accentColor[0] = 0.25f;
    cfg.accentColor[1] = 0.55f;
    cfg.accentColor[2] = 0.95f;
    cfg.uiRounding = 9.0f;
    cfg.uiScale = 1.25f;
    cfg.uiRegularFont = UiFontFamily::Calibri;
    cfg.uiRegularFontSize = 18.0f;
    cfg.uiBoldFont = UiFontFamily::Custom;
    cfg.customBoldFontPath = "C:\\Fonts\\KhmerUIb.ttf";
    cfg.uiBoldFontSize = 22.0f;
    cfg.mergeKhmerFallback = false;
    cfg.defaultProjectWidth = 3840;
    cfg.defaultProjectHeight = 2160;
    cfg.defaultProjectFps = 60;
    cfg.defaultTextFontSize = 72;
    cfg.defaultTextFontStyle = TextFontStyle::KhmerUIBold;
    cfg.defaultOverlayDurationSec = 6.5;
    cfg.timelineSnapByDefault = false;
    cfg.showWaveforms = false;
    cfg.defaultExportPreset = 0;
    cfg.defaultExportFpsPreset = 2;
    cfg.defaultExportQualityPreset = 0;
    cfg.defaultExportEncoderPreset = 2;
    cfg.defaultExportDir = "D:\\Exports\\VCut";
    cfg.autoSaveEnabled = true;
    cfg.autoSaveIntervalSec = 45;
    cfg.whisperModelPreset = 2;
    cfg.whisperLanguage = "km";
    cfg.whisperUseGpu = false;
    cfg.captionStylePreset = 2;
    cfg.captionMaxChars = 28;

    VCUT_CHECK(saveUserSettings(cfg, tmpSettings, &err));
    const UserSettings reloadedCfg = loadUserSettings(tmpSettings, &err);
    VCUT_CHECK(reloadedCfg == cfg);
    std::filesystem::remove(tmpSettings);

    UserSettings extremeCfg;
    VCUT_CHECK(deserializeSettingsJson(
        R"({"appearance":{"theme":"invalid","uiRounding":99,"uiScale":0.1},
            "typography":{"regularFontSize":2,"boldFontSize":200},
            "export":{"autoSaveIntervalSec":1}})",
        extremeCfg, &err));
    VCUT_CHECK(extremeCfg.theme == AppTheme::StudioDark);
    VCUT_CHECK(std::fabs(extremeCfg.uiRounding - 12.0f) < 1e-4f);
    VCUT_CHECK(std::fabs(extremeCfg.uiScale - 0.75f) < 1e-4f);
    VCUT_CHECK(std::fabs(extremeCfg.uiRegularFontSize - 11.0f) < 1e-4f);
    VCUT_CHECK(std::fabs(extremeCfg.uiBoldFontSize - 32.0f) < 1e-4f);
    VCUT_CHECK(extremeCfg.autoSaveIntervalSec == 15);

    // Auto Captions: UTF-8/Khmer splitting, applyCaptionSegments + Undo, and SRT round-trip
    {
        const std::vector<CaptionSegment> rawCaps = {
            {kSecond, 5 * kSecond, "Hello world from VCut auto transcription", true},
            {5 * kSecond, 8 * kSecond, "សួស្តីកម្ពុជា", true},
        };
        const auto splitEn = ops::splitCaptionSegments({rawCaps[0]}, 16);
        VCUT_CHECK(splitEn.size() >= 2);
        for (std::size_t i = 0; i < splitEn.size(); ++i) {
            VCUT_CHECK(splitEn[i].end > splitEn[i].start);
            if (i > 0) VCUT_CHECK(splitEn[i].start >= splitEn[i - 1].end);
        }

        // Khmer text should never split in the middle of Coeng (U+17D2: E1 9F 92)
        const auto splitKh = ops::splitCaptionSegments({rawCaps[1]}, 2);
        VCUT_CHECK(splitKh.size() >= 2);
        const std::string coengUtf8 = "\xE1\x9F\x92";
        for (const auto& s : splitKh) {
            VCUT_CHECK(!s.text.empty());
            VCUT_CHECK(s.text.size() < 3 ||
                       s.text.substr(s.text.size() - 3) != coengUtf8);
        }

        TextOverlay badgeStyle;
        ops::applyCaptionPreset(badgeStyle, CaptionStylePreset::AccentBadge);
        VCUT_CHECK(badgeStyle.bgBorderWidth > 2.0f && badgeStyle.bgOpacity > 0.5f);

        CaptionApplyOptions capOpts;
        capOpts.trackName = "Auto Captions";
        ops::applyCaptionPreset(capOpts.textStyle, CaptionStylePreset::CapCutPop);
        capOpts.textStyle.fontSize = 54;
        const std::size_t tracksBefore = ed.project().tracks.size();
        int addedCaps = 0;
        VCUT_CHECK(ed.edit([&](Project& p) {
            addedCaps = ops::applyCaptionSegments(p, splitEn, capOpts);
            return addedCaps > 0;
        }));
        VCUT_CHECK(ed.project().tracks.size() == tracksBefore + 1);
        VCUT_CHECK(ed.project().tracks.front().name == "Auto Captions");
        VCUT_CHECK(ed.project().tracks.front().clips.size() ==
                   static_cast<std::size_t>(addedCaps));
        VCUT_CHECK(ed.project().tracks.front().clips.front().text.outlineWidth > 4.0f);

        // Replacing keeps single Auto Captions track
        VCUT_CHECK(ed.edit([&](Project& p) {
            return ops::applyCaptionSegments(p, splitKh, capOpts) ==
                   static_cast<int>(splitKh.size());
        }));
        VCUT_CHECK(ed.project().tracks.size() == tracksBefore + 1);
        VCUT_CHECK(ed.project().tracks.front().clips.size() == splitKh.size());

        // Undo reverts back cleanly
        VCUT_CHECK(ed.canUndo());
        ed.undo();
        VCUT_CHECK(ed.canUndo());
        ed.undo();
        VCUT_CHECK(ed.project().tracks.size() == tracksBefore);

        const std::string srtOut = "test_autocap_out.srt";
        VCUT_CHECK(ops::exportCaptionsToSrt(rawCaps, srtOut, &err));
        Project srtProj = Project::createDefault();
        VCUT_CHECK(ops::importSrtSubtitles(srtProj, srtOut, &err) == 2);
        std::filesystem::remove(srtOut);
    }

    // Multi-aspect ratio helpers, scaling & undoable canvas aspect changes
    {
        VCUT_CHECK(formatAspectRatio(1920, 1080) == "16:9");
        VCUT_CHECK(formatAspectRatio(1080, 1920) == "9:16");
        VCUT_CHECK(formatAspectRatio(1080, 1080) == "1:1");
        VCUT_CHECK(formatAspectRatio(1080, 1350) == "4:5");
        VCUT_CHECK(formatAspectRatio(1440, 1080) == "4:3");
        VCUT_CHECK(formatAspectRatio(2560, 1080) == "21:9");

        VCUT_CHECK((scaleAspectDimensions(1080, 1920, 2160) == std::pair<int, int>{2160, 3840}));
        VCUT_CHECK((scaleAspectDimensions(1080, 1920, 720) == std::pair<int, int>{720, 1280}));
        VCUT_CHECK((scaleAspectDimensions(1080, 1350, 2160) == std::pair<int, int>{2160, 2700}));
        VCUT_CHECK((scaleAspectDimensions(1920, 1080, 480) == std::pair<int, int>{854, 480}));

        VCUT_CHECK(sameAspectRatio(1920, 1080, 3840, 2160));
        VCUT_CHECK(sameAspectRatio(1080, 1920, 720, 1280));
        VCUT_CHECK(!sameAspectRatio(1920, 1080, 1080, 1920));
        VCUT_CHECK(!sameAspectRatio(1080, 1080, 1080, 1350));

        VCUT_CHECK((computePreviewRenderSize(1080, 1920) == std::pair<int, int>{720, 1280}));
        VCUT_CHECK((computePreviewRenderSize(1920, 1080) == std::pair<int, int>{1280, 720}));
        VCUT_CHECK(std::fabs(overlayScaleFactor(1080, 1920, 1.0f) - 1.0f) < 1e-5f);
        VCUT_CHECK(std::fabs(overlayScaleFactor(1920, 1080, 1.0f) - 1.0f) < 1e-5f);

        VCUT_CHECK(ed.edit([](Project& p) {
            p.settings.width = 1080;
            p.settings.height = 1920;
            return true;
        }));
        VCUT_CHECK(ed.project().settings.width == 1080 && ed.project().settings.height == 1920);
        ed.undo();
        VCUT_CHECK(ed.project().settings.width == 1920 && ed.project().settings.height == 1080);
    }

    // Multi-clip selection, group move, duplicate, paste, split & ripple delete
    {
        Editor ms;
        MediaAsset vid;
        vid.path = "ms.mp4";
        vid.name = "ms.mp4";
        vid.type = MediaType::Video;
        vid.duration = 10 * kSecond;
        vid.width = 1920;
        vid.height = 1080;
        vid.fps = 30.0;
        vid.hasVideo = true;
        vid.hasAudio = true;

        int aid = 0;
        int m1 = 0, m2 = 0, m3 = 0, txtId = 0;
        int mainTrackId = 0;
        VCUT_CHECK(ms.edit([&](Project& p) {
            vid.id = p.newId();
            aid = vid.id;
            p.assets.push_back(vid);
            mainTrackId = p.tracks.front().id;
            m1 = ops::addClip(p, mainTrackId, aid, 1 * kSecond);
            VCUT_CHECK(ops::trimRight(p, m1, 3 * kSecond));  // [1s..3s)
            m2 = ops::addClip(p, mainTrackId, aid, 4 * kSecond);
            VCUT_CHECK(ops::trimRight(p, m2, 6 * kSecond));  // [4s..6s)
            m3 = ops::addClip(p, mainTrackId, aid, 8 * kSecond);
            VCUT_CHECK(ops::trimRight(p, m3, 10 * kSecond));  // [8s..10s)
            txtId = ops::addTextClip(p, 0, 1 * kSecond, "Synced Label", 2 * kSecond);  // V2 [1s..3s)
            return m1 != 0 && m2 != 0 && m3 != 0 && txtId != 0;
        }));

        ms.selectSingleClip(m1);
        VCUT_CHECK(ms.selectionCount() == 1 && ms.selectedClip() == m1);
        ms.toggleClipSelection(txtId);
        VCUT_CHECK(ms.selectionCount() == 2 && ms.isClipSelected(m1) && ms.isClipSelected(txtId));
        ms.toggleClipSelection(m1);
        VCUT_CHECK(ms.selectionCount() == 1 && ms.selectedClip() == txtId);

        ms.setSelectedClips({m1, txtId}, m1);
        VCUT_CHECK(ms.selectionCount() == 2 && ms.selectedClip() == m1);

        // Group move forward by +0.5s preserves relative positions across tracks
        VCUT_CHECK(ms.edit([&](Project& p) {
            return ops::moveClips(p, ms.selectedClips(), m1, mainTrackId,
                                  1 * kSecond + kSecond / 2);
        }));
        VCUT_CHECK(ops::findClip(ms.project(), m1)->start == 1 * kSecond + kSecond / 2);
        VCUT_CHECK(ops::findClip(ms.project(), txtId)->start == 1 * kSecond + kSecond / 2);

        // Snap ignoring group members ignores txtId [1.5s..3.5s) and snaps right edge to m2 [4s..6s)
        Time snapOut = -1;
        const Time noSelfSnap =
            ops::snapClipMoveIgnoring(ms.project(), 3 * kSecond + 550'000, 2 * kSecond, 200'000, 0,
                                      ms.selectedClips(), &snapOut);
        VCUT_CHECK(noSelfSnap == 3 * kSecond + 550'000 && snapOut == -1);

        const Time sn = ops::snapClipMoveIgnoring(ms.project(), 2 * kSecond + 50'000, 2 * kSecond,
                                                  200'000, 0, ms.selectedClips(), &snapOut);
        VCUT_CHECK(sn == 2 * kSecond && snapOut == 4 * kSecond);  // snaps m1 right edge to m2 start

        // Group duplicate creates 2 synced clips placed after group maxEnd and keeps offset
        std::vector<int> dups;
        VCUT_CHECK(ms.edit([&](Project& p) {
            dups = ops::duplicateClips(p, ms.selectedClips());
            return dups.size() == 2;
        }));
        VCUT_CHECK(ops::findClip(ms.project(), dups[0]) != nullptr);
        VCUT_CHECK(ops::findClip(ms.project(), dups[1]) != nullptr);

        // Group ripple delete on two clips on same track [m1, m2] closes both gaps cleanly
        VCUT_CHECK(ms.edit([&](Project& p) {
            return ops::rippleDeleteClips(p, {m1, m2}) == 2;
        }));
        // Both m1 & m2 were 2s each before m3 (was 8s) -> m3 shifts left by 4s to 4s
        VCUT_CHECK(ops::findClip(ms.project(), m3)->start == 4 * kSecond);
        VCUT_CHECK(!ms.isClipSelected(m1));  // pruneSelection removed deleted clip ID
    }

    std::printf("All timeline, transform, speed, captions, subtitle, aspect, multi-select, settings & v2 tests passed!\n");
    return 0;
}
