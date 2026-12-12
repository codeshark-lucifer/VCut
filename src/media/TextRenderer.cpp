#include "media/TextRenderer.hpp"

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_STROKER_H
#include <hb-ft.h>
#include <hb.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

namespace vcut {

namespace {

uint32_t nextUtf8(const std::string& s, std::size_t& pos) {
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
        return '?';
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

struct Utf8Line {
    std::size_t byteStart = 0;
    std::size_t byteEnd = 0;  // excludes trailing '\r' / '\n'
};

std::vector<Utf8Line> splitLineSpans(const std::string& text) {
    std::vector<Utf8Line> lines;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == '\n') {
            std::size_t end = i;
            if (end > start && text[end - 1] == '\r') --end;
            lines.push_back({start, end});
            start = i + 1;
        }
    }
    if (lines.empty()) lines.push_back({0, 0});
    return lines;
}

bool isJoinerOrBreak(uint32_t cp) {
    return cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0x200E || cp == 0x200F ||
           cp == 0xFEFF;
}

bool isKhmerCodepoint(uint32_t cp) {
    return (cp >= 0x1780 && cp <= 0x17FF) || (cp >= 0x19E0 && cp <= 0x19FF);
}

inline void blendPixel(uint8_t* dst, uint8_t r, uint8_t g, uint8_t b, float a) {
    if (a <= 0.001f) return;
    if (a >= 0.999f) {
        dst[0] = r;
        dst[1] = g;
        dst[2] = b;
        dst[3] = 255;
        return;
    }
    const float inv = 1.0f - a;
    dst[0] = static_cast<uint8_t>(std::clamp(r * a + dst[0] * inv, 0.0f, 255.0f));
    dst[1] = static_cast<uint8_t>(std::clamp(g * a + dst[1] * inv, 0.0f, 255.0f));
    dst[2] = static_cast<uint8_t>(std::clamp(b * a + dst[2] * inv, 0.0f, 255.0f));
    dst[3] = 255;
}

struct GlyphBitmap {
    int width = 0;
    int height = 0;
    int left = 0;
    int top = 0;
    std::vector<uint8_t> alpha;
};

struct GlyphKey {
    int fontIdx = 0;
    int pxSize = 0;
    int strokeTenths = 0;
    uint32_t glyphId = 0;
    bool operator==(const GlyphKey& o) const {
        return fontIdx == o.fontIdx && pxSize == o.pxSize &&
               strokeTenths == o.strokeTenths && glyphId == o.glyphId;
    }
};

struct GlyphKeyHash {
    std::size_t operator()(const GlyphKey& k) const {
        std::size_t h = static_cast<std::size_t>(k.fontIdx) * 1315423911u;
        h ^= static_cast<std::size_t>(k.pxSize) * 2654435761u;
        h ^= static_cast<std::size_t>(k.strokeTenths) * 97531u;
        h ^= static_cast<std::size_t>(k.glyphId);
        return h;
    }
};

struct FontSlot {
    std::string path;
    FT_Face face = nullptr;
    hb_font_t* hbFont = nullptr;
    int curPx = 0;
};

struct ShapedGlyph {
    int fontIdx = 0;
    uint32_t glyphId = 0;
    float relX = 0.0f;
    float relY = 0.0f;  // offset from line baseline (+down)
    const GlyphBitmap* fill = nullptr;
};

struct ShapedLine {
    std::vector<ShapedGlyph> glyphs;
    float advanceW = 0.0f;
    int minX = 0;
    int maxX = 0;
    int minY = 0;  // relative to baseline (+down)
    int maxY = 0;
};

void copyFtBitmap(const FT_Bitmap& bmp, int left, int top, GlyphBitmap& dst) {
    dst.width = static_cast<int>(bmp.width);
    dst.height = static_cast<int>(bmp.rows);
    dst.left = left;
    dst.top = top;
    if (dst.width > 0 && dst.height > 0 && bmp.buffer) {
        dst.alpha.resize(static_cast<std::size_t>(dst.width) * dst.height);
        for (int r = 0; r < dst.height; ++r) {
            const uint8_t* src = bmp.buffer + r * bmp.pitch;
            std::copy(src, src + dst.width,
                      dst.alpha.data() + static_cast<std::size_t>(r) * dst.width);
        }
    }
}

void boxBlurSeparable(const std::vector<float>& src, std::vector<float>& tmp,
                      std::vector<float>& dst, int w, int h, int radius) {
    if (w <= 0 || h <= 0 || radius <= 0) {
        dst = src;
        return;
    }
    tmp.assign(src.size(), 0.0f);
    dst.assign(src.size(), 0.0f);
    const float invWin = 1.0f / static_cast<float>(2 * radius + 1);

    // Horizontal pass
    for (int y = 0; y < h; ++y) {
        const float* row = src.data() + static_cast<std::size_t>(y) * w;
        float* out = tmp.data() + static_cast<std::size_t>(y) * w;
        float sum = 0.0f;
        for (int k = -radius; k <= radius; ++k) sum += row[std::clamp(k, 0, w - 1)];
        out[0] = sum * invWin;
        for (int x = 1; x < w; ++x) {
            sum += row[std::clamp(x + radius, 0, w - 1)] - row[std::clamp(x - radius - 1, 0, w - 1)];
            out[x] = sum * invWin;
        }
    }

    // Vertical pass
    for (int x = 0; x < w; ++x) {
        float sum = 0.0f;
        for (int k = -radius; k <= radius; ++k)
            sum += tmp[static_cast<std::size_t>(std::clamp(k, 0, h - 1)) * w + x];
        dst[static_cast<std::size_t>(x)] = sum * invWin;
        for (int y = 1; y < h; ++y) {
            sum += tmp[static_cast<std::size_t>(std::clamp(y + radius, 0, h - 1)) * w + x] -
                   tmp[static_cast<std::size_t>(std::clamp(y - radius - 1, 0, h - 1)) * w + x];
            dst[static_cast<std::size_t>(y) * w + x] = sum * invWin;
        }
    }
}

}  // namespace

struct TextRenderer::Impl {
    FT_Library ft = nullptr;
    FT_Stroker stroker = nullptr;
    int strokerFixed = -1;
    hb_buffer_t* hbBuf = nullptr;
    std::vector<FontSlot> fonts;
    std::unordered_map<std::string, int> pathToSlot;
    std::unordered_map<GlyphKey, GlyphBitmap, GlyphKeyHash> glyphCache;

    Impl() {
        if (FT_Init_FreeType(&ft) != 0) return;
        FT_Stroker_New(ft, &stroker);
        hbBuf = hb_buffer_create();

        // Pre-load available Windows/Linux fonts so primary + Khmer/complex script fallbacks exist.
        static constexpr const char* kFontPaths[] = {
            "C:\\Windows\\Fonts\\segoeuib.ttf",
            "C:\\Windows\\Fonts\\segoeui.ttf",
            "C:\\Windows\\Fonts\\KhmerOSbattambang.ttf",
            "C:\\Windows\\Fonts\\KhmerOSmuol.ttf",
            "C:\\Windows\\Fonts\\KhmerUIb.ttf",
            "C:\\Windows\\Fonts\\KhmerUI.ttf",
            "C:\\Windows\\Fonts\\KhmerOScontent.ttf",
            "C:\\Windows\\Fonts\\KhmerOSsiemreap.ttf",
            "C:\\Windows\\Fonts\\KhmerOS.ttf",
            "C:\\Windows\\Fonts\\LeelawUI.ttf",
            "C:\\Windows\\Fonts\\daunpenh.ttf",
            "C:\\Windows\\Fonts\\arialbd.ttf",
            "C:\\Windows\\Fonts\\tahoma.ttf",
            "/usr/share/fonts/truetype/noto/NotoSansKhmer-Bold.ttf",
            "/usr/share/fonts/truetype/noto/NotoSansKhmer-Regular.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf",
            "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
        };
        for (const char* p : kFontPaths) loadFont(p);
    }

    ~Impl() {
        for (FontSlot& f : fonts) {
            if (f.hbFont) hb_font_destroy(f.hbFont);
            if (f.face) FT_Done_Face(f.face);
        }
        if (hbBuf) hb_buffer_destroy(hbBuf);
        if (stroker) FT_Stroker_Done(stroker);
        if (ft) FT_Done_FreeType(ft);
    }

    int loadFont(const char* path) {
        if (!ft || !path) return -1;
        auto it = pathToSlot.find(path);
        if (it != pathToSlot.end()) return it->second;
        if (!std::filesystem::exists(path)) return -1;
        FT_Face face = nullptr;
        if (FT_New_Face(ft, path, 0, &face) != 0 || !face) return -1;
        FT_Select_Charmap(face, FT_ENCODING_UNICODE);
        FontSlot slot;
        slot.path = path;
        slot.face = face;
        slot.hbFont = hb_ft_font_create_referenced(face);
        const int idx = static_cast<int>(fonts.size());
        fonts.push_back(std::move(slot));
        pathToSlot[path] = idx;
        return idx;
    }

    std::vector<int> priorityOrder(TextFontStyle style) const {
        std::vector<int> order;
        auto pushBySuffix = [&](const char* suffix) {
            for (int i = 0; i < static_cast<int>(fonts.size()); ++i) {
                if (fonts[i].path.find(suffix) != std::string::npos &&
                    std::find(order.begin(), order.end(), i) == order.end()) {
                    order.push_back(i);
                }
            }
        };
        switch (style) {
            case TextFontStyle::KhmerBattambang:
                pushBySuffix("KhmerOSbattambang.ttf");
                pushBySuffix("KhmerUI.ttf");
                pushBySuffix("LeelawUI.ttf");
                break;
            case TextFontStyle::KhmerMuol:
                pushBySuffix("KhmerOSmuol.ttf");
                pushBySuffix("KhmerUIb.ttf");
                pushBySuffix("LeelawUI.ttf");
                break;
            case TextFontStyle::KhmerUIBold:
                pushBySuffix("KhmerUIb.ttf");
                pushBySuffix("KhmerUI.ttf");
                pushBySuffix("LeelawUI.ttf");
                break;
            case TextFontStyle::KhmerContent:
                pushBySuffix("KhmerOScontent.ttf");
                pushBySuffix("KhmerOSsiemreap.ttf");
                pushBySuffix("KhmerUI.ttf");
                pushBySuffix("LeelawUI.ttf");
                break;
            case TextFontStyle::SegoeUIBold:
                pushBySuffix("segoeuib.ttf");
                pushBySuffix("segoeui.ttf");
                break;
            case TextFontStyle::LeelawadeeUI:
                pushBySuffix("LeelawUI.ttf");
                break;
            case TextFontStyle::Auto:
            default:
                pushBySuffix("segoeuib.ttf");
                pushBySuffix("segoeui.ttf");
                pushBySuffix("KhmerOSbattambang.ttf");
                pushBySuffix("KhmerUIb.ttf");
                pushBySuffix("KhmerUI.ttf");
                pushBySuffix("LeelawUI.ttf");
                break;
        }
        for (int i = 0; i < static_cast<int>(fonts.size()); ++i) {
            if (std::find(order.begin(), order.end(), i) == order.end()) order.push_back(i);
        }
        return order;
    }

    void ensurePixelSize(int fontIdx, int pxSize) {
        if (fontIdx < 0 || fontIdx >= static_cast<int>(fonts.size())) return;
        FontSlot& s = fonts[fontIdx];
        if (s.curPx != pxSize) {
            FT_Set_Pixel_Sizes(s.face, 0, static_cast<FT_UInt>(pxSize));
            s.curPx = pxSize;
            if (s.hbFont) hb_ft_font_changed(s.hbFont);
        }
    }

    const GlyphBitmap* getFillGlyph(int fontIdx, int pxSize, uint32_t glyphId) {
        if (fontIdx < 0 || fontIdx >= static_cast<int>(fonts.size())) return nullptr;
        const GlyphKey key{fontIdx, pxSize, 0, glyphId};
        auto it = glyphCache.find(key);
        if (it != glyphCache.end()) return &it->second;
        if (glyphCache.size() > 4096) glyphCache.clear();

        ensurePixelSize(fontIdx, pxSize);
        FontSlot& s = fonts[fontIdx];
        GlyphBitmap gb;
        if (FT_Load_Glyph(s.face, glyphId, FT_LOAD_RENDER) == 0 && s.face->glyph) {
            const FT_GlyphSlot g = s.face->glyph;
            copyFtBitmap(g->bitmap, g->bitmap_left, g->bitmap_top, gb);
        }
        auto [ins, _] = glyphCache.emplace(key, std::move(gb));
        return &ins->second;
    }

    const GlyphBitmap* getStrokeGlyph(int fontIdx, int pxSize, float strokePx, uint32_t glyphId) {
        if (fontIdx < 0 || fontIdx >= static_cast<int>(fonts.size()) || !stroker || strokePx <= 0.1f)
            return nullptr;
        const int tenths = std::max(1, static_cast<int>(std::lround(strokePx * 10.0f)));
        const GlyphKey key{fontIdx, pxSize, tenths, glyphId};
        auto it = glyphCache.find(key);
        if (it != glyphCache.end()) return &it->second;
        if (glyphCache.size() > 4096) glyphCache.clear();

        ensurePixelSize(fontIdx, pxSize);
        const FT_Fixed fxRadius = static_cast<FT_Fixed>(std::lround((tenths / 10.0f) * 64.0f));
        if (strokerFixed != fxRadius) {
            FT_Stroker_Set(stroker, fxRadius, FT_STROKER_LINECAP_ROUND, FT_STROKER_LINEJOIN_ROUND, 0);
            strokerFixed = fxRadius;
        }

        FontSlot& s = fonts[fontIdx];
        GlyphBitmap gb;
        if (FT_Load_Glyph(s.face, glyphId, FT_LOAD_NO_BITMAP) == 0) {
            FT_Glyph glyph = nullptr;
            if (FT_Get_Glyph(s.face->glyph, &glyph) == 0) {
                if (glyph->format == FT_GLYPH_FORMAT_OUTLINE &&
                    FT_Glyph_StrokeBorder(&glyph, stroker, 0, 1) == 0 &&
                    FT_Glyph_To_Bitmap(&glyph, FT_RENDER_MODE_NORMAL, nullptr, 1) == 0) {
                    auto* bmpGlyph = reinterpret_cast<FT_BitmapGlyph>(glyph);
                    copyFtBitmap(bmpGlyph->bitmap, bmpGlyph->left, bmpGlyph->top, gb);
                }
                FT_Done_Glyph(glyph);
            }
        }
        auto [ins, _] = glyphCache.emplace(key, std::move(gb));
        return &ins->second;
    }

    int chooseFontFor(uint32_t cp, const std::vector<int>& order, int prevFont) const {
        if (fonts.empty()) return -1;
        if (isJoinerOrBreak(cp) && prevFont >= 0) return prevFont;
        if (cp == ' ' || cp == '\t') {
            if (prevFont >= 0 && FT_Get_Char_Index(fonts[prevFont].face, cp) != 0) return prevFont;
        }
        // When encountering Khmer, bias toward a font with Khmer coverage immediately so adjacent
        // coeng/vowels never split across unrelated Latin fonts.
        if (isKhmerCodepoint(cp) && prevFont >= 0 &&
            FT_Get_Char_Index(fonts[prevFont].face, cp) != 0) {
            return prevFont;
        }
        for (int idx : order) {
            if (FT_Get_Char_Index(fonts[idx].face, cp) != 0) return idx;
        }
        return order.empty() ? 0 : order.front();
    }

    void shapeSingleLine(const std::string& text, std::size_t lineByteStart,
                         std::size_t lineByteEnd, const std::vector<int>& order, int outPx,
                         int strokePad, int defaultLineH, ShapedLine& sl,
                         std::vector<TextRenderer::ShapedCaretStop>* outStops = nullptr) {
        if (outStops) outStops->clear();
        if (lineByteEnd <= lineByteStart) {
            sl.minX = 0;
            sl.maxX = 0;
            sl.minY = -outPx * 4 / 5;
            sl.maxY = outPx / 5;
            if (outStops) outStops->push_back({lineByteStart, 0.0f});
            return;
        }
        if (fonts.empty() || !hbBuf) {
            std::size_t cpCount = 0;
            const float step = std::max(6.0f, outPx * 0.6f);
            std::size_t pos = lineByteStart;
            while (pos < lineByteEnd) {
                const std::size_t cpStart = pos;
                const uint32_t cp = nextUtf8(text, pos);
                if (cp == '\r') continue;
                if (outStops) outStops->push_back({cpStart, static_cast<float>(cpCount) * step});
                ++cpCount;
            }
            sl.advanceW = static_cast<float>(cpCount) * step;
            if (outStops) outStops->push_back({lineByteEnd, sl.advanceW});
            sl.minX = 0;
            sl.maxX = std::max(1, static_cast<int>(std::ceil(sl.advanceW)));
            sl.minY = -outPx;
            sl.maxY = outPx / 4;
            return;
        }

        struct Run {
            int fontIdx = 0;
            std::size_t relByteStart = 0;
            std::size_t relByteEnd = 0;
        };
        std::vector<Run> runs;
        int prevFont = -1;
        std::size_t pos = lineByteStart;
        while (pos < lineByteEnd) {
            const std::size_t cpRelStart = pos - lineByteStart;
            const uint32_t cp = nextUtf8(text, pos);
            const std::size_t cpRelEnd = pos - lineByteStart;
            if (cp == '\r') continue;
            const int fIdx = chooseFontFor(cp, order, prevFont);
            if (!runs.empty() && runs.back().fontIdx == fIdx &&
                runs.back().relByteEnd == cpRelStart) {
                runs.back().relByteEnd = cpRelEnd;
            } else {
                runs.push_back({fIdx, cpRelStart, cpRelEnd});
            }
            prevFont = fIdx;
        }

        if (runs.empty()) {
            sl.minX = 0;
            sl.maxX = 0;
            sl.minY = -outPx * 4 / 5;
            sl.maxY = outPx / 5;
            if (outStops) outStops->push_back({lineByteStart, 0.0f});
            return;
        }

        float penX = 0.0f;
        float penY = 0.0f;
        bool hasBounds = false;
        int lMinX = 0, lMaxX = 0, lMinY = 0, lMaxY = 0;
        const char* linePtr = text.data() + lineByteStart;
        const int lineLen = static_cast<int>(lineByteEnd - lineByteStart);

        for (const Run& r : runs) {
            ensurePixelSize(r.fontIdx, outPx);
            hb_buffer_clear_contents(hbBuf);
            hb_buffer_add_utf8(hbBuf, linePtr, lineLen,
                               static_cast<unsigned int>(r.relByteStart),
                               static_cast<int>(r.relByteEnd - r.relByteStart));
            hb_buffer_guess_segment_properties(hbBuf);
            hb_shape(fonts[r.fontIdx].hbFont, hbBuf, nullptr, 0);

            unsigned int glyphCount = 0;
            const hb_glyph_info_t* infos = hb_buffer_get_glyph_infos(hbBuf, &glyphCount);
            const hb_glyph_position_t* gpos = hb_buffer_get_glyph_positions(hbBuf, &glyphCount);
            const bool rtl = HB_DIRECTION_IS_BACKWARD(hb_buffer_get_direction(hbBuf)) != 0;

            bool hasLastCluster = false;
            uint32_t lastCluster = 0;
            for (unsigned int gi = 0; gi < glyphCount; ++gi) {
                if (outStops && !rtl && (!hasLastCluster || infos[gi].cluster != lastCluster)) {
                    hasLastCluster = true;
                    lastCluster = infos[gi].cluster;
                    outStops->push_back(
                        {lineByteStart + static_cast<std::size_t>(infos[gi].cluster), penX});
                }

                const uint32_t gid = infos[gi].codepoint;
                const float gx = penX + static_cast<float>(gpos[gi].x_offset) / 64.0f;
                const float gy = penY - static_cast<float>(gpos[gi].y_offset) / 64.0f;
                const GlyphBitmap* fill = getFillGlyph(r.fontIdx, outPx, gid);

                if (fill && fill->width > 0 && fill->height > 0) {
                    const int x0 = static_cast<int>(std::lround(gx)) + fill->left - strokePad;
                    const int y0 = static_cast<int>(std::lround(gy)) - fill->top - strokePad;
                    const int x1 = x0 + fill->width + strokePad * 2;
                    const int y1 = y0 + fill->height + strokePad * 2;
                    if (!hasBounds) {
                        lMinX = x0;
                        lMaxX = x1;
                        lMinY = y0;
                        lMaxY = y1;
                        hasBounds = true;
                    } else {
                        lMinX = std::min(lMinX, x0);
                        lMaxX = std::max(lMaxX, x1);
                        lMinY = std::min(lMinY, y0);
                        lMaxY = std::max(lMaxY, y1);
                    }
                }

                sl.glyphs.push_back({r.fontIdx, gid, gx, gy, fill});
                penX += static_cast<float>(gpos[gi].x_advance) / 64.0f;
                penY -= static_cast<float>(gpos[gi].y_advance) / 64.0f;

                if (outStops && rtl && (!hasLastCluster || infos[gi].cluster != lastCluster)) {
                    hasLastCluster = true;
                    lastCluster = infos[gi].cluster;
                    outStops->push_back(
                        {lineByteStart + static_cast<std::size_t>(infos[gi].cluster), penX});
                }
            }
        }

        sl.advanceW = penX;
        if (outStops) {
            outStops->push_back({lineByteEnd, penX});
            std::sort(outStops->begin(), outStops->end(),
                      [](const auto& a, const auto& b) { return a.byteOffset < b.byteOffset; });
            outStops->erase(
                std::unique(outStops->begin(), outStops->end(),
                            [](const auto& a, const auto& b) { return a.byteOffset == b.byteOffset; }),
                outStops->end());
        }

        if (hasBounds) {
            sl.minX = std::min(0, lMinX);
            sl.maxX = std::max(static_cast<int>(std::ceil(penX)), lMaxX);
            sl.minY = lMinY;
            sl.maxY = lMaxY;
        } else {
            sl.minX = 0;
            sl.maxX = std::max(1, static_cast<int>(std::ceil(penX)));
            sl.minY = -outPx * 4 / 5;
            sl.maxY = outPx / 5;
        }
        (void)defaultLineH;
    }

    void shapeLines(const TextOverlay& overlay, int dstW, int dstH, float scale, float posX,
                    float posY, int& outPx, int& outPadX, int& outPadY, float& outScaleFactor,
                    std::vector<ShapedLine>& outLines, int& outLineGap, Box& outBox) {
        const float scaleFactor = overlayScaleFactor(dstW, dstH, scale);
        outScaleFactor = scaleFactor;
        outPx = std::clamp(static_cast<int>(std::lround(overlay.fontSize * scaleFactor)), 8, 512);

        const auto rawLines = splitLineSpans(overlay.content);
        const auto order = priorityOrder(overlay.fontStyle);
        outLines.clear();
        outLines.resize(rawLines.size());

        const float outlinePx =
            overlay.outlineWidth > 0.05f ? std::max(0.5f, overlay.outlineWidth * scaleFactor) : 0.0f;
        const int strokePad = static_cast<int>(std::ceil(outlinePx));

        int maxContentW = std::max(outPx, 20);
        int defaultLineH = outPx + std::max(4, outPx / 3);
        if (!order.empty() && !fonts.empty()) {
            ensurePixelSize(order.front(), outPx);
            defaultLineH = std::max(
                defaultLineH, static_cast<int>(fonts[order.front()].face->size->metrics.height >> 6));
        }

        for (std::size_t li = 0; li < rawLines.size(); ++li) {
            shapeSingleLine(overlay.content, rawLines[li].byteStart, rawLines[li].byteEnd, order,
                            outPx, strokePad, defaultLineH, outLines[li]);
            maxContentW = std::max(maxContentW, outLines[li].maxX - outLines[li].minX);
        }

        outPadX = std::max(10, outPx / 3);
        outPadY = std::max(8, outPx / 4);
        outLineGap = std::max(4, outPx / 6);

        int totalH = 0;
        for (std::size_t li = 0; li < outLines.size(); ++li) {
            const int visH = std::max(defaultLineH, outLines[li].maxY - outLines[li].minY);
            totalH += visH;
            if (li + 1 < outLines.size()) totalH += outLineGap;
        }

        outBox.w = maxContentW + outPadX * 2;
        outBox.h = std::max(outPx + outPadY * 2, totalH + outPadY * 2);
        const int cx = static_cast<int>(std::lround(dstW * (0.5f + posX)));
        const int cy = static_cast<int>(std::lround(dstH * (0.5f + posY)));
        outBox.x = cx - outBox.w / 2;
        outBox.y = cy - outBox.h / 2;
    }
};

TextRenderer::TextRenderer() : impl_(std::make_unique<Impl>()) {}
TextRenderer::~TextRenderer() = default;

TextRenderer::Box TextRenderer::measure(const TextOverlay& overlay, int dstW, int dstH, float scale,
                                        float posX, float posY) {
    int px = 0, padX = 0, padY = 0, lineGap = 0;
    float sf = 1.0f;
    std::vector<ShapedLine> lines;
    Box b;
    impl_->shapeLines(overlay, dstW, dstH, scale, posX, posY, px, padX, padY, sf, lines, lineGap,
                      b);
    return b;
}

void TextRenderer::render(const TextOverlay& overlay, int dstW, int dstH, float scale, float posX,
                          float posY, float opacity, uint8_t* rgba, float wipeMinX, float wipeMaxX) {
    if (!rgba || dstW <= 0 || dstH <= 0 || opacity <= 0.001f || overlay.content.empty()) return;

    int px = 0, padX = 0, padY = 0, lineGap = 0;
    float scaleFactor = 1.0f;
    std::vector<ShapedLine> lines;
    Box box;
    impl_->shapeLines(overlay, dstW, dstH, scale, posX, posY, px, padX, padY, scaleFactor, lines,
                      lineGap, box);

    const int clipX0 = std::clamp(static_cast<int>(std::floor(wipeMinX * dstW)), 0, dstW);
    const int clipX1 = std::clamp(static_cast<int>(std::ceil(wipeMaxX * dstW)), 0, dstW);
    if (clipX1 <= clipX0) return;

    // 1. Background rounded box with optional border
    const float borderW = std::max(0.0f, overlay.bgBorderWidth * scaleFactor);
    if (overlay.bgOpacity > 0.005f || borderW > 0.25f) {
        const uint8_t br = static_cast<uint8_t>(std::clamp(overlay.bgColor[0], 0.0f, 1.0f) * 255.0f);
        const uint8_t bg = static_cast<uint8_t>(std::clamp(overlay.bgColor[1], 0.0f, 1.0f) * 255.0f);
        const uint8_t bb = static_cast<uint8_t>(std::clamp(overlay.bgColor[2], 0.0f, 1.0f) * 255.0f);
        const uint8_t bdr =
            static_cast<uint8_t>(std::clamp(overlay.bgBorderColor[0], 0.0f, 1.0f) * 255.0f);
        const uint8_t bdg =
            static_cast<uint8_t>(std::clamp(overlay.bgBorderColor[1], 0.0f, 1.0f) * 255.0f);
        const uint8_t bdb =
            static_cast<uint8_t>(std::clamp(overlay.bgBorderColor[2], 0.0f, 1.0f) * 255.0f);

        const float bgA = std::clamp(overlay.bgOpacity * opacity, 0.0f, 1.0f);
        const float halfBw = borderW * 0.5f;
        const int margin = static_cast<int>(std::ceil(halfBw + 1.5f));
        const float hw = box.w * 0.5f;
        const float hh = box.h * 0.5f;
        const float radius = std::min(std::max(0.0f, overlay.bgRadius * scaleFactor),
                                      std::min(hw, hh));
        const float cx = box.x + hw;
        const float cy = box.y + hh;

        const int yStart = std::max(0, box.y - margin);
        const int yEnd = std::min(dstH, box.y + box.h + margin);
        const int xStart = std::max(clipX0, box.x - margin);
        const int xEnd = std::min(clipX1, box.x + box.w + margin);

        for (int y = yStart; y < yEnd; ++y) {
            const float qy = std::fabs((y + 0.5f) - cy) - (hh - radius);
            for (int x = xStart; x < xEnd; ++x) {
                const float qx = std::fabs((x + 0.5f) - cx) - (hw - radius);
                const float ox = std::max(qx, 0.0f);
                const float oy = std::max(qy, 0.0f);
                const float sdf = std::hypot(ox, oy) + std::min(std::max(qx, qy), 0.0f) - radius;

                uint8_t* pxDst = rgba + (static_cast<std::size_t>(y) * dstW + x) * 4;
                if (bgA > 0.001f) {
                    const float fillCov = std::clamp(0.5f - sdf, 0.0f, 1.0f);
                    if (fillCov > 0.001f) blendPixel(pxDst, br, bg, bb, bgA * fillCov);
                }
                if (halfBw > 0.1f) {
                    const float bCov = std::clamp(halfBw + 0.5f - std::fabs(sdf), 0.0f, 1.0f);
                    if (bCov > 0.001f) blendPixel(pxDst, bdr, bdg, bdb, opacity * bCov);
                }
            }
        }
    }

    // Compute per-line screen origin according to alignment
    const int contentW = std::max(1, box.w - padX * 2);
    int defaultLineH = px + std::max(4, px / 3);
    struct LinePlacement {
        float x0 = 0.0f;
        float baselineY = 0.0f;
    };
    std::vector<LinePlacement> placements(lines.size());
    float curY = static_cast<float>(box.y + padY);
    for (std::size_t li = 0; li < lines.size(); ++li) {
        const ShapedLine& sl = lines[li];
        const int lineW = sl.maxX - sl.minX;
        float xStart = static_cast<float>(box.x + padX - sl.minX);
        if (overlay.align == TextAlign::Center) {
            xStart += (contentW - lineW) * 0.5f;
        } else if (overlay.align == TextAlign::Right) {
            xStart += static_cast<float>(contentW - lineW);
        }
        const int ascSpan = -sl.minY;
        const int visH = std::max(defaultLineH, sl.maxY - sl.minY);
        const float extra = static_cast<float>(visH - (sl.maxY - sl.minY)) * 0.5f;
        placements[li].x0 = xStart;
        placements[li].baselineY = curY + extra + static_cast<float>(ascSpan);
        curY += static_cast<float>(visH + lineGap);
    }

    // 2. Soft Outer Glow (separable tent blur over a local mask)
    if (overlay.glowAmount > 0.005f) {
        const int glowPad = std::clamp(static_cast<int>(std::lround(px * 0.18f)), 2, 36);
        const int gx0 = std::max(clipX0, box.x - glowPad);
        const int gy0 = std::max(0, box.y - glowPad);
        const int gx1 = std::min(clipX1, box.x + box.w + glowPad);
        const int gy1 = std::min(dstH, box.y + box.h + glowPad);
        const int gw = gx1 - gx0;
        const int gh = gy1 - gy0;
        if (gw > 0 && gh > 0) {
            std::vector<float> mask(static_cast<std::size_t>(gw) * gh, 0.0f);
            for (std::size_t li = 0; li < lines.size(); ++li) {
                const auto& lp = placements[li];
                for (const ShapedGlyph& sg : lines[li].glyphs) {
                    if (!sg.fill || sg.fill->alpha.empty()) continue;
                    const int pxX0 =
                        static_cast<int>(std::lround(lp.x0 + sg.relX)) + sg.fill->left;
                    const int pxY0 =
                        static_cast<int>(std::lround(lp.baselineY + sg.relY)) - sg.fill->top;
                    for (int row = 0; row < sg.fill->height; ++row) {
                        const int py = pxY0 + row;
                        if (py < gy0 || py >= gy1) continue;
                        for (int col = 0; col < sg.fill->width; ++col) {
                            const int pxX = pxX0 + col;
                            if (pxX < gx0 || pxX >= gx1) continue;
                            const float a =
                                static_cast<float>(
                                    sg.fill->alpha[static_cast<std::size_t>(row) * sg.fill->width +
                                                   col]) /
                                255.0f;
                            float& m =
                                mask[static_cast<std::size_t>(py - gy0) * gw + (pxX - gx0)];
                            m = std::max(m, a);
                        }
                    }
                }
            }

            std::vector<float> tmp, blurred1, blurred2;
            const int rad = std::max(2, glowPad / 2);
            boxBlurSeparable(mask, tmp, blurred1, gw, gh, rad);
            boxBlurSeparable(blurred1, tmp, blurred2, gw, gh, rad);

            const uint8_t gr =
                static_cast<uint8_t>(std::clamp(overlay.glowColor[0], 0.0f, 1.0f) * 255.0f);
            const uint8_t gg =
                static_cast<uint8_t>(std::clamp(overlay.glowColor[1], 0.0f, 1.0f) * 255.0f);
            const uint8_t gb =
                static_cast<uint8_t>(std::clamp(overlay.glowColor[2], 0.0f, 1.0f) * 255.0f);
            const float glowGain = overlay.glowAmount * opacity * 1.85f;
            for (int y = gy0; y < gy1; ++y) {
                for (int x = gx0; x < gx1; ++x) {
                    const float ga = std::clamp(
                        blurred2[static_cast<std::size_t>(y - gy0) * gw + (x - gx0)] * glowGain,
                        0.0f, 1.0f);
                    if (ga > 0.002f) {
                        blendPixel(rgba + (static_cast<std::size_t>(y) * dstW + x) * 4, gr, gg, gb,
                                   ga);
                    }
                }
            }
        }
    }

    auto blitBitmap = [&](const GlyphBitmap& g, int gx, int gy, uint8_t r, uint8_t gr, uint8_t b,
                          float mulA) {
        if (g.alpha.empty()) return;
        for (int row = 0; row < g.height; ++row) {
            const int py = gy + row;
            if (py < 0 || py >= dstH) continue;
            for (int col = 0; col < g.width; ++col) {
                const int pxX = gx + col;
                if (pxX < clipX0 || pxX >= clipX1) continue;
                const uint8_t cov = g.alpha[static_cast<std::size_t>(row) * g.width + col];
                if (cov == 0) continue;
                blendPixel(rgba + (static_cast<std::size_t>(py) * dstW + pxX) * 4, r, gr, b,
                           (static_cast<float>(cov) / 255.0f) * mulA);
            }
        }
    };

    const float outlinePx =
        overlay.outlineWidth > 0.05f ? std::max(0.5f, overlay.outlineWidth * scaleFactor) : 0.0f;

    // 3. Drop shadow pass (underneath outline & fill)
    if (overlay.shadow) {
        const int shadowOff = std::max(1, px / 18);
        for (std::size_t li = 0; li < lines.size(); ++li) {
            const auto& lp = placements[li];
            for (const ShapedGlyph& sg : lines[li].glyphs) {
                const GlyphBitmap* shBmp =
                    outlinePx > 0.0f
                        ? impl_->getStrokeGlyph(sg.fontIdx, px, outlinePx, sg.glyphId)
                        : sg.fill;
                if (!shBmp) shBmp = sg.fill;
                if (!shBmp) continue;
                const int gx = static_cast<int>(std::lround(lp.x0 + sg.relX)) + shBmp->left;
                const int gy = static_cast<int>(std::lround(lp.baselineY + sg.relY)) - shBmp->top;
                blitBitmap(*shBmp, gx + shadowOff, gy + shadowOff, 0, 0, 0, opacity * 0.72f);
            }
        }
    }

    // 4. Stroked outline pass (via FreeType FT_Stroker so Khmer ligatures & curves stroke cleanly)
    if (outlinePx > 0.0f) {
        const uint8_t or_ =
            static_cast<uint8_t>(std::clamp(overlay.outlineColor[0], 0.0f, 1.0f) * 255.0f);
        const uint8_t og =
            static_cast<uint8_t>(std::clamp(overlay.outlineColor[1], 0.0f, 1.0f) * 255.0f);
        const uint8_t ob =
            static_cast<uint8_t>(std::clamp(overlay.outlineColor[2], 0.0f, 1.0f) * 255.0f);
        for (std::size_t li = 0; li < lines.size(); ++li) {
            const auto& lp = placements[li];
            for (const ShapedGlyph& sg : lines[li].glyphs) {
                if (const GlyphBitmap* st =
                        impl_->getStrokeGlyph(sg.fontIdx, px, outlinePx, sg.glyphId)) {
                    const int gx = static_cast<int>(std::lround(lp.x0 + sg.relX)) + st->left;
                    const int gy = static_cast<int>(std::lround(lp.baselineY + sg.relY)) - st->top;
                    blitBitmap(*st, gx, gy, or_, og, ob, opacity);
                }
            }
        }
    }

    // 5. Main text fill pass
    const uint8_t tr = static_cast<uint8_t>(std::clamp(overlay.color[0], 0.0f, 1.0f) * 255.0f);
    const uint8_t tg = static_cast<uint8_t>(std::clamp(overlay.color[1], 0.0f, 1.0f) * 255.0f);
    const uint8_t tb = static_cast<uint8_t>(std::clamp(overlay.color[2], 0.0f, 1.0f) * 255.0f);

    if (impl_->fonts.empty()) {
        // Fallback block glyphs if no font files exist on host
        for (std::size_t li = 0; li < lines.size(); ++li) {
            const int w = std::max(4, px / 2);
            const int h = std::max(6, (px * 3) / 4);
            int penX = static_cast<int>(std::lround(placements[li].x0));
            const int gy = static_cast<int>(std::lround(placements[li].baselineY)) - h;
            for (std::size_t c = 0; c < std::max<std::size_t>(1, overlay.content.size()); ++c) {
                for (int ry = std::max(0, gy); ry < std::min(dstH, gy + h); ++ry) {
                    for (int rx = std::max(clipX0, penX); rx < std::min(clipX1, penX + w); ++rx) {
                        blendPixel(rgba + (static_cast<std::size_t>(ry) * dstW + rx) * 4, tr, tg, tb,
                                   opacity * 0.85f);
                    }
                }
                penX += w + std::max(2, px / 8);
            }
        }
        return;
    }

    for (std::size_t li = 0; li < lines.size(); ++li) {
        const auto& lp = placements[li];
        for (const ShapedGlyph& sg : lines[li].glyphs) {
            if (!sg.fill) continue;
            const int gx = static_cast<int>(std::lround(lp.x0 + sg.relX)) + sg.fill->left;
            const int gy = static_cast<int>(std::lround(lp.baselineY + sg.relY)) - sg.fill->top;
            blitBitmap(*sg.fill, gx, gy, tr, tg, tb, opacity);
        }
    }
}

bool TextRenderer::renderUiText(const std::string& utf8, TextFontStyle fontStyle, int pixelSize,
                                int maxWidthPx, uint8_t r, uint8_t g, uint8_t b,
                                std::vector<uint8_t>& outRgba, int& outW, int& outH,
                                ShapedUiText* outLayout) {
    outRgba.clear();
    outW = 0;
    outH = 0;
    if (outLayout) *outLayout = ShapedUiText{};

    const int px = std::clamp(pixelSize, 10, 128);
    const auto order = impl_->priorityOrder(fontStyle);
    int defaultLineH = px + std::max(4, px / 3);
    if (!order.empty() && !impl_->fonts.empty()) {
        impl_->ensurePixelSize(order.front(), px);
        defaultLineH = std::max(
            defaultLineH,
            static_cast<int>(impl_->fonts[order.front()].face->size->metrics.height >> 6));
    }
    const int lineGap = std::max(2, px / 6);
    const int padX = 2;
    const int padY = 2;

    if (utf8.empty()) {
        if (outLayout) {
            outLayout->width = padX * 2 + 1;
            outLayout->height = defaultLineH + padY * 2;
            outLayout->lineHeight = defaultLineH;
            ShapedUiLine emptyLine;
            emptyLine.byteStart = 0;
            emptyLine.byteEnd = 0;
            emptyLine.yTop = static_cast<float>(padY);
            emptyLine.yBottom = static_cast<float>(padY + defaultLineH);
            emptyLine.width = 0.0f;
            emptyLine.stops.push_back({0, static_cast<float>(padX)});
            outLayout->lines.push_back(std::move(emptyLine));
        }
        return false;
    }

    const auto rawLines = splitLineSpans(utf8);
    std::vector<ShapedLine> lines(rawLines.size());
    std::vector<std::vector<ShapedCaretStop>> lineStops(
        outLayout ? rawLines.size() : std::size_t{0});
    int maxW = 1;
    int totalH = 0;
    for (std::size_t li = 0; li < rawLines.size(); ++li) {
        impl_->shapeSingleLine(utf8, rawLines[li].byteStart, rawLines[li].byteEnd, order, px, 0,
                               defaultLineH, lines[li], outLayout ? &lineStops[li] : nullptr);
        maxW = std::max(maxW, lines[li].maxX - lines[li].minX);
        totalH += std::max(defaultLineH, lines[li].maxY - lines[li].minY);
        if (li + 1 < rawLines.size()) totalH += lineGap;
    }

    outW = maxW + padX * 2;
    if (maxWidthPx > 0) outW = std::min(outW, maxWidthPx);
    outH = std::max(defaultLineH, totalH) + padY * 2;

    outRgba.resize(static_cast<std::size_t>(outW) * outH * 4);
    for (std::size_t i = 0; i < outRgba.size(); i += 4) {
        outRgba[i] = r;
        outRgba[i + 1] = g;
        outRgba[i + 2] = b;
        outRgba[i + 3] = 0;
    }

    if (outLayout) {
        outLayout->width = outW;
        outLayout->height = outH;
        outLayout->lineHeight = defaultLineH;
        outLayout->lines.resize(lines.size());
    }

    float curY = static_cast<float>(padY);
    for (std::size_t li = 0; li < lines.size(); ++li) {
        const ShapedLine& sl = lines[li];
        const int visH = std::max(defaultLineH, sl.maxY - sl.minY);
        const float extra = static_cast<float>(visH - (sl.maxY - sl.minY)) * 0.5f;
        const float x0 = static_cast<float>(padX - sl.minX);
        const float baselineY = curY + extra + static_cast<float>(-sl.minY);

        if (outLayout) {
            ShapedUiLine& uiLine = outLayout->lines[li];
            uiLine.byteStart = rawLines[li].byteStart;
            uiLine.byteEnd = rawLines[li].byteEnd;
            uiLine.yTop = curY;
            uiLine.yBottom = curY + static_cast<float>(visH);
            uiLine.width = sl.advanceW;
            uiLine.stops = std::move(lineStops[li]);
            for (ShapedCaretStop& st : uiLine.stops) {
                st.x += x0;
            }
        }

        for (const ShapedGlyph& sg : sl.glyphs) {
            if (!sg.fill || sg.fill->alpha.empty()) continue;
            const int gx0 = static_cast<int>(std::lround(x0 + sg.relX)) + sg.fill->left;
            const int gy0 = static_cast<int>(std::lround(baselineY + sg.relY)) - sg.fill->top;
            for (int row = 0; row < sg.fill->height; ++row) {
                const int py = gy0 + row;
                if (py < 0 || py >= outH) continue;
                for (int col = 0; col < sg.fill->width; ++col) {
                    const int pxX = gx0 + col;
                    if (pxX < 0 || pxX >= outW) continue;
                    const uint8_t cov =
                        sg.fill->alpha[static_cast<std::size_t>(row) * sg.fill->width + col];
                    if (cov == 0) continue;
                    uint8_t& dstA =
                        outRgba[(static_cast<std::size_t>(py) * outW + pxX) * 4 + 3];
                    dstA = static_cast<uint8_t>(std::min(255, static_cast<int>(dstA) + cov));
                }
            }
        }
        curY += static_cast<float>(visH + lineGap);
    }
    return true;
}

}  // namespace vcut
