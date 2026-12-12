#include "core/Project.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <utility>

namespace vcut {

const MediaAsset* Project::findAsset(int id) const {
    for (const auto& a : assets)
        if (a.id == id) return &a;
    return nullptr;
}

MediaAsset* Project::findAsset(int id) {
    return const_cast<MediaAsset*>(std::as_const(*this).findAsset(id));
}

const Track* Project::findTrack(int id) const {
    for (const auto& t : tracks)
        if (t.id == id) return &t;
    return nullptr;
}

Track* Project::findTrack(int id) { return const_cast<Track*>(std::as_const(*this).findTrack(id)); }

Time Project::duration() const {
    Time d = 0;
    for (const auto& t : tracks)
        for (const auto& c : t.clips) d = std::max(d, c.end());
    return d;
}

Project Project::createDefault() {
    Project p;
    Track video;
    video.id = p.newId();
    video.kind = TrackKind::Video;
    video.name = "Video 1";
    Track audio;
    audio.id = p.newId();
    audio.kind = TrackKind::Audio;
    audio.name = "Audio 1";
    p.tracks.push_back(std::move(video));
    p.tracks.push_back(std::move(audio));
    return p;
}

const std::vector<AspectPreset>& standardAspectPresets() {
    static const std::vector<AspectPreset> kPresets = {
        {"16:9", "16:9 Landscape (YouTube / Desktop)", 1920, 1080},
        {"9:16", "9:16 Vertical (Reels / TikTok / Shorts)", 1080, 1920},
        {"1:1", "1:1 Square (Instagram / Social)", 1080, 1080},
        {"4:5", "4:5 Portrait Feed", 1080, 1350},
        {"4:3", "4:3 Classic / Tablet", 1440, 1080},
        {"3:4", "3:4 Portrait", 1080, 1440},
        {"21:9", "21:9 Cinema / Ultrawide", 2560, 1080},
    };
    return kPresets;
}

std::string formatAspectRatio(int w, int h) {
    if (w <= 0 || h <= 0) return "16:9";
    struct KnownRatio {
        int rw, rh;
        const char* text;
    };
    static constexpr std::array<KnownRatio, 11> kKnown = {{
        {16, 9, "16:9"},
        {9, 16, "9:16"},
        {1, 1, "1:1"},
        {4, 5, "4:5"},
        {5, 4, "5:4"},
        {4, 3, "4:3"},
        {3, 4, "3:4"},
        {21, 9, "21:9"},
        {3, 2, "3:2"},
        {2, 3, "2:3"},
        {16, 10, "16:10"},
    }};
    const double ratio = static_cast<double>(w) / static_cast<double>(h);
    for (const auto& k : kKnown) {
        const double target = static_cast<double>(k.rw) / static_cast<double>(k.rh);
        if (std::fabs(ratio - target) <= 0.025 * target) return k.text;
    }
    const int g = std::gcd(w, h);
    const int rw = w / std::max(1, g);
    const int rh = h / std::max(1, g);
    if (rw <= 32 && rh <= 32) {
        return std::to_string(rw) + ":" + std::to_string(rh);
    }
    char buf[32];
    if (ratio >= 1.0)
        std::snprintf(buf, sizeof buf, "%.2f:1", ratio);
    else
        std::snprintf(buf, sizeof buf, "1:%.2f", 1.0 / std::max(1e-4, ratio));
    return buf;
}

bool sameAspectRatio(int w1, int h1, int w2, int h2) {
    if (w1 <= 0 || h1 <= 0 || w2 <= 0 || h2 <= 0) return true;
    const double a1 = static_cast<double>(w1) / static_cast<double>(h1);
    const double a2 = static_cast<double>(w2) / static_cast<double>(h2);
    return std::fabs(a1 - a2) <= 0.02 * std::max(a1, a2);
}

std::pair<int, int> scaleAspectDimensions(int baseW, int baseH, int shortEdge) {
    baseW = std::max(2, baseW);
    baseH = std::max(2, baseH);
    shortEdge = std::clamp(shortEdge, 64, 4320);
    const int baseMin = std::min(baseW, baseH);
    double dw = static_cast<double>(baseW) * (static_cast<double>(shortEdge) / baseMin);
    double dh = static_cast<double>(baseH) * (static_cast<double>(shortEdge) / baseMin);
    const double maxDim = std::max(dw, dh);
    if (maxDim > 7680.0) {
        const double clampFactor = 7680.0 / maxDim;
        dw *= clampFactor;
        dh *= clampFactor;
    }
    auto roundEven = [](double v) {
        return std::clamp(static_cast<int>(std::lround(v * 0.5)) * 2, 64, 7680);
    };
    return {roundEven(dw), roundEven(dh)};
}

std::pair<int, int> computePreviewRenderSize(int projW, int projH) {
    projW = std::max(64, projW);
    projH = std::max(64, projH);
    constexpr double kTargetPixels = 1280.0 * 720.0;
    const double pxScale =
        std::sqrt(kTargetPixels / (static_cast<double>(projW) * static_cast<double>(projH)));
    const double dimScale = 1600.0 / static_cast<double>(std::max(projW, projH));
    const double scale = std::min({1.0, pxScale, dimScale});
    auto roundEven = [](double v) {
        return std::clamp(static_cast<int>(std::lround(v * 0.5)) * 2, 64, 1600);
    };
    return {roundEven(projW * scale), roundEven(projH * scale)};
}

}  // namespace vcut
