#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <vector>

#include "core/Project.hpp"
#include "core/TimelineOps.hpp"
#include "engine/AudioMixer.hpp"
#include "engine/Compositor.hpp"
#include "export/Exporter.hpp"
#include "media/FrameBlit.hpp"
#include "media/MediaProbe.hpp"
#include "media/Transcriber.hpp"
#include "media/Waveform.hpp"

using namespace vcut;

#define VCUT_CHECK(cond)                                                                         \
    do {                                                                                         \
        if (!(cond)) {                                                                           \
            std::fprintf(stderr, "Check failed (%s:%d): %s\n", __FILE__, __LINE__, #cond);       \
            std::abort();                                                                        \
        }                                                                                        \
    } while (0)

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::fprintf(stderr, "Usage: vcut_pipeline_test <input.mp4> <output.mp4>\n");
        return 1;
    }
    const std::string inPath = argv[1];
    const std::string outPath = argv[2];

    std::string err;
    auto assetOpt = probeMedia(inPath, &err);
    if (!assetOpt) {
        std::fprintf(stderr, "probeMedia failed: %s\n", err.c_str());
        return 1;
    }
    VCUT_CHECK(assetOpt->hasVideo);
    VCUT_CHECK(assetOpt->hasAudio);
    VCUT_CHECK(assetOpt->duration > 3 * kSecond);

    std::vector<std::uint8_t> thumb;
    VCUT_CHECK(makeThumbnail(inPath, kSecond / 2, 96, 54, thumb));
    VCUT_CHECK(thumb.size() == 96 * 54 * 4);

    // Test waveform generation on real audio stream
    AudioWaveform wf;
    VCUT_CHECK(buildWaveform(inPath, wf));
    VCUT_CHECK(!wf.peaks.empty());
    VCUT_CHECK(wf.peakAt(kSecond / 2) > 0.05f);

    Project proj = Project::createDefault();
    proj.settings.width = 640;
    proj.settings.height = 360;
    proj.settings.fps = 30;
    proj.settings.sampleRate = 48000;

    MediaAsset a = *assetOpt;
    a.id = proj.newId();
    proj.assets.push_back(a);

    const int c1 = ops::appendClip(proj, a.id);
    VCUT_CHECK(c1 != 0);
    // Trim to 2 seconds and split at 1 second
    VCUT_CHECK(ops::trimRight(proj, c1, 2 * kSecond));
    const int c2 = ops::splitClip(proj, c1, 1 * kSecond);
    VCUT_CHECK(c2 != 0);
    VCUT_CHECK(proj.duration() == 2 * kSecond);

    // Apply Dissolve transition on c2 and color grade + PiP text overlay on top track
    if (auto r = ops::findClip(proj, c2)) {
        r.clip->transitionIn = TransitionKind::Dissolve;
        r.clip->transitionInDur = kSecond / 3;
        r.clip->contrast = 1.15f;
        r.clip->vignette = 0.25f;
    }
    const int textClip = ops::addTextClip(proj, 0, kSecond / 4, "VCut Overlay", kSecond);
    VCUT_CHECK(textClip != 0);
    if (auto r = ops::findClip(proj, textClip)) {
        r.clip->text.fontSize = 72;
        r.clip->videoFadeIn = kSecond / 5;
    }

    // Extract audio of c2 onto Audio 1 and apply fade-out + 1.5x speed check
    const int audioClip = ops::extractAudio(proj, c2);
    VCUT_CHECK(audioClip != 0);
    if (auto r = ops::findClip(proj, audioClip)) {
        r.clip->volume = 1.2f;
        r.clip->fadeOut = kSecond / 4;
    }

    // Test compositor with text + transition + color filter
    Compositor comp;
    std::vector<std::uint8_t> frame;
    comp.render(proj, kSecond / 2, 640, 360, frame);
    VCUT_CHECK(frame.size() == 640 * 360 * 4);
    comp.render(proj, kSecond + 100'000, 640, 360, frame);  // mid-transition
    VCUT_CHECK(frame.size() == 640 * 360 * 4);

    // Verify AudioMixer at normal and 2x speed
    AudioMixer mixer;
    std::vector<float> samples(1024 * 2);
    float peakL = 0.0f, peakR = 0.0f;
    mixer.mix(proj, kSecond / 2, 1024, 48000, samples.data(), 1.0f, &peakL, &peakR);
    VCUT_CHECK(peakL > 0.05f && peakR > 0.05f);

    if (auto r = ops::findClip(proj, c1)) r.clip->speed = 2.0f;
    float fastL = 0.0f, fastR = 0.0f;
    mixer.mix(proj, kSecond / 8, 1024, 48000, samples.data(), 1.0f, &fastL, &fastR);
    VCUT_CHECK(fastL > 0.05f && fastR > 0.05f);
    if (auto r = ops::findClip(proj, c1)) r.clip->speed = 1.0f;

    if (auto r = ops::findClip(proj, c1)) r.clip->muted = true;
    float mutedL = 1.0f, mutedR = 1.0f;
    mixer.mix(proj, kSecond / 2, 1024, 48000, samples.data(), 1.0f, &mutedL, &mutedR);
    VCUT_CHECK(mutedL == 0.0f && mutedR == 0.0f);
    if (auto r = ops::findClip(proj, c1)) r.clip->muted = false;

    // Export MP4 using Auto backend (probes GPU, safely falls back to libx264 if unavailable)
    ExportOptions opts;
    opts.outputPath = outPath;
    opts.width = 640;
    opts.height = 360;
    opts.fps = 30;
    opts.sampleRate = 48000;
    opts.encoder = EncoderBackend::Auto;

    std::string usedEnc;
    if (!exportProject(proj, opts, &err, nullptr, nullptr, &usedEnc)) {
        std::fprintf(stderr, "exportProject failed: %s\n", err.c_str());
        return 1;
    }
    VCUT_CHECK(!usedEnc.empty());

    auto outAsset = probeMedia(outPath, &err);
    if (!outAsset) {
        std::fprintf(stderr, "probeMedia(output) failed: %s\n", err.c_str());
        return 1;
    }
    VCUT_CHECK(outAsset->hasVideo);
    VCUT_CHECK(outAsset->hasAudio);
    VCUT_CHECK(outAsset->width == 640 && outAsset->height == 360);
    VCUT_CHECK(std::abs(toSeconds(outAsset->duration) - 2.0) < 0.25);

    std::printf("Media & audio pipeline test passed! Encoder=%s, Peak=(%.2f, %.2f), Exported=%.2fs\n",
                usedEnc.c_str(), peakL, peakR, toSeconds(outAsset->duration));

    // Verify 4K UHD (3840x2160) export with Text overlay & PiP scale on 0.25s clip
    VCUT_CHECK(ops::deleteClip(proj, c2));
    VCUT_CHECK(ops::deleteClip(proj, audioClip));
    VCUT_CHECK(ops::trimRight(proj, c1, kSecond / 4));
    VCUT_CHECK(ops::trimRight(proj, textClip, kSecond / 4));
    VCUT_CHECK(ops::moveClip(proj, textClip, proj.tracks.front().id, 0));
    if (auto r = ops::findClip(proj, c1)) {
        r.clip->scale = 0.85f;
        r.clip->chromaKey = true;
    }
    VCUT_CHECK(proj.duration() == kSecond / 4);

    const std::string out4kPath =
        (std::filesystem::path(outPath).parent_path() / "export_4k.mp4").string();
    ExportOptions opts4k;
    opts4k.outputPath = out4kPath;
    opts4k.width = 3840;
    opts4k.height = 2160;
    opts4k.fps = 30;
    opts4k.sampleRate = 48000;
    opts4k.crf = 21;
    opts4k.encoder = EncoderBackend::Auto;

    std::string usedEnc4k;
    if (!exportProject(proj, opts4k, &err, nullptr, nullptr, &usedEnc4k)) {
        std::fprintf(stderr, "4K exportProject failed: %s\n", err.c_str());
        return 1;
    }
    auto out4kAsset = probeMedia(out4kPath, &err);
    if (!out4kAsset) {
        std::fprintf(stderr, "probeMedia(4K output) failed: %s\n", err.c_str());
        return 1;
    }
    VCUT_CHECK(out4kAsset->hasVideo);
    VCUT_CHECK(out4kAsset->hasAudio);
    VCUT_CHECK(out4kAsset->width == 3840 && out4kAsset->height == 2160);
    std::filesystem::remove(out4kPath);

    // Verify Khmer HarfBuzz text shaping + style effects + SDF vector Shapes on clean canvas
    {
        Project fxProj = Project::createDefault();
        fxProj.settings.width = 1920;
        fxProj.settings.height = 1080;

        const int shpId = ops::addShapeClip(fxProj, 0, 0, ShapeKind::Rectangle, 2 * kSecond);
        VCUT_CHECK(shpId != 0);
        if (auto r = ops::findClip(fxProj, shpId)) {
            r.clip->shape.width = 400.0f;
            r.clip->shape.height = 200.0f;
            r.clip->shape.cornerRadius = 0.0f;
            r.clip->shape.fillColor[0] = 1.0f;
            r.clip->shape.fillColor[1] = 0.0f;
            r.clip->shape.fillColor[2] = 0.0f;
            r.clip->shape.fillOpacity = 1.0f;
            r.clip->shape.borderColor[0] = 0.0f;
            r.clip->shape.borderColor[1] = 1.0f;
            r.clip->shape.borderColor[2] = 0.0f;
            r.clip->shape.borderWidth = 16.0f;
            r.clip->shape.borderOpacity = 1.0f;
        }

        std::vector<std::uint8_t> fxFrame;
        Compositor fxComp;
        fxComp.render(fxProj, kSecond / 2, 1920, 1080, fxFrame);
        // Center pixel (960, 540) should be red fill
        const std::size_t centerOff = (540ULL * 1920 + 960) * 4;
        VCUT_CHECK(fxFrame[centerOff] > 230 && fxFrame[centerOff + 1] < 20);
        // Top edge pixel (960, 440) should be green border
        const std::size_t borderOff = (440ULL * 1920 + 960) * 4;
        VCUT_CHECK(fxFrame[borderOff + 1] > 230 && fxFrame[borderOff] < 20);

        // Also test Circle, Triangle, Star, Arrow + Khmer HarfBuzz text with outline & glow
        for (ShapeKind sk : {ShapeKind::Circle, ShapeKind::Triangle, ShapeKind::Star, ShapeKind::Arrow}) {
            if (auto r = ops::findClip(fxProj, shpId)) r.clip->shape.kind = sk;
            fxComp.render(fxProj, kSecond / 2, 640, 360, fxFrame);
            VCUT_CHECK(fxFrame.size() == 640 * 360 * 4);
        }

        VCUT_CHECK(ops::deleteClip(fxProj, shpId));
        const int khId =
            ops::addTextClip(fxProj, 0, 0, "សួស្តីកម្ពុជា VCut", 2 * kSecond);
        VCUT_CHECK(khId != 0);
        if (auto r = ops::findClip(fxProj, khId)) {
            r.clip->text.fontSize = 96;
            r.clip->text.color[0] = 1.0f;
            r.clip->text.color[1] = 1.0f;
            r.clip->text.color[2] = 1.0f;
            r.clip->text.outlineColor[0] = 0.0f;
            r.clip->text.outlineColor[1] = 0.5f;
            r.clip->text.outlineColor[2] = 1.0f;
            r.clip->text.outlineWidth = 4.0f;
            r.clip->text.glowAmount = 0.75f;
            r.clip->text.bgBorderWidth = 3.0f;
        }
        fxComp.render(fxProj, kSecond / 2, 1280, 720, fxFrame);
        std::size_t litPixels = 0;
        for (std::size_t i = 0; i < fxFrame.size(); i += 4) {
            if (fxFrame[i] > 180 && fxFrame[i + 1] > 180 && fxFrame[i + 2] > 180) ++litPixels;
        }
        VCUT_CHECK(litPixels > 500);
        const Clip* kc = ops::findClip(fxProj, khId).clip;
        VCUT_CHECK(kc != nullptr);
        const FitRect kBox = fxComp.clipScreenBox(fxProj, *kc, 1280, 720);
        VCUT_CHECK(kBox.w > 100 && kBox.h > 40);

        // Also test TextRenderer::renderUiText straight-alpha UI rendering & HarfBuzz caret layout for Khmer
        TextRenderer uiTr;
        std::vector<std::uint8_t> uiRgba;
        int uiW = 0, uiH = 0;
        TextRenderer::ShapedUiText uiLayout;
        VCUT_CHECK(uiTr.renderUiText("សុវណ្ណ 2026", TextFontStyle::Auto, 28, 0, 255, 255, 255,
                                     uiRgba, uiW, uiH, &uiLayout));
        VCUT_CHECK(uiW > 40 && uiH > 20);
        VCUT_CHECK(uiLayout.lines.size() == 1);
        const auto& uiLine = uiLayout.lines[0];
        VCUT_CHECK(uiLine.byteStart == 0 && uiLine.byteEnd == std::string("សុវណ្ណ 2026").size());
        VCUT_CHECK(uiLine.stops.size() >= 2 && uiLine.stops.size() < 11);
        VCUT_CHECK(uiLine.stops.front().byteOffset == 0);
        VCUT_CHECK(uiLine.stops.back().byteOffset == uiLine.byteEnd);
        for (std::size_t si = 1; si < uiLine.stops.size(); ++si) {
            VCUT_CHECK(uiLine.stops[si].byteOffset > uiLine.stops[si - 1].byteOffset);
            VCUT_CHECK(uiLine.stops[si].x >= uiLine.stops[si - 1].x);
        }
        std::size_t uiAlphaPx = 0;
        for (std::size_t i = 3; i < uiRgba.size(); i += 4) {
            if (uiRgba[i] > 128) ++uiAlphaPx;
        }
        VCUT_CHECK(uiAlphaPx > 50);

        TextRenderer::ShapedUiText mlLayout;
        std::vector<std::uint8_t> mlRgba;
        int mlW = 0, mlH = 0;
        VCUT_CHECK(uiTr.renderUiText("សុវណ្ណ\nABC", TextFontStyle::Auto, 28, 0, 255, 255, 255,
                                     mlRgba, mlW, mlH, &mlLayout));
        VCUT_CHECK(mlLayout.lines.size() == 2);
        VCUT_CHECK(mlLayout.lines[0].byteStart == 0);
        VCUT_CHECK(mlLayout.lines[1].byteStart == mlLayout.lines[0].byteEnd + 1);
        VCUT_CHECK(mlLayout.lines[1].yTop > mlLayout.lines[0].yTop);

        TextRenderer::ShapedUiText emptyUiLayout;
        VCUT_CHECK(!uiTr.renderUiText("", TextFontStyle::Auto, 28, 0, 255, 255, 255, uiRgba, uiW,
                                      uiH, &emptyUiLayout));
        VCUT_CHECK(emptyUiLayout.lines.size() == 1 &&
                   emptyUiLayout.lines[0].stops.size() == 1 &&
                   emptyUiLayout.lines[0].stops[0].byteOffset == 0);
    }

    // Auto Captions: verify Whisper runtime linkage, model catalog, and 16 kHz mono extraction
    {
        VCUT_CHECK(whisperModelCatalog().size() >= 5);
        VCUT_CHECK(!whisperRuntimeInfo().empty());

        // Short 0.25s clip in `proj` extracts non-silent audio and pads to >= 1s (16,000 samples)
        std::vector<float> shortPcm;
        Time shortOrigin = -1;
        std::string audioErr;
        VCUT_CHECK(extractProjectAudio16kMono(proj, 0, shortOrigin, shortPcm, nullptr, nullptr,
                                              &audioErr));
        VCUT_CHECK(shortOrigin == 0 && shortPcm.size() >= 16000);

        // Build a 2s clip shifted to start = 1s to test both timeline mix and single-clip isolation
        Project capProj = Project::createDefault();
        capProj.assets.push_back(a);
        const int capCid = ops::appendClip(capProj, a.id);
        VCUT_CHECK(ops::trimRight(capProj, capCid, 2 * kSecond));
        const Track* capTrack = nullptr;
        VCUT_CHECK(ops::findClip(capProj, capCid, &capTrack) != nullptr);
        VCUT_CHECK(ops::moveClip(capProj, capCid, capTrack->id, 1 * kSecond));

        std::vector<float> mixPcm;
        Time mixOrigin = -1;
        VCUT_CHECK(extractProjectAudio16kMono(capProj, 0, mixOrigin, mixPcm, nullptr, nullptr,
                                              &audioErr));
        VCUT_CHECK(mixOrigin == 0 && mixPcm.size() >= 45000);  // [0..3s)

        std::vector<float> clipPcm;
        Time clipOrigin = -1;
        VCUT_CHECK(extractProjectAudio16kMono(capProj, capCid, clipOrigin, clipPcm, nullptr,
                                              nullptr, &audioErr));
        VCUT_CHECK(clipOrigin == 1 * kSecond && clipPcm.size() >= 30000);  // [1s..3s) = 2s

        // Verify Compositor::renderOverlayPreview works over backdrop and video frame
        TextOverlay capPreview;
        ops::applyCaptionPreset(capPreview, CaptionStylePreset::CapCutPop);
        capPreview.content = "Preview សួស្តី";
        std::vector<std::uint8_t> capBackdropRgba;
        comp.renderOverlayPreview(capProj, 2 * kSecond, capPreview, 0.34f, 320, 180, false,
                                  capBackdropRgba);
        VCUT_CHECK(capBackdropRgba.size() == 320 * 180 * 4);
        std::vector<std::uint8_t> capVideoRgba;
        comp.renderOverlayPreview(capProj, 2 * kSecond, capPreview, 0.34f, 320, 180, true,
                                  capVideoRgba);
        VCUT_CHECK(capVideoRgba.size() == 320 * 180 * 4);
        VCUT_CHECK(capBackdropRgba != capVideoRgba);

        // Multi-Aspect Editor (9:16 Fill vs Fit + consistent overlay sizing) & Cross-Aspect Exports
        Project vertProj = Project::createDefault();
        vertProj.settings.width = 720;
        vertProj.settings.height = 1280;
        vertProj.assets.push_back(a);
        const int vCid = ops::appendClip(vertProj, a.id);
        VCUT_CHECK(ops::trimRight(vertProj, vCid, kSecond));
        const int vShpId = ops::addShapeClip(vertProj, 0, 0, ShapeKind::Rectangle, kSecond);
        VCUT_CHECK(vShpId != 0);
        if (auto r = ops::findClip(vertProj, vShpId)) {
            r.clip->shape.width = 400.0f;
            r.clip->shape.height = 200.0f;
        }
        Compositor vertComp;
        const Clip* vClipPtr = ops::findClip(vertProj, vCid).clip;
        const Clip* vShpPtr = ops::findClip(vertProj, vShpId).clip;
        VCUT_CHECK(vClipPtr && vShpPtr);
        const FitRect fitBox = vertComp.clipScreenBox(vertProj, *vClipPtr, 720, 1280);
        VCUT_CHECK(fitBox.w == 720 && fitBox.h < 500);
        const FitRect shpBoxPortrait = vertComp.clipScreenBox(vertProj, *vShpPtr, 1080, 1920);
        VCUT_CHECK(shpBoxPortrait.w == 400 && shpBoxPortrait.h == 200);

        if (auto r = ops::findClip(vertProj, vCid)) r.clip->fitMode = ClipFitMode::Fill;
        vClipPtr = ops::findClip(vertProj, vCid).clip;
        const FitRect fillBox = vertComp.clipScreenBox(vertProj, *vClipPtr, 720, 1280);
        VCUT_CHECK(fillBox.w >= 2200 && fillBox.h == 1280);
        std::vector<std::uint8_t> vertRgba;
        vertComp.render(vertProj, kSecond / 2, 720, 1280, vertRgba);
        VCUT_CHECK(vertRgba.size() == 720 * 1280 * 4);

        // Cross-aspect exports: 16:9 project -> 9:16 Fill/Crop & 1:1 Fit/Letterbox MP4
        const std::string outVertPath = outPath + ".vert_9x16.mp4";
        ExportOptions expVert;
        expVert.outputPath = outVertPath;
        expVert.width = 720;
        expVert.height = 1280;
        expVert.fps = 30;
        expVert.encoder = EncoderBackend::Auto;
        expVert.framing = ExportFraming::FillCanvas;
        expVert.framingPanX = 0.25f;
        VCUT_CHECK(exportProject(proj, expVert, &err));
        auto vertOutInfo = probeMedia(outVertPath, &err);
        VCUT_CHECK(vertOutInfo && vertOutInfo->width == 720 && vertOutInfo->height == 1280);
        std::filesystem::remove(outVertPath);

        const std::string outSqPath = outPath + ".square_1x1.mp4";
        ExportOptions expSq;
        expSq.outputPath = outSqPath;
        expSq.width = 720;
        expSq.height = 720;
        expSq.fps = 30;
        expSq.encoder = EncoderBackend::Auto;
        expSq.framing = ExportFraming::FitCanvas;
        VCUT_CHECK(exportProject(proj, expSq, &err));
        auto sqOutInfo = probeMedia(outSqPath, &err);
        VCUT_CHECK(sqOutInfo && sqOutInfo->width == 720 && sqOutInfo->height == 720);
        std::filesystem::remove(outSqPath);
    }

    std::printf("4K UHD (3840x2160) & Auto Captions audio pipeline test passed! Encoder=%s\n",
                usedEnc4k.c_str());
    return 0;
}
