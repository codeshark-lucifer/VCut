#include "ui/Panels.hpp"

#include <imgui.h>
#include <imgui_internal.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <iterator>
#include <utility>

#include "core/PathUtil.hpp"
#include "core/TimelineOps.hpp"
#include "media/FrameBlit.hpp"
#include "ui/Widgets.hpp"

namespace vcut {

namespace {

const char* mediaBadge(MediaType t) {
    switch (t) {
        case MediaType::Video:
            return "VIDEO";
        case MediaType::Audio:
            return "AUDIO";
        case MediaType::Image:
            return "IMAGE";
        case MediaType::Text:
            return "TEXT";
    }
    return "MEDIA";
}

void drawStereoMeter(ImDrawList* dl, ImVec2 pos, float w, float h, float peakL, float peakR) {
    const ui::ThemePalette& t = ui::theme();
    dl->AddRectFilled(pos, ImVec2(pos.x + w, pos.y + h), t.timelineBg, 3.0f);
    const float barH = (h - 6.0f) * 0.5f;
    const float innerW = w - 6.0f;

    auto drawBar = [&](float y, float level) {
        level = std::clamp(level, 0.0f, 1.0f);
        const float fill = innerW * level;
        if (fill <= 0.5f) return;
        const ImU32 col = level > 0.88f   ? IM_COL32(245, 75, 75, 255)
                          : level > 0.65f ? IM_COL32(245, 200, 65, 255)
                                          : IM_COL32(65, 210, 120, 255);
        dl->AddRectFilled(ImVec2(pos.x + 3.0f, y), ImVec2(pos.x + 3.0f + fill, y + barH), col,
                          2.0f);
    };
    drawBar(pos.y + 2.0f, peakL);
    drawBar(pos.y + 4.0f + barH, peakR);
    dl->AddRect(pos, ImVec2(pos.x + w, pos.y + h), t.border, 3.0f);
}

bool boldCollapsingHeader(const char* label, ImGuiTreeNodeFlags flags = 0) {
    ui::PushBoldFont();
    const bool open = ImGui::CollapsingHeader(label, flags);
    ui::PopBoldFont();
    return open;
}

void createConfiguredTextOverlayClip(Editor& editor, Time at, const UserSettings& settings) {
    const Time dur = fromSeconds(settings.defaultOverlayDurationSec);
    int clipId = 0;
    editor.edit([&](Project& p) {
        clipId = ops::addTextClip(p, 0, at, "Sample Text", dur);
        if (clipId != 0) {
            if (auto r = ops::findClip(p, clipId)) {
                r.clip->text.fontSize = settings.defaultTextFontSize;
                r.clip->text.fontStyle = settings.defaultTextFontStyle;
            }
        }
        return clipId != 0;
    });
    if (clipId != 0) {
        editor.selectSingleClip(clipId);
        editor.selectedAsset = 0;
    }
}

void createConfiguredShapeOverlayClip(Editor& editor, Time at, const UserSettings& settings) {
    const Time dur = fromSeconds(settings.defaultOverlayDurationSec);
    int clipId = 0;
    editor.edit([&](Project& p) {
        clipId = ops::addShapeClip(p, 0, at, ShapeKind::Rectangle, dur);
        return clipId != 0;
    });
    if (clipId != 0) {
        editor.selectSingleClip(clipId);
        editor.selectedAsset = 0;
    }
}

constexpr const char* kTextFontLabels[] = {
    "Auto (Sans + Khmer)",
    "Khmer OS Battambang",
    "Khmer OS Muol",
    "Khmer UI Bold",
    "Khmer OS Content",
    "Segoe UI Bold",
    "Leelawadee UI",
};

constexpr int kExportShortEdges[] = {2160, 1440, 1080, 720, 480, 0};
constexpr const char* kExportTierNames[] = {
    "4K UHD (2160p)",
    "1440p QHD",
    "1080p FHD",
    "720p HD",
    "480p SD",
    "Project Native",
};
constexpr const char* kExportFpsItems[] = {"24 fps", "30 fps", "60 fps"};
constexpr int kExportFpsValues[] = {24, 30, 60};
constexpr const char* kExportQualityItems[] = {
    "High Quality (CRF 18)",
    "Balanced (CRF 21)",
    "Compact File (CRF 25)",
};
constexpr int kExportQualityCrfs[] = {18, 21, 25};
constexpr const char* kExportEncoderItems[] = {
    "Auto (GPU NVENC / AMF / QSV -> CPU)",
    "CPU libx264 (Maximum Compatibility)",
    "NVIDIA NVENC (h264_nvenc)",
    "AMD AMF (h264_amf)",
    "Intel Quick Sync (h264_qsv)",
};
constexpr EncoderBackend kExportEncoderValues[] = {
    EncoderBackend::Auto,
    EncoderBackend::CpuX264,
    EncoderBackend::Nvenc,
    EncoderBackend::Amf,
    EncoderBackend::Qsv,
};

std::pair<int, int> resolveExportDimensions(const Project& proj, int aspectPreset,
                                            int resolutionPreset, int customW, int customH) {
    const auto& presets = standardAspectPresets();
    if (aspectPreset >= static_cast<int>(presets.size()) + 1) {
        return {std::clamp((customW + 1) & ~1, 64, 7680),
                std::clamp((customH + 1) & ~1, 64, 7680)};
    }
    int baseW = std::max(64, proj.settings.width);
    int baseH = std::max(64, proj.settings.height);
    if (aspectPreset >= 1 && aspectPreset <= static_cast<int>(presets.size())) {
        baseW = presets[static_cast<std::size_t>(aspectPreset - 1)].width;
        baseH = presets[static_cast<std::size_t>(aspectPreset - 1)].height;
    }
    const int tier = std::clamp(resolutionPreset, 0, 5);
    if (tier == 5) {
        return {std::clamp((baseW + 1) & ~1, 64, 7680),
                std::clamp((baseH + 1) & ~1, 64, 7680)};
    }
    return scaleAspectDimensions(baseW, baseH, kExportShortEdges[tier]);
}

void setProjectCanvasSize(Editor& editor, int newW, int newH) {
    const int w = std::clamp((newW + 1) & ~1, 64, 7680);
    const int h = std::clamp((newH + 1) & ~1, 64, 7680);
    editor.edit([w, h](Project& p) {
        if (p.settings.width == w && p.settings.height == h) return false;
        p.settings.width = w;
        p.settings.height = h;
        return true;
    });
}

std::pair<int, int> findMediaClipAspectSize(const Project& proj, int selectedClipId) {
    if (selectedClipId != 0) {
        if (const Clip* c = ops::findClip(proj, selectedClipId)) {
            if (!c->isText && !c->isShape) {
                if (const MediaAsset* a = proj.findAsset(c->assetId);
                    a && a->hasVideo && a->width > 0 && a->height > 0) {
                    return {a->width, a->height};
                }
            }
        }
    }
    for (const Track& tr : proj.tracks) {
        if (tr.kind != TrackKind::Video) continue;
        for (const Clip& c : tr.clips) {
            if (c.isText || c.isShape) continue;
            if (const MediaAsset* a = proj.findAsset(c.assetId);
                a && a->hasVideo && a->width > 0 && a->height > 0) {
                return {a->width, a->height};
            }
        }
    }
    for (const MediaAsset& a : proj.assets) {
        if (a.hasVideo && a.width > 0 && a.height > 0) return {a.width, a.height};
    }
    return {0, 0};
}

void drawCanvasAspectPopup(const char* popupId, Editor& editor, bool justOpened) {
    static int customW = 1920;
    static int customH = 1080;
    const Project& proj = editor.project();
    if (justOpened) {
        customW = proj.settings.width;
        customH = proj.settings.height;
    }
    if (!ImGui::BeginPopup(popupId)) return;

    const auto& presets = standardAspectPresets();
    ImGui::TextDisabled("Canvas Aspect Presets");
    ImGui::Separator();
    for (const auto& ap : presets) {
        const bool active = sameAspectRatio(proj.settings.width, proj.settings.height, ap.width,
                                            ap.height);
        char lbl[96];
        std::snprintf(lbl, sizeof lbl, "%s  (%dx%d)##%s", ap.name, ap.width, ap.height, ap.ratio);
        if (ImGui::Selectable(lbl, active)) {
            const int curShort = std::min(proj.settings.width, proj.settings.height);
            if (curShort == 720 || curShort == 1440 || curShort == 2160) {
                const auto [sw, sh] = scaleAspectDimensions(ap.width, ap.height, curShort);
                setProjectCanvasSize(editor, sw, sh);
            } else {
                setProjectCanvasSize(editor, ap.width, ap.height);
            }
        }
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Scale Current Aspect (%s)",
                        formatAspectRatio(proj.settings.width, proj.settings.height).c_str());
    static constexpr struct {
        const char* label;
        int shortEdge;
    } kResScaleBtns[] = {
        {"480p", 480}, {"720p", 720}, {"1080p", 1080}, {"1440p", 1440}, {"4K", 2160},
    };
    const int curShort = std::min(proj.settings.width, proj.settings.height);
    for (int i = 0; i < 5; ++i) {
        if (i > 0) ImGui::SameLine(0.0f, 4.0f);
        const bool active = (curShort == kResScaleBtns[i].shortEdge);
        if (ui::Button(kResScaleBtns[i].label, ImVec2(48, 22), active)) {
            const auto [nw, nh] = scaleAspectDimensions(proj.settings.width, proj.settings.height,
                                                        kResScaleBtns[i].shortEdge);
            setProjectCanvasSize(editor, nw, nh);
        }
        if (ImGui::IsItemHovered()) {
            const auto [nw, nh] = scaleAspectDimensions(proj.settings.width, proj.settings.height,
                                                        kResScaleBtns[i].shortEdge);
            ImGui::SetTooltip("%dx%d", nw, nh);
        }
    }

    ImGui::Spacing();
    if (ui::Button("Swap W <-> H", ImVec2(124, 24))) {
        setProjectCanvasSize(editor, proj.settings.height, proj.settings.width);
    }
    const auto [mw, mh] = findMediaClipAspectSize(proj, editor.selectedClip());
    ImGui::SameLine(0.0f, 6.0f);
    ImGui::BeginDisabled(mw <= 0 || mh <= 0);
    char matchLbl[48];
    if (mw > 0 && mh > 0)
        std::snprintf(matchLbl, sizeof matchLbl, "Match Clip (%dx%d)", mw, mh);
    else
        std::snprintf(matchLbl, sizeof matchLbl, "Match Clip (None)");
    if (ui::Button(matchLbl, ImVec2(150, 24))) {
        setProjectCanvasSize(editor, mw, mh);
    }
    ImGui::EndDisabled();

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextDisabled("Custom Size");
    ImGui::SetNextItemWidth(92.0f);
    ImGui::InputInt("W##canvw", &customW, 16, 128);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(92.0f);
    ImGui::InputInt("H##canvh", &customH, 16, 128);
    ImGui::SameLine();
    if (ui::PrimaryButton("Apply##canvapply", ImVec2(64, 24))) {
        setProjectCanvasSize(editor, customW, customH);
        ImGui::CloseCurrentPopup();
    }
    customW = std::clamp(customW, 64, 7680);
    customH = std::clamp(customH, 64, 7680);

    ImGui::EndPopup();
}

void sameLineWrap(float nextEstimatedWidth) {
    const float avail = ImGui::GetWindowContentRegionMax().x;
    const float lastRight = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    if (lastRight + spacing + nextEstimatedWidth <= avail) {
        ImGui::SameLine();
    }
}

struct TextStyleDrawResult {
    bool immediateChange = false;
    bool sliderChanged = false;
    bool sliderActivated = false;
    bool sliderDeactivated = false;
};

TextStyleDrawResult drawTextStyleFields(TextOverlay& tx, int activePresetIdx = -1,
                                        bool compactPresets = false,
                                        int* outClickedPreset = nullptr) {
    TextStyleDrawResult res;
    if (outClickedPreset) *outClickedPreset = -1;
    ImGui::PushID("txtstylefields");

    ImGui::TextDisabled("Style Presets:");
    struct PresetBtn {
        const char* label;
        CaptionStylePreset preset;
        float wrapW;
    };
    static constexpr PresetBtn kPresetBtns[] = {
        {"Sub##tp0", CaptionStylePreset::ClassicSubtitle, 56.0f},
        {"CapCut Pop##tp1", CaptionStylePreset::CapCutPop, 88.0f},
        {"Neon##tp2", CaptionStylePreset::NeonGlow, 56.0f},
        {"Badge##tp3", CaptionStylePreset::AccentBadge, 62.0f},
        {"Clean##tp4", CaptionStylePreset::MinimalShadow, 58.0f},
    };
    for (int i = 0; i < static_cast<int>(std::size(kPresetBtns)); ++i) {
        if (i > 0) sameLineWrap(kPresetBtns[i].wrapW);
        const bool isAct = (activePresetIdx == static_cast<int>(kPresetBtns[i].preset));
        if (ui::Button(kPresetBtns[i].label, ImVec2(0, compactPresets ? 24.0f : 22.0f), isAct)) {
            ops::applyCaptionPreset(tx, kPresetBtns[i].preset);
            res.immediateChange = true;
            if (outClickedPreset) *outClickedPreset = static_cast<int>(kPresetBtns[i].preset);
        }
    }

    int fontIdx = static_cast<int>(tx.fontStyle);
    const float fieldW = std::max(100.0f, ImGui::GetContentRegionAvail().x - 86.0f);
    ImGui::SetNextItemWidth(fieldW);
    if (ImGui::Combo("Font##txtfont", &fontIdx, kTextFontLabels,
                     static_cast<int>(std::size(kTextFontLabels)))) {
        tx.fontStyle = static_cast<TextFontStyle>(std::clamp(fontIdx, 0, 6));
        res.immediateChange = true;
    }

    static constexpr const char* kAlignLabels[] = {"Left", "Center", "Right"};
    int alignIdx = static_cast<int>(tx.align);
    ImGui::SetNextItemWidth(fieldW);
    if (ImGui::Combo("Align##txtalign", &alignIdx, kAlignLabels, 3)) {
        tx.align = static_cast<TextAlign>(std::clamp(alignIdx, 0, 2));
        res.immediateChange = true;
    }

    auto trackSlider = [&](bool changed) {
        if (ImGui::IsItemActivated()) res.sliderActivated = true;
        if (ImGui::IsItemDeactivated()) res.sliderDeactivated = true;
        if (changed) res.sliderChanged = true;
    };

    float fontSizeF = static_cast<float>(tx.fontSize);
    if (ui::SliderFloat("Font Size", &fontSizeF, 16.0f, 180.0f, "%.0f px")) {
        const int ns = std::clamp(static_cast<int>(std::lround(fontSizeF)), 12, 240);
        if (ns != tx.fontSize) {
            tx.fontSize = ns;
            res.sliderChanged = true;
        }
    }
    trackSlider(false);

    if (ImGui::ColorEdit3("Text Color", tx.color)) res.immediateChange = true;
    if (ImGui::ColorEdit3("Outline Col", tx.outlineColor)) res.immediateChange = true;

    float outW = tx.outlineWidth;
    const bool owCh = ui::SliderFloat("Outline W##txtow", &outW, 0.0f, 16.0f, "%.1f px");
    if (owCh) tx.outlineWidth = std::clamp(outW, 0.0f, 24.0f);
    trackSlider(owCh);

    if (ImGui::ColorEdit3("Glow Color", tx.glowColor)) res.immediateChange = true;

    float glAmt = tx.glowAmount * 100.0f;
    const bool glCh = ui::SliderFloat("Neon Glow", &glAmt, 0.0f, 100.0f, "%.0f%%");
    if (glCh) tx.glowAmount = std::clamp(glAmt / 100.0f, 0.0f, 1.0f);
    trackSlider(glCh);

    if (ImGui::ColorEdit3("Box Color", tx.bgColor)) res.immediateChange = true;

    float bgOp = tx.bgOpacity * 100.0f;
    const bool bgCh = ui::SliderFloat("Box Alpha", &bgOp, 0.0f, 100.0f, "%.0f%%");
    if (bgCh) tx.bgOpacity = std::clamp(bgOp / 100.0f, 0.0f, 1.0f);
    trackSlider(bgCh);

    if (ImGui::ColorEdit3("Box Border", tx.bgBorderColor)) res.immediateChange = true;

    float bgBW = tx.bgBorderWidth;
    const bool bbwCh = ui::SliderFloat("Border W##bgb", &bgBW, 0.0f, 16.0f, "%.1f px");
    if (bbwCh) tx.bgBorderWidth = std::clamp(bgBW, 0.0f, 24.0f);
    trackSlider(bbwCh);

    float bgRad = tx.bgRadius;
    const bool radCh = ui::SliderFloat("Box Radius", &bgRad, 0.0f, 60.0f, "%.0f px");
    if (radCh) tx.bgRadius = std::clamp(bgRad, 0.0f, 100.0f);
    trackSlider(radCh);

    if (ui::ToggleSwitch("Drop Shadow", &tx.shadow)) {
        res.immediateChange = true;
    }

    ImGui::PopID();
    return res;
}

std::uint64_t hashBytes(std::uint64_t h, const void* data, std::size_t n) {
    const auto* p = static_cast<const std::uint8_t*>(data);
    for (std::size_t i = 0; i < n; ++i) {
        h ^= p[i];
        h *= 1099511628211ULL;
    }
    return h;
}

std::uint64_t computeCaptionPreviewHash(std::uint64_t projVer, Time playhead, int pw, int ph,
                                        const AutoCaptionsDialogState& st) {
    std::uint64_t h = 14695981039346656037ULL;
    h = hashBytes(h, &projVer, sizeof projVer);
    if (st.previewUseVideoFrame) h = hashBytes(h, &playhead, sizeof playhead);
    h = hashBytes(h, &st.previewUseVideoFrame, sizeof st.previewUseVideoFrame);
    h = hashBytes(h, &pw, sizeof pw);
    h = hashBytes(h, &ph, sizeof ph);
    h = hashBytes(h, &st.posY, sizeof st.posY);
    h = hashBytes(h, &st.captionStyle.fontSize, sizeof st.captionStyle.fontSize);
    h = hashBytes(h, &st.captionStyle.fontStyle, sizeof st.captionStyle.fontStyle);
    h = hashBytes(h, &st.captionStyle.align, sizeof st.captionStyle.align);
    h = hashBytes(h, st.captionStyle.color, sizeof st.captionStyle.color);
    h = hashBytes(h, st.captionStyle.bgColor, sizeof st.captionStyle.bgColor);
    h = hashBytes(h, &st.captionStyle.bgOpacity, sizeof st.captionStyle.bgOpacity);
    h = hashBytes(h, st.captionStyle.bgBorderColor, sizeof st.captionStyle.bgBorderColor);
    h = hashBytes(h, &st.captionStyle.bgBorderWidth, sizeof st.captionStyle.bgBorderWidth);
    h = hashBytes(h, &st.captionStyle.bgRadius, sizeof st.captionStyle.bgRadius);
    h = hashBytes(h, st.captionStyle.outlineColor, sizeof st.captionStyle.outlineColor);
    h = hashBytes(h, &st.captionStyle.outlineWidth, sizeof st.captionStyle.outlineWidth);
    h = hashBytes(h, st.captionStyle.glowColor, sizeof st.captionStyle.glowColor);
    h = hashBytes(h, &st.captionStyle.glowAmount, sizeof st.captionStyle.glowAmount);
    h = hashBytes(h, &st.captionStyle.shadow, sizeof st.captionStyle.shadow);
    h = hashBytes(h, st.previewSampleText.data(), st.previewSampleText.size());
    return h;
}

std::string ellipsizeText(const std::string& s, float maxWidth) {
    if (maxWidth <= 8.0f || s.empty()) return "";
    if (ImGui::CalcTextSize(s.c_str()).x <= maxWidth) return s;

    const char* dots = "...";
    const float dotsW = ImGui::CalcTextSize(dots).x;
    if (maxWidth <= dotsW) return dots;

    std::size_t end = s.size();
    while (end > 0) {
        --end;
        // Step back to the start of a UTF-8 codepoint
        while (end > 0 && (static_cast<unsigned char>(s[end]) & 0xC0) == 0x80) {
            --end;
        }
        if (ImGui::CalcTextSize(s.data(), s.data() + end).x + dotsW <= maxWidth) {
            return s.substr(0, end) + dots;
        }
    }
    return dots;
}

void drawClipWaveform(ImDrawList* dl, const Clip& c, const AudioWaveform& wf, float x0, float x1,
                      float wy0, float wy1, float viewMinX, float viewMaxX, ImU32 color) {
    const float startX = std::max(x0 + 2.0f, viewMinX);
    const float endX = std::min(x1 - 2.0f, viewMaxX);
    if (endX <= startX || c.duration() <= 0) return;

    const float midY = (wy0 + wy1) * 0.5f;
    const float halfH = (wy1 - wy0) * 0.46f;
    const float clipW = std::max(1.0f, x1 - x0);
    const Time clipDur = c.duration();

    for (float px = startX; px < endX; px += 3.0f) {
        const double frac = std::clamp(static_cast<double>(px - x0) / clipW, 0.0, 1.0);
        const Time rel = static_cast<Time>(frac * static_cast<double>(clipDur));
        const Time srcT = c.in + c.timelineToSourceOffset(rel);
        float env = c.muted ? 0.0f : c.volume;
        if (c.fadeIn > 0 && rel < c.fadeIn) {
            env *= static_cast<float>(rel) / static_cast<float>(c.fadeIn);
        }
        if (c.fadeOut > 0 && clipDur - rel < c.fadeOut) {
            env *= static_cast<float>(clipDur - rel) / static_cast<float>(c.fadeOut);
        }
        const float amp = std::clamp(wf.peakAt(srcT) * env, 0.0f, 1.0f);
        const float dy = std::max(1.0f, amp * halfH);
        dl->AddLine(ImVec2(px, midY - dy), ImVec2(px, midY + dy), color, 1.5f);
    }
}

template <class Fn>
void applyControlEdit(Editor& editor, bool& inspectorGesture, bool changed, Fn&& fn) {
    if (ImGui::IsItemActivated() && !editor.inGesture()) {
        editor.beginGesture();
        inspectorGesture = true;
    }
    if (changed) {
        if (inspectorGesture && editor.inGesture())
            editor.gestureApply(std::forward<Fn>(fn));
        else
            editor.edit(std::forward<Fn>(fn));
    }
    if (ImGui::IsItemDeactivated() && inspectorGesture) {
        if (editor.inGesture()) editor.endGesture();
        inspectorGesture = false;
    }
}

const char* shapeKindLabel(ShapeKind k) {
    switch (k) {
        case ShapeKind::Rectangle:
            return "Rectangle";
        case ShapeKind::Circle:
            return "Circle";
        case ShapeKind::Triangle:
            return "Triangle";
        case ShapeKind::Star:
            return "Star";
        case ShapeKind::Arrow:
            return "Arrow";
    }
    return "Rectangle";
}

void drawShapedUiLabel(ImDrawList* dl, ShapedTextCache& cache, const std::string& text,
                       TextFontStyle style, ImVec2 pos, float maxW, ImU32 color) {
    if (text.empty()) return;
    if (!hasNonAscii(text)) {
        dl->AddText(pos, color, text.c_str());
        return;
    }
    const int px2x = std::clamp(static_cast<int>(std::lround(ImGui::GetFontSize() * 2.0f)), 20, 64);
    const auto st = cache.get(text, style, px2x, static_cast<int>(std::max(32.0f, maxW) * 2.0f));
    if (st.tex) {
        dl->AddImage(st.tex, pos, ImVec2(pos.x + st.texW * 0.5f, pos.y + st.texH * 0.5f),
                     ImVec2(0, 0), ImVec2(1, 1), color);
    } else {
        dl->AddText(pos, color, text.c_str());
    }
}

constexpr float kUiShapeScaleInv = 0.5f;

std::size_t utf8PrevCp(const std::string& s, std::size_t pos) {
    if (pos == 0) return 0;
    --pos;
    while (pos > 0 && (static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80) --pos;
    return pos;
}

std::size_t utf8NextCp(const std::string& s, std::size_t pos) {
    if (pos >= s.size()) return s.size();
    ++pos;
    while (pos < s.size() && (static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80) ++pos;
    return pos;
}

std::size_t clampUtf8Boundary(const std::string& s, std::size_t pos) {
    pos = std::min(pos, s.size());
    while (pos > 0 && pos < s.size() && (static_cast<unsigned char>(s[pos]) & 0xC0) == 0x80) {
        --pos;
    }
    return pos;
}

std::string normalizeClipboardUtf8(const char* raw) {
    std::string out;
    if (!raw) return out;
    for (const char* p = raw; *p; ++p) {
        if (*p == '\r') {
            if (p[1] == '\n') continue;
            out.push_back('\n');
        } else {
            out.push_back(*p);
        }
    }
    return out;
}

const TextRenderer::ShapedUiLine* findUiLine(const TextRenderer::ShapedUiText* layout,
                                            std::size_t bytePos, std::size_t* outIdx = nullptr) {
    if (!layout || layout->lines.empty()) {
        if (outIdx) *outIdx = 0;
        return nullptr;
    }
    for (std::size_t i = 0; i < layout->lines.size(); ++i) {
        if (bytePos <= layout->lines[i].byteEnd || i + 1 == layout->lines.size()) {
            if (outIdx) *outIdx = i;
            return &layout->lines[i];
        }
    }
    if (outIdx) *outIdx = layout->lines.size() - 1;
    return &layout->lines.back();
}

float layoutXForByte(const TextRenderer::ShapedUiLine& line, std::size_t bytePos) {
    if (line.stops.empty()) return 1.0f;
    bytePos = std::clamp(bytePos, line.byteStart, line.byteEnd);
    for (std::size_t i = 0; i < line.stops.size(); ++i) {
        if (line.stops[i].byteOffset == bytePos) {
            return line.stops[i].x * kUiShapeScaleInv;
        }
        if (line.stops[i].byteOffset > bytePos) {
            if (i == 0) return line.stops[0].x * kUiShapeScaleInv;
            const auto& a = line.stops[i - 1];
            const auto& b = line.stops[i];
            const std::size_t span = b.byteOffset - a.byteOffset;
            const float t = span > 0 ? static_cast<float>(bytePos - a.byteOffset) / span : 0.0f;
            return (a.x + (b.x - a.x) * t) * kUiShapeScaleInv;
        }
    }
    return line.stops.back().x * kUiShapeScaleInv;
}

std::size_t hitTestLine(const TextRenderer::ShapedUiLine& line, float relX) {
    if (line.stops.empty()) return line.byteStart;
    const float targetPx = relX / kUiShapeScaleInv;
    std::size_t bestStop = line.stops[0].byteOffset;
    float bestDist = std::abs(line.stops[0].x - targetPx);
    for (std::size_t i = 1; i < line.stops.size(); ++i) {
        const float d = std::abs(line.stops[i].x - targetPx);
        if (d < bestDist) {
            bestDist = d;
            bestStop = line.stops[i].byteOffset;
        }
    }
    return bestStop;
}

std::size_t hitTestLayout(const TextRenderer::ShapedUiText* layout, float relX, float relY) {
    if (!layout || layout->lines.empty()) return 0;
    std::size_t bestLine = layout->lines.size() - 1;
    if (relY <= layout->lines[0].yTop * kUiShapeScaleInv) {
        bestLine = 0;
    } else {
        for (std::size_t i = 0; i < layout->lines.size(); ++i) {
            const float yMidNext = (i + 1 < layout->lines.size())
                                       ? (layout->lines[i].yBottom + layout->lines[i + 1].yTop) *
                                             0.5f * kUiShapeScaleInv
                                       : layout->lines[i].yBottom * kUiShapeScaleInv;
            if (relY < yMidNext) {
                bestLine = i;
                break;
            }
        }
    }
    return hitTestLine(layout->lines[bestLine], relX);
}

std::size_t moveClusterLeft(const TextRenderer::ShapedUiText* layout, const std::string& text,
                            std::size_t cursor) {
    if (cursor == 0) return 0;
    std::size_t li = 0;
    const auto* line = findUiLine(layout, cursor, &li);
    if (!line) return utf8PrevCp(text, cursor);
    if (cursor <= line->byteStart) {
        return (li > 0) ? layout->lines[li - 1].byteEnd : 0;
    }
    for (std::size_t i = line->stops.size(); i-- > 0;) {
        if (line->stops[i].byteOffset < cursor) return line->stops[i].byteOffset;
    }
    return line->byteStart;
}

std::size_t moveClusterRight(const TextRenderer::ShapedUiText* layout, const std::string& text,
                             std::size_t cursor) {
    if (cursor >= text.size()) return text.size();
    std::size_t li = 0;
    const auto* line = findUiLine(layout, cursor, &li);
    if (!line) return utf8NextCp(text, cursor);
    if (cursor >= line->byteEnd) {
        return (li + 1 < layout->lines.size()) ? layout->lines[li + 1].byteStart : text.size();
    }
    for (const auto& stop : line->stops) {
        if (stop.byteOffset > cursor) return stop.byteOffset;
    }
    return line->byteEnd;
}

bool isWordBreakByte(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

std::size_t moveWordLeft(const TextRenderer::ShapedUiText* layout, const std::string& text,
                         std::size_t cursor) {
    if (cursor == 0) return 0;
    while (cursor > 0 && isWordBreakByte(text[cursor - 1])) {
        const std::size_t next = moveClusterLeft(layout, text, cursor);
        if (next == cursor) break;
        cursor = next;
    }
    while (cursor > 0 && !isWordBreakByte(text[cursor - 1])) {
        const std::size_t next = moveClusterLeft(layout, text, cursor);
        if (next == cursor) break;
        cursor = next;
    }
    return cursor;
}

std::size_t moveWordRight(const TextRenderer::ShapedUiText* layout, const std::string& text,
                          std::size_t cursor) {
    const std::size_t n = text.size();
    if (cursor >= n) return n;
    while (cursor < n && !isWordBreakByte(text[cursor])) {
        const std::size_t next = moveClusterRight(layout, text, cursor);
        if (next == cursor) break;
        cursor = next;
    }
    while (cursor < n && isWordBreakByte(text[cursor])) {
        const std::size_t next = moveClusterRight(layout, text, cursor);
        if (next == cursor) break;
        cursor = next;
    }
    return cursor;
}

bool drawShapedTextInput(const char* strId, std::string& text, TextFontStyle fontStyle,
                         ShapedTextCache& shapedText, TimelineViewState::ShapedTextInputState& state,
                         int clipId, float boxW) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    ImGuiContext& g = *GImGui;
    const ImGuiIO& io = g.IO;
    const ImGuiStyle& style = g.Style;
    const ImGuiID id = window->GetID(strId);

    if (state.clipId != clipId) {
        if (g.ActiveId == id) ImGui::ClearActiveID();
        state = {};
        state.clipId = clipId;
        state.cursor = text.size();
        state.selAnchor = state.cursor;
    }
    state.cursor = clampUtf8Boundary(text, state.cursor);
    state.selAnchor = clampUtf8Boundary(text, state.selAnchor);

    const int px2x = std::clamp(
        static_cast<int>(std::lround(ImGui::GetFontSize() * 1.15f * 2.0f)), 24, 64);
    auto stRes = shapedText.get(text, fontStyle, px2x, 0);
    const TextRenderer::ShapedUiText* layout = stRes.layout;

    constexpr float kPadX = 10.0f;
    constexpr float kPadY = 8.0f;
    const float fallbackLineH = ImGui::GetTextLineHeight();
    const float lineH =
        (layout && layout->lineHeight > 0) ? layout->lineHeight * kUiShapeScaleInv : fallbackLineH;
    const float textH =
        (layout && layout->height > 0) ? layout->height * kUiShapeScaleInv : lineH;
    const float boxH = std::clamp(textH + kPadY * 2.0f + 6.0f, 60.0f, 132.0f);

    const ImVec2 pMin = window->DC.CursorPos;
    const ImVec2 pMax(pMin.x + boxW, pMin.y + boxH);
    const ImRect bb(pMin, pMax);

    ImGui::ItemSize(bb, style.FramePadding.y);
    if (!ImGui::ItemAdd(bb, id, &bb, ImGuiItemFlags_Inputable)) return false;

    const bool hovered =
        ImGui::ItemHoverable(bb, id, g.LastItemData.ItemFlags | ImGuiItemFlags_NoNavDisableMouseHover);
    if (hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_TextInput);

    const bool clicked = hovered && io.MouseClicked[0];
    const bool navActivated = (g.ActiveId != id) && (g.NavActivateId == id);
    const bool justActivated = (clicked || navActivated) && (g.ActiveId != id);

    if (justActivated) {
        ImGui::SetActiveID(id, window);
        ImGui::SetFocusID(id, window);
        ImGui::FocusWindow(window);
        state.cursorAnim = 0.0f;
        g.IO.InputQueueCharacters.resize(0);
        if (navActivated && !clicked) {
            state.selAnchor = 0;
            state.cursor = text.size();
        }
    }

    if (g.ActiveId == id && !hovered && (io.MouseClicked[0] || io.MouseClicked[1])) {
        ImGui::ClearActiveID();
        state.dragging = false;
    }

    bool edited = false;
    std::string nextText = text;
    const bool active = (g.ActiveId == id);

    if (active) {
        g.ActiveIdAllowOverlap = !state.dragging && !io.MouseDown[0];
        ImGui::SetActiveIdUsingAllKeyboardKeys();
        const ImGuiKey ownedKeys[] = {
            ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow,
            ImGuiKey_Home,      ImGuiKey_End,        ImGuiKey_Delete,  ImGuiKey_Backspace,
            ImGuiKey_Enter,     ImGuiKey_KeypadEnter};
        for (ImGuiKey k : ownedKeys) ImGui::SetKeyOwner(k, id);
        g.ActiveIdUsingNavDirMask |=
            (1 << ImGuiDir_Left) | (1 << ImGuiDir_Right) | (1 << ImGuiDir_Up) | (1 << ImGuiDir_Down);

        const float innerH = std::max(16.0f, boxH - kPadY * 2.0f);
        const float maxScrollY = std::max(0.0f, textH - innerH);
        if (hovered && maxScrollY > 0.5f && io.MouseWheel != 0.0f) {
            state.scrollY = std::clamp(state.scrollY - io.MouseWheel * lineH, 0.0f, maxScrollY);
        }

        // Mouse click, multi-click & drag selection
        const float relX = (io.MousePos.x - (pMin.x + kPadX)) + state.scrollX;
        const float relY = (io.MousePos.y - (pMin.y + kPadY)) + state.scrollY;
        if (clicked) {
            const std::size_t hit = hitTestLayout(layout, relX, relY);
            if (io.MouseClickedCount[0] >= 3) {
                if (const auto* ln = findUiLine(layout, hit)) {
                    state.selAnchor = ln->byteStart;
                    state.cursor = ln->byteEnd;
                }
                state.dragging = false;
            } else if (io.MouseDoubleClicked[0]) {
                std::size_t ws = hit;
                while (ws > 0 && !isWordBreakByte(nextText[ws - 1])) {
                    const std::size_t prev = moveClusterLeft(layout, nextText, ws);
                    if (prev == ws) break;
                    ws = prev;
                }
                std::size_t we = hit;
                while (we < nextText.size() && !isWordBreakByte(nextText[we])) {
                    const std::size_t nxt = moveClusterRight(layout, nextText, we);
                    if (nxt == we) break;
                    we = nxt;
                }
                state.selAnchor = ws;
                state.cursor = we;
                state.dragging = false;
            } else {
                state.cursor = hit;
                if (!io.KeyShift) state.selAnchor = hit;
                state.dragging = true;
            }
            state.preferredX = -1.0f;
            state.cursorAnim = 0.0f;
        } else if (state.dragging && io.MouseDown[0]) {
            state.cursor = hitTestLayout(layout, relX, relY);
            state.preferredX = -1.0f;
            state.cursorAnim = 0.0f;
        } else if (!io.MouseDown[0]) {
            state.dragging = false;
        }

        auto selRange = [&]() {
            return std::pair<std::size_t, std::size_t>{
                std::min(state.cursor, state.selAnchor),
                std::max(state.cursor, state.selAnchor)};
        };
        auto replaceSel = [&](const std::string& rep) {
            const auto [lo, hi] = selRange();
            nextText.replace(lo, hi - lo, rep);
            state.cursor = lo + rep.size();
            state.selAnchor = state.cursor;
            state.preferredX = -1.0f;
            state.cursorAnim = 0.0f;
            edited = true;
        };
        auto moveTo = [&](std::size_t pos, bool resetPrefX = true) {
            state.cursor = pos;
            if (!io.KeyShift) state.selAnchor = pos;
            if (resetPrefX) state.preferredX = -1.0f;
            state.cursorAnim = 0.0f;
        };

        if (!navActivated) {
            const bool ctrl = io.KeyCtrl;
            const bool hasSel = state.cursor != state.selAnchor;

            if (ctrl && ImGui::IsKeyPressed(ImGuiKey_A, false)) {
                state.selAnchor = 0;
                state.cursor = nextText.size();
                state.preferredX = -1.0f;
            } else if ((ctrl && ImGui::IsKeyPressed(ImGuiKey_C, false)) ||
                       (ctrl && ImGui::IsKeyPressed(ImGuiKey_Insert, false))) {
                if (hasSel) {
                    const auto [lo, hi] = selRange();
                    ImGui::SetClipboardText(nextText.substr(lo, hi - lo).c_str());
                }
            } else if ((ctrl && ImGui::IsKeyPressed(ImGuiKey_X, true)) ||
                       (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Delete, true))) {
                if (hasSel) {
                    const auto [lo, hi] = selRange();
                    ImGui::SetClipboardText(nextText.substr(lo, hi - lo).c_str());
                    replaceSel("");
                }
            } else if ((ctrl && ImGui::IsKeyPressed(ImGuiKey_V, true)) ||
                       (io.KeyShift && ImGui::IsKeyPressed(ImGuiKey_Insert, true))) {
                const std::string clipTxt = normalizeClipboardUtf8(ImGui::GetClipboardText());
                if (!clipTxt.empty() || hasSel) replaceSel(clipTxt);
            } else if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                ImGui::ClearActiveID();
                state.dragging = false;
            } else if (ImGui::IsKeyPressed(ImGuiKey_Backspace, true)) {
                if (hasSel) {
                    replaceSel("");
                } else if (state.cursor > 0) {
                    const std::size_t prev = ctrl ? moveWordLeft(layout, nextText, state.cursor)
                                                  : utf8PrevCp(nextText, state.cursor);
                    nextText.erase(prev, state.cursor - prev);
                    state.cursor = state.selAnchor = prev;
                    state.preferredX = -1.0f;
                    state.cursorAnim = 0.0f;
                    edited = true;
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_Delete, true)) {
                if (hasSel) {
                    replaceSel("");
                } else if (state.cursor < nextText.size()) {
                    const std::size_t nxt = ctrl ? moveWordRight(layout, nextText, state.cursor)
                                                 : utf8NextCp(nextText, state.cursor);
                    nextText.erase(state.cursor, nxt - state.cursor);
                    state.selAnchor = state.cursor;
                    state.preferredX = -1.0f;
                    state.cursorAnim = 0.0f;
                    edited = true;
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_Enter, true) ||
                       ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, true)) {
                if (ctrl) {
                    ImGui::ClearActiveID();
                    state.dragging = false;
                } else {
                    replaceSel("\n");
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow, true)) {
                if (!io.KeyShift && !ctrl && hasSel) {
                    moveTo(selRange().first);
                } else {
                    moveTo(ctrl ? moveWordLeft(layout, nextText, state.cursor)
                                : moveClusterLeft(layout, nextText, state.cursor));
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_RightArrow, true)) {
                if (!io.KeyShift && !ctrl && hasSel) {
                    moveTo(selRange().second);
                } else {
                    moveTo(ctrl ? moveWordRight(layout, nextText, state.cursor)
                                : moveClusterRight(layout, nextText, state.cursor));
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow, true)) {
                std::size_t li = 0;
                const auto* curLn = findUiLine(layout, state.cursor, &li);
                if (curLn && li > 0 && layout) {
                    if (state.preferredX < 0.0f) state.preferredX = layoutXForByte(*curLn, state.cursor);
                    moveTo(hitTestLine(layout->lines[li - 1], state.preferredX), false);
                } else {
                    moveTo(0);
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_DownArrow, true)) {
                std::size_t li = 0;
                const auto* curLn = findUiLine(layout, state.cursor, &li);
                if (curLn && layout && li + 1 < layout->lines.size()) {
                    if (state.preferredX < 0.0f) state.preferredX = layoutXForByte(*curLn, state.cursor);
                    moveTo(hitTestLine(layout->lines[li + 1], state.preferredX), false);
                } else {
                    moveTo(nextText.size());
                }
            } else if (ImGui::IsKeyPressed(ImGuiKey_Home, true)) {
                const auto* curLn = findUiLine(layout, state.cursor);
                moveTo((ctrl || !curLn) ? 0 : curLn->byteStart);
            } else if (ImGui::IsKeyPressed(ImGuiKey_End, true)) {
                const auto* curLn = findUiLine(layout, state.cursor);
                moveTo((ctrl || !curLn) ? nextText.size() : curLn->byteEnd);
            }

            if (g.IO.InputQueueCharacters.Size > 0) {
                std::string typed;
                for (int i = 0; i < g.IO.InputQueueCharacters.Size; ++i) {
                    unsigned int c = static_cast<unsigned int>(g.IO.InputQueueCharacters[i]);
                    if (c >= 0xD800 && c <= 0xDBFF && i + 1 < g.IO.InputQueueCharacters.Size) {
                        const unsigned int c2 =
                            static_cast<unsigned int>(g.IO.InputQueueCharacters[i + 1]);
                        if (c2 >= 0xDC00 && c2 <= 0xDFFF) {
                            c = 0x10000u + (((c - 0xD800u) << 10) | (c2 - 0xDC00u));
                            ++i;
                        }
                    }
                    if (c == 0 || c == '\r' || c == '\n' || (c < 0x20 && c != '\t')) continue;
                    if (c == '\t') {
                        typed.append("    ");
                        continue;
                    }
                    char u8[5];
                    const int n = ImTextCharToUtf8(u8, c);
                    if (n > 0) typed.append(u8, static_cast<std::size_t>(n));
                }
                g.IO.InputQueueCharacters.resize(0);
                if (!typed.empty()) replaceSel(typed);
            }
        }
    }

    if (edited) {
        text = nextText;
        stRes = shapedText.get(text, fontStyle, px2x, 0);
        layout = stRes.layout;
    }

    const TextRenderer::ShapedUiLine* curLine = findUiLine(layout, state.cursor);
    const float caretLocalX = curLine ? layoutXForByte(*curLine, state.cursor) : 1.0f;
    const float caretTopY = curLine ? (curLine->yTop * kUiShapeScaleInv) : 1.0f;
    const float caretBotY = curLine ? (curLine->yBottom * kUiShapeScaleInv) : (1.0f + lineH);

    const float innerW = std::max(16.0f, boxW - kPadX * 2.0f);
    const float innerH = std::max(16.0f, boxH - kPadY * 2.0f);
    const float drawTextW = layout ? (layout->width * kUiShapeScaleInv) : 0.0f;
    const float drawTextH = layout ? (layout->height * kUiShapeScaleInv) : lineH;
    const float maxScrollX = std::max(0.0f, drawTextW + 6.0f - innerW);
    const float maxScrollY = std::max(0.0f, drawTextH - innerH);

    if (g.ActiveId == id) {
        if (caretLocalX - state.scrollX > innerW - 4.0f) {
            state.scrollX = caretLocalX - (innerW - 4.0f);
        }
        if (caretLocalX - state.scrollX < 0.0f) state.scrollX = caretLocalX;
        if (caretBotY - state.scrollY > innerH) state.scrollY = caretBotY - innerH;
        if (caretTopY - state.scrollY < 0.0f) state.scrollY = caretTopY;
    }
    state.scrollX = std::clamp(state.scrollX, 0.0f, maxScrollX);
    state.scrollY = std::clamp(state.scrollY, 0.0f, maxScrollY);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ui::ThemePalette& t = ui::theme();
    const bool stillActive = (g.ActiveId == id);
    const ImU32 bgCol = (!stillActive && hovered) ? ImGui::GetColorU32(ImGuiCol_FrameBgHovered)
                                                  : ImGui::GetColorU32(ImGuiCol_FrameBg);
    const ImU32 borderCol = stillActive ? t.accent : (hovered ? t.borderHover : t.border);
    dl->AddRectFilled(pMin, pMax, bgCol, t.rounding);
    dl->AddRect(pMin, pMax, borderCol, t.rounding, 0, stillActive ? 1.5f : 1.0f);

    const float originX = pMin.x + kPadX - state.scrollX;
    const float originY = pMin.y + kPadY - state.scrollY;
    dl->PushClipRect(ImVec2(pMin.x + kPadX - 3.0f, pMin.y + kPadY - 2.0f),
                     ImVec2(pMax.x - kPadX + 3.0f, pMax.y - kPadY + 2.0f), true);

    if (stillActive && state.cursor != state.selAnchor && layout) {
        const std::size_t selLo = std::min(state.cursor, state.selAnchor);
        const std::size_t selHi = std::max(state.cursor, state.selAnchor);
        const ImU32 selCol = ImGui::GetColorU32(ImGuiCol_TextSelectedBg);
        for (const auto& ln : layout->lines) {
            if (selHi <= ln.byteStart || selLo > ln.byteEnd) {
                if (!(selLo <= ln.byteEnd && selHi > ln.byteEnd)) continue;
            }
            const bool charsSelected = (selLo < ln.byteEnd && selHi > ln.byteStart);
            const bool eolSelected = (selHi > ln.byteEnd && selLo <= ln.byteEnd);
            if (!charsSelected && !eolSelected) continue;
            const std::size_t lStart = std::max(selLo, ln.byteStart);
            const std::size_t lEnd = std::min(selHi, ln.byteEnd);
            const float sx0 = originX + layoutXForByte(ln, lStart);
            float sx1 = originX + layoutXForByte(ln, lEnd);
            if (eolSelected) sx1 += 6.0f;
            dl->AddRectFilled(
                ImVec2(sx0, originY + ln.yTop * kUiShapeScaleInv),
                ImVec2(sx1, originY + ln.yBottom * kUiShapeScaleInv), selCol);
        }
    }

    if (stRes.tex) {
        dl->AddImage(stRes.tex, ImVec2(originX, originY),
                     ImVec2(originX + stRes.texW * kUiShapeScaleInv,
                            originY + stRes.texH * kUiShapeScaleInv),
                     ImVec2(0, 0), ImVec2(1, 1), t.text);
    } else if (text.empty() && !stillActive) {
        dl->AddText(ImVec2(pMin.x + kPadX, pMin.y + kPadY), t.textMuted, "Click to type text...");
    }

    if (stillActive) {
        state.cursorAnim += io.DeltaTime;
        const bool showCaret = !g.IO.ConfigInputTextCursorBlink || state.cursorAnim <= 0.0f ||
                               std::fmod(state.cursorAnim, 1.20f) <= 0.80f;
        const float cx = std::floor(originX + caretLocalX);
        const float cy0 = originY + caretTopY;
        const float cy1 = originY + caretBotY;
        if (showCaret) {
            dl->AddLine(ImVec2(cx, cy0 + 1.0f), ImVec2(cx, cy1 - 1.0f), t.accentHover, 1.5f);
        }
        g.PlatformImeData.WantVisible = true;
        g.PlatformImeData.WantTextInput = true;
        g.PlatformImeData.InputPos = ImVec2(cx - 1.0f, cy0);
        g.PlatformImeData.InputLineHeight = std::max(12.0f, cy1 - cy0);
        g.PlatformImeData.ViewportId = window->Viewport->ID;
    }

    dl->PopClipRect();
    return edited;
}

}  // namespace

void drawMediaBinPanel(Editor& editor, PlaybackEngine& playback, ThumbnailCache& thumbs,
                       ShapedTextCache& shapedText, const UserSettings& settings,
                       const UiCallbacks& cb) {
    ImGui::Begin("Media Bin");

    if (ui::PrimaryButton("+ Import", ImVec2(92, 30))) {
        if (cb.onImportMedia) cb.onImportMedia();
    }
    ImGui::SameLine(0.0f, 5.0f);
    if (ui::Button("+ Text", ImVec2(58, 30))) {
        createConfiguredTextOverlayClip(editor, playback.playhead(), settings);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a Text overlay clip at the playhead");
    ImGui::SameLine(0.0f, 5.0f);
    if (ui::Button("+ Shape", ImVec2(66, 30))) {
        createConfiguredShapeOverlayClip(editor, playback.playhead(), settings);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add a vector Shape overlay clip at the playhead");
    ImGui::SameLine(0.0f, 5.0f);
    if (ui::Button(".SRT", ImVec2(44, 30))) {
        if (cb.onImportSubtitles) cb.onImportSubtitles();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Import .srt subtitle file onto a track");

    ImGui::TextDisabled("%zu media item%s", editor.project().assets.size(),
                        editor.project().assets.size() == 1 ? "" : "s");
    ImGui::Separator();

    if (editor.project().assets.empty()) {
        ImGui::Spacing();
        ImGui::TextDisabled(
            "Drop video, audio, image, or .srt files here,\n"
            "or click '+ Import', '+ Text', or '+ Shape'.");
        ImGui::End();
        return;
    }

    int appendAssetId = 0;
    int deleteAssetId = 0;

    ImGui::BeginChild("MediaList", ImVec2(0, 0), ImGuiChildFlags_None);
    for (const MediaAsset& a : editor.project().assets) {
        ImGui::PushID(a.id);
        const bool selected = (editor.selectedAsset == a.id);

        const ImVec2 cardMin = ImGui::GetCursorScreenPos();
        const float cardW = std::max(200.0f, ImGui::GetContentRegionAvail().x - 2.0f);
        const float rowH = 62.0f;
        const ImVec2 cardMax(cardMin.x + cardW, cardMin.y + rowH);

        const float btnSize = 26.0f;
        const float btnGap = 6.0f;
        const float rightPad = 8.0f;
        const float buttonsBlockW = btnSize * 2.0f + btnGap + rightPad;
        const float plusX = cardMax.x - buttonsBlockW;
        const float delX = plusX + btnSize + btnGap;
        const float btnY = cardMin.y + (rowH - btnSize) * 0.5f;

        if (ImGui::InvisibleButton("##asset", ImVec2(std::max(60.0f, cardW - buttonsBlockW - 6.0f), rowH))) {
            editor.selectedAsset = a.id;
            editor.clearSelection();
        }
        const bool cardHovered = ImGui::IsItemHovered();
        if (cardHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            appendAssetId = a.id;
        }
        if (cardHovered) {
            ImGui::SetTooltip("%s\nDouble-click or press '+' to add to timeline", a.name.c_str());
        }

        if (ImGui::BeginDragDropSource(ImGuiDragDropFlags_SourceAllowNullID)) {
            ImGui::SetDragDropPayload("VCUT_ASSET", &a.id, sizeof(int));
            ImGui::Text("Add %s", a.name.c_str());
            ImGui::EndDragDropSource();
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ui::ThemePalette& t = ui::theme();
        const ImU32 cardBg = selected ? t.cardSelected : (cardHovered ? t.cardHover : t.cardBg);
        const ImU32 cardBorder = selected ? t.cardBorderSel : t.cardBorder;
        dl->AddRectFilled(cardMin, cardMax, cardBg, t.rounding);
        dl->AddRect(cardMin, cardMax, cardBorder, t.rounding);

        const float thumbY = cardMin.y + (rowH - ThumbnailCache::kThumbH) * 0.5f;
        const ImVec2 thumbMin(cardMin.x + 6.0f, thumbY);
        const ImVec2 thumbMax(thumbMin.x + ThumbnailCache::kThumbW,
                              thumbMin.y + ThumbnailCache::kThumbH);
        dl->AddRectFilled(thumbMin, thumbMax, t.timelineBg, 4.0f);
        if (ImTextureID tid = thumbs.get(a)) {
            dl->AddImage(tid, thumbMin, thumbMax);
        } else {
            const char* badge = mediaBadge(a.type);
            const ImVec2 bsz = ImGui::CalcTextSize(badge);
            dl->AddText(ImVec2(thumbMin.x + (ThumbnailCache::kThumbW - bsz.x) * 0.5f,
                               thumbMin.y + (ThumbnailCache::kThumbH - bsz.y) * 0.5f),
                        t.textMuted, badge);
        }
        dl->AddRect(thumbMin, thumbMax, t.border, 4.0f);

        const float textX = thumbMax.x + 10.0f;
        const float textMaxX = std::max(textX + 16.0f, plusX - 8.0f);
        const float textMaxW = textMaxX - textX;

        const std::string displayTitle =
            hasNonAscii(a.name) ? a.name : ellipsizeText(a.name, textMaxW);
        char meta[128];
        if (a.type == MediaType::Image) {
            std::snprintf(meta, sizeof meta, "IMAGE  %dx%d", a.width, a.height);
        } else if (a.type == MediaType::Video) {
            std::snprintf(meta, sizeof meta, "%s  %dx%d%s", formatTime(a.duration).c_str(), a.width,
                          a.height, a.hasAudio ? "  [Audio]" : "");
        } else {
            std::snprintf(meta, sizeof meta, "AUDIO  %s", formatTime(a.duration).c_str());
        }
        const std::string displayMeta = ellipsizeText(meta, textMaxW);

        dl->PushClipRect(ImVec2(textX, cardMin.y + 4.0f), ImVec2(textMaxX, cardMax.y - 4.0f), true);
        drawShapedUiLabel(dl, shapedText, displayTitle, TextFontStyle::Auto,
                          ImVec2(textX, cardMin.y + 8.0f), textMaxW,
                          a.missing ? IM_COL32(255, 100, 100, 255) : t.text);
        dl->AddText(ImVec2(textX, cardMin.y + 33.0f), t.textMuted, displayMeta.c_str());
        dl->PopClipRect();

        ImGui::SetCursorScreenPos(ImVec2(plusX, btnY));
        if (ui::CircleActionButton("##add", false, btnSize)) appendAssetId = a.id;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Add to timeline");

        ImGui::SetCursorScreenPos(ImVec2(delX, btnY));
        if (ui::CircleActionButton("##del", true, btnSize)) deleteAssetId = a.id;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Remove from project");

        ImGui::SetCursorScreenPos(ImVec2(cardMin.x, cardMax.y + 6.0f));
        ImGui::Dummy(ImVec2(1.0f, 0.0f));
        ImGui::PopID();
    }
    ImGui::EndChild();

    if (appendAssetId != 0) {
        int newClip = 0;
        editor.edit([&](Project& p) {
            newClip = ops::appendClip(p, appendAssetId);
            return newClip != 0;
        });
        if (newClip != 0) editor.selectSingleClip(newClip);
    }
    if (deleteAssetId != 0) {
        editor.edit([&](Project& p) { return ops::removeAsset(p, deleteAssetId); });
        if (editor.selectedAsset == deleteAssetId) editor.selectedAsset = 0;
    }

    ImGui::End();
}

void drawPreviewPanel(Editor& editor, PlaybackEngine& playback, TimelineViewState& view,
                      GlTexture& previewTex) {
    ImGui::Begin("Preview");

    const Project& proj = editor.project();
    const Time curPlayhead = playback.playhead();
    const Track* selTrack = nullptr;
    const Clip* selClip = ops::findClip(proj, editor.selectedClip(), &selTrack);
    const bool selMediaVisual =
        selClip && selTrack && selTrack->kind == TrackKind::Video && !selClip->isText &&
        !selClip->isShape;

    // Compact Canvas Aspect & Framing bar
    const std::string aspectLabel = formatAspectRatio(proj.settings.width, proj.settings.height);
    char ratioBtnLbl[64];
    std::snprintf(ratioBtnLbl, sizeof ratioBtnLbl, "Ratio %s (%dx%d)", aspectLabel.c_str(),
                  proj.settings.width, proj.settings.height);
    bool openRatioPopup = false;
    if (ui::Button(ratioBtnLbl, ImVec2(0, 23))) {
        openRatioPopup = true;
        ImGui::OpenPopup("##preview_ratio_popup");
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Change canvas aspect ratio & resolution");
    ImGui::SameLine(0.0f, 5.0f);
    if (ui::Button("Swap##prevswap", ImVec2(0, 23))) {
        setProjectCanvasSize(editor, proj.settings.height, proj.settings.width);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Swap width and height (Landscape <-> Portrait)");
    if (selMediaVisual) {
        const int selCid = selClip->id;
        const bool isFill = (selClip->fitMode == ClipFitMode::Fill);
        ImGui::SameLine(0.0f, 8.0f);
        if (ui::Button("Fit##prevfit", ImVec2(0, 23), !isFill)) {
            editor.edit([selCid](Project& p) {
                if (auto r = ops::findClip(p, selCid); r && r.clip->fitMode != ClipFitMode::Fit) {
                    r.clip->fitMode = ClipFitMode::Fit;
                    return true;
                }
                return false;
            });
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fit whole clip inside canvas");
        ImGui::SameLine(0.0f, 3.0f);
        if (ui::Button("Fill##prevfill", ImVec2(0, 23), isFill)) {
            editor.edit([selCid](Project& p) {
                if (auto r = ops::findClip(p, selCid); r && r.clip->fitMode != ClipFitMode::Fill) {
                    r.clip->fitMode = ClipFitMode::Fill;
                    return true;
                }
                return false;
            });
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Scale & crop clip to fill canvas aspect");
    }
    drawCanvasAspectPopup("##preview_ratio_popup", editor, openRatioPopup);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float controlsH = 70.0f;
    const float canvasW = std::max(64.0f, avail.x);
    const float canvasH = std::max(64.0f, avail.y - controlsH);

    const FitRect fit = fitRect(proj.settings.width, proj.settings.height,
                                static_cast<int>(canvasW), static_cast<int>(canvasH));
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImVec2 canvasMax(origin.x + canvasW, origin.y + canvasH);
    const ImVec2 pMin(origin.x + fit.x, origin.y + fit.y);
    const ImVec2 pMax(pMin.x + fit.w, pMin.y + fit.h);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(origin, canvasMax, IM_COL32(14, 15, 19, 255), 4.0f);
    if (previewTex.valid()) {
        dl->AddImage(previewTex.imguiId(), pMin, pMax);
    }
    dl->AddRect(pMin, pMax, IM_COL32(72, 80, 96, 255), 0.0f, 0, 1.25f);

    // Interactive on-canvas selection overlay & drag/scale handles for the selected clip
    const bool showOverlay = selClip && selTrack && selTrack->kind == TrackKind::Video &&
                             !selTrack->hidden && selClip->contains(curPlayhead) && fit.w > 8 &&
                             fit.h > 8;

    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;
    const bool previewHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

    if (showOverlay) {
        const FitRect cBox =
            playback.clipScreenBox(proj, *selClip, proj.settings.width, proj.settings.height);
        if (cBox.w > 0 && cBox.h > 0) {
            const float sx = static_cast<float>(fit.w) / static_cast<float>(proj.settings.width);
            const float sy = static_cast<float>(fit.h) / static_cast<float>(proj.settings.height);
            const ImVec2 bMin(pMin.x + cBox.x * sx, pMin.y + cBox.y * sy);
            const ImVec2 bMax(pMin.x + (cBox.x + cBox.w) * sx, pMin.y + (cBox.y + cBox.h) * sy);

            const ui::ThemePalette& t = ui::theme();
            dl->PushClipRect(origin, canvasMax, true);
            dl->AddRect(bMin, bMax, t.accentHover, 0.0f, 0, 1.5f);

            const float hr = 5.5f;
            const ImVec2 corners[4] = {
                bMin,
                ImVec2(bMax.x, bMin.y),
                ImVec2(bMin.x, bMax.y),
                bMax,
            };
            bool onCorner = false;
            for (const ImVec2& c : corners) {
                dl->AddRectFilled(ImVec2(c.x - hr, c.y - hr), ImVec2(c.x + hr, c.y + hr),
                                  t.knobInner, 2.0f);
                dl->AddRect(ImVec2(c.x - hr, c.y - hr), ImVec2(c.x + hr, c.y + hr), t.accent, 2.0f);
                if (std::fabs(mouse.x - c.x) <= hr + 4.0f &&
                    std::fabs(mouse.y - c.y) <= hr + 4.0f) {
                    onCorner = true;
                }
            }
            dl->PopClipRect();

            const bool insideBox = (mouse.x >= bMin.x && mouse.x <= bMax.x && mouse.y >= bMin.y &&
                                    mouse.y <= bMax.y);
            const bool insideViewport = (mouse.x >= origin.x && mouse.x <= canvasMax.x &&
                                         mouse.y >= origin.y && mouse.y <= canvasMax.y);
            if (previewHovered && view.previewDragKind == TimelineViewState::PreviewDragKind::None &&
                insideViewport) {
                if (onCorner)
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
                else if (insideBox)
                    ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
            }

            if (previewHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                (onCorner || insideBox) && insideViewport) {
                view.previewDragKind = onCorner ? TimelineViewState::PreviewDragKind::Scale
                                                : TimelineViewState::PreviewDragKind::Move;
                view.previewDragClipId = selClip->id;
                view.previewStartMouseX = mouse.x;
                view.previewStartMouseY = mouse.y;
                view.previewOrigPosX = selClip->posX;
                view.previewOrigPosY = selClip->posY;
                view.previewOrigScale = selClip->scale;
                editor.beginGesture();
            }
        }
    }

    if (view.previewDragKind != TimelineViewState::PreviewDragKind::None) {
        if (ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            const int cid = view.previewDragClipId;
            if (view.previewDragKind == TimelineViewState::PreviewDragKind::Move) {
                float nx = view.previewOrigPosX + (mouse.x - view.previewStartMouseX) / fit.w;
                float ny = view.previewOrigPosY + (mouse.y - view.previewStartMouseY) / fit.h;
                if (std::fabs(nx) < 0.015f) nx = 0.0f;
                if (std::fabs(ny) < 0.015f) ny = 0.0f;
                nx = std::clamp(nx, -1.5f, 1.5f);
                ny = std::clamp(ny, -1.5f, 1.5f);
                editor.gestureApply([cid, nx, ny](Project& p) {
                    if (auto r = ops::findClip(p, cid)) {
                        r.clip->posX = nx;
                        r.clip->posY = ny;
                        return true;
                    }
                    return false;
                });
            } else {
                const float cx = pMin.x + (0.5f + view.previewOrigPosX) * fit.w;
                const float cy = pMin.y + (0.5f + view.previewOrigPosY) * fit.h;
                const float d0 = std::hypot(view.previewStartMouseX - cx, view.previewStartMouseY - cy);
                const float d1 = std::hypot(mouse.x - cx, mouse.y - cy);
                if (d0 > 8.0f) {
                    const float newScale =
                        std::clamp(view.previewOrigScale * (d1 / d0), 0.1f, 4.0f);
                    editor.gestureApply([cid, newScale](Project& p) {
                        if (auto r = ops::findClip(p, cid)) {
                            r.clip->scale = newScale;
                            return true;
                        }
                        return false;
                    });
                }
            }
        } else {
            if (editor.inGesture()) editor.endGesture();
            view.previewDragKind = TimelineViewState::PreviewDragKind::None;
            view.previewDragClipId = 0;
        }
    }

    ImGui::Dummy(ImVec2(canvasW, canvasH));

    // Scrubber bar
    const Time dur = std::max(proj.duration(), Time{1});
    float sec = static_cast<float>(toSeconds(curPlayhead));
    const float maxSec = static_cast<float>(toSeconds(dur));
    if (ui::ScrubberBar("##scrub", &sec, maxSec)) {
        playback.pause();
        playback.seek(fromSeconds(sec));
    }

    // Transport buttons
    const float transportY = ImGui::GetCursorPosY();
    ImGui::SetCursorPosY(transportY + 3.0f);
    if (ui::TransportButton("##start", ui::TransportIcon::SkipStart)) playback.seek(0);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Jump to Start (Home)");
    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY + 3.0f);
    if (ui::TransportButton("##prev", ui::TransportIcon::StepBack)) playback.stepFrames(proj, -1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Previous Frame (Left)");
    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY);
    if (ui::TransportButton(
            "##play", playback.isPlaying() ? ui::TransportIcon::Pause : ui::TransportIcon::Play,
            true)) {
        playback.togglePlay();
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Play / Pause (Space)  |  Shuttle: J / K / L");
    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY + 3.0f);
    if (ui::TransportButton("##next", ui::TransportIcon::StepFwd)) playback.stepFrames(proj, 1);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Next Frame (Right)");
    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY + 3.0f);
    if (ui::TransportButton("##end", ui::TransportIcon::SkipEnd)) {
        playback.pause();
        playback.seek(proj.duration());
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Jump to End");

    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY + 7.0f);
    bool loop = playback.loop();
    if (ui::ToggleSwitch("Loop", &loop)) playback.setLoop(loop);

    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY + 7.0f);
    const float pSpeed = playback.playbackSpeed();
    if (playback.isPlaying() && std::fabs(pSpeed - 1.0f) > 0.05f) {
        ImGui::Text(" %s / %s (%.0fx)", formatTime(curPlayhead).c_str(),
                    formatTime(proj.duration()).c_str(), pSpeed);
    } else {
        ImGui::Text(" %s / %s", formatTime(curPlayhead).c_str(),
                    formatTime(proj.duration()).c_str());
    }

    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY + 3.0f);
    const bool muted = playback.masterMuted();
    if (ui::Button(muted ? "Muted" : "Audio", ImVec2(58, 28), !muted)) {
        playback.setMasterMuted(!muted);
    }
    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY + 5.0f);
    float vol = playback.masterVolume() * 100.0f;
    if (ui::SliderFloat("##mastervol", &vol, 0.0f, 150.0f, "%.0f%%", 82.0f)) {
        playback.setMasterVolume(vol / 100.0f);
    }

    // Live stereo peak level meter
    ImGui::SameLine();
    ImGui::SetCursorPosY(transportY + 7.0f);
    const ImVec2 meterPos = ImGui::GetCursorScreenPos();
    drawStereoMeter(dl, meterPos, 64.0f, 20.0f, playback.peakLeft(), playback.peakRight());
    ImGui::Dummy(ImVec2(64.0f, 20.0f));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Stereo Output Level (L / R)");

    ImGui::End();
}

void drawInspectorPanel(Editor& editor, PlaybackEngine& playback, TimelineViewState& view,
                        ShapedTextCache& shapedText, const UiCallbacks& cb) {
    ImGui::Begin("Inspector");

    static bool inspectorGesture = false;
    static int gestureClipId = 0;

    const Project& proj = editor.project();
    const Track* clipTrack = nullptr;
    const Clip* clip = ops::findClip(proj, editor.selectedClip(), &clipTrack);

    if (inspectorGesture && (!clip || clip->id != gestureClipId)) {
        if (editor.inGesture()) editor.endGesture();
        inspectorGesture = false;
        gestureClipId = 0;
    }
    if (view.textInput.clipId != 0 && (!clip || clip->id != view.textInput.clipId)) {
        view.textInput = {};
    }

    if (editor.selectionCount() > 1) {
        ui::SectionTitle("Multi-Clip Selection");
        ImGui::Text("%zu clips selected on timeline", editor.selectionCount());
        const float bw = std::max(52.0f, (ImGui::GetContentRegionAvail().x - 12.0f) * 0.25f);
        if (ui::Button("Copy##mc", ImVec2(bw, 26))) copySelectedClips(editor, view);
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::Button("Dup##mc", ImVec2(bw, 26))) duplicateSelectedClips(editor);
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::Button("Del##mc", ImVec2(bw, 26))) deleteSelectedClips(editor, false);
        ImGui::SameLine(0.0f, 4.0f);
        if (ui::Button("Ripple##mc", ImVec2(bw, 26))) deleteSelectedClips(editor, true);
        ImGui::Separator();
    }

    if (clip) {
        const bool isSynthetic = clip->isText || clip->isShape;
        const MediaAsset* asset = isSynthetic ? nullptr : proj.findAsset(clip->assetId);
        const int clipId = clip->id;
        gestureClipId = clipId;
        const bool isVisual =
            isSynthetic || (clipTrack && clipTrack->kind == TrackKind::Video);

        ui::SectionTitle(editor.selectionCount() > 1 ? "Primary Selected Clip" : "Selected Clip");
        ImGui::TextWrapped("Source: %s",
                           clip->isText    ? "Text Overlay"
                           : clip->isShape ? shapeKindLabel(clip->shape.kind)
                                           : (asset ? asset->name.c_str() : "(unknown)"));
        ImGui::Text("Track:  %s", clipTrack ? clipTrack->name.c_str() : "");
        ImGui::Text("Length: %s", formatTime(clip->duration()).c_str());
        ImGui::Text("Range:  %s - %s", formatTime(clip->start).c_str(),
                    formatTime(clip->end()).c_str());

        if (clip->isText && boldCollapsingHeader("Text & Style Effects", ImGuiTreeNodeFlags_DefaultOpen)) {
            const float boxW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
            std::string editedText = clip->text.content;
            const bool edited = drawShapedTextInput("##txtcontent", editedText, clip->text.fontStyle,
                                                    shapedText, view.textInput, clipId, boxW);
            applyControlEdit(editor, inspectorGesture, edited,
                             [clipId, s = std::move(editedText)](Project& p) {
                                 if (auto r = ops::findClip(p, clipId)) {
                                     if (r.clip->text.content == s) return false;
                                     r.clip->text.content = s;
                                     return true;
                                 }
                                 return false;
                             });

            TextOverlay editedStyle = clip->text;
            const TextStyleDrawResult sr = drawTextStyleFields(editedStyle);
            if (sr.sliderActivated && !editor.inGesture()) {
                editor.beginGesture();
                inspectorGesture = true;
            }
            if (sr.immediateChange) {
                editor.edit([clipId, editedStyle](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->text = editedStyle;
                        return true;
                    }
                    return false;
                });
            } else if (sr.sliderChanged) {
                auto applyFn = [clipId, editedStyle](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->text = editedStyle;
                        return true;
                    }
                    return false;
                };
                if (inspectorGesture && editor.inGesture())
                    editor.gestureApply(applyFn);
                else
                    editor.edit(applyFn);
            }
            if (sr.sliderDeactivated && inspectorGesture) {
                if (editor.inGesture()) editor.endGesture();
                inspectorGesture = false;
            }
        }

        if (clip->isShape && boldCollapsingHeader("Shape Style", ImGuiTreeNodeFlags_DefaultOpen)) {
            static constexpr const char* kShapeLabels[] = {
                "Rectangle", "Circle / Ellipse", "Triangle", "Star", "Arrow",
            };
            int sIdx = static_cast<int>(clip->shape.kind);
            if (ImGui::Combo("Shape##shpkind", &sIdx, kShapeLabels, 5)) {
                editor.edit([clipId, sIdx](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->shape.kind = static_cast<ShapeKind>(std::clamp(sIdx, 0, 4));
                        return true;
                    }
                    return false;
                });
            }

            float sw = clip->shape.width;
            const bool swChanged = ui::SliderFloat("Width##shpw", &sw, 40.0f, 2560.0f, "%.0f px");
            applyControlEdit(editor, inspectorGesture, swChanged, [clipId, sw](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->shape.width = std::clamp(sw, 20.0f, 3840.0f);
                    return true;
                }
                return false;
            });

            float shH = clip->shape.height;
            const bool shChanged = ui::SliderFloat("Height##shph", &shH, 40.0f, 2560.0f, "%.0f px");
            applyControlEdit(editor, inspectorGesture, shChanged, [clipId, shH](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->shape.height = std::clamp(shH, 20.0f, 3840.0f);
                    return true;
                }
                return false;
            });

            if (clip->shape.kind == ShapeKind::Rectangle) {
                float cr = clip->shape.cornerRadius;
                const bool crChanged = ui::SliderFloat("Corner Rad", &cr, 0.0f, 200.0f, "%.0f px");
                applyControlEdit(editor, inspectorGesture, crChanged, [clipId, cr](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->shape.cornerRadius = std::clamp(cr, 0.0f, 400.0f);
                        return true;
                    }
                    return false;
                });
            }

            float fcol[3] = {clip->shape.fillColor[0], clip->shape.fillColor[1],
                             clip->shape.fillColor[2]};
            if (ImGui::ColorEdit3("Fill Color", fcol)) {
                editor.edit([clipId, fcol](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        for (int i = 0; i < 3; ++i) r.clip->shape.fillColor[i] = fcol[i];
                        return true;
                    }
                    return false;
                });
            }

            float fop = clip->shape.fillOpacity * 100.0f;
            const bool fopChanged = ui::SliderFloat("Fill Alpha", &fop, 0.0f, 100.0f, "%.0f%%");
            applyControlEdit(editor, inspectorGesture, fopChanged, [clipId, fop](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->shape.fillOpacity = std::clamp(fop / 100.0f, 0.0f, 1.0f);
                    return true;
                }
                return false;
            });

            float bcol[3] = {clip->shape.borderColor[0], clip->shape.borderColor[1],
                             clip->shape.borderColor[2]};
            if (ImGui::ColorEdit3("Border Col", bcol)) {
                editor.edit([clipId, bcol](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        for (int i = 0; i < 3; ++i) r.clip->shape.borderColor[i] = bcol[i];
                        return true;
                    }
                    return false;
                });
            }

            float bw = clip->shape.borderWidth;
            const bool bwChanged = ui::SliderFloat("Border W##shpbw", &bw, 0.0f, 40.0f, "%.1f px");
            applyControlEdit(editor, inspectorGesture, bwChanged, [clipId, bw](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->shape.borderWidth = std::clamp(bw, 0.0f, 80.0f);
                    return true;
                }
                return false;
            });

            float bop = clip->shape.borderOpacity * 100.0f;
            const bool bopChanged =
                ui::SliderFloat("Border Alpha", &bop, 0.0f, 100.0f, "%.0f%%");
            applyControlEdit(editor, inspectorGesture, bopChanged, [clipId, bop](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->shape.borderOpacity = std::clamp(bop / 100.0f, 0.0f, 1.0f);
                    return true;
                }
                return false;
            });

            bool sh = clip->shape.shadow;
            if (ui::ToggleSwitch("Drop Shadow##shpsh", &sh)) {
                editor.edit([clipId, sh](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->shape.shadow = sh;
                        return true;
                    }
                    return false;
                });
            }
        }

        if (isVisual && boldCollapsingHeader("Transform & Opacity", ImGuiTreeNodeFlags_DefaultOpen)) {
            if (!isSynthetic) {
                const bool isFill = (clip->fitMode == ClipFitMode::Fill);
                const float halfW = std::max(72.0f, (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f);
                if (ui::Button("Fit (Contain)##trfit", ImVec2(halfW, 24), !isFill)) {
                    editor.edit([clipId](Project& p) {
                        if (auto r = ops::findClip(p, clipId);
                            r && r.clip->fitMode != ClipFitMode::Fit) {
                            r.clip->fitMode = ClipFitMode::Fit;
                            return true;
                        }
                        return false;
                    });
                }
                ImGui::SameLine(0.0f, 6.0f);
                if (ui::Button("Fill (Cover)##trfill", ImVec2(halfW, 24), isFill)) {
                    editor.edit([clipId](Project& p) {
                        if (auto r = ops::findClip(p, clipId);
                            r && r.clip->fitMode != ClipFitMode::Fill) {
                            r.clip->fitMode = ClipFitMode::Fill;
                            return true;
                        }
                        return false;
                    });
                }
                if (ImGui::IsItemHovered()) {
                    ImGui::SetTooltip("Scale to fill canvas edge-to-edge without black bars");
                }
            }

            float scPct = clip->scale * 100.0f;
            const bool scChanged = ui::SliderFloat("Scale", &scPct, 10.0f, 400.0f, "%.0f%%");
            applyControlEdit(editor, inspectorGesture, scChanged, [clipId, scPct](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->scale = std::clamp(scPct / 100.0f, 0.1f, 4.0f);
                    return true;
                }
                return false;
            });

            float pxPct = clip->posX * 100.0f;
            const bool pxChanged = ui::SliderFloat("Pos X", &pxPct, -100.0f, 100.0f, "%.0f%%");
            applyControlEdit(editor, inspectorGesture, pxChanged, [clipId, pxPct](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->posX = std::clamp(pxPct / 100.0f, -1.5f, 1.5f);
                    return true;
                }
                return false;
            });

            float pyPct = clip->posY * 100.0f;
            const bool pyChanged = ui::SliderFloat("Pos Y", &pyPct, -100.0f, 100.0f, "%.0f%%");
            applyControlEdit(editor, inspectorGesture, pyChanged, [clipId, pyPct](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->posY = std::clamp(pyPct / 100.0f, -1.5f, 1.5f);
                    return true;
                }
                return false;
            });

            float opPct = clip->opacity * 100.0f;
            const bool opChanged = ui::SliderFloat("Opacity", &opPct, 0.0f, 100.0f, "%.0f%%");
            applyControlEdit(editor, inspectorGesture, opChanged, [clipId, opPct](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->opacity = std::clamp(opPct / 100.0f, 0.0f, 1.0f);
                    return true;
                }
                return false;
            });

            const float maxFadeSec =
                std::max(0.1f, static_cast<float>(toSeconds(clip->duration()) * 0.5));
            float vFadeIn = static_cast<float>(toSeconds(clip->videoFadeIn));
            const bool vfiChanged = ui::SliderFloat("Vid Fade In", &vFadeIn, 0.0f, maxFadeSec, "%.2f s");
            applyControlEdit(editor, inspectorGesture, vfiChanged, [clipId, vFadeIn](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->videoFadeIn =
                        std::clamp<Time>(fromSeconds(vFadeIn), 0, r.clip->duration());
                    return true;
                }
                return false;
            });

            float vFadeOut = static_cast<float>(toSeconds(clip->videoFadeOut));
            const bool vfoChanged =
                ui::SliderFloat("Vid Fade Out", &vFadeOut, 0.0f, maxFadeSec, "%.2f s");
            applyControlEdit(editor, inspectorGesture, vfoChanged, [clipId, vFadeOut](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->videoFadeOut =
                        std::clamp<Time>(fromSeconds(vFadeOut), 0, r.clip->duration());
                    return true;
                }
                return false;
            });

            if (ui::Button("Reset Transform", ImVec2(ImGui::GetContentRegionAvail().x, 26))) {
                editor.edit([clipId](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->fitMode = ClipFitMode::Fit;
                        r.clip->scale = 1.0f;
                        r.clip->posX = 0.0f;
                        r.clip->posY = 0.0f;
                        r.clip->opacity = 1.0f;
                        return true;
                    }
                    return false;
                });
            }
        }

        // Playback speed (for media clips: video & audio)
        if (!isSynthetic && (!asset || asset->type != MediaType::Image) &&
            boldCollapsingHeader("Speed", ImGuiTreeNodeFlags_DefaultOpen)) {
            float spd = clip->speed;
            const bool spdChanged = ui::SliderFloat("Speed", &spd, 0.25f, 4.0f, "%.2fx");
            applyControlEdit(editor, inspectorGesture, spdChanged, [clipId, spd](Project& p) {
                return ops::setClipSpeed(p, clipId, spd);
            });

            static constexpr float kSpeedPresets[] = {0.5f, 1.0f, 1.5f, 2.0f};
            for (int si = 0; si < 4; ++si) {
                if (si > 0) ImGui::SameLine(0.0f, 4.0f);
                char sl[16];
                std::snprintf(sl, sizeof sl, "%.1fx##sp", kSpeedPresets[si]);
                const bool active = std::fabs(clip->speed - kSpeedPresets[si]) < 0.02f;
                if (ui::Button(sl, ImVec2(48, 24), active)) {
                    const float target = kSpeedPresets[si];
                    editor.edit([clipId, target](Project& p) {
                        return ops::setClipSpeed(p, clipId, target);
                    });
                }
            }
        }

        if (isVisual && !isSynthetic && boldCollapsingHeader("Color & Filters")) {
            float br = clip->brightness;
            const bool brChanged = ui::SliderFloat("Brightness", &br, -1.0f, 1.0f, "%.2f");
            applyControlEdit(editor, inspectorGesture, brChanged, [clipId, br](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->brightness = std::clamp(br, -1.0f, 1.0f);
                    return true;
                }
                return false;
            });

            float ct = clip->contrast;
            const bool ctChanged = ui::SliderFloat("Contrast", &ct, 0.0f, 2.0f, "%.2f");
            applyControlEdit(editor, inspectorGesture, ctChanged, [clipId, ct](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->contrast = std::clamp(ct, 0.0f, 2.0f);
                    return true;
                }
                return false;
            });

            float sat = clip->saturation;
            const bool satChanged = ui::SliderFloat("Saturation", &sat, 0.0f, 2.0f, "%.2f");
            applyControlEdit(editor, inspectorGesture, satChanged, [clipId, sat](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->saturation = std::clamp(sat, 0.0f, 2.0f);
                    return true;
                }
                return false;
            });

            float vig = clip->vignette * 100.0f;
            const bool vigChanged = ui::SliderFloat("Vignette", &vig, 0.0f, 100.0f, "%.0f%%");
            applyControlEdit(editor, inspectorGesture, vigChanged, [clipId, vig](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->vignette = std::clamp(vig / 100.0f, 0.0f, 1.0f);
                    return true;
                }
                return false;
            });

            bool gs = clip->grayscale;
            if (ui::ToggleSwitch("Black & White", &gs)) {
                editor.edit([clipId, gs](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->grayscale = gs;
                        return true;
                    }
                    return false;
                });
            }

            if (ui::Button("Reset Color", ImVec2(ImGui::GetContentRegionAvail().x, 26))) {
                editor.edit([clipId](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->brightness = 0.0f;
                        r.clip->contrast = 1.0f;
                        r.clip->saturation = 1.0f;
                        r.clip->vignette = 0.0f;
                        r.clip->grayscale = false;
                        return true;
                    }
                    return false;
                });
            }
        }

        if (isVisual && !isSynthetic && boldCollapsingHeader("Chroma Key (Green Screen)")) {
            bool ck = clip->chromaKey;
            if (ui::ToggleSwitch("Enable Chroma Key", &ck)) {
                editor.edit([clipId, ck](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->chromaKey = ck;
                        return true;
                    }
                    return false;
                });
            }
            if (ck) {
                float ccol[3] = {clip->chromaColor[0], clip->chromaColor[1], clip->chromaColor[2]};
                if (ImGui::ColorEdit3("Key Color", ccol)) {
                    editor.edit([clipId, ccol](Project& p) {
                        if (auto r = ops::findClip(p, clipId)) {
                            for (int i = 0; i < 3; ++i) r.clip->chromaColor[i] = ccol[i];
                            return true;
                        }
                        return false;
                    });
                }

                float sim = clip->chromaSimilarity;
                const bool simChanged = ui::SliderFloat("Similarity", &sim, 0.02f, 0.65f, "%.2f");
                applyControlEdit(editor, inspectorGesture, simChanged, [clipId, sim](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->chromaSimilarity = std::clamp(sim, 0.02f, 0.65f);
                        return true;
                    }
                    return false;
                });

                float bld = clip->chromaBlend;
                const bool bldChanged = ui::SliderFloat("Edge Blend", &bld, 0.0f, 0.35f, "%.2f");
                applyControlEdit(editor, inspectorGesture, bldChanged, [clipId, bld](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->chromaBlend = std::clamp(bld, 0.0f, 0.35f);
                        return true;
                    }
                    return false;
                });
            }
        }

        if (isVisual && boldCollapsingHeader("Transition In")) {
            static constexpr const char* kTransLabels[] = {
                "None", "Cross Dissolve", "Dip to Black", "Wipe Left", "Wipe Right",
            };
            int trIdx = static_cast<int>(clip->transitionIn);
            ImGui::SetNextItemWidth(-1.0f);
            if (ImGui::Combo("##transin", &trIdx, kTransLabels, 5)) {
                editor.edit([clipId, trIdx](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->transitionIn = static_cast<TransitionKind>(std::clamp(trIdx, 0, 4));
                        if (r.clip->transitionIn != TransitionKind::None &&
                            r.clip->transitionInDur <= 0) {
                            r.clip->transitionInDur = std::min<Time>(kSecond / 2, r.clip->duration());
                        }
                        return true;
                    }
                    return false;
                });
            }
            if (clip->transitionIn != TransitionKind::None) {
                const float maxTr =
                    std::max(0.1f, static_cast<float>(toSeconds(clip->duration())));
                float trSec = static_cast<float>(toSeconds(clip->transitionInDur));
                const bool trChanged = ui::SliderFloat("Duration##tr", &trSec, 0.05f, maxTr, "%.2f s");
                applyControlEdit(editor, inspectorGesture, trChanged, [clipId, trSec](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->transitionInDur =
                            std::clamp<Time>(fromSeconds(trSec), 0, r.clip->duration());
                        return true;
                    }
                    return false;
                });
            }
        }

        if (asset && asset->hasAudio &&
            boldCollapsingHeader("Clip Audio", ImGuiTreeNodeFlags_DefaultOpen)) {
            bool clipMuted = clip->muted;
            if (ui::ToggleSwitch("Mute Clip Audio", &clipMuted)) {
                editor.edit([clipId, clipMuted](Project& p) {
                    if (auto r = ops::findClip(p, clipId)) {
                        r.clip->muted = clipMuted;
                        return true;
                    }
                    return false;
                });
            }

            float volPct = clip->volume * 100.0f;
            const bool vChanged = ui::SliderFloat("Volume", &volPct, 0.0f, 200.0f, "%.0f%%");
            applyControlEdit(editor, inspectorGesture, vChanged, [clipId, volPct](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->volume = std::clamp(volPct / 100.0f, 0.0f, 2.0f);
                    return true;
                }
                return false;
            });

            const float maxFadeSec =
                std::max(0.1f, static_cast<float>(toSeconds(clip->duration()) * 0.5));
            float fadeInSec = static_cast<float>(toSeconds(clip->fadeIn));
            const bool fiChanged =
                ui::SliderFloat("Fade In", &fadeInSec, 0.0f, maxFadeSec, "%.2f s");
            applyControlEdit(editor, inspectorGesture, fiChanged, [clipId, fadeInSec](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->fadeIn = std::clamp<Time>(fromSeconds(fadeInSec), 0, r.clip->duration());
                    return true;
                }
                return false;
            });

            float fadeOutSec = static_cast<float>(toSeconds(clip->fadeOut));
            const bool foChanged =
                ui::SliderFloat("Fade Out", &fadeOutSec, 0.0f, maxFadeSec, "%.2f s");
            applyControlEdit(editor, inspectorGesture, foChanged, [clipId, fadeOutSec](Project& p) {
                if (auto r = ops::findClip(p, clipId)) {
                    r.clip->fadeOut = std::clamp<Time>(fromSeconds(fadeOutSec), 0, r.clip->duration());
                    return true;
                }
                return false;
            });

            if (clipTrack && clipTrack->kind == TrackKind::Video) {
                ImGui::Spacing();
                if (ui::PrimaryButton("Extract Audio to Track",
                                      ImVec2(ImGui::GetContentRegionAvail().x, 30))) {
                    int audioClipId = 0;
                    editor.edit([&](Project& p) {
                        audioClipId = ops::extractAudio(p, clipId);
                        return audioClipId != 0;
                    });
                    if (audioClipId != 0) editor.selectSingleClip(audioClipId);
                }
            }
        }

        ImGui::Spacing();
        ui::SectionTitle("Clip Actions");
        const float halfW = (ImGui::GetContentRegionAvail().x - 6.0f) * 0.5f;
        if (ui::Button("Duplicate (Ctrl+D)", ImVec2(halfW, 28))) {
            duplicateSelectedClips(editor);
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::Button("Split (S)", ImVec2(halfW, 28))) {
            splitSelectedClipsAt(editor, playback.playhead());
        }
        if (ui::Button("Delete (Del)", ImVec2(halfW, 28))) {
            deleteSelectedClips(editor, false);
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::Button("Ripple Del", ImVec2(halfW, 28))) {
            deleteSelectedClips(editor, true);
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetTooltip("Delete clip and shift later clips on track left (Shift+Del)");
        }
        if (!isSynthetic && asset && asset->hasAudio) {
            if (ui::PrimaryButton("Auto Captions (Whisper)",
                                  ImVec2(ImGui::GetContentRegionAvail().x, 28))) {
                if (cb.onOpenAutoCaptions) cb.onOpenAutoCaptions(clipId);
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("Transcribe speech from this clip into editable captions");
            }
        }
        (void)view;
    } else if (const MediaAsset* asset = proj.findAsset(editor.selectedAsset)) {
        ui::SectionTitle("Media Asset");
        ImGui::Text("Name: %s", asset->name.c_str());
        ImGui::Text("Type: %s", mediaBadge(asset->type));
        if (asset->hasVideo) {
            ImGui::Text("Size: %d x %d", asset->width, asset->height);
            if (asset->fps > 0.0) ImGui::Text("FPS:  %.2f", asset->fps);
        }
        ImGui::Text("Audio: %s", asset->hasAudio ? "Yes" : "No");
        if (asset->duration > 0) ImGui::Text("Duration: %s", formatTime(asset->duration).c_str());
        ImGui::TextWrapped("Path: %s", asset->path.c_str());

        ImGui::Spacing();
        const int assetId = asset->id;
        if (ui::PrimaryButton("Add to Timeline", ImVec2(ImGui::GetContentRegionAvail().x, 30))) {
            int newClip = 0;
            editor.edit([&](Project& p) {
                newClip = ops::appendClip(p, assetId);
                return newClip != 0;
            });
            if (newClip != 0) editor.selectSingleClip(newClip);
        }
    } else {
        ImGui::TextDisabled("Select a clip on the timeline or a file in the Media Bin.");
    }

    ImGui::Spacing();
    ui::SectionTitle("Project Settings");
    {
        const std::string curRatio = formatAspectRatio(proj.settings.width, proj.settings.height);
        char canvasBtn[80];
        std::snprintf(canvasBtn, sizeof canvasBtn, "Canvas: %s (%dx%d)##insp_ratio",
                      curRatio.c_str(), proj.settings.width, proj.settings.height);
        const float btnW = std::max(120.0f, ImGui::GetContentRegionAvail().x - 62.0f);
        bool openInspPopup = false;
        if (ui::Button(canvasBtn, ImVec2(btnW, 25))) {
            openInspPopup = true;
            ImGui::OpenPopup("##inspector_ratio_popup");
        }
        ImGui::SameLine(0.0f, 6.0f);
        if (ui::Button("Swap##inspswap", ImVec2(56.0f, 25))) {
            setProjectCanvasSize(editor, proj.settings.height, proj.settings.width);
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Swap width and height");
        drawCanvasAspectPopup("##inspector_ratio_popup", editor, openInspPopup);

        static constexpr int kProjectFps[] = {24, 30, 60};
        static constexpr const char* kProjectFpsLabels[] = {"24 fps", "30 fps", "60 fps"};
        int fpsIdx = 1;
        for (int i = 0; i < static_cast<int>(std::size(kProjectFps)); ++i) {
            if (proj.settings.fps == kProjectFps[i]) {
                fpsIdx = i;
                break;
            }
        }
        ImGui::SetNextItemWidth(110.0f);
        if (ImGui::Combo("Frame rate##proj", &fpsIdx, kProjectFpsLabels,
                         static_cast<int>(std::size(kProjectFpsLabels)))) {
            const int newFps = kProjectFps[fpsIdx];
            editor.edit([newFps](Project& p) {
                if (p.settings.fps == newFps) return false;
                p.settings.fps = newFps;
                return true;
            });
        }
    }
    ImGui::Text("Audio: %d Hz stereo", proj.settings.sampleRate);
    ImGui::Text("Timeline duration: %s", formatTime(proj.duration()).c_str());

    ImGui::End();
}

void drawTimelinePanel(Editor& editor, PlaybackEngine& playback, TimelineViewState& view,
                       WaveformCache& waveforms, ShapedTextCache& shapedText,
                       const UserSettings& settings, const UiCallbacks& cb) {
    ImGui::Begin("Timeline");
    const ui::ThemePalette& themePal = ui::theme();

    const Project& proj = editor.project();

    // Tools: Select (V), Razor (C), Hand (H)
    if (ui::Button("Select (V)", ImVec2(0, 28), view.tool == TimelineTool::Select)) {
        view.tool = TimelineTool::Select;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Select & Move clips (V)\n"
            "Drag empty space to box-select, Ctrl+Click to toggle, Shift+Click for range, Ctrl+A "
            "Select All.");
    }
    sameLineWrap(82.0f);
    if (ui::Button("Razor (C)", ImVec2(0, 28), view.tool == TimelineTool::Razor)) {
        view.tool = TimelineTool::Razor;
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Click directly on any clip to slice it (C)");
    sameLineWrap(76.0f);
    if (ui::Button("Hand (H)", ImVec2(0, 28), view.tool == TimelineTool::Hand)) {
        view.tool = TimelineTool::Hand;
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip(
            "Pan timeline (H).\n"
            "Tip: You can always pan with Middle/Right-drag or Alt+Left-drag.");
    }

    sameLineWrap(74.0f);
    if (ui::Button("Split (S)")) {
        splitSelectedClipsAt(editor, playback.playhead());
    }
    sameLineWrap(56.0f);
    const bool hasAnySelected = !editor.selectedClips().empty();
    ImGui::BeginDisabled(!hasAnySelected);
    if (ui::Button("Dup")) {
        duplicateSelectedClips(editor);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Duplicate selected clip(s) (Ctrl+D)");
    sameLineWrap(62.0f);
    if (ui::Button("Delete")) {
        deleteSelectedClips(editor, false);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Delete selected clip(s) (Del)");
    sameLineWrap(66.0f);
    if (ui::Button("Ripple")) {
        deleteSelectedClips(editor, true);
    }
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Ripple Delete selected clip(s) (Shift+Del)");
    ImGui::EndDisabled();

    const Track* selTrack = nullptr;
    const Clip* selClip = ops::findClip(proj, editor.selectedClip(), &selTrack);
    const bool selSyn = selClip && (selClip->isText || selClip->isShape);
    const MediaAsset* selAsset = (selClip && !selSyn) ? proj.findAsset(selClip->assetId) : nullptr;
    const bool canExtract =
        selClip && selTrack && selTrack->kind == TrackKind::Video && selAsset && selAsset->hasAudio;
    sameLineWrap(105.0f);
    ImGui::BeginDisabled(!canExtract);
    if (ui::Button("Extract Audio", ImVec2(0, 28), canExtract)) {
        const int cid = editor.selectedClip();
        int newAudioId = 0;
        editor.edit([&](Project& p) {
            newAudioId = ops::extractAudio(p, cid);
            return newAudioId != 0;
        });
        if (newAudioId != 0) editor.selectSingleClip(newAudioId);
    }
    ImGui::EndDisabled();

    sameLineWrap(64.0f);
    if (ui::Button("+ Text", ImVec2(0, 28))) {
        createConfiguredTextOverlayClip(editor, playback.playhead(), settings);
    }
    sameLineWrap(72.0f);
    if (ui::Button("+ Shape", ImVec2(0, 28))) {
        createConfiguredShapeOverlayClip(editor, playback.playhead(), settings);
    }
    sameLineWrap(108.0f);
    if (ui::PrimaryButton("Auto Captions", ImVec2(0, 28))) {
        if (cb.onOpenAutoCaptions) cb.onOpenAutoCaptions(editor.selectedClip());
    }
    if (ImGui::IsItemHovered()) {
        ImGui::SetTooltip("Auto-transcribe speech from timeline or selected clip (CapCut-style)");
    }

    sameLineWrap(56.0f);
    ImGui::BeginDisabled(!editor.canUndo());
    if (ui::Button("Undo")) editor.undo();
    ImGui::EndDisabled();
    sameLineWrap(56.0f);
    ImGui::BeginDisabled(!editor.canRedo());
    if (ui::Button("Redo")) editor.redo();
    ImGui::EndDisabled();

    sameLineWrap(80.0f);
    if (ui::Button("+V Track")) {
        editor.edit([](Project& p) { return ops::addTrack(p, TrackKind::Video) != 0; });
    }
    sameLineWrap(80.0f);
    if (ui::Button("+A Track")) {
        editor.edit([](Project& p) { return ops::addTrack(p, TrackKind::Audio) != 0; });
    }

    sameLineWrap(82.0f);
    ui::ToggleSwitch("Snap", &view.snapEnabled);

    sameLineWrap(36.0f);
    if (ui::Button("<<", ImVec2(32, 28))) view.scrollX = std::max(0.0f, view.scrollX - 240.0f);
    sameLineWrap(36.0f);
    if (ui::Button(">>", ImVec2(32, 28))) view.scrollX += 240.0f;
    sameLineWrap(44.0f);
    bool fitRequested = ui::Button("Fit", ImVec2(40, 28));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Fit entire timeline in view");

    sameLineWrap(180.0f);
    if (ui::Button("-", ImVec2(26, 28))) {
        view.pixelsPerSecond = std::clamp(view.pixelsPerSecond * 0.8f, 10.0f, 400.0f);
    }
    ImGui::SameLine();
    ui::SliderFloat("##zoom", &view.pixelsPerSecond, 10.0f, 400.0f, "%.0f px/s", 110.0f);
    ImGui::SameLine();
    if (ui::Button("+", ImVec2(26, 28))) {
        view.pixelsPerSecond = std::clamp(view.pixelsPerSecond * 1.25f, 10.0f, 400.0f);
    }
    if (editor.selectionCount() > 1) {
        sameLineWrap(112.0f);
        ImGui::AlignTextToFramePadding();
        ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(themePal.accentHover),
                           "%zu clips selected", editor.selectionCount());
    }

    ImGui::Separator();

    constexpr float kHeaderW = 186.0f;
    constexpr float kRulerH = 26.0f;
    constexpr float kTrackH = 58.0f;
    constexpr float kTrackGap = 4.0f;
    constexpr float kScrollbarH = 16.0f;

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const float viewW = std::max(100.0f, avail.x - kHeaderW - 6.0f);
    const float viewH = std::max(80.0f, avail.y);
    const float tracksAreaH = std::max(40.0f, viewH - kRulerH - kScrollbarH);

    if (fitRequested) {
        const double durSec = std::max(5.0, toSeconds(proj.duration()) * 1.1);
        view.pixelsPerSecond =
            std::clamp(static_cast<float>(viewW / durSec), 10.0f, 400.0f);
        view.scrollX = 0.0f;
    }

    const float pps = view.pixelsPerSecond;
    const double totalSec =
        std::max({30.0, toSeconds(proj.duration()) + 20.0, toSeconds(playback.playhead()) + 15.0});
    const float totalContentW = std::max(viewW, static_cast<float>(totalSec * pps));
    const float totalTracksH =
        static_cast<float>(proj.tracks.size()) * (kTrackH + kTrackGap) + 8.0f;
    const float maxScrollX = std::max(0.0f, totalContentW - viewW);
    const float maxScrollY = std::max(0.0f, totalTracksH - tracksAreaH);

    // Auto-follow playhead while playing
    if (playback.isPlaying() && view.autoFollow &&
        view.dragKind == TimelineViewState::DragKind::None) {
        const float playheadPx = static_cast<float>(toSeconds(playback.playhead()) * pps);
        if (playheadPx > view.scrollX + viewW * 0.9f) {
            view.scrollX = playheadPx - viewW * 0.2f;
        } else if (playheadPx < view.scrollX) {
            view.scrollX = std::max(0.0f, playheadPx - 40.0f);
        }
    }

    view.scrollX = std::clamp(view.scrollX, 0.0f, maxScrollX);
    view.scrollY = std::clamp(view.scrollY, 0.0f, maxScrollY);

    // Left column: Track headers (synced with view.scrollY)
    ImGui::BeginChild("TrackHeaders", ImVec2(kHeaderW, viewH), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoScrollbar);
    const ImVec2 hdrOrigin = ImGui::GetCursorScreenPos();
    ImDrawList* hdl = ImGui::GetWindowDrawList();

    hdl->AddRectFilled(hdrOrigin, ImVec2(hdrOrigin.x + kHeaderW - 4.0f, hdrOrigin.y + kRulerH),
                       themePal.rulerBg);
    hdl->AddText(ImVec2(hdrOrigin.x + 8.0f, hdrOrigin.y + 5.0f), themePal.rulerText, "Tracks");

    hdl->PushClipRect(ImVec2(hdrOrigin.x, hdrOrigin.y + kRulerH),
                      ImVec2(hdrOrigin.x + kHeaderW, hdrOrigin.y + kRulerH + tracksAreaH), true);

    int removeTrackId = 0;
    int moveTrackId = 0;
    int moveTrackDelta = 0;
    for (std::size_t i = 0; i < proj.tracks.size(); ++i) {
        const Track& tr = proj.tracks[i];
        ImGui::PushID(tr.id);
        const float y0 =
            hdrOrigin.y + kRulerH + static_cast<float>(i) * (kTrackH + kTrackGap) - view.scrollY;
        const float y1 = y0 + kTrackH;

        hdl->AddRectFilled(ImVec2(hdrOrigin.x, y0), ImVec2(hdrOrigin.x + kHeaderW - 4.0f, y1),
                           tr.kind == TrackKind::Video ? themePal.trackHdrVideo
                                                       : themePal.trackHdrAudio,
                           4.0f);
        hdl->AddText(ImVec2(hdrOrigin.x + 8.0f, y0 + 6.0f), themePal.text, tr.name.c_str());

        ImGui::SetCursorScreenPos(ImVec2(hdrOrigin.x + 6.0f, y0 + 27.0f));
        const int tid = tr.id;
        if (ui::Button(tr.muted ? "M*" : "Mute", ImVec2(42, 22), tr.muted)) {
            editor.edit([tid](Project& p) {
                if (Track* t = p.findTrack(tid)) {
                    t->muted = !t->muted;
                    return true;
                }
                return false;
            });
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr.muted ? "Unmute track" : "Mute track");

        if (tr.kind == TrackKind::Video) {
            ImGui::SameLine(0.0f, 3.0f);
            if (ui::Button(tr.hidden ? "H*" : "Hide", ImVec2(42, 22), tr.hidden)) {
                editor.edit([tid](Project& p) {
                    if (Track* t = p.findTrack(tid)) {
                        t->hidden = !t->hidden;
                        return true;
                    }
                    return false;
                });
            }
            if (ImGui::IsItemHovered()) ImGui::SetTooltip(tr.hidden ? "Show track" : "Hide track");
        }

        ImGui::SameLine(0.0f, 3.0f);
        if (ui::Button("^", ImVec2(22, 22))) {
            moveTrackId = tid;
            moveTrackDelta = -1;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Move track up");
        ImGui::SameLine(0.0f, 2.0f);
        if (ui::Button("v", ImVec2(22, 22))) {
            moveTrackId = tid;
            moveTrackDelta = +1;
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Move track down");

        ImGui::SameLine(0.0f, 3.0f);
        if (ui::CircleActionButton("##deltrack", true, 22.0f)) removeTrackId = tid;
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Delete track");

        ImGui::PopID();
    }
    hdl->PopClipRect();
    ImGui::EndChild();

    if (moveTrackId != 0) {
        editor.edit(
            [moveTrackId, moveTrackDelta](Project& p) {
                return ops::moveTrack(p, moveTrackId, moveTrackDelta);
            });
    }
    if (removeTrackId != 0) {
        editor.edit([removeTrackId](Project& p) { return ops::removeTrack(p, removeTrackId); });
    }

    ImGui::SameLine(0.0f, 6.0f);

    // Right column: Custom panned/zoomed timeline viewport
    ImGui::BeginChild("TimelineViewport", ImVec2(viewW, viewH), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);

    const ImVec2 vpOrigin = ImGui::GetCursorScreenPos();
    const ImVec2 vpMax(vpOrigin.x + viewW, vpOrigin.y + viewH);
    const ImVec2 tracksMin(vpOrigin.x, vpOrigin.y + kRulerH);
    const ImVec2 tracksMax(vpOrigin.x + viewW, vpOrigin.y + kRulerH + tracksAreaH);
    const ImVec2 sbMin(vpOrigin.x, tracksMax.y);
    const ImVec2 sbMax(vpOrigin.x + viewW, vpMax.y);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 mouse = io.MousePos;
    const bool vpHovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);

    const auto xToTime = [&](float screenX) -> Time {
        return std::max<Time>(0, fromSeconds((screenX - vpOrigin.x + view.scrollX) / pps));
    };
    const auto timeToX = [&](Time t) -> float {
        return vpOrigin.x + static_cast<float>(toSeconds(t) * pps) - view.scrollX;
    };

    if (vpHovered && (io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f)) {
        if (io.KeyCtrl && io.MouseWheel != 0.0f) {
            const Time anchorTime = xToTime(mouse.x);
            const float factor = io.MouseWheel > 0.0f ? 1.18f : (1.0f / 1.18f);
            view.pixelsPerSecond = std::clamp(view.pixelsPerSecond * factor, 10.0f, 400.0f);
            const float newX = static_cast<float>(toSeconds(anchorTime) * view.pixelsPerSecond);
            view.scrollX = std::clamp(
                newX - (mouse.x - vpOrigin.x), 0.0f,
                std::max(0.0f, static_cast<float>(totalSec * view.pixelsPerSecond) - viewW));
        } else if (io.KeyShift) {
            view.scrollY = std::clamp(view.scrollY - io.MouseWheel * 36.0f, 0.0f, maxScrollY);
        } else {
            const float delta = (io.MouseWheel != 0.0f ? -io.MouseWheel : -io.MouseWheelH) * 90.0f;
            view.scrollX = std::clamp(view.scrollX + delta, 0.0f, maxScrollX);
        }
    }

    // 1. Draw Ruler
    dl->AddRectFilled(vpOrigin, ImVec2(vpOrigin.x + viewW, vpOrigin.y + kRulerH), themePal.rulerBg);
    double majorStep = 1.0;
    if (pps < 25.0f)
        majorStep = 10.0;
    else if (pps < 60.0f)
        majorStep = 5.0;
    else if (pps < 140.0f)
        majorStep = 2.0;

    const double firstTick = std::floor((view.scrollX / pps) / majorStep) * majorStep;
    const double lastTick = (view.scrollX + viewW) / pps + majorStep;
    dl->PushClipRect(vpOrigin, ImVec2(vpOrigin.x + viewW, vpOrigin.y + kRulerH), true);
    for (double s = std::max(0.0, firstTick); s <= lastTick; s += majorStep) {
        const float x = vpOrigin.x + static_cast<float>(s * pps) - view.scrollX;
        dl->AddLine(ImVec2(x, vpOrigin.y + kRulerH - 10.0f), ImVec2(x, vpOrigin.y + kRulerH),
                    themePal.rulerTick);
        char label[32];
        const int ti = static_cast<int>(std::lround(s));
        std::snprintf(label, sizeof label, "%02d:%02d", ti / 60, ti % 60);
        dl->AddText(ImVec2(x + 3.0f, vpOrigin.y + 4.0f), themePal.rulerText, label);
    }
    dl->PopClipRect();

    // 2. Draw Track Lanes & Clips
    int hoveredClipId = 0;
    int hoveredTrackId = 0;
    float hoveredClipY0 = 0.0f;
    float hoveredClipY1 = 0.0f;
    TimelineViewState::DragKind hoverEdge = TimelineViewState::DragKind::MoveClip;

    dl->PushClipRect(tracksMin, tracksMax, true);
    for (std::size_t i = 0; i < proj.tracks.size(); ++i) {
        const Track& tr = proj.tracks[i];
        const float y0 =
            tracksMin.y + static_cast<float>(i) * (kTrackH + kTrackGap) - view.scrollY;
        const float y1 = y0 + kTrackH;

        if (y1 >= tracksMin.y && y0 <= tracksMax.y) {
            dl->AddRectFilled(ImVec2(tracksMin.x, y0), ImVec2(tracksMax.x, y1),
                              themePal.timelineBg);
            dl->AddLine(ImVec2(tracksMin.x, y1), ImVec2(tracksMax.x, y1), themePal.trackLaneSep);
        }

        if (mouse.x >= tracksMin.x && mouse.x <= tracksMax.x &&
            mouse.y >= std::max(y0, tracksMin.y) && mouse.y < std::min(y1, tracksMax.y)) {
            hoveredTrackId = tr.id;
        }

        const ImRect laneRect(ImVec2(tracksMin.x, std::max(y0, tracksMin.y)),
                              ImVec2(tracksMax.x, std::min(y1, tracksMax.y)));
        if (laneRect.Min.y < laneRect.Max.y &&
            ImGui::BeginDragDropTargetCustom(laneRect, ImGui::GetID(&tr))) {
            if (const ImGuiPayload* payload = ImGui::AcceptDragDropPayload("VCUT_ASSET")) {
                const int assetId = *static_cast<const int*>(payload->Data);
                const Time dropTime = xToTime(mouse.x);
                const int tid = tr.id;
                int created = 0;
                editor.edit([&](Project& p) {
                    created = ops::addClip(p, tid, assetId, dropTime);
                    return created != 0;
                });
                if (created != 0) editor.selectSingleClip(created);
            }
            ImGui::EndDragDropTarget();
        }

        for (const Clip& c : tr.clips) {
            const float x0 = timeToX(c.start);
            const float x1 = std::max(x0 + 6.0f, timeToX(c.end()));
            if (x1 < tracksMin.x || x0 > tracksMax.x) continue;

            const bool selected = editor.isClipSelected(c.id);
            const bool cSyn = c.isText || c.isShape;
            ImU32 fillCol = 0;
            if (c.isText) {
                fillCol = selected ? IM_COL32(146, 98, 225, 255) : IM_COL32(106, 70, 175, 240);
            } else if (c.isShape) {
                fillCol = selected ? IM_COL32(236, 146, 56, 255) : IM_COL32(194, 112, 38, 240);
            } else if (tr.kind == TrackKind::Video) {
                fillCol = selected ? IM_COL32(58, 134, 220, 255) : IM_COL32(42, 98, 168, 240);
            } else {
                fillCol = selected ? IM_COL32(46, 162, 114, 255) : IM_COL32(32, 118, 84, 240);
            }
            const ImU32 borderCol =
                selected ? IM_COL32(255, 214, 92, 255) : IM_COL32(90, 140, 200, 180);

            dl->AddRectFilled(ImVec2(x0, y0 + 2.0f), ImVec2(x1, y1 - 2.0f), fillCol, 5.0f);

            const MediaAsset* asset = cSyn ? nullptr : proj.findAsset(c.assetId);
            if (settings.showWaveforms && asset && asset->hasAudio && !tr.muted && !c.muted) {
                if (const AudioWaveform* wf = waveforms.get(*asset)) {
                    const float wy0 = tr.kind == TrackKind::Audio ? (y0 + 18.0f) : (y1 - 22.0f);
                    const float wy1 = y1 - 3.0f;
                    const ImU32 wfCol = tr.kind == TrackKind::Audio
                                            ? IM_COL32(160, 245, 200, 195)
                                            : IM_COL32(145, 210, 255, 165);
                    drawClipWaveform(dl, c, *wf, x0, x1, wy0, wy1, tracksMin.x, tracksMax.x, wfCol);
                }
            }

            // Transition in wedge
            if (c.transitionIn != TransitionKind::None && c.transitionInDur > 0) {
                const float tw = std::min(
                    x1 - x0, static_cast<float>(toSeconds(c.transitionInDur) * pps));
                if (tw > 2.0f) {
                    dl->AddTriangleFilled(ImVec2(x0, y0 + 2.0f), ImVec2(x0 + tw, y0 + 2.0f),
                                          ImVec2(x0, y1 - 2.0f), IM_COL32(0, 230, 245, 130));
                }
            }

            // Fade-in / Fade-out visual envelopes
            const Time visFadeIn = std::max(c.fadeIn, c.videoFadeIn);
            const Time visFadeOut = std::max(c.fadeOut, c.videoFadeOut);
            if (visFadeIn > 0) {
                const float fx = std::min(x1, x0 + static_cast<float>(toSeconds(visFadeIn) * pps));
                dl->AddLine(ImVec2(x0, y1 - 3.0f), ImVec2(fx, y0 + 3.0f),
                            IM_COL32(255, 235, 120, 210), 1.8f);
            }
            if (visFadeOut > 0) {
                const float fx = std::max(x0, x1 - static_cast<float>(toSeconds(visFadeOut) * pps));
                dl->AddLine(ImVec2(fx, y0 + 3.0f), ImVec2(x1, y1 - 3.0f),
                            IM_COL32(255, 235, 120, 210), 1.8f);
            }

            dl->AddRect(ImVec2(x0, y0 + 2.0f), ImVec2(x1, y1 - 2.0f), borderCol, 5.0f, 0,
                        selected ? 2.0f : 1.0f);

            dl->AddRectFilled(ImVec2(x0, y0 + 2.0f), ImVec2(x0 + 5.0f, y1 - 2.0f),
                              IM_COL32(255, 255, 255, 75), 4.0f);
            dl->AddRectFilled(ImVec2(x1 - 5.0f, y0 + 2.0f), ImVec2(x1, y1 - 2.0f),
                              IM_COL32(255, 255, 255, 75), 4.0f);

            std::string titleStr = c.isText    ? ("T: " + c.text.content)
                                   : c.isShape ? (std::string("Shape: ") + shapeKindLabel(c.shape.kind))
                                               : (asset ? asset->name : std::string("Clip"));
            for (char& ch : titleStr) {
                if (ch == '\n' || ch == '\r') ch = ' ';
            }
            char sub[96];
            const std::string durStr = formatTime(c.duration());
            if (c.muted && !cSyn && asset && asset->hasAudio) {
                std::snprintf(sub, sizeof sub, "%s [Muted]", durStr.c_str());
            } else if (std::fabs(c.speed - 1.0f) > 0.02f) {
                std::snprintf(sub, sizeof sub, "%s (%.2fx)", durStr.c_str(), c.speed);
            } else if (!cSyn && std::fabs(c.volume - 1.0f) > 0.01f) {
                std::snprintf(sub, sizeof sub, "%s (%.0f%%)", durStr.c_str(), c.volume * 100.0f);
            } else {
                std::snprintf(sub, sizeof sub, "%s", durStr.c_str());
            }

            const float titleClipW = std::max(16.0f, std::min(x1 - 6.0f, tracksMax.x) - std::max(x0 + 6.0f, tracksMin.x));
            dl->PushClipRect(ImVec2(std::max(x0 + 6.0f, tracksMin.x), y0 + 3.0f),
                             ImVec2(std::min(x1 - 6.0f, tracksMax.x), y1 - 3.0f), true);
            drawShapedUiLabel(dl, shapedText, titleStr,
                              c.isText ? c.text.fontStyle : TextFontStyle::Auto,
                              ImVec2(x0 + 8.0f, y0 + 4.0f), titleClipW,
                              IM_COL32(248, 250, 255, 255));
            dl->AddText(ImVec2(x0 + 8.0f, y0 + 23.0f), IM_COL32(210, 226, 245, 215), sub);
            dl->PopClipRect();

            if (mouse.x >= x0 && mouse.x <= x1 && mouse.y >= std::max(y0 + 2.0f, tracksMin.y) &&
                mouse.y <= std::min(y1 - 2.0f, tracksMax.y)) {
                hoveredClipId = c.id;
                hoveredClipY0 = y0 + 2.0f;
                hoveredClipY1 = y1 - 2.0f;
                constexpr float kEdgePx = 8.0f;
                if (mouse.x - x0 <= kEdgePx)
                    hoverEdge = TimelineViewState::DragKind::TrimLeft;
                else if (x1 - mouse.x <= kEdgePx)
                    hoverEdge = TimelineViewState::DragKind::TrimRight;
                else
                    hoverEdge = TimelineViewState::DragKind::MoveClip;
            }
        }
    }

    // Razor blade guide line when hovering a clip
    if (view.tool == TimelineTool::Razor && vpHovered && hoveredClipId != 0 &&
        mouse.y >= tracksMin.y && mouse.y <= tracksMax.y) {
        dl->AddLine(ImVec2(mouse.x, hoveredClipY0), ImVec2(mouse.x, hoveredClipY1),
                    themePal.accentHover, 2.0f);
    }
    dl->PopClipRect();

    // 3. Draw Interactive Horizontal Scrollbar at the bottom
    dl->AddRectFilled(sbMin, sbMax, themePal.scrollTrackBg);
    const float thumbRatio = std::clamp(viewW / totalContentW, 0.05f, 1.0f);
    const float thumbW = std::max(30.0f, viewW * thumbRatio);
    const float scrollRatio = maxScrollX > 0.0f ? (view.scrollX / maxScrollX) : 0.0f;
    const float thumbX = sbMin.x + scrollRatio * (viewW - thumbW);
    const bool inScrollbar =
        (mouse.x >= sbMin.x && mouse.x <= sbMax.x && mouse.y >= sbMin.y && mouse.y <= sbMax.y);
    dl->AddRectFilled(ImVec2(thumbX, sbMin.y + 3.0f), ImVec2(thumbX + thumbW, sbMax.y - 3.0f),
                      (inScrollbar || view.dragKind == TimelineViewState::DragKind::Scrollbar)
                          ? themePal.scrollThumbHover
                          : themePal.scrollThumb,
                      5.0f);

    // 4. Cursor feedback
    if (vpHovered) {
        if (view.dragKind == TimelineViewState::DragKind::Pan ||
            view.tool == TimelineTool::Hand) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        } else if (view.tool == TimelineTool::Razor && hoveredClipId != 0) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        } else if (hoveredClipId != 0 && view.dragKind == TimelineViewState::DragKind::None) {
            ImGui::SetMouseCursor(hoverEdge != TimelineViewState::DragKind::MoveClip
                                      ? ImGuiMouseCursor_ResizeEW
                                      : ImGuiMouseCursor_Hand);
        }
    }

    // 5. Right-click context menu on clip(s)
    if (vpHovered && hoveredClipId != 0 && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        if (!editor.isClipSelected(hoveredClipId)) {
            editor.selectSingleClip(hoveredClipId);
        }
        ImGui::OpenPopup("ClipContextMenu");
    }
    if (ImGui::BeginPopup("ClipContextMenu")) {
        const std::size_t selCount = editor.selectionCount();
        if (selCount > 1) {
            ImGui::TextDisabled("%zu Clips Selected", selCount);
            ImGui::Separator();
            char lbl[64];
            if (ImGui::MenuItem("Split Selected at Playhead", "S")) {
                splitSelectedClipsAt(editor, playback.playhead());
            }
            std::snprintf(lbl, sizeof lbl, "Duplicate %zu Clips", selCount);
            if (ImGui::MenuItem(lbl, "Ctrl+D")) {
                duplicateSelectedClips(editor);
            }
            std::snprintf(lbl, sizeof lbl, "Copy %zu Clips", selCount);
            if (ImGui::MenuItem(lbl, "Ctrl+C")) {
                copySelectedClips(editor, view);
            }
            bool anyAudioUnmuted = false;
            bool anyAudioCapable = false;
            for (int cid : editor.selectedClips()) {
                if (const Clip* mc = ops::findClip(proj, cid)) {
                    const bool mSyn = mc->isText || mc->isShape;
                    const MediaAsset* ma = mSyn ? nullptr : proj.findAsset(mc->assetId);
                    if (ma && ma->hasAudio) {
                        anyAudioCapable = true;
                        if (!mc->muted) anyAudioUnmuted = true;
                    }
                }
            }
            if (anyAudioCapable) {
                const bool targetMuted = anyAudioUnmuted;
                if (ImGui::MenuItem(targetMuted ? "Mute Selected Audio"
                                                : "Unmute Selected Audio")) {
                    const std::vector<int> ids = editor.selectedClips();
                    editor.edit([&ids, targetMuted](Project& p) {
                        bool changed = false;
                        for (int cid : ids) {
                            if (auto r = ops::findClip(p, cid)) {
                                if (!r.clip->isText && !r.clip->isShape &&
                                    r.clip->muted != targetMuted) {
                                    r.clip->muted = targetMuted;
                                    changed = true;
                                }
                            }
                        }
                        return changed;
                    });
                }
            }
            ImGui::Separator();
            std::snprintf(lbl, sizeof lbl, "Delete %zu Clips", selCount);
            if (ImGui::MenuItem(lbl, "Del")) {
                deleteSelectedClips(editor, false);
            }
            std::snprintf(lbl, sizeof lbl, "Ripple Delete %zu Clips", selCount);
            if (ImGui::MenuItem(lbl, "Shift+Del")) {
                deleteSelectedClips(editor, true);
            }
        } else {
            const Track* ctr = nullptr;
            const Clip* cc = ops::findClip(proj, editor.selectedClip(), &ctr);
            const MediaAsset* ca =
                (cc && !cc->isText && !cc->isShape) ? proj.findAsset(cc->assetId) : nullptr;
            if (cc) {
                const int cid = cc->id;
                if (ImGui::MenuItem("Split at Playhead", "S")) {
                    editor.edit(
                        [&](Project& p) { return ops::splitClip(p, cid, playback.playhead()) != 0; });
                }
                if (ImGui::MenuItem("Duplicate Clip", "Ctrl+D")) {
                    duplicateSelectedClips(editor);
                }
                if (ImGui::MenuItem("Copy Clip", "Ctrl+C")) {
                    copySelectedClips(editor, view);
                }
                if (ctr && ctr->kind == TrackKind::Video && ca && ca->hasAudio) {
                    if (ImGui::MenuItem("Extract Audio to Track")) {
                        int aid = 0;
                        editor.edit([&](Project& p) {
                            aid = ops::extractAudio(p, cid);
                            return aid != 0;
                        });
                        if (aid != 0) editor.selectSingleClip(aid);
                    }
                }
                if (ca && ca->hasAudio) {
                    const bool m = cc->muted;
                    if (ImGui::MenuItem(m ? "Unmute Clip Audio" : "Mute Clip Audio")) {
                        editor.edit([cid, m](Project& p) {
                            if (auto r = ops::findClip(p, cid)) {
                                r.clip->muted = !m;
                                return true;
                            }
                            return false;
                        });
                    }
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Delete Clip", "Del")) {
                    deleteSelectedClips(editor, false);
                }
                if (ImGui::MenuItem("Ripple Delete", "Shift+Del")) {
                    deleteSelectedClips(editor, true);
                }
            }
        }
        ImGui::EndPopup();
    }

    // 6. Start mouse interactions
    const float playheadScreenX = timeToX(playback.playhead());
    const bool onPlayheadHandle =
        (std::fabs(mouse.x - playheadScreenX) <= 8.0f && mouse.y >= vpOrigin.y &&
         mouse.y <= vpOrigin.y + kRulerH + 10.0f);
    const bool inRuler = (mouse.y >= vpOrigin.y && mouse.y <= vpOrigin.y + kRulerH);

    if (vpHovered && (ImGui::IsMouseClicked(ImGuiMouseButton_Middle) ||
                      (ImGui::IsMouseClicked(ImGuiMouseButton_Right) && hoveredClipId == 0))) {
        view.dragKind = TimelineViewState::DragKind::Pan;
        view.dragStartMouseX = mouse.x;
        view.dragStartMouseY = mouse.y;
        view.dragStartScrollX = view.scrollX;
        view.dragStartScrollY = view.scrollY;
        view.panMoved = true;
    }

    if (vpHovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        if (inScrollbar) {
            view.dragKind = TimelineViewState::DragKind::Scrollbar;
            if (mouse.x < thumbX || mouse.x > thumbX + thumbW) {
                const float ratio =
                    std::clamp((mouse.x - sbMin.x - thumbW * 0.5f) / std::max(1.0f, viewW - thumbW),
                               0.0f, 1.0f);
                view.scrollX = ratio * maxScrollX;
            }
            view.dragStartMouseX = mouse.x;
            view.dragStartScrollX = view.scrollX;
        } else if (inRuler || onPlayheadHandle) {
            view.dragKind = TimelineViewState::DragKind::Scrub;
            playback.pause();
            playback.seek(xToTime(mouse.x));
        } else if (view.tool == TimelineTool::Hand || io.KeyAlt) {
            view.dragKind = TimelineViewState::DragKind::Pan;
            view.dragStartMouseX = mouse.x;
            view.dragStartMouseY = mouse.y;
            view.dragStartScrollX = view.scrollX;
            view.dragStartScrollY = view.scrollY;
            view.panMoved = false;
        } else if (view.tool == TimelineTool::Razor && hoveredClipId != 0) {
            Time cutT = xToTime(mouse.x);
            if (view.snapEnabled) {
                bool snapped = false;
                const Time snapThresh = fromSeconds(8.0 / pps);
                const Time s = ops::snapTime(proj, cutT, snapThresh, playback.playhead(),
                                             hoveredClipId, &snapped);
                if (snapped) cutT = s;
            }
            const int cid = hoveredClipId;
            int newRight = 0;
            editor.edit([&](Project& p) {
                newRight = ops::splitClip(p, cid, cutT);
                return newRight != 0;
            });
            editor.selectSingleClip(newRight != 0 ? newRight : cid);
        } else if (hoveredClipId != 0) {
            editor.selectedAsset = 0;
            if (io.KeyCtrl) {
                editor.toggleClipSelection(hoveredClipId);
            } else if (io.KeyShift) {
                const Track* anchorTr = nullptr;
                const Clip* anchorClip =
                    ops::findClip(proj, editor.selectedClip(), &anchorTr);
                const Track* clickTr = nullptr;
                const Clip* clickClip = ops::findClip(proj, hoveredClipId, &clickTr);
                if (anchorClip && anchorTr && clickClip && clickTr) {
                    int tiA = -1, tiB = -1;
                    for (int ti = 0; ti < static_cast<int>(proj.tracks.size()); ++ti) {
                        if (proj.tracks[static_cast<std::size_t>(ti)].id == anchorTr->id) tiA = ti;
                        if (proj.tracks[static_cast<std::size_t>(ti)].id == clickTr->id) tiB = ti;
                    }
                    const int loT = std::min(tiA, tiB);
                    const int hiT = std::max(tiA, tiB);
                    const Time loTime = std::min(anchorClip->start, clickClip->start);
                    const Time hiTime = std::max(anchorClip->end(), clickClip->end());
                    std::vector<int> rangeIds;
                    for (int ti = std::max(0, loT);
                         ti <= std::min(static_cast<int>(proj.tracks.size()) - 1, hiT); ++ti) {
                        for (const Clip& rc : proj.tracks[static_cast<std::size_t>(ti)].clips) {
                            if (rc.end() > loTime && rc.start < hiTime) {
                                rangeIds.push_back(rc.id);
                            }
                        }
                    }
                    editor.setSelectedClips(std::move(rangeIds), hoveredClipId);
                } else {
                    editor.selectSingleClip(hoveredClipId);
                }
            } else {
                const bool keepMultiDrag =
                    editor.isClipSelected(hoveredClipId) && editor.selectionCount() > 1 &&
                    hoverEdge == TimelineViewState::DragKind::MoveClip;
                if (!keepMultiDrag) {
                    editor.selectSingleClip(hoveredClipId);
                }
                const Track* tr = nullptr;
                if (const Clip* c = ops::findClip(proj, hoveredClipId, &tr)) {
                    view.dragKind = hoverEdge;
                    view.dragClipId = c->id;
                    view.dragClipIds = (hoverEdge == TimelineViewState::DragKind::MoveClip)
                                           ? editor.selectedClips()
                                           : std::vector<int>{c->id};
                    view.dragOriginTrackId = tr->id;
                    view.dragOriginStart = c->start;
                    view.dragOriginEnd = c->end();
                    view.dragGrabOffset = xToTime(mouse.x) - c->start;
                    view.dragStartMouseX = mouse.x;
                    view.dragStartMouseY = mouse.y;
                    view.clipDragMoved = false;
                    editor.beginGesture();
                }
            }
        } else {
            view.dragKind = TimelineViewState::DragKind::BoxSelect;
            view.dragStartMouseX = mouse.x;
            view.dragStartMouseY = mouse.y;
            view.boxMoved = false;
            view.boxAdditive = (io.KeyCtrl || io.KeyShift);
            view.boxBaseSelection = editor.selectedClips();
        }
    }

    // 7. Update active drag
    view.snapLineTime = -1;
    const bool anyDragButtonDown = ImGui::IsMouseDown(ImGuiMouseButton_Left) ||
                                   ImGui::IsMouseDown(ImGuiMouseButton_Middle) ||
                                   ImGui::IsMouseDown(ImGuiMouseButton_Right);

    if (view.dragKind != TimelineViewState::DragKind::None && anyDragButtonDown) {
        const Time snapThresh = view.snapEnabled ? fromSeconds(9.0 / pps) : 0;

        if (view.dragKind == TimelineViewState::DragKind::Scrub) {
            playback.seek(xToTime(mouse.x));
        } else if (view.dragKind == TimelineViewState::DragKind::Pan) {
            const float dx = mouse.x - view.dragStartMouseX;
            const float dy = mouse.y - view.dragStartMouseY;
            if (std::fabs(dx) > 3.0f || std::fabs(dy) > 3.0f) view.panMoved = true;
            if (view.panMoved) {
                view.scrollX = std::clamp(view.dragStartScrollX - dx, 0.0f, maxScrollX);
                view.scrollY = std::clamp(view.dragStartScrollY - dy, 0.0f, maxScrollY);
            }
        } else if (view.dragKind == TimelineViewState::DragKind::Scrollbar) {
            const float dx = mouse.x - view.dragStartMouseX;
            const float trackSpan = std::max(1.0f, viewW - thumbW);
            view.scrollX =
                std::clamp(view.dragStartScrollX + (dx / trackSpan) * maxScrollX, 0.0f, maxScrollX);
        } else if (view.dragKind == TimelineViewState::DragKind::BoxSelect) {
            const float dx = mouse.x - view.dragStartMouseX;
            const float dy = mouse.y - view.dragStartMouseY;
            if (std::fabs(dx) > 4.0f || std::fabs(dy) > 4.0f) view.boxMoved = true;
            if (view.boxMoved) {
                const float bMinX =
                    std::clamp(std::min(view.dragStartMouseX, mouse.x), tracksMin.x, tracksMax.x);
                const float bMaxX =
                    std::clamp(std::max(view.dragStartMouseX, mouse.x), tracksMin.x, tracksMax.x);
                const float bMinY =
                    std::clamp(std::min(view.dragStartMouseY, mouse.y), tracksMin.y, tracksMax.y);
                const float bMaxY =
                    std::clamp(std::max(view.dragStartMouseY, mouse.y), tracksMin.y, tracksMax.y);

                std::vector<int> boxedIds =
                    view.boxAdditive ? view.boxBaseSelection : std::vector<int>{};
                for (std::size_t ti = 0; ti < proj.tracks.size(); ++ti) {
                    const Track& tr = proj.tracks[ti];
                    const float ty0 = tracksMin.y + static_cast<float>(ti) * (kTrackH + kTrackGap) -
                                      view.scrollY + 2.0f;
                    const float ty1 = ty0 + kTrackH - 4.0f;
                    if (ty1 < bMinY || ty0 > bMaxY) continue;
                    for (const Clip& c : tr.clips) {
                        const float cx0 = timeToX(c.start);
                        const float cx1 = std::max(cx0 + 6.0f, timeToX(c.end()));
                        if (cx1 >= bMinX && cx0 <= bMaxX) {
                            if (std::find(boxedIds.begin(), boxedIds.end(), c.id) ==
                                boxedIds.end()) {
                                boxedIds.push_back(c.id);
                            }
                        }
                    }
                }
                editor.selectedAsset = 0;
                editor.setSelectedClips(std::move(boxedIds));

                const ImU32 boxFillCol = (themePal.accent & 0x00FFFFFFu) | 0x34000000u;
                dl->PushClipRect(tracksMin, tracksMax, true);
                dl->AddRectFilled(ImVec2(bMinX, bMinY), ImVec2(bMaxX, bMaxY), boxFillCol, 2.0f);
                dl->AddRect(ImVec2(bMinX, bMinY), ImVec2(bMaxX, bMaxY), themePal.accentHover, 2.0f,
                            0, 1.5f);
                dl->PopClipRect();
            }
        } else if (view.dragKind == TimelineViewState::DragKind::MoveClip) {
            if (std::fabs(mouse.x - view.dragStartMouseX) > 3.0f ||
                std::fabs(mouse.y - view.dragStartMouseY) > 3.0f) {
                view.clipDragMoved = true;
            }
            const Time clipLen = view.dragOriginEnd - view.dragOriginStart;
            Time target = std::max<Time>(0, xToTime(mouse.x) - view.dragGrabOffset);
            if (view.snapEnabled) {
                target = ops::snapClipMoveIgnoring(proj, target, clipLen, snapThresh,
                                                   playback.playhead(), view.dragClipIds,
                                                   &view.snapLineTime);
            }
            const int dstTrack = hoveredTrackId != 0 ? hoveredTrackId : view.dragOriginTrackId;
            const int cid = view.dragClipId;
            const std::vector<int>& dragIds = view.dragClipIds;
            editor.gestureApply([&](Project& p) {
                return ops::moveClips(p, dragIds, cid, dstTrack, target);
            });
        } else if (view.dragKind == TimelineViewState::DragKind::TrimLeft) {
            Time target = xToTime(mouse.x);
            bool snapped = false;
            if (view.snapEnabled) {
                target = ops::snapTime(proj, target, snapThresh, playback.playhead(),
                                       view.dragClipId, &snapped);
                if (snapped) view.snapLineTime = target;
            }
            const int cid = view.dragClipId;
            editor.gestureApply([&](Project& p) { return ops::trimLeft(p, cid, target); });
        } else if (view.dragKind == TimelineViewState::DragKind::TrimRight) {
            Time target = xToTime(mouse.x);
            bool snapped = false;
            if (view.snapEnabled) {
                target = ops::snapTime(proj, target, snapThresh, playback.playhead(),
                                       view.dragClipId, &snapped);
                if (snapped) view.snapLineTime = target;
            }
            const int cid = view.dragClipId;
            editor.gestureApply([&](Project& p) { return ops::trimRight(p, cid, target); });
        }
    }

    if (view.dragKind != TimelineViewState::DragKind::None && !anyDragButtonDown) {
        if (view.dragKind == TimelineViewState::DragKind::MoveClip && !view.clipDragMoved &&
            view.dragClipIds.size() > 1 && view.dragClipId != 0) {
            editor.selectSingleClip(view.dragClipId);
        } else if (view.dragKind == TimelineViewState::DragKind::BoxSelect && !view.boxMoved) {
            if (!view.boxAdditive) editor.clearSelection();
            playback.pause();
            playback.seek(xToTime(mouse.x));
        } else if (view.dragKind == TimelineViewState::DragKind::Pan && !view.panMoved &&
                   view.tool != TimelineTool::Hand) {
            editor.clearSelection();
            playback.pause();
            playback.seek(xToTime(mouse.x));
        }
        if (editor.inGesture()) editor.endGesture();
        view.dragKind = TimelineViewState::DragKind::None;
        view.dragClipId = 0;
        view.dragClipIds.clear();
        view.boxBaseSelection.clear();
        view.clipDragMoved = false;
        view.boxMoved = false;
    }

    // 8. Draw Snap line & Playhead
    dl->PushClipRect(vpOrigin, tracksMax, true);
    if (view.snapLineTime >= 0) {
        const float sx = timeToX(view.snapLineTime);
        dl->AddLine(ImVec2(sx, vpOrigin.y), ImVec2(sx, tracksMax.y),
                    IM_COL32(255, 215, 64, 230), 1.5f);
    }

    const float px = timeToX(playback.playhead());
    dl->AddTriangleFilled(ImVec2(px - 7.0f, vpOrigin.y), ImVec2(px + 7.0f, vpOrigin.y),
                          ImVec2(px, vpOrigin.y + 12.0f), themePal.playhead);
    dl->AddLine(ImVec2(px, vpOrigin.y), ImVec2(px, tracksMax.y), themePal.playhead, 2.0f);
    dl->PopClipRect();

    ImGui::Dummy(ImVec2(viewW, viewH));
    ImGui::EndChild();
    ImGui::End();
}

void drawExportDialog(const Project& project, ExportDialogState& state, ExportJob& job,
                      const UiCallbacks& cb) {
    if (state.open) {
        ImGui::OpenPopup("Export Video");
        state.open = false;
        if (state.aspectPreset != static_cast<int>(standardAspectPresets().size()) + 1) {
            state.customWidth = project.settings.width;
            state.customHeight = project.settings.height;
        }
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(520, 0), ImVec2(700, 680));

    if (ImGui::BeginPopupModal("Export Video", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        const auto& aspectPresets = standardAspectPresets();
        const int aspectPresetCount = static_cast<int>(aspectPresets.size());
        const int kCustomAspectIdx = aspectPresetCount + 1;

        state.aspectPreset = std::clamp(state.aspectPreset, 0, kCustomAspectIdx);
        state.resolutionPreset = std::clamp(state.resolutionPreset, 0, 5);
        state.framingPreset = std::clamp(state.framingPreset, 0, 2);
        state.fpsPreset = std::clamp(state.fpsPreset, 0, 2);
        state.qualityPreset = std::clamp(state.qualityPreset, 0, 2);
        state.encoderPreset = std::clamp(state.encoderPreset, 0, 4);

        const std::string projRatio =
            formatAspectRatio(project.settings.width, project.settings.height);
        char matchAspectLbl[64];
        std::snprintf(matchAspectLbl, sizeof matchAspectLbl, "Match Project (%s)", projRatio.c_str());

        auto aspectOptionLabel = [&](int idx) -> const char* {
            if (idx == 0) return matchAspectLbl;
            if (idx >= 1 && idx <= aspectPresetCount) {
                return aspectPresets[static_cast<std::size_t>(idx - 1)].name;
            }
            return "Custom Resolution...";
        };

        ImGui::BeginDisabled(job.isRunning());
        if (ImGui::BeginCombo("Aspect Ratio", aspectOptionLabel(state.aspectPreset))) {
            for (int i = 0; i <= kCustomAspectIdx; ++i) {
                const bool selected = (i == state.aspectPreset);
                if (ImGui::Selectable(aspectOptionLabel(i), selected)) {
                    state.aspectPreset = i;
                }
                if (selected) ImGui::SetItemDefaultFocus();
            }
            ImGui::EndCombo();
        }

        if (state.aspectPreset == kCustomAspectIdx) {
            ImGui::SetNextItemWidth(130.0f);
            ImGui::InputInt("Width", &state.customWidth, 64, 256);
            ImGui::SameLine();
            ImGui::SetNextItemWidth(130.0f);
            ImGui::InputInt("Height", &state.customHeight, 64, 256);
            state.customWidth = std::clamp(state.customWidth, 64, 7680);
            state.customHeight = std::clamp(state.customHeight, 64, 7680);
        } else {
            auto tierLabel = [&](int tierIdx, char* buf, std::size_t bufSz) {
                const auto [tw, th] = resolveExportDimensions(
                    project, state.aspectPreset, tierIdx, state.customWidth, state.customHeight);
                const char* baseName =
                    (tierIdx == 5 && state.aspectPreset > 0) ? "Aspect Base" : kExportTierNames[tierIdx];
                std::snprintf(buf, bufSz, "%s (%dx%d)", baseName, tw, th);
            };
            char curTierLbl[64];
            tierLabel(state.resolutionPreset, curTierLbl, sizeof curTierLbl);
            if (ImGui::BeginCombo("Resolution", curTierLbl)) {
                for (int i = 0; i < 6; ++i) {
                    char itemLbl[64];
                    tierLabel(i, itemLbl, sizeof itemLbl);
                    const bool selected = (i == state.resolutionPreset);
                    if (ImGui::Selectable(itemLbl, selected)) {
                        state.resolutionPreset = i;
                    }
                    if (selected) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
        }

        const auto [outW, outH] = resolveExportDimensions(
            project, state.aspectPreset, state.resolutionPreset, state.customWidth, state.customHeight);
        const bool crossAspect =
            !sameAspectRatio(project.settings.width, project.settings.height, outW, outH);

        if (crossAspect) {
            static constexpr const char* kFramingLabels[] = {
                "Fit Project (Letterbox / Keep Full Frame)",
                "Fill / Crop Project (No Black Bars)",
                "Reflow Layers to Export Canvas",
            };
            ImGui::Combo("Cross-Aspect", &state.framingPreset, kFramingLabels, 3);
            const double projA =
                static_cast<double>(project.settings.width) / std::max(1, project.settings.height);
            const double outA = static_cast<double>(outW) / std::max(1, outH);
            if (state.framingPreset == 1) {
                if (projA > outA) {
                    ui::SliderFloat("Crop Pan X", &state.framingPanX, -1.0f, 1.0f, "%.2f");
                } else {
                    ui::SliderFloat("Crop Pan Y", &state.framingPanY, -1.0f, 1.0f, "%.2f");
                }
            }

            // Visual framing diagram comparing project canvas against export aspect ratio
            const float diagW = ImGui::GetContentRegionAvail().x;
            const float diagH = 82.0f;
            const ImVec2 dMin = ImGui::GetCursorScreenPos();
            const ImVec2 dMax(dMin.x + diagW, dMin.y + diagH);
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ui::ThemePalette& pal = ui::theme();
            dl->AddRectFilled(dMin, dMax, IM_COL32(16, 18, 24, 255), 5.0f);
            dl->AddRect(dMin, dMax, pal.border, 5.0f);

            const FitRect outBox =
                fitRect(outW, outH, static_cast<int>(diagW - 24.0f), static_cast<int>(diagH - 16.0f));
            const ImVec2 oMin(dMin.x + 12.0f + outBox.x, dMin.y + 8.0f + outBox.y);
            const ImVec2 oMax(oMin.x + outBox.w, oMin.y + outBox.h);
            dl->AddRectFilled(oMin, oMax, IM_COL32(8, 9, 12, 255), 2.0f);

            if (state.framingPreset == 0) {
                const FitRect inBox =
                    fitRect(project.settings.width, project.settings.height, outBox.w, outBox.h);
                const ImVec2 iMin(oMin.x + inBox.x, oMin.y + inBox.y);
                const ImVec2 iMax(iMin.x + inBox.w, iMin.y + inBox.h);
                dl->AddRectFilled(iMin, iMax, IM_COL32(42, 130, 148, 135), 2.0f);
                dl->AddRect(iMin, iMax, pal.accent, 2.0f);
            } else if (state.framingPreset == 1) {
                const FitRect cover =
                    fillRect(project.settings.width, project.settings.height, outBox.w, outBox.h);
                const int maxOx = std::max(0, cover.w - outBox.w);
                const int maxOy = std::max(0, cover.h - outBox.h);
                const int cropX = static_cast<int>(
                    std::lround((0.5 + 0.5 * std::clamp(state.framingPanX, -1.0f, 1.0f)) * maxOx));
                const int cropY = static_cast<int>(
                    std::lround((0.5 + 0.5 * std::clamp(state.framingPanY, -1.0f, 1.0f)) * maxOy));
                const ImVec2 cMin(oMin.x - cropX, oMin.y - cropY);
                const ImVec2 cMax(cMin.x + cover.w, cMin.y + cover.h);
                dl->PushClipRect(dMin, dMax, true);
                dl->AddRectFilled(cMin, cMax, IM_COL32(42, 130, 148, 45), 2.0f);
                dl->AddRect(cMin, cMax, IM_COL32(120, 135, 160, 120), 2.0f);
                dl->PushClipRect(oMin, oMax, true);
                dl->AddRectFilled(cMin, cMax, IM_COL32(42, 130, 148, 140), 2.0f);
                dl->PopClipRect();
                dl->PopClipRect();
            } else {
                dl->AddRectFilled(oMin, oMax, IM_COL32(42, 130, 148, 125), 2.0f);
            }
            dl->AddRect(oMin, oMax, pal.accentHover, 2.0f, 0, 1.5f);
            ImGui::Dummy(ImVec2(diagW, diagH));
        }

        ImGui::Combo("Frame Rate", &state.fpsPreset, kExportFpsItems, 3);
        ImGui::Combo("Quality", &state.qualityPreset, kExportQualityItems, 3);
        ImGui::Combo("Encoder", &state.encoderPreset, kExportEncoderItems, 5);

        ImGui::InputText("Output MP4", state.outputPath, sizeof state.outputPath);
        ImGui::SameLine();
        if (ui::Button("Browse...", ImVec2(0, 26))) {
            if (cb.onBrowseExportPath) cb.onBrowseExportPath();
        }
        ImGui::EndDisabled();

        const int outFps = kExportFpsValues[state.fpsPreset];
        const std::string outRatio = formatAspectRatio(outW, outH);

        ImGui::Spacing();
        ImGui::TextDisabled("MP4 (H.264 + AAC)  |  %s (%dx%d) @ %d fps  |  Duration: %s",
                            outRatio.c_str(), outW, outH, outFps,
                            formatTime(project.duration()).c_str());
        if (static_cast<std::int64_t>(outW) * outH >= 3840LL * 2160LL &&
            state.encoderPreset == 1) {
            ImGui::TextDisabled("Tip: Switch Encoder to 'Auto' to use GPU acceleration if available.");
        }

        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (job.isRunning()) {
            ImGui::ProgressBar(job.progress(), ImVec2(-1, 22));
            if (ui::Button("Cancel Export", ImVec2(130, 28))) job.cancel();
        } else {
            if (job.isDone()) {
                if (job.succeeded()) {
                    const std::string enc = job.usedEncoder();
                    ImGui::TextColored(ImVec4(0.35f, 0.90f, 0.50f, 1.0f),
                                       "Export finished (%s): %s",
                                       enc.empty() ? "h264" : enc.c_str(), state.outputPath);
                } else {
                    ImGui::TextColored(ImVec4(0.95f, 0.40f, 0.40f, 1.0f), "Error: %s",
                                       job.error().c_str());
                }
            }

            if (ui::PrimaryButton("Start Export", ImVec2(145, 32))) {
                ExportOptions opts;
                opts.outputPath = state.outputPath;
                opts.width = outW;
                opts.height = outH;
                opts.fps = outFps;
                opts.sampleRate = project.settings.sampleRate;
                opts.crf = kExportQualityCrfs[state.qualityPreset];
                opts.encoder = kExportEncoderValues[state.encoderPreset];
                opts.framing = static_cast<ExportFraming>(state.framingPreset);
                opts.framingPanX = state.framingPanX;
                opts.framingPanY = state.framingPanY;
                job.start(project, std::move(opts));
            }
            ImGui::SameLine();
            if (ui::Button("Close", ImVec2(100, 32))) {
                ImGui::CloseCurrentPopup();
            }
        }

        ImGui::EndPopup();
    }
}

void drawSettingsDialog(SettingsDialogState& state, UserSettings& activeSettings,
                        const std::string& settingsPath, const UiCallbacks& cb, bool& outChanged,
                        bool& outSaveRequested) {
    outChanged = false;
    outSaveRequested = false;

    if (state.open) {
        state.backup = activeSettings;
        state.draft = activeSettings;
        state.initializedDraft = true;
        ImGui::OpenPopup("User Settings");
        state.open = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(580, 460), ImVec2(760, 680));

    if (!ImGui::BeginPopupModal("User Settings", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    if (!state.initializedDraft) {
        state.backup = activeSettings;
        state.draft = activeSettings;
        state.initializedDraft = true;
    }

    UserSettings& d = state.draft;
    bool modified = false;

    static constexpr const char* kThemeLabels[] = {
        "Studio Dark (Teal)",
        "Midnight Indigo (Blue)",
        "Warm Obsidian (Amber)",
        "Clean Daylight (Light)",
        "High Contrast",
    };
    static constexpr const char* kUiFontLabels[] = {
        "Segoe UI (Windows Default)",
        "Calibri",
        "Arial",
        "Verdana",
        "Tahoma",
        "Consolas (Monospace)",
        "Khmer UI",
        "Embedded Vector Font",
        "Custom Font File (.ttf/.otf)...",
    };

    if (ImGui::BeginTabBar("UserSettingsTabs")) {
        if (ImGui::BeginTabItem("Appearance & Theme")) {
            ui::SectionTitle("Application Theme");
            int themeIdx = static_cast<int>(d.theme);
            if (ImGui::Combo("App Theme", &themeIdx, kThemeLabels,
                             static_cast<int>(std::size(kThemeLabels)))) {
                d.theme = static_cast<AppTheme>(std::clamp(themeIdx, 0, 4));
                modified = true;
            }
            if (ui::ToggleSwitch("Custom Accent Color", &d.useCustomAccent)) {
                modified = true;
            }
            if (d.useCustomAccent) {
                ImGui::SameLine();
                if (ImGui::ColorEdit3("##accentpicker", d.accentColor,
                                      ImGuiColorEditFlags_NoInputs)) {
                    modified = true;
                }
            }

            ui::SectionTitle("Layout & Scaling");
            if (ui::SliderFloat("Corner Rounding", &d.uiRounding, 0.0f, 12.0f, "%.0f px")) {
                modified = true;
            }
            if (ui::SliderFloat("UI Scale", &d.uiScale, 0.75f, 1.75f, "%.2fx")) {
                modified = true;
            }

            ImGui::Spacing();
            ui::SectionTitle("Theme Palette Preview");
            const ui::ThemePalette& pal = ui::theme();
            const ImVec2 swPos = ImGui::GetCursorScreenPos();
            const float swW = std::max(320.0f, ImGui::GetContentRegionAvail().x);
            const float swH = 44.0f;
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(swPos, ImVec2(swPos.x + swW, swPos.y + swH), pal.cardBg,
                              d.uiRounding);
            dl->AddRect(swPos, ImVec2(swPos.x + swW, swPos.y + swH), pal.border, d.uiRounding);
            const float chipW = 54.0f;
            dl->AddRectFilled(ImVec2(swPos.x + 10.0f, swPos.y + 8.0f),
                              ImVec2(swPos.x + 10.0f + chipW, swPos.y + swH - 8.0f), pal.surface,
                              4.0f);
            dl->AddRectFilled(ImVec2(swPos.x + 72.0f, swPos.y + 8.0f),
                              ImVec2(swPos.x + 72.0f + chipW, swPos.y + swH - 8.0f), pal.accent,
                              4.0f);
            dl->AddText(ImVec2(swPos.x + 138.0f, swPos.y + 13.0f), pal.text,
                        "Active text contrast & timeline accent preview");
            ImGui::Dummy(ImVec2(swW, swH + 4.0f));
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Fonts & Sizes")) {
            ui::SectionTitle("Regular UI Font");
            int regIdx = static_cast<int>(d.uiRegularFont);
            if (ImGui::Combo("Regular Font Family", &regIdx, kUiFontLabels,
                             static_cast<int>(std::size(kUiFontLabels)))) {
                d.uiRegularFont = static_cast<UiFontFamily>(std::clamp(regIdx, 0, 8));
                modified = true;
            }
            if (d.uiRegularFont == UiFontFamily::Custom) {
                char regBuf[512];
                std::snprintf(regBuf, sizeof regBuf, "%s", d.customRegularFontPath.c_str());
                if (ImGui::InputText("Regular TTF Path", regBuf, sizeof regBuf)) {
                    d.customRegularFontPath = regBuf;
                    modified = true;
                }
                ImGui::SameLine();
                if (ui::Button("Browse##regfont", ImVec2(0, 26)) && cb.onBrowseUiFont) {
                    cb.onBrowseUiFont(false);
                }
            }
            if (ui::SliderFloat("Regular Font Size", &d.uiRegularFontSize, 11.0f, 26.0f,
                                "%.0f px")) {
                modified = true;
            }

            ImGui::Spacing();
            ui::SectionTitle("Bold / Heading Font");
            int boldIdx = static_cast<int>(d.uiBoldFont);
            if (ImGui::Combo("Bold Font Family", &boldIdx, kUiFontLabels,
                             static_cast<int>(std::size(kUiFontLabels)))) {
                d.uiBoldFont = static_cast<UiFontFamily>(std::clamp(boldIdx, 0, 8));
                modified = true;
            }
            if (d.uiBoldFont == UiFontFamily::Custom) {
                char boldBuf[512];
                std::snprintf(boldBuf, sizeof boldBuf, "%s", d.customBoldFontPath.c_str());
                if (ImGui::InputText("Bold TTF Path", boldBuf, sizeof boldBuf)) {
                    d.customBoldFontPath = boldBuf;
                    modified = true;
                }
                ImGui::SameLine();
                if (ui::Button("Browse##boldfont", ImVec2(0, 26)) && cb.onBrowseUiFont) {
                    cb.onBrowseUiFont(true);
                }
            }
            if (ui::SliderFloat("Bold / Heading Size", &d.uiBoldFontSize, 11.0f, 32.0f,
                                "%.0f px")) {
                modified = true;
            }

            if (ui::ToggleSwitch("Merge Khmer & SEA Fallback Glyphs in UI Fonts",
                                 &d.mergeKhmerFallback)) {
                modified = true;
            }

            ImGui::Spacing();
            ui::SectionTitle("Live Typography Sample");
            ui::PushBoldFont();
            ImGui::Text("Bold Header (%.0f px): VCut Studio Timeline & Inspector",
                        d.uiBoldFontSize);
            ui::PopBoldFont();
            ImGui::Text("Regular Text (%.0f px): Clips, labels, menus, and properties.",
                        d.uiRegularFontSize);
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Project & Timeline")) {
            ui::SectionTitle("Default New Project");
            struct ProjPreset {
                const char* label;
                int w;
                int h;
            };
            static constexpr ProjPreset kProjPresets[] = {
                {"4K 16:9 UHD (3840x2160)", 3840, 2160},
                {"1440p 16:9 QHD (2560x1440)", 2560, 1440},
                {"1080p 16:9 Landscape (1920x1080)", 1920, 1080},
                {"720p 16:9 HD (1280x720)", 1280, 720},
                {"1080p 9:16 Vertical (1080x1920)", 1080, 1920},
                {"4K 9:16 Vertical (2160x3840)", 2160, 3840},
                {"1:1 Square (1080x1080)", 1080, 1080},
                {"4:5 Portrait Feed (1080x1350)", 1080, 1350},
                {"4:3 Classic (1440x1080)", 1440, 1080},
                {"3:4 Portrait (1080x1440)", 1080, 1440},
                {"21:9 Cinema (2560x1080)", 2560, 1080},
                {"Custom Canvas...", -1, -1},
            };
            int pIdx = static_cast<int>(std::size(kProjPresets)) - 1;
            for (int i = 0; i < static_cast<int>(std::size(kProjPresets)) - 1; ++i) {
                if (d.defaultProjectWidth == kProjPresets[i].w &&
                    d.defaultProjectHeight == kProjPresets[i].h) {
                    pIdx = i;
                    break;
                }
            }
            if (ImGui::BeginCombo("Default Canvas", kProjPresets[pIdx].label)) {
                for (int i = 0; i < static_cast<int>(std::size(kProjPresets)); ++i) {
                    if (ImGui::Selectable(kProjPresets[i].label, i == pIdx)) {
                        if (kProjPresets[i].w > 0) {
                            d.defaultProjectWidth = kProjPresets[i].w;
                            d.defaultProjectHeight = kProjPresets[i].h;
                            modified = true;
                        }
                    }
                }
                ImGui::EndCombo();
            }
            if (pIdx == static_cast<int>(std::size(kProjPresets)) - 1) {
                if (ImGui::InputInt("Default Width", &d.defaultProjectWidth, 64, 256)) {
                    d.defaultProjectWidth = std::clamp(d.defaultProjectWidth, 240, 7680);
                    modified = true;
                }
                if (ImGui::InputInt("Default Height", &d.defaultProjectHeight, 64, 256)) {
                    d.defaultProjectHeight = std::clamp(d.defaultProjectHeight, 240, 7680);
                    modified = true;
                }
            }
            int fpsIdx = d.defaultProjectFps <= 24 ? 0 : (d.defaultProjectFps >= 60 ? 2 : 1);
            if (ImGui::Combo("Default Frame Rate", &fpsIdx, kExportFpsItems, 3)) {
                d.defaultProjectFps = kExportFpsValues[fpsIdx];
                modified = true;
            }

            ImGui::Spacing();
            ui::SectionTitle("Timeline & Overlay Defaults");
            if (ui::ToggleSwitch("Enable Snap on Startup", &d.timelineSnapByDefault)) {
                modified = true;
            }
            if (ui::ToggleSwitch("Show Audio Waveforms on Clips", &d.showWaveforms)) {
                modified = true;
            }
            int txtStyleIdx = static_cast<int>(d.defaultTextFontStyle);
            if (ImGui::Combo("Default Text Font", &txtStyleIdx, kTextFontLabels,
                             static_cast<int>(std::size(kTextFontLabels)))) {
                d.defaultTextFontStyle = static_cast<TextFontStyle>(std::clamp(txtStyleIdx, 0, 6));
                modified = true;
            }
            float defTxtSize = static_cast<float>(d.defaultTextFontSize);
            if (ui::SliderFloat("Default Text Size", &defTxtSize, 16.0f, 180.0f, "%.0f pt")) {
                d.defaultTextFontSize = static_cast<int>(std::lround(defTxtSize));
                modified = true;
            }
            float defDur = static_cast<float>(d.defaultOverlayDurationSec);
            if (ui::SliderFloat("Default Overlay Duration", &defDur, 1.0f, 15.0f, "%.1f s")) {
                d.defaultOverlayDurationSec = static_cast<double>(defDur);
                modified = true;
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Export & Auto-Save")) {
            ui::SectionTitle("Export Defaults");
            static constexpr const char* kExpResLabels[] = {
                "4K (2160p - Match Project Aspect)",  "1440p QHD (Match Project Aspect)",
                "1080p FHD (Match Project Aspect)",  "720p HD (Match Project Aspect)",
                "480p SD (Match Project Aspect)",    "4K 9:16 Vertical (2160x3840)",
                "Match Project Native Size",
            };
            int expRes = std::clamp(d.defaultExportPreset, 0, 6);
            if (ImGui::Combo("Default Resolution", &expRes, kExpResLabels, 7)) {
                d.defaultExportPreset = expRes;
                modified = true;
            }
            if (ImGui::Combo("Default Export FPS", &d.defaultExportFpsPreset, kExportFpsItems,
                             3)) {
                modified = true;
            }
            if (ImGui::Combo("Default Quality", &d.defaultExportQualityPreset,
                             kExportQualityItems, 3)) {
                modified = true;
            }
            if (ImGui::Combo("Default Encoder", &d.defaultExportEncoderPreset,
                             kExportEncoderItems, 5)) {
                modified = true;
            }
            char expDirBuf[512];
            std::snprintf(expDirBuf, sizeof expDirBuf, "%s", d.defaultExportDir.c_str());
            if (ImGui::InputText("Default Output Folder", expDirBuf, sizeof expDirBuf)) {
                d.defaultExportDir = expDirBuf;
                modified = true;
            }
            ImGui::SameLine();
            if (ui::Button("Browse##expdir", ImVec2(0, 26)) && cb.onBrowseDefaultExportDir) {
                cb.onBrowseDefaultExportDir();
            }

            ImGui::Spacing();
            ui::SectionTitle("Auto-Save");
            if (ui::ToggleSwitch("Auto-Save Backup When Project Has Unsaved Changes",
                                 &d.autoSaveEnabled)) {
                modified = true;
            }
            if (d.autoSaveEnabled) {
                float intervalSec = static_cast<float>(d.autoSaveIntervalSec);
                if (ui::SliderFloat("Auto-Save Interval", &intervalSec, 15.0f, 600.0f, "%.0f s")) {
                    d.autoSaveIntervalSec = static_cast<int>(std::lround(intervalSec));
                    modified = true;
                }
            }
            ImGui::Spacing();
            ImGui::TextDisabled("Config File: %s", settingsPath.c_str());
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    if (modified) {
        clampSettings(d);
        activeSettings = d;
        outChanged = true;
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (ui::PrimaryButton("Save & Close", ImVec2(130, 32))) {
        clampSettings(d);
        activeSettings = d;
        outChanged = true;
        outSaveRequested = true;
        state.initializedDraft = false;
        ImGui::CloseCurrentPopup();
    }
    ImGui::SameLine();
    if (ui::Button("Apply", ImVec2(88, 32))) {
        clampSettings(d);
        activeSettings = d;
        outChanged = true;
        outSaveRequested = true;
    }
    ImGui::SameLine();
    if (ui::Button("Reset Defaults", ImVec2(126, 32))) {
        d = UserSettings{};
        activeSettings = d;
        outChanged = true;
    }
    ImGui::SameLine();
    if (ui::Button("Cancel", ImVec2(90, 32))) {
        activeSettings = state.backup;
        outChanged = true;
        state.initializedDraft = false;
        ImGui::CloseCurrentPopup();
    }

    ImGui::EndPopup();
}

void drawAutoCaptionsDialog(Editor& editor, PlaybackEngine& playback, ShapedTextCache& shapedText,
                            Compositor& captionComp, GlTexture& captionTex,
                            AutoCaptionsDialogState& state, TranscribeJob& job,
                            ModelDownloadJob& downloader, UserSettings& settings,
                            const std::string& modelsDir, const UiCallbacks& cb,
                            bool& outSaveSettingsRequested) {
    outSaveSettingsRequested = false;

    const auto& catalog = whisperModelCatalog();
    const auto& langs = whisperLanguages();

    auto clipHasAudio = [&](int cid) -> const Clip* {
        if (cid == 0) return nullptr;
        const Clip* c = ops::findClip(editor.project(), cid);
        if (!c || c->isText || c->isShape) return nullptr;
        const MediaAsset* a = editor.project().findAsset(c->assetId);
        return (a && a->hasAudio && !a->missing) ? c : nullptr;
    };

    if (state.open) {
        if (!state.initialized) {
            state.initialized = true;
            state.modelPreset = std::clamp(settings.whisperModelPreset, 0,
                                           static_cast<int>(catalog.size()) - 1);
            state.useGpu = settings.whisperUseGpu;
            state.stylePreset = std::clamp(settings.captionStylePreset, 0, 4);
            ops::applyCaptionPreset(state.captionStyle,
                                    static_cast<CaptionStylePreset>(state.stylePreset));
            state.captionStyle.fontStyle = settings.defaultTextFontStyle;
            state.captionStyle.fontSize = 52;
            state.maxCharsPerCaption = std::clamp(settings.captionMaxChars, 12, 80);
            state.langIdx = 0;
            for (int i = 0; i < static_cast<int>(langs.size()); ++i) {
                if (settings.whisperLanguage == langs[i].code) {
                    state.langIdx = i;
                    break;
                }
            }
            if (!settings.whisperModelPath.empty() &&
                std::filesystem::exists(pathFromUtf8(settings.whisperModelPath))) {
                std::snprintf(state.customModelPath, sizeof state.customModelPath, "%s",
                              settings.whisperModelPath.c_str());
            } else {
                const std::string presetPath =
                    whisperModelPathForPreset(modelsDir, state.modelPreset);
                if (!std::filesystem::exists(pathFromUtf8(presetPath))) {
                    const std::string best = findBestInstalledWhisperModel(modelsDir);
                    if (!best.empty()) {
                        for (int i = 0; i < static_cast<int>(catalog.size()); ++i) {
                            if (whisperModelPathForPreset(modelsDir, i) == best) {
                                state.modelPreset = i;
                                break;
                            }
                        }
                    }
                }
            }
        }

        const int cand =
            state.preferredClipId != 0 ? state.preferredClipId : editor.selectedClip();
        if (clipHasAudio(cand)) {
            state.targetClipId = cand;
            state.scope = 1;
        } else {
            state.targetClipId = 0;
            state.scope = 0;
        }
        state.preferredClipId = 0;
        state.lastPreviewHash = 0;  // Force fresh video frame capture on dialog open
        ImGui::OpenPopup("Auto Captions (Whisper AI)");
        state.open = false;
    }

    const ImVec2 vpSize = ImGui::GetMainViewport()->WorkSize;
    const float modalW = std::clamp(vpSize.x * 0.86f, 680.0f, 1020.0f);
    const float modalH = std::clamp(vpSize.y * 0.86f, 480.0f, 740.0f);
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(modalW, modalH), ImGuiCond_Appearing);
    ImGui::SetNextWindowSizeConstraints(ImVec2(640.0f, 440.0f),
                                        ImVec2(vpSize.x * 0.96f, vpSize.y * 0.96f));

    if (!ImGui::BeginPopupModal("Auto Captions (Whisper AI)", nullptr, ImGuiWindowFlags_None)) {
        return;
    }

    const Clip* targetClip = clipHasAudio(state.targetClipId);
    if (!targetClip) {
        const Clip* sel = clipHasAudio(editor.selectedClip());
        targetClip = sel;
        if (sel) state.targetClipId = sel->id;
    }
    if (!targetClip && state.scope == 1) state.scope = 0;

    auto applyReviewedToTimeline = [&]() -> int {
        CaptionApplyOptions opts;
        opts.trackName = "Auto Captions";
        opts.replaceExistingTrack = state.replaceExistingTrack;
        opts.textStyle = state.captionStyle;
        opts.posY = state.posY;

        int created = 0;
        editor.edit([&](Project& p) {
            created = ops::applyCaptionSegments(p, state.reviewedSegments, opts);
            return created > 0;
        });
        if (created > 0) {
            for (const Track& tr : editor.project().tracks) {
                if (tr.kind == TrackKind::Video && tr.name == opts.trackName && !tr.clips.empty()) {
                    editor.selectSingleClip(tr.clips.front().id);
                    break;
                }
            }
        }
        return created;
    };

    if (!job.isRunning() && job.isDone() && !state.appliedCurrentResult) {
        state.appliedCurrentResult = true;
        if (job.succeeded()) {
            state.reviewedSegments = job.segments();
            state.selectedSegIdx = state.reviewedSegments.empty() ? -1 : 0;
            state.segEditState = {};
            const std::string detLang = job.detectedLanguage();
            if (state.reviewedSegments.empty()) {
                state.statusBanner = "No spoken speech detected in audio.";
            } else if (state.autoApplyWhenDone) {
                const int nAdded = applyReviewedToTimeline();
                state.statusBanner =
                    "Added " + std::to_string(nAdded) + " captions to timeline" +
                    (detLang.empty() ? "" : (" (Language: " + detLang + ")")) +
                    (job.usedGpuBackend() ? " [GPU]" : " [CPU]");
            } else {
                state.statusBanner =
                    "Transcribed " + std::to_string(state.reviewedSegments.size()) + " captions" +
                    (detLang.empty() ? "" : (" (Language: " + detLang + ")"));
            }
        } else {
            state.statusBanner = job.error();
        }
    }

    const bool busy = job.isRunning() || downloader.isRunning();
    const std::string presetModelPath = whisperModelPathForPreset(modelsDir, state.modelPreset);
    const std::string effectiveModelPath =
        (state.customModelPath[0] != '\0') ? std::string(state.customModelPath) : presetModelPath;
    std::error_code ec;
    const bool modelExists = std::filesystem::exists(pathFromUtf8(effectiveModelPath), ec) &&
                             std::filesystem::file_size(pathFromUtf8(effectiveModelPath), ec) >
                                 1024ULL * 1024ULL;

    const float footerH = 46.0f + (!state.statusBanner.empty() ? 24.0f : 0.0f);
    const ImVec2 availAll = ImGui::GetContentRegionAvail();
    const float bodyH = std::max(200.0f, availAll.y - footerH);
    const float leftW = std::clamp(availAll.x * 0.45f, 280.0f, 440.0f);
    const float rightW = std::max(220.0f, availAll.x - leftW - 10.0f);

    // Left Column: Scrollable Setup & Full Style Controls
    ImGui::BeginChild("AutoCapLeft", ImVec2(leftW, bodyH), ImGuiChildFlags_None);
    {
        if (boldCollapsingHeader("Caption Style & Effects", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::BeginDisabled(job.isRunning());
            int clickedPreset = -1;
            const TextStyleDrawResult sr =
                drawTextStyleFields(state.captionStyle, state.stylePreset, true, &clickedPreset);
            if (clickedPreset >= 0) {
                state.stylePreset = clickedPreset;
            } else if (sr.immediateChange || sr.sliderChanged) {
                state.stylePreset = -1;
            }
            ui::SliderFloat("Position Y##capposy", &state.posY, -0.45f, 0.45f, "%.2f");
            ImGui::EndDisabled();
        }

        ImGui::Spacing();
        if (boldCollapsingHeader("Audio, Language & Whisper AI", ImGuiTreeNodeFlags_DefaultOpen)) {
            ImGui::BeginDisabled(busy);
            const char* scopeItems[] = {"Entire Timeline Mix", "Selected Clip Audio"};
            int maxScope = targetClip ? 2 : 1;
            if (state.scope >= maxScope) state.scope = 0;
            ImGui::Combo("Scope##capscope", &state.scope, scopeItems, maxScope);
            if (state.scope == 1 && targetClip) {
                const MediaAsset* a = editor.project().findAsset(targetClip->assetId);
                ImGui::TextDisabled("Clip: %s (%s)", a ? a->name.c_str() : "Clip",
                                    formatTime(targetClip->duration()).c_str());
            }

            state.langIdx = std::clamp(state.langIdx, 0, static_cast<int>(langs.size()) - 1);
            if (ImGui::BeginCombo("Language##caplang", langs[state.langIdx].label)) {
                for (int i = 0; i < static_cast<int>(langs.size()); ++i) {
                    const bool sel = (i == state.langIdx);
                    if (ImGui::Selectable(langs[i].label, sel)) state.langIdx = i;
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }
            ui::ToggleSwitch("Translate Spoken Audio to English", &state.translateToEnglish);

            state.modelPreset =
                std::clamp(state.modelPreset, 0, static_cast<int>(catalog.size()) - 1);
            if (ImGui::BeginCombo("Model##whpreset", catalog[state.modelPreset].displayName)) {
                for (int i = 0; i < static_cast<int>(catalog.size()); ++i) {
                    const bool sel = (i == state.modelPreset);
                    if (ImGui::Selectable(catalog[i].displayName, sel)) {
                        state.modelPreset = i;
                        state.customModelPath[0] = '\0';
                    }
                    if (sel) ImGui::SetItemDefaultFocus();
                }
                ImGui::EndCombo();
            }

            ImGui::InputText("Custom .bin##whcust", state.customModelPath,
                             sizeof state.customModelPath);
            ImGui::SameLine();
            if (ui::Button("Browse##whmdl", ImVec2(0, 26)) && cb.onBrowseWhisperModel) {
                cb.onBrowseWhisperModel();
            }
            ui::ToggleSwitch("GPU Acceleration (Vulkan)", &state.useGpu);
            ImGui::EndDisabled();

            if (downloader.isRunning()) {
                const float dlMb =
                    static_cast<float>(downloader.downloadedBytes()) / (1024.0f * 1024.0f);
                const float totMb =
                    static_cast<float>(downloader.totalBytes()) / (1024.0f * 1024.0f);
                char ov[96];
                if (totMb > 0.5f)
                    std::snprintf(ov, sizeof ov, "%.1f / %.1f MB", dlMb, totMb);
                else
                    std::snprintf(ov, sizeof ov, "%.1f MB...", dlMb);
                ImGui::ProgressBar(downloader.progress(), ImVec2(-92.0f, 22), ov);
                ImGui::SameLine();
                if (ui::Button("Cancel##dmdl", ImVec2(82, 22))) downloader.cancel();
            } else if (modelExists) {
                ImGui::TextColored(
                    ImVec4(0.35f, 0.90f, 0.50f, 1.0f), "Model Ready: %s",
                    pathToUtf8(pathFromUtf8(effectiveModelPath).filename()).c_str());
            } else {
                ImGui::TextColored(ImVec4(0.96f, 0.72f, 0.25f, 1.0f),
                                   "Model not downloaded (%s, ~%d MB).",
                                   catalog[state.modelPreset].fileName,
                                   catalog[state.modelPreset].approxSizeMb);
                if (state.customModelPath[0] == '\0') {
                    char dlLabel[64];
                    std::snprintf(dlLabel, sizeof dlLabel, "Download %s (~%d MB)",
                                  catalog[state.modelPreset].id,
                                  catalog[state.modelPreset].approxSizeMb);
                    if (ui::PrimaryButton(dlLabel, ImVec2(0, 28))) {
                        downloader.start(catalog[state.modelPreset].url, presetModelPath);
                    }
                }
                if (downloader.isDone() && !downloader.succeeded() &&
                    !downloader.error().empty()) {
                    ImGui::TextColored(ImVec4(0.95f, 0.40f, 0.40f, 1.0f), "%s",
                                       downloader.error().c_str());
                }
            }

            ImGui::Spacing();
            ImGui::BeginDisabled(job.isRunning());
            float maxChF = static_cast<float>(state.maxCharsPerCaption);
            if (ui::SliderFloat("Max Chars / Cue", &maxChF, 14.0f, 64.0f, "%.0f chars")) {
                state.maxCharsPerCaption = static_cast<int>(std::lround(maxChF));
            }
            ui::ToggleSwitch("Auto-Add Captions When Done", &state.autoApplyWhenDone);
            ui::ToggleSwitch("Replace Existing 'Auto Captions' Track", &state.replaceExistingTrack);
            ImGui::EndDisabled();
        }
    }
    ImGui::EndChild();

    ImGui::SameLine(0.0f, 10.0f);

    // Right Column: Live Visualized Compositor Preview + Sample Text + Transcript Review
    ImGui::BeginChild("AutoCapRight", ImVec2(rightW, bodyH), ImGuiChildFlags_None);
    {
        ui::SectionTitle("Visual Style Preview");

        const Project& proj = editor.project();
        const int baseW = std::max(16, proj.settings.width);
        const int baseH = std::max(16, proj.settings.height);
        const float aspectScale = 512.0f / static_cast<float>(std::max(baseW, baseH));
        const int pw = std::max(128, (static_cast<int>(std::lround(baseW * aspectScale)) + 1) & ~1);
        const int ph = std::max(128, (static_cast<int>(std::lround(baseH * aspectScale)) + 1) & ~1);

        const std::uint64_t wantHash =
            computeCaptionPreviewHash(editor.version(), playback.playhead(), pw, ph, state);
        if (!captionTex.valid() || wantHash != state.lastPreviewHash || pw != state.previewW ||
            ph != state.previewH) {
            TextOverlay previewOverlay = state.captionStyle;
            previewOverlay.content =
                state.previewSampleText.empty() ? "Caption Preview" : state.previewSampleText;
            captionComp.renderOverlayPreview(proj, playback.playhead(), previewOverlay, state.posY,
                                             pw, ph, state.previewUseVideoFrame,
                                             state.previewRgba);
            captionTex.upload(pw, ph, state.previewRgba.data());
            state.lastPreviewHash = wantHash;
            state.previewW = pw;
            state.previewH = ph;
        }

        const float prevBoxW = std::max(160.0f, ImGui::GetContentRegionAvail().x);
        const float prevBoxH =
            std::clamp(bodyH * (state.reviewedSegments.empty() ? 0.56f : 0.42f), 150.0f, 290.0f);
        const FitRect fit = fitRect(state.previewW, state.previewH, static_cast<int>(prevBoxW),
                                    static_cast<int>(prevBoxH));

        const ImVec2 canvasMin = ImGui::GetCursorScreenPos();
        const ImVec2 canvasMax(canvasMin.x + prevBoxW, canvasMin.y + prevBoxH);
        const ImVec2 imgMin(canvasMin.x + fit.x, canvasMin.y + fit.y);
        const ImVec2 imgMax(imgMin.x + fit.w, imgMin.y + fit.h);

        ImGui::InvisibleButton("##capprevcanvas", ImVec2(prevBoxW, prevBoxH));
        const bool prevHovered = ImGui::IsItemHovered();
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 0.0f)) {
            state.draggingPreviewPosY = true;
        }
        if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && prevHovered) {
            state.draggingPreviewPosY = true;
        }
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
            state.draggingPreviewPosY = false;
        }
        if (state.draggingPreviewPosY && fit.h > 8) {
            const float imgCenterY = imgMin.y + fit.h * 0.5f;
            state.posY = std::clamp((ImGui::GetIO().MousePos.y - imgCenterY) /
                                        static_cast<float>(fit.h),
                                    -0.45f, 0.45f);
        }
        if (prevHovered || state.draggingPreviewPosY) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
        }

        const ui::ThemePalette& pal = ui::theme();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(canvasMin, canvasMax, IM_COL32(14, 15, 19, 255), 5.0f);
        if (captionTex.valid()) {
            dl->AddImage(captionTex.imguiId(), imgMin, imgMax);
        }
        dl->AddRect(imgMin, imgMax,
                    (prevHovered || state.draggingPreviewPosY) ? pal.accent : pal.border, 0.0f, 0,
                    (prevHovered || state.draggingPreviewPosY) ? 1.5f : 1.0f);
        if (prevHovered || state.draggingPreviewPosY) {
            const float guideY = imgMin.y + (0.5f + state.posY) * static_cast<float>(fit.h);
            dl->AddLine(ImVec2(imgMin.x, guideY), ImVec2(imgMax.x, guideY), pal.accentDim, 1.0f);
        }

        ImGui::TextDisabled("Tip: Drag up/down on the preview canvas to adjust caption Y position.");

        ui::ToggleSwitch("Over Video Frame", &state.previewUseVideoFrame);
        ImGui::SameLine();
        if (ui::Button("Sample EN##cap_en", ImVec2(0, 24))) {
            state.previewSampleText = "Welcome to VCut!  Auto Captions";
            state.sampleEditState = {};
        }
        ImGui::SameLine();
        if (ui::Button("Sample KH##cap_kh", ImVec2(0, 24))) {
            state.previewSampleText = "សួស្តីកម្ពុជា VCut AI";
            state.sampleEditState = {};
        }

        const float sampW = std::max(140.0f, ImGui::GetContentRegionAvail().x);
        drawShapedTextInput("##capsample_edit", state.previewSampleText,
                            state.captionStyle.fontStyle, shapedText, state.sampleEditState, 200001,
                            sampW);

        // Transcript Review & SRT Export once segments exist
        if (!job.isRunning() && !state.reviewedSegments.empty()) {
            ImGui::Spacing();
            ui::SectionTitle("Transcript Review");
            const float listH = std::max(95.0f, ImGui::GetContentRegionAvail().y - 102.0f);
            ImGui::BeginChild("TranscriptList", ImVec2(-1, listH), ImGuiChildFlags_Borders);
            for (int i = 0; i < static_cast<int>(state.reviewedSegments.size()); ++i) {
                CaptionSegment& seg = state.reviewedSegments[i];
                ImGui::PushID(i);
                ImGui::Checkbox("##en", &seg.enabled);
                ImGui::SameLine();
                const std::string tsLabel = formatTime(seg.start);
                if (ui::Button(tsLabel.c_str(), ImVec2(86, 22), state.selectedSegIdx == i)) {
                    playback.seek(seg.start);
                    state.selectedSegIdx = i;
                }
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("Seek playhead & edit caption");
                ImGui::SameLine();

                const float remW = std::max(80.0f, ImGui::GetContentRegionAvail().x);
                const ImVec2 pos = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("##segrow", ImVec2(remW, 22.0f))) {
                    playback.seek(seg.start);
                    state.selectedSegIdx = i;
                }
                const bool rowSel = (state.selectedSegIdx == i);
                if (rowSel || ImGui::IsItemHovered()) {
                    dl->AddRectFilled(pos, ImVec2(pos.x + remW, pos.y + 22.0f),
                                      rowSel ? pal.accentTintBg : pal.surfaceHover, 4.0f);
                }
                dl->PushClipRect(pos, ImVec2(pos.x + remW, pos.y + 22.0f), true);
                drawShapedUiLabel(dl, shapedText, seg.text, state.captionStyle.fontStyle,
                                  ImVec2(pos.x + 6.0f, pos.y + 2.0f), remW - 10.0f,
                                  seg.enabled ? pal.text : pal.textMuted);
                dl->PopClipRect();
                ImGui::PopID();
            }
            ImGui::EndChild();

            if (state.selectedSegIdx >= 0 &&
                state.selectedSegIdx < static_cast<int>(state.reviewedSegments.size())) {
                CaptionSegment& cur = state.reviewedSegments[state.selectedSegIdx];
                const float editW = std::max(140.0f, ImGui::GetContentRegionAvail().x);
                drawShapedTextInput("##cap_edit", cur.text, state.captionStyle.fontStyle,
                                    shapedText, state.segEditState, 100000 + state.selectedSegIdx,
                                    editW);
            }

            if (ui::Button("Apply / Update Captions on Timeline", ImVec2(0, 28))) {
                const int n = applyReviewedToTimeline();
                state.statusBanner = "Updated timeline with " + std::to_string(n) + " captions.";
            }
            ImGui::SameLine();
            if (ui::Button("Export .SRT...", ImVec2(0, 28)) && cb.onBrowseSaveSrt) {
                cb.onBrowseSaveSrt();
            }
        }
    }
    ImGui::EndChild();

    // Bottom Action Footer (pinned cleanly outside scrolling columns)
    ImGui::Separator();
    ImGui::Spacing();
    if (job.isRunning()) {
        char stBuf[128];
        const int liveCount = job.liveSegmentCount();
        const std::string st = job.status();
        if (liveCount > 0)
            std::snprintf(stBuf, sizeof stBuf, "%s  (%d segments)", st.c_str(), liveCount);
        else
            std::snprintf(stBuf, sizeof stBuf, "%s", st.c_str());
        ImGui::ProgressBar(job.progress(), ImVec2(-120.0f, 28), stBuf);
        ImGui::SameLine();
        if (ui::Button("Cancel##trcancel", ImVec2(108, 28))) job.cancel();
    } else {
        const bool canRun =
            modelExists && !downloader.isRunning() && editor.project().duration() > 0;
        ImGui::BeginDisabled(!canRun);
        if (ui::PrimaryButton("Generate Captions", ImVec2(175, 32))) {
            settings.whisperModelPreset = state.modelPreset;
            settings.whisperModelPath = state.customModelPath;
            settings.whisperLanguage = langs[state.langIdx].code;
            settings.whisperUseGpu = state.useGpu;
            if (state.stylePreset >= 0) settings.captionStylePreset = state.stylePreset;
            settings.captionMaxChars = state.maxCharsPerCaption;
            outSaveSettingsRequested = true;

            TranscribeOptions opts;
            opts.modelPath = effectiveModelPath;
            opts.language = langs[state.langIdx].code;
            opts.translateToEnglish = state.translateToEnglish;
            opts.useGpu = state.useGpu;
            opts.clipId = (state.scope == 1 && targetClip) ? targetClip->id : 0;
            opts.maxCharsPerCaption = state.maxCharsPerCaption;

            state.appliedCurrentResult = false;
            state.selectedSegIdx = -1;
            state.segEditState = {};
            state.statusBanner.clear();
            job.start(editor.project(), std::move(opts));
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        if (ui::Button("Close##capclose", ImVec2(96, 32))) {
            ImGui::CloseCurrentPopup();
        }
        if (!canRun && !modelExists && !downloader.isRunning()) {
            ImGui::SameLine();
            ImGui::TextDisabled("Download or select a Whisper model on the left first.");
        }
    }

    if (!state.statusBanner.empty()) {
        const bool isErr = !job.isRunning() && job.isDone() && !job.succeeded();
        ImGui::TextColored(isErr ? ImVec4(0.95f, 0.42f, 0.42f, 1.0f)
                                 : ImVec4(0.35f, 0.90f, 0.50f, 1.0f),
                           "%s", state.statusBanner.c_str());
    }

    ImGui::EndPopup();
}

void selectAllClips(Editor& editor) {
    std::vector<int> ids;
    for (const Track& tr : editor.project().tracks) {
        for (const Clip& c : tr.clips) ids.push_back(c.id);
    }
    editor.setSelectedClips(std::move(ids));
    editor.selectedAsset = 0;
}

int copySelectedClips(const Editor& editor, TimelineViewState& view) {
    view.clipboard.clear();
    const Project& proj = editor.project();
    for (int cid : editor.selectedClips()) {
        const Track* tr = nullptr;
        if (const Clip* c = ops::findClip(proj, cid, &tr)) {
            view.clipboard.push_back({tr ? tr->id : 0, *c});
        }
    }
    return static_cast<int>(view.clipboard.size());
}

int pasteClipboardClips(Editor& editor, const TimelineViewState& view, Time at) {
    if (view.clipboard.empty()) return 0;
    std::vector<Clip> clips;
    std::vector<int> trackIds;
    clips.reserve(view.clipboard.size());
    trackIds.reserve(view.clipboard.size());
    for (const auto& item : view.clipboard) {
        clips.push_back(item.clip);
        trackIds.push_back(item.trackId);
    }
    std::vector<int> pastedIds;
    editor.edit([&](Project& p) {
        pastedIds = ops::pasteClips(p, clips, trackIds, at);
        return !pastedIds.empty();
    });
    if (!pastedIds.empty()) {
        editor.setSelectedClips(pastedIds);
        editor.selectedAsset = 0;
    }
    return static_cast<int>(pastedIds.size());
}

int duplicateSelectedClips(Editor& editor) {
    const std::vector<int> ids = editor.selectedClips();
    if (ids.empty()) return 0;
    std::vector<int> dupIds;
    editor.edit([&](Project& p) {
        dupIds = ops::duplicateClips(p, ids);
        return !dupIds.empty();
    });
    if (!dupIds.empty()) {
        editor.setSelectedClips(dupIds);
        editor.selectedAsset = 0;
    }
    return static_cast<int>(dupIds.size());
}

int deleteSelectedClips(Editor& editor, bool ripple) {
    const std::vector<int> ids = editor.selectedClips();
    if (ids.empty()) return 0;
    int removed = 0;
    editor.edit([&](Project& p) {
        removed = ripple ? ops::rippleDeleteClips(p, ids) : ops::deleteClips(p, ids);
        return removed > 0;
    });
    return removed;
}

int splitSelectedClipsAt(Editor& editor, Time t) {
    const std::vector<int> ids = editor.selectedClips();
    const int pref = editor.selectedClip();
    std::vector<int> created;
    editor.edit([&](Project& p) {
        created = ops::splitSelectedAt(p, t, ids, pref);
        return !created.empty();
    });
    return static_cast<int>(created.size());
}

}  // namespace vcut
