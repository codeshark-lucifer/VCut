#include "core/TimelineOps.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <unordered_set>

#include "core/PathUtil.hpp"

namespace vcut::ops {

namespace {

Time minClipDuration(const Project& p) { return std::max<Time>(1, p.settings.frameDuration()); }
bool isStill(const MediaAsset& a) { return a.type == MediaType::Image || a.type == MediaType::Text; }
bool isSyntheticOverlay(const Clip& c) { return c.isText || c.isShape; }
bool isElasticClip(const Clip& c, const MediaAsset* a) {
    return isSyntheticOverlay(c) || (a && isStill(*a));
}

Track* findOrCreateOverlayTrack(Project& p, int trackId, Time start, Time duration) {
    Track* target = trackId != 0 ? p.findTrack(trackId) : nullptr;
    if (target && target->kind != TrackKind::Video) target = nullptr;
    if (!target) {
        for (auto& t : p.tracks) {
            if (t.kind == TrackKind::Video && isFree(t, start, start + duration)) {
                target = &t;
                break;
            }
        }
        if (!target) target = p.findTrack(addTrack(p, TrackKind::Video));
    }
    return target;
}

void clampFades(Clip& c) {
    const Time dur = c.duration();
    c.fadeIn = std::clamp<Time>(c.fadeIn, 0, dur);
    c.fadeOut = std::clamp<Time>(c.fadeOut, 0, dur - c.fadeIn);
    c.videoFadeIn = std::clamp<Time>(c.videoFadeIn, 0, dur);
    c.videoFadeOut = std::clamp<Time>(c.videoFadeOut, 0, dur - c.videoFadeIn);
    c.transitionInDur = std::clamp<Time>(c.transitionInDur, 0, dur);
}

bool parseSrtTime(const std::string& s, Time& out) {
    int hh = 0, mm = 0, ss = 0, ms = 0;
    if (std::sscanf(s.c_str(), "%d:%d:%d,%d", &hh, &mm, &ss, &ms) != 4 &&
        std::sscanf(s.c_str(), "%d:%d:%d.%d", &hh, &mm, &ss, &ms) != 4) {
        return false;
    }
    if (hh < 0 || mm < 0 || ss < 0 || ms < 0) return false;
    out = (static_cast<Time>(hh) * 3600 + static_cast<Time>(mm) * 60 + ss) * kSecond +
          static_cast<Time>(ms) * 1000;
    return true;
}

std::string trimCrWs(std::string s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    std::size_t i = 0;
    while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) ++i;
    if (i > 0) s.erase(0, i);
    return s;
}

}  // namespace

void sortTrack(Track& track) {
    std::sort(track.clips.begin(), track.clips.end(),
              [](const Clip& a, const Clip& b) { return a.start < b.start; });
}

ClipRef findClip(Project& p, int clipId) {
    if (clipId == 0) return {};
    for (auto& t : p.tracks)
        for (auto& c : t.clips)
            if (c.id == clipId) return {&t, &c};
    return {};
}

const Clip* findClip(const Project& p, int clipId, const Track** outTrack) {
    if (clipId == 0) return nullptr;
    for (const auto& t : p.tracks)
        for (const auto& c : t.clips)
            if (c.id == clipId) {
                if (outTrack) *outTrack = &t;
                return &c;
            }
    return nullptr;
}

bool trackAccepts(const Track& track, const MediaAsset& asset) {
    if (track.kind == TrackKind::Video) return asset.hasVideo || asset.type == MediaType::Text;
    return asset.hasAudio && asset.type != MediaType::Image && asset.type != MediaType::Text;
}

bool clipAcceptsTrack(const Track& track, const Clip& clip, const Project& p) {
    if (isSyntheticOverlay(clip)) return track.kind == TrackKind::Video;
    const MediaAsset* asset = p.findAsset(clip.assetId);
    return asset != nullptr && trackAccepts(track, *asset);
}

bool isFree(const Track& track, Time start, Time end, int ignoreClipId) {
    for (const auto& c : track.clips) {
        if (c.id == ignoreClipId) continue;
        if (start < c.end() && c.start < end) return false;
    }
    return true;
}

Time findFreeStart(const Track& track, Time desired, Time length, int ignoreClipId) {
    desired = std::max<Time>(0, desired);
    if (isFree(track, desired, desired + length, ignoreClipId)) return desired;

    std::vector<Time> candidates{0};
    for (const auto& c : track.clips) {
        if (c.id == ignoreClipId) continue;
        candidates.push_back(c.end());
        if (c.start - length >= 0) candidates.push_back(c.start - length);
    }
    Time best = -1;
    Time bestDist = std::numeric_limits<Time>::max();
    for (Time s : candidates) {
        if (!isFree(track, s, s + length, ignoreClipId)) continue;
        const Time d = std::llabs(s - desired);
        if (d < bestDist) {
            best = s;
            bestDist = d;
        }
    }
    return best;  // the end of the last clip is always free, so best >= 0
}

Time defaultClipDuration(const MediaAsset& asset) {
    if (asset.type == MediaType::Text) return kDefaultTextDuration;
    return isStill(asset) ? kDefaultImageDuration : asset.duration;
}

int addClip(Project& p, int trackId, int assetId, Time start) {
    Track* track = p.findTrack(trackId);
    const MediaAsset* asset = p.findAsset(assetId);
    if (!track || !asset || !trackAccepts(*track, *asset)) return 0;
    const Time len = defaultClipDuration(*asset);
    if (len <= 0) return 0;

    Clip c;
    c.id = p.newId();
    c.assetId = assetId;
    c.in = 0;
    c.out = len;
    c.start = findFreeStart(*track, start, len);
    if (asset->type == MediaType::Text) {
        c.isText = true;
        c.text.content = asset->name.empty() ? "Sample Text" : asset->name;
    }
    const int newId = c.id;
    track->clips.push_back(std::move(c));
    sortTrack(*track);
    return newId;
}

int appendClip(Project& p, int assetId) {
    const MediaAsset* asset = p.findAsset(assetId);
    if (!asset) return 0;
    const TrackKind kind =
        (asset->hasVideo || asset->type == MediaType::Text) ? TrackKind::Video : TrackKind::Audio;

    // Main video track = bottom-most video track; main audio track = first audio track.
    Track* target = nullptr;
    for (auto& t : p.tracks) {
        if (t.kind != kind) continue;
        target = &t;
        if (kind == TrackKind::Audio) break;
    }
    if (!target) target = p.findTrack(addTrack(p, kind));

    Time end = 0;
    for (const auto& c : target->clips) end = std::max(end, c.end());
    return addClip(p, target->id, assetId, end);
}

int addTextClip(Project& p, int trackId, Time start, const std::string& text, Time duration) {
    if (duration <= 0) duration = kDefaultTextDuration;
    start = std::max<Time>(0, start);
    Track* target = findOrCreateOverlayTrack(p, trackId, start, duration);
    if (!target) return 0;

    Clip c;
    c.id = p.newId();
    c.assetId = 0;
    c.isText = true;
    c.text.content = text.empty() ? "Sample Text" : text;
    c.in = 0;
    c.out = duration;
    c.start = findFreeStart(*target, start, duration);
    const int id = c.id;
    target->clips.push_back(std::move(c));
    sortTrack(*target);
    return id;
}

int addShapeClip(Project& p, int trackId, Time start, ShapeKind kind, Time duration) {
    if (duration <= 0) duration = kDefaultTextDuration;
    start = std::max<Time>(0, start);
    Track* target = findOrCreateOverlayTrack(p, trackId, start, duration);
    if (!target) return 0;

    Clip c;
    c.id = p.newId();
    c.assetId = 0;
    c.isShape = true;
    c.shape.kind = kind;
    if (kind == ShapeKind::Circle || kind == ShapeKind::Star || kind == ShapeKind::Triangle) {
        c.shape.width = 280.0f;
        c.shape.height = 280.0f;
    }
    c.in = 0;
    c.out = duration;
    c.start = findFreeStart(*target, start, duration);
    const int id = c.id;
    target->clips.push_back(std::move(c));
    sortTrack(*target);
    return id;
}

int importSrtSubtitles(Project& p, const std::string& path, std::string* error) {
    std::ifstream in(pathFromUtf8(path), std::ios::binary);
    if (!in) {
        if (error) *error = "Cannot open subtitle file: " + path;
        return 0;
    }
    std::ostringstream ss;
    ss << in.rdbuf();
    std::string raw = ss.str();
    // Strip UTF-8 BOM if present
    if (raw.size() >= 3 && static_cast<unsigned char>(raw[0]) == 0xEF &&
        static_cast<unsigned char>(raw[1]) == 0xBB &&
        static_cast<unsigned char>(raw[2]) == 0xBF) {
        raw.erase(0, 3);
    }

    struct Cue {
        Time start = 0;
        Time end = 0;
        std::string text;
    };
    std::vector<Cue> cues;

    std::istringstream lines(raw);
    std::string line;
    while (std::getline(lines, line)) {
        line = trimCrWs(line);
        if (line.empty()) continue;

        // Accept either cue index followed by timing line, or timing line directly.
        if (line.find("-->") == std::string::npos) {
            if (!std::getline(lines, line)) break;
            line = trimCrWs(line);
        }
        const std::size_t arrow = line.find("-->");
        if (arrow == std::string::npos) continue;

        Time st = 0, en = 0;
        if (!parseSrtTime(trimCrWs(line.substr(0, arrow)), st) ||
            !parseSrtTime(trimCrWs(line.substr(arrow + 3)), en) || en <= st) {
            continue;
        }

        std::string body;
        while (std::getline(lines, line)) {
            const std::string t = trimCrWs(line);
            if (t.empty()) break;
            if (!body.empty()) body += '\n';
            body += t;
        }
        if (!body.empty()) cues.push_back({st, en, std::move(body)});
    }

    if (cues.empty()) {
        if (error) *error = "No valid subtitle entries found in file";
        return 0;
    }

    const int trackId = addTrack(p, TrackKind::Video);
    Track* tr = p.findTrack(trackId);
    if (!tr) return 0;
    tr->name = "Subtitles";

    int created = 0;
    for (const Cue& cue : cues) {
        Clip c;
        c.id = p.newId();
        c.isText = true;
        c.text.content = cue.text;
        c.text.fontSize = 44;
        c.text.bgOpacity = 0.65f;
        c.posY = 0.36f;
        c.in = 0;
        c.out = cue.end - cue.start;
        c.start = findFreeStart(*tr, cue.start, c.out);
        tr->clips.push_back(std::move(c));
        ++created;
    }
    sortTrack(*tr);
    return created;
}

void applyCaptionPreset(TextOverlay& tx, CaptionStylePreset preset) {
    tx.bgBorderWidth = 0.0f;
    tx.outlineWidth = 0.0f;
    tx.glowAmount = 0.0f;
    tx.bgOpacity = 0.0f;
    tx.shadow = true;

    switch (preset) {
        case CaptionStylePreset::ClassicSubtitle:
            tx.color[0] = tx.color[1] = tx.color[2] = 1.0f;
            tx.bgColor[0] = tx.bgColor[1] = tx.bgColor[2] = 0.0f;
            tx.bgOpacity = 0.65f;
            tx.bgRadius = 14.0f;
            break;
        case CaptionStylePreset::CapCutPop:
            tx.color[0] = 1.0f;
            tx.color[1] = 0.94f;
            tx.color[2] = 0.45f;
            tx.outlineColor[0] = tx.outlineColor[1] = tx.outlineColor[2] = 0.0f;
            tx.outlineWidth = 5.5f;
            break;
        case CaptionStylePreset::NeonGlow:
            tx.color[0] = tx.color[1] = tx.color[2] = 1.0f;
            tx.outlineColor[0] = 0.0f;
            tx.outlineColor[1] = 0.72f;
            tx.outlineColor[2] = 0.92f;
            tx.outlineWidth = 2.5f;
            tx.glowColor[0] = 0.0f;
            tx.glowColor[1] = 0.88f;
            tx.glowColor[2] = 1.0f;
            tx.glowAmount = 0.85f;
            tx.shadow = false;
            break;
        case CaptionStylePreset::MinimalShadow:
            tx.color[0] = tx.color[1] = tx.color[2] = 1.0f;
            break;
        case CaptionStylePreset::AccentBadge:
            tx.color[0] = tx.color[1] = tx.color[2] = 1.0f;
            tx.bgColor[0] = 0.06f;
            tx.bgColor[1] = 0.12f;
            tx.bgColor[2] = 0.20f;
            tx.bgOpacity = 0.85f;
            tx.bgBorderColor[0] = 0.0f;
            tx.bgBorderColor[1] = 0.82f;
            tx.bgBorderColor[2] = 0.92f;
            tx.bgBorderWidth = 3.5f;
            tx.bgRadius = 18.0f;
            break;
    }
}

namespace {

struct Utf8Unit {
    std::size_t byteStart = 0;
    std::size_t byteEnd = 0;
    uint32_t cp = 0;
    bool isSoftBreak = false;
    bool canBreakBefore = true;
    bool isClusterStart = true;
};

uint32_t decodeUtf8Unit(const std::string& s, std::size_t& pos) {
    const unsigned char c0 = static_cast<unsigned char>(s[pos]);
    if (c0 < 0x80) {
        ++pos;
        return c0;
    }
    uint32_t cp = 0xFFFD;
    std::size_t extra = 0;
    if ((c0 & 0xE0) == 0xC0) {
        cp = c0 & 0x1F;
        extra = 1;
    } else if ((c0 & 0xF0) == 0xE0) {
        cp = c0 & 0x0F;
        extra = 2;
    } else if ((c0 & 0xF8) == 0xF0) {
        cp = c0 & 0x07;
        extra = 3;
    } else {
        ++pos;
        return 0xFFFD;
    }
    ++pos;
    for (std::size_t i = 0; i < extra && pos < s.size(); ++i) {
        const unsigned char cx = static_cast<unsigned char>(s[pos]);
        if ((cx & 0xC0) != 0x80) break;
        cp = (cp << 6) | (cx & 0x3F);
        ++pos;
    }
    return cp;
}

bool isCombiningOrKhmerTail(uint32_t cp) {
    return (cp >= 0x17B6 && cp <= 0x17D3) || cp == 0x17DD ||
           (cp >= 0x0300 && cp <= 0x036F) || cp == 0x200C || cp == 0x200D;
}

}  // namespace

std::vector<CaptionSegment> splitCaptionSegments(const std::vector<CaptionSegment>& raw,
                                                 int maxCharsPerCaption) {
    std::vector<CaptionSegment> out;
    for (const CaptionSegment& src : raw) {
        if (!src.enabled || src.end <= src.start) continue;
        std::string clean;
        clean.reserve(src.text.size());
        bool prevWs = true;
        for (std::size_t i = 0; i < src.text.size(); ++i) {
            const char ch = src.text[i];
            const bool ws = (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r');
            if (ws) {
                if (!prevWs) clean.push_back(' ');
                prevWs = true;
            } else {
                clean.push_back(ch);
                prevWs = false;
            }
        }
        clean = trimCrWs(std::move(clean));
        if (clean.empty()) continue;

        if (maxCharsPerCaption <= 0) {
            out.push_back({src.start, src.end, std::move(clean), true});
            continue;
        }

        std::vector<Utf8Unit> units;
        std::size_t pos = 0;
        uint32_t prevCp = 0;
        int totalClusters = 0;
        while (pos < clean.size()) {
            const std::size_t st = pos;
            const uint32_t cp = decodeUtf8Unit(clean, pos);
            const bool softBreak = (cp == ' ' || cp == 0x200B);
            const bool attachPrev = (prevCp == 0x17D2) || isCombiningOrKhmerTail(cp);
            const bool breakBefore = !attachPrev && (softBreak || prevCp == 0 ||
                                                     clean[st] < 0 || !units.empty());
            const bool clusterStart = !attachPrev;
            if (clusterStart) ++totalClusters;
            units.push_back({st, pos, cp, softBreak, st > 0 && breakBefore, clusterStart});
            prevCp = cp;
        }

        if (totalClusters <= maxCharsPerCaption || units.size() <= 1) {
            out.push_back({src.start, src.end, std::move(clean), true});
            continue;
        }

        std::size_t uStart = 0;
        const Time spanDur = src.end - src.start;
        while (uStart < units.size()) {
            // Skip leading space on continuation chunks
            while (uStart < units.size() && units[uStart].cp == ' ') ++uStart;
            if (uStart >= units.size()) break;

            int clusters = 0;
            std::size_t uEnd = uStart;
            std::size_t lastSoftBreak = 0;
            std::size_t lastClusterBreak = 0;
            while (uEnd < units.size()) {
                if (units[uEnd].isClusterStart) ++clusters;
                if (uEnd > uStart) {
                    if (units[uEnd].isSoftBreak) lastSoftBreak = uEnd;
                    if (units[uEnd].canBreakBefore) lastClusterBreak = uEnd;
                }
                if (clusters > maxCharsPerCaption) break;
                ++uEnd;
            }

            if (uEnd < units.size()) {
                if (lastSoftBreak > uStart && lastSoftBreak >= uStart + (uEnd - uStart) / 2) {
                    uEnd = lastSoftBreak;
                } else if (lastClusterBreak > uStart) {
                    uEnd = lastClusterBreak;
                } else {
                    // Advance past one full cluster cleanly so we never loop infinitely
                    ++uEnd;
                    while (uEnd < units.size() && !units[uEnd].canBreakBefore) ++uEnd;
                }
            }

            const std::size_t b0 = units[uStart].byteStart;
            const std::size_t b1 = units[uEnd - 1].byteEnd;
            std::string piece = trimCrWs(clean.substr(b0, b1 - b0));
            if (!piece.empty()) {
                const double f0 = static_cast<double>(b0) / static_cast<double>(clean.size());
                const double f1 = static_cast<double>(b1) / static_cast<double>(clean.size());
                Time cStart = src.start + static_cast<Time>(std::llround(spanDur * f0));
                Time cEnd = src.start + static_cast<Time>(std::llround(spanDur * f1));
                if (!out.empty() && cStart < out.back().end && cStart >= src.start) {
                    cStart = out.back().end;
                }
                if (cEnd <= cStart) cEnd = std::min(src.end, cStart + kSecond / 4);
                out.push_back({cStart, cEnd, std::move(piece), true});
            }
            uStart = uEnd;
        }
    }
    return out;
}

int applyCaptionSegments(Project& p, const std::vector<CaptionSegment>& segments,
                         const CaptionApplyOptions& opts) {
    std::vector<CaptionSegment> valid;
    valid.reserve(segments.size());
    for (const auto& s : segments) {
        if (!s.enabled || s.end <= s.start) continue;
        std::string txt = trimCrWs(s.text);
        if (txt.empty()) continue;
        valid.push_back({s.start, s.end, std::move(txt), true});
    }
    if (valid.empty()) return 0;

    Track* tr = nullptr;
    const std::string tName = opts.trackName.empty() ? "Auto Captions" : opts.trackName;
    if (opts.replaceExistingTrack) {
        for (auto& existing : p.tracks) {
            if (existing.kind == TrackKind::Video && existing.name == tName) {
                tr = &existing;
                tr->clips.clear();
                break;
            }
        }
    }
    if (!tr) {
        const int tid = addTrack(p, TrackKind::Video);
        tr = p.findTrack(tid);
        if (!tr) return 0;
        tr->name = tName;
    }

    const Time minDur = minClipDuration(p);
    int created = 0;
    for (const CaptionSegment& s : valid) {
        Clip c;
        c.id = p.newId();
        c.isText = true;
        c.text = opts.textStyle;
        c.text.content = s.text;
        c.text.fontSize = std::clamp(c.text.fontSize, 12, 240);
        c.posY = std::clamp(opts.posY, -0.5f, 0.5f);
        c.in = 0;
        c.out = std::max(minDur, s.end - s.start);
        c.start = findFreeStart(*tr, std::max<Time>(0, s.start), c.duration());
        tr->clips.push_back(std::move(c));
        ++created;
    }
    sortTrack(*tr);
    return created;
}

std::string formatSrtTime(Time t) {
    t = std::max<Time>(0, t);
    const std::int64_t totalMs = t / 1000;
    const int ms = static_cast<int>(totalMs % 1000);
    const std::int64_t totalSec = totalMs / 1000;
    const int sec = static_cast<int>(totalSec % 60);
    const int min = static_cast<int>((totalSec / 60) % 60);
    const int hr = static_cast<int>(totalSec / 3600);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02d:%02d:%02d,%03d", hr, min, sec, ms);
    return buf;
}

bool exportCaptionsToSrt(const std::vector<CaptionSegment>& segments, const std::string& path,
                         std::string* error) {
    try {
        std::ofstream out(pathFromUtf8(path), std::ios::binary);
        if (!out) {
            if (error) *error = "Cannot open file for writing: " + path;
            return false;
        }
        int idx = 1;
        for (const auto& s : segments) {
            if (!s.enabled || s.end <= s.start) continue;
            const std::string txt = trimCrWs(s.text);
            if (txt.empty()) continue;
            out << idx++ << "\n"
                << formatSrtTime(s.start) << " --> " << formatSrtTime(s.end) << "\n"
                << txt << "\n\n";
        }
        if (!out.good()) {
            if (error) *error = "Failed writing SRT file: " + path;
            return false;
        }
        return true;
    } catch (const std::exception& ex) {
        if (error) *error = ex.what();
        return false;
    }
}

bool moveClip(Project& p, int clipId, int newTrackId, Time newStart) {
    ClipRef ref = findClip(p, clipId);
    if (!ref) return false;
    Track* dst = p.findTrack(newTrackId);
    if (!dst || !clipAcceptsTrack(*dst, *ref.clip, p)) return false;

    Clip c = *ref.clip;
    const Time s = findFreeStart(*dst, newStart, c.duration(), clipId);
    if (dst == ref.track) {
        ref.clip->start = s;
        sortTrack(*dst);
        return true;
    }
    auto& src = ref.track->clips;
    src.erase(std::remove_if(src.begin(), src.end(), [&](const Clip& x) { return x.id == clipId; }),
              src.end());
    c.start = s;
    dst->clips.push_back(std::move(c));
    sortTrack(*dst);
    return true;
}

bool moveClips(Project& p, const std::vector<int>& clipIds, int primaryClipId,
               int dstPrimaryTrackId, Time newPrimaryStart) {
    if (clipIds.empty()) return moveClip(p, primaryClipId, dstPrimaryTrackId, newPrimaryStart);
    if (clipIds.size() == 1) {
        return moveClip(p, clipIds.front(), dstPrimaryTrackId, newPrimaryStart);
    }

    struct MoveItem {
        int origTrackIdx = -1;
        int dstTrackIdx = -1;
        Clip clip;
        Time dur = 0;
    };
    std::vector<MoveItem> items;
    std::unordered_set<int> idSet;
    items.reserve(clipIds.size());
    int primaryIdx = -1;
    Time minOrigStart = std::numeric_limits<Time>::max();

    for (int cid : clipIds) {
        if (cid == 0 || !idSet.insert(cid).second) continue;
        for (int ti = 0; ti < static_cast<int>(p.tracks.size()); ++ti) {
            const Track& tr = p.tracks[static_cast<std::size_t>(ti)];
            auto it = std::find_if(tr.clips.begin(), tr.clips.end(),
                                   [cid](const Clip& c) { return c.id == cid; });
            if (it != tr.clips.end()) {
                if (cid == primaryClipId) primaryIdx = static_cast<int>(items.size());
                minOrigStart = std::min(minOrigStart, it->start);
                items.push_back({ti, ti, *it, it->duration()});
                break;
            }
        }
    }
    if (items.empty()) return false;
    if (primaryIdx < 0) primaryIdx = 0;

    int dstPrimaryTrackIdx = -1;
    for (int ti = 0; ti < static_cast<int>(p.tracks.size()); ++ti) {
        if (p.tracks[static_cast<std::size_t>(ti)].id == dstPrimaryTrackId) {
            dstPrimaryTrackIdx = ti;
            break;
        }
    }
    const int dTrack = (dstPrimaryTrackIdx >= 0)
                           ? (dstPrimaryTrackIdx - items[static_cast<std::size_t>(primaryIdx)].origTrackIdx)
                           : 0;
    if (dTrack != 0) {
        bool allTrackValid = true;
        const int nTracks = static_cast<int>(p.tracks.size());
        for (auto& m : items) {
            const int nt = m.origTrackIdx + dTrack;
            if (nt < 0 || nt >= nTracks ||
                !clipAcceptsTrack(p.tracks[static_cast<std::size_t>(nt)], m.clip, p)) {
                allTrackValid = false;
                break;
            }
        }
        if (allTrackValid) {
            for (auto& m : items) m.dstTrackIdx = m.origTrackIdx + dTrack;
        }
    }

    const Time primaryOrigStart = items[static_cast<std::size_t>(primaryIdx)].clip.start;
    const Time desiredDt = std::max(newPrimaryStart - primaryOrigStart, -minOrigStart);

    auto canPlaceAtDelta = [&](Time candDt) -> bool {
        if (minOrigStart + candDt < 0) return false;
        for (std::size_t i = 0; i < items.size(); ++i) {
            const MoveItem& m = items[i];
            const Time ns = m.clip.start + candDt;
            const Time ne = ns + m.dur;
            const Track& dstTr = p.tracks[static_cast<std::size_t>(m.dstTrackIdx)];
            for (const Clip& u : dstTr.clips) {
                if (idSet.count(u.id)) continue;
                if (u.start < ne && u.end() > ns) return false;
            }
            for (std::size_t j = 0; j < i; ++j) {
                if (items[j].dstTrackIdx != m.dstTrackIdx) continue;
                const Time os = items[j].clip.start + candDt;
                const Time oe = os + items[j].dur;
                if (os < ne && oe > ns) return false;
            }
        }
        return true;
    };

    Time chosenDt = 0;
    bool foundPlacement = false;
    if (canPlaceAtDelta(desiredDt)) {
        chosenDt = desiredDt;
        foundPlacement = true;
    } else {
        Time bestDist = std::numeric_limits<Time>::max();
        std::vector<Time> candidates = {0, -minOrigStart};
        for (const MoveItem& m : items) {
            const Time ns = m.clip.start + desiredDt;
            const Time ne = ns + m.dur;
            const Track& dstTr = p.tracks[static_cast<std::size_t>(m.dstTrackIdx)];
            for (const Clip& u : dstTr.clips) {
                if (idSet.count(u.id)) continue;
                if (u.start < ne && u.end() > ns) {
                    candidates.push_back(u.end() - m.clip.start);
                    candidates.push_back(u.start - (m.clip.start + m.dur));
                }
            }
        }
        for (Time cand : candidates) {
            if (!canPlaceAtDelta(cand)) continue;
            const Time d = std::llabs(cand - desiredDt);
            if (d < bestDist) {
                bestDist = d;
                chosenDt = cand;
                foundPlacement = true;
            }
        }
    }
    if (!foundPlacement) return false;

    bool changed = false;
    for (const MoveItem& m : items) {
        if (m.dstTrackIdx != m.origTrackIdx || chosenDt != 0) changed = true;
    }
    if (!changed) return false;

    for (Track& tr : p.tracks) {
        tr.clips.erase(
            std::remove_if(tr.clips.begin(), tr.clips.end(),
                           [&](const Clip& c) { return idSet.count(c.id) > 0; }),
            tr.clips.end());
    }
    for (MoveItem& m : items) {
        m.clip.start += chosenDt;
        p.tracks[static_cast<std::size_t>(m.dstTrackIdx)].clips.push_back(std::move(m.clip));
    }
    for (Track& tr : p.tracks) sortTrack(tr);
    return true;
}

bool trimLeft(Project& p, int clipId, Time newStart) {
    ClipRef ref = findClip(p, clipId);
    if (!ref) return false;
    Clip& c = *ref.clip;
    const MediaAsset* asset = isSyntheticOverlay(c) ? nullptr : p.findAsset(c.assetId);
    if (!isSyntheticOverlay(c) && !asset) return false;

    const bool elastic = isElasticClip(c, asset);
    const Time oldEnd = c.end();
    const double sp = std::clamp(static_cast<double>(c.speed), 0.25, 4.0);

    Time lo = 0;
    for (const auto& o : ref.track->clips)
        if (o.id != c.id && o.end() <= c.start) lo = std::max(lo, o.end());
    if (!elastic) {
        const Time availLeft = static_cast<Time>(std::llround(static_cast<double>(c.in) / sp));
        lo = std::max(lo, c.start - availLeft);
    }
    const Time hi = oldEnd - minClipDuration(p);
    if (hi < lo) return false;

    newStart = std::clamp(newStart, lo, hi);
    const Time newDur = oldEnd - newStart;
    const Time newSrcLen =
        std::max<Time>(1, static_cast<Time>(std::llround(static_cast<double>(newDur) * sp)));
    if (elastic) {
        c.in = 0;
        c.out = newSrcLen;
    } else {
        c.in = std::max<Time>(0, c.out - newSrcLen);
    }
    c.start = oldEnd - c.duration();
    clampFades(c);
    return true;
}

bool trimRight(Project& p, int clipId, Time newEnd) {
    ClipRef ref = findClip(p, clipId);
    if (!ref) return false;
    Clip& c = *ref.clip;
    const MediaAsset* asset = isSyntheticOverlay(c) ? nullptr : p.findAsset(c.assetId);
    if (!isSyntheticOverlay(c) && !asset) return false;

    const bool elastic = isElasticClip(c, asset);
    const double sp = std::clamp(static_cast<double>(c.speed), 0.25, 4.0);

    Time hi = std::numeric_limits<Time>::max() / 4;
    for (const auto& o : ref.track->clips)
        if (o.id != c.id && o.start >= c.end()) hi = std::min(hi, o.start);
    if (!elastic) {
        const Time availRight =
            static_cast<Time>(std::llround(static_cast<double>(asset->duration - c.in) / sp));
        hi = std::min(hi, c.start + availRight);
    }
    const Time lo = c.start + minClipDuration(p);
    if (hi < lo) return false;

    newEnd = std::clamp(newEnd, lo, hi);
    c.out = c.in + std::max<Time>(
                       1, static_cast<Time>(std::llround(static_cast<double>(newEnd - c.start) * sp)));
    clampFades(c);
    return true;
}

bool setClipSpeed(Project& p, int clipId, float newSpeed) {
    ClipRef ref = findClip(p, clipId);
    if (!ref) return false;
    Clip& c = *ref.clip;
    newSpeed = std::clamp(newSpeed, 0.25f, 4.0f);
    if (std::fabs(newSpeed - c.speed) < 1e-4f) return false;

    Time nextStart = std::numeric_limits<Time>::max() / 4;
    for (const auto& o : ref.track->clips) {
        if (o.id != c.id && o.start >= c.end()) nextStart = std::min(nextStart, o.start);
    }

    const Time maxTimelineDur = nextStart - c.start;
    if (maxTimelineDur < minClipDuration(p)) return false;

    c.speed = newSpeed;
    if (c.duration() > maxTimelineDur) {
        const Time clampedSrc = std::max<Time>(
            1, static_cast<Time>(std::floor(static_cast<double>(maxTimelineDur) * newSpeed)));
        c.out = c.in + clampedSrc;
    }
    clampFades(c);
    return true;
}

int splitClip(Project& p, int clipId, Time t) {
    ClipRef ref = findClip(p, clipId);
    if (!ref) return 0;
    Clip& c = *ref.clip;
    const Time minDur = minClipDuration(p);
    if (t < c.start + minDur || t > c.end() - minDur) return 0;

    const MediaAsset* asset = isSyntheticOverlay(c) ? nullptr : p.findAsset(c.assetId);
    const bool elastic = isElasticClip(c, asset);
    const Time leftTimeline = t - c.start;
    const Time rightTimeline = c.end() - t;
    const double sp = std::clamp(static_cast<double>(c.speed), 0.25, 4.0);

    Clip right = c;
    right.id = p.newId();
    right.start = t;
    right.transitionIn = TransitionKind::None;
    right.transitionInDur = 0;

    if (elastic) {
        right.in = 0;
        right.out =
            std::max<Time>(1, static_cast<Time>(std::llround(static_cast<double>(rightTimeline) * sp)));
        c.out =
            std::max<Time>(1, static_cast<Time>(std::llround(static_cast<double>(leftTimeline) * sp)));
    } else {
        const Time srcSplit = c.in + c.timelineToSourceOffset(leftTimeline);
        right.in = srcSplit;
        c.out = srcSplit;
    }

    c.fadeOut = 0;
    c.videoFadeOut = 0;
    clampFades(c);
    right.fadeIn = 0;
    right.videoFadeIn = 0;
    clampFades(right);

    const int rightId = right.id;
    Track* track = ref.track;  // `c` is invalid after push_back
    track->clips.push_back(std::move(right));
    sortTrack(*track);
    return rightId;
}

std::vector<int> splitAt(Project& p, Time t, int preferredClipId) {
    if (preferredClipId) {
        ClipRef ref = findClip(p, preferredClipId);
        if (ref && ref.clip->contains(t)) {
            const int id = splitClip(p, preferredClipId, t);
            return id ? std::vector<int>{id} : std::vector<int>{};
        }
    }
    std::vector<int> targets;
    for (const auto& tr : p.tracks)
        for (const auto& c : tr.clips)
            if (c.contains(t)) targets.push_back(c.id);
    std::vector<int> created;
    for (int id : targets)
        if (int n = splitClip(p, id, t)) created.push_back(n);
    return created;
}

std::vector<int> splitSelectedAt(Project& p, Time t, const std::vector<int>& selectedIds,
                                 int preferredClipId) {
    if (selectedIds.size() <= 1) return splitAt(p, t, preferredClipId);
    std::vector<int> created;
    for (int cid : selectedIds) {
        if (ClipRef ref = findClip(p, cid); ref && ref.clip->contains(t)) {
            if (int n = splitClip(p, cid, t)) created.push_back(n);
        }
    }
    if (!created.empty()) return created;
    return splitAt(p, t, preferredClipId);
}

int extractAudio(Project& p, int videoClipId) {
    ClipRef ref = findClip(p, videoClipId);
    if (!ref || ref.track->kind != TrackKind::Video) return 0;
    const MediaAsset* asset = p.findAsset(ref.clip->assetId);
    if (!asset || !asset->hasAudio) return 0;

    const Clip srcClip = *ref.clip;
    ref.clip->muted = true;  // mute video clip so extracted audio doesn't double-play

    Track* targetAudio = nullptr;
    for (auto& t : p.tracks) {
        if (t.kind == TrackKind::Audio && isFree(t, srcClip.start, srcClip.end())) {
            targetAudio = &t;
            break;
        }
    }
    if (!targetAudio) {
        const int newTrackId = addTrack(p, TrackKind::Audio);
        targetAudio = p.findTrack(newTrackId);
    }
    if (!targetAudio) return 0;

    Clip audioClip = srcClip;
    audioClip.id = p.newId();
    audioClip.muted = false;
    audioClip.isText = false;
    audioClip.isShape = false;
    audioClip.start = findFreeStart(*targetAudio, srcClip.start, srcClip.duration());
    const int newId = audioClip.id;
    targetAudio->clips.push_back(std::move(audioClip));
    sortTrack(*targetAudio);
    return newId;
}

int pasteClip(Project& p, const Clip& srcClip, int preferredTrackId, Time targetStart) {
    Track* target = preferredTrackId != 0 ? p.findTrack(preferredTrackId) : nullptr;
    if (!target || !clipAcceptsTrack(*target, srcClip, p)) {
        target = nullptr;
        for (auto& t : p.tracks) {
            if (clipAcceptsTrack(t, srcClip, p)) {
                target = &t;
                break;
            }
        }
    }
    if (!target) return 0;

    Clip copy = srcClip;
    copy.id = p.newId();
    copy.start = findFreeStart(*target, std::max<Time>(0, targetStart), copy.duration());
    const int newId = copy.id;
    target->clips.push_back(std::move(copy));
    sortTrack(*target);
    return newId;
}

int duplicateClip(Project& p, int clipId) {
    ClipRef ref = findClip(p, clipId);
    if (!ref) return 0;
    const Clip copy = *ref.clip;
    return pasteClip(p, copy, ref.track->id, copy.end());
}

std::vector<int> pasteClips(Project& p, const std::vector<Clip>& srcClips,
                            const std::vector<int>& preferredTrackIds, Time targetStart) {
    std::vector<int> created;
    if (srcClips.empty()) return created;
    Time minStart = std::numeric_limits<Time>::max();
    for (const Clip& c : srcClips) minStart = std::min(minStart, c.start);
    const Time baseTarget = std::max<Time>(0, targetStart);

    for (std::size_t i = 0; i < srcClips.size(); ++i) {
        const int tid = i < preferredTrackIds.size() ? preferredTrackIds[i] : 0;
        const Time tPos = std::max<Time>(0, baseTarget + (srcClips[i].start - minStart));
        if (const int nid = pasteClip(p, srcClips[i], tid, tPos); nid != 0) {
            created.push_back(nid);
        }
    }
    return created;
}

std::vector<int> duplicateClips(Project& p, const std::vector<int>& clipIds) {
    std::vector<Clip> copies;
    std::vector<int> trackIds;
    std::unordered_set<int> seen;
    Time maxEnd = 0;
    for (int cid : clipIds) {
        if (cid == 0 || !seen.insert(cid).second) continue;
        if (ClipRef ref = findClip(p, cid)) {
            maxEnd = std::max(maxEnd, ref.clip->end());
            copies.push_back(*ref.clip);
            trackIds.push_back(ref.track->id);
        }
    }
    if (copies.empty()) return {};
    if (copies.size() == 1) {
        const int id = duplicateClip(p, copies.front().id);
        return id != 0 ? std::vector<int>{id} : std::vector<int>{};
    }
    return pasteClips(p, copies, trackIds, maxEnd);
}

bool deleteClip(Project& p, int clipId) {
    for (auto& t : p.tracks) {
        auto it = std::find_if(t.clips.begin(), t.clips.end(),
                               [&](const Clip& c) { return c.id == clipId; });
        if (it != t.clips.end()) {
            t.clips.erase(it);
            return true;
        }
    }
    return false;
}

int deleteClips(Project& p, const std::vector<int>& clipIds) {
    if (clipIds.empty()) return 0;
    std::unordered_set<int> idSet(clipIds.begin(), clipIds.end());
    int removed = 0;
    for (Track& t : p.tracks) {
        const std::size_t before = t.clips.size();
        t.clips.erase(std::remove_if(t.clips.begin(), t.clips.end(),
                                     [&](const Clip& c) { return idSet.count(c.id) > 0; }),
                      t.clips.end());
        removed += static_cast<int>(before - t.clips.size());
    }
    return removed;
}

bool rippleDeleteClip(Project& p, int clipId) {
    for (auto& t : p.tracks) {
        auto it = std::find_if(t.clips.begin(), t.clips.end(),
                               [&](const Clip& c) { return c.id == clipId; });
        if (it != t.clips.end()) {
            const Time removedEnd = it->end();
            const Time shift = it->duration();
            t.clips.erase(it);
            for (auto& c : t.clips) {
                if (c.start >= removedEnd) c.start = std::max<Time>(0, c.start - shift);
            }
            sortTrack(t);
            return true;
        }
    }
    return false;
}

int rippleDeleteClips(Project& p, const std::vector<int>& clipIds) {
    if (clipIds.empty()) return 0;
    std::unordered_set<int> idSet(clipIds.begin(), clipIds.end());
    int removed = 0;
    for (Track& t : p.tracks) {
        std::vector<int> idsDesc;
        for (auto it = t.clips.rbegin(); it != t.clips.rend(); ++it) {
            if (idSet.count(it->id) > 0) idsDesc.push_back(it->id);
        }
        for (int cid : idsDesc) {
            auto it = std::find_if(t.clips.begin(), t.clips.end(),
                                   [cid](const Clip& c) { return c.id == cid; });
            if (it != t.clips.end()) {
                const Time removedEnd = it->end();
                const Time shift = it->duration();
                t.clips.erase(it);
                for (Clip& c : t.clips) {
                    if (c.start >= removedEnd) c.start = std::max<Time>(0, c.start - shift);
                }
                ++removed;
            }
        }
        sortTrack(t);
    }
    return removed;
}

Time snapTimeIgnoring(const Project& p, Time t, Time threshold, Time playhead,
                      const std::vector<int>& ignoreClipIds, bool* snapped) {
    std::unordered_set<int> ignoreSet(ignoreClipIds.begin(), ignoreClipIds.end());
    Time best = t;
    Time bestDist = threshold + 1;
    auto consider = [&](Time candidate) {
        const Time d = std::llabs(candidate - t);
        if (d <= threshold && d < bestDist) {
            best = candidate;
            bestDist = d;
        }
    };
    consider(0);
    consider(playhead);
    for (const auto& tr : p.tracks)
        for (const auto& c : tr.clips) {
            if (ignoreSet.count(c.id) > 0) continue;
            consider(c.start);
            consider(c.end());
        }
    if (snapped) *snapped = bestDist <= threshold;
    return best;
}

Time snapTime(const Project& p, Time t, Time threshold, Time playhead, int ignoreClipId,
              bool* snapped) {
    if (ignoreClipId != 0)
        return snapTimeIgnoring(p, t, threshold, playhead, std::vector<int>{ignoreClipId}, snapped);
    return snapTimeIgnoring(p, t, threshold, playhead, {}, snapped);
}

Time snapClipMoveIgnoring(const Project& p, Time desiredStart, Time clipDuration, Time threshold,
                          Time playhead, const std::vector<int>& ignoreClipIds,
                          Time* outSnapLine) {
    if (threshold <= 0) {
        if (outSnapLine) *outSnapLine = -1;
        return std::max<Time>(0, desiredStart);
    }
    bool snappedLeft = false;
    bool snappedRight = false;
    const Time leftSnap =
        snapTimeIgnoring(p, desiredStart, threshold, playhead, ignoreClipIds, &snappedLeft);
    const Time rightSnap = snapTimeIgnoring(p, desiredStart + clipDuration, threshold, playhead,
                                            ignoreClipIds, &snappedRight);

    const Time dLeft = snappedLeft ? std::llabs(leftSnap - desiredStart) : threshold + 1;
    const Time dRight =
        snappedRight ? std::llabs(rightSnap - (desiredStart + clipDuration)) : threshold + 1;

    if (snappedLeft && dLeft <= dRight) {
        if (outSnapLine) *outSnapLine = leftSnap;
        return std::max<Time>(0, leftSnap);
    }
    if (snappedRight && rightSnap - clipDuration >= 0) {
        if (outSnapLine) *outSnapLine = rightSnap;
        return rightSnap - clipDuration;
    }
    if (outSnapLine) *outSnapLine = -1;
    return std::max<Time>(0, desiredStart);
}

Time snapClipMove(const Project& p, Time desiredStart, Time clipDuration, Time threshold,
                  Time playhead, int ignoreClipId, Time* outSnapLine) {
    if (ignoreClipId != 0)
        return snapClipMoveIgnoring(p, desiredStart, clipDuration, threshold, playhead,
                                    std::vector<int>{ignoreClipId}, outSnapLine);
    return snapClipMoveIgnoring(p, desiredStart, clipDuration, threshold, playhead, {}, outSnapLine);
}

int addTrack(Project& p, TrackKind kind) {
    int count = 1;
    for (const auto& t : p.tracks)
        if (t.kind == kind) ++count;
    Track t;
    t.id = p.newId();
    t.kind = kind;
    t.name = (kind == TrackKind::Video ? "Video " : "Audio ") + std::to_string(count);
    const int id = t.id;
    if (kind == TrackKind::Video)
        p.tracks.insert(p.tracks.begin(), std::move(t));  // new video tracks go on top
    else
        p.tracks.push_back(std::move(t));
    return id;
}

bool removeTrack(Project& p, int trackId) {
    const Track* track = p.findTrack(trackId);
    if (!track) return false;
    int sameKind = 0;
    for (const auto& t : p.tracks)
        if (t.kind == track->kind) ++sameKind;
    if (sameKind <= 1) return false;
    p.tracks.erase(std::remove_if(p.tracks.begin(), p.tracks.end(),
                                  [&](const Track& t) { return t.id == trackId; }),
                   p.tracks.end());
    return true;
}

bool moveTrack(Project& p, int trackId, int delta) {
    if (delta == 0) return false;
    int idx = -1;
    for (int i = 0; i < static_cast<int>(p.tracks.size()); ++i) {
        if (p.tracks[i].id == trackId) {
            idx = i;
            break;
        }
    }
    if (idx < 0) return false;
    const int step = delta < 0 ? -1 : 1;
    const int next = idx + step;
    if (next < 0 || next >= static_cast<int>(p.tracks.size())) return false;
    if (p.tracks[next].kind != p.tracks[idx].kind) return false;
    std::swap(p.tracks[idx], p.tracks[next]);
    return true;
}

bool removeAsset(Project& p, int assetId) {
    auto it = std::find_if(p.assets.begin(), p.assets.end(),
                           [&](const MediaAsset& a) { return a.id == assetId; });
    if (it == p.assets.end()) return false;
    for (auto& t : p.tracks)
        t.clips.erase(
            std::remove_if(t.clips.begin(), t.clips.end(),
                           [&](const Clip& c) { return !isSyntheticOverlay(c) && c.assetId == assetId; }),
            t.clips.end());
    p.assets.erase(it);
    return true;
}

}  // namespace vcut::ops
