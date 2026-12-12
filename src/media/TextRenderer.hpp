#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/Project.hpp"

namespace vcut {

// Headless UTF-8 text overlay renderer backed by FreeType2 (with a compact bitmap fallback).
// Renders anti-aliased multi-line text with optional drop shadow and background pill into RGBA.
class TextRenderer {
public:
    TextRenderer();
    ~TextRenderer();
    TextRenderer(const TextRenderer&) = delete;
    TextRenderer& operator=(const TextRenderer&) = delete;

    // Bounding box on a dstW x dstH canvas (also used for Preview interactive selection handles).
    struct Box {
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;
    };

    struct ShapedCaretStop {
        std::size_t byteOffset = 0;  // UTF-8 byte offset in the input string
        float x = 0.0f;              // visual X relative to rendered texture left (px)
    };

    struct ShapedUiLine {
        std::size_t byteStart = 0;
        std::size_t byteEnd = 0;  // excludes trailing '\n'
        float yTop = 0.0f;
        float yBottom = 0.0f;
        float width = 0.0f;
        std::vector<ShapedCaretStop> stops;
    };

    struct ShapedUiText {
        int width = 0;
        int height = 0;
        int lineHeight = 0;
        std::vector<ShapedUiLine> lines;
    };

    Box measure(const TextOverlay& overlay, int dstW, int dstH, float scale, float posX,
                float posY);

    void render(const TextOverlay& overlay, int dstW, int dstH, float scale, float posX, float posY,
                float opacity, std::uint8_t* rgba, float wipeMinX = 0.0f, float wipeMaxX = 1.0f);

    // Renders UTF-8 text at an exact UI pixel height onto a tight straight-alpha transparent
    // RGBA buffer and optionally outputs HarfBuzz cluster caret stops per line.
    bool renderUiText(const std::string& utf8, TextFontStyle fontStyle, int pixelSize,
                      int maxWidthPx, std::uint8_t r, std::uint8_t g, std::uint8_t b,
                      std::vector<std::uint8_t>& outRgba, int& outW, int& outH,
                      ShapedUiText* outLayout = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace vcut
