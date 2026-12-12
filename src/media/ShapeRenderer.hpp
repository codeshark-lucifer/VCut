#pragma once

#include <cstdint>

#include "core/Project.hpp"

namespace vcut {

// Headless Signed Distance Field (SDF) vector shape renderer for Rectangle, Circle, Triangle,
// Star, and Arrow overlays with anti-aliased fill color, border stroke, and optional shadow.
class ShapeRenderer {
public:
    struct Box {
        int x = 0;
        int y = 0;
        int w = 0;
        int h = 0;
    };

    Box measure(const ShapeOverlay& overlay, int dstW, int dstH, float scale, float posX,
                float posY) const;

    void render(const ShapeOverlay& overlay, int dstW, int dstH, float scale, float posX,
                float posY, float opacity, std::uint8_t* rgba, float wipeMinX = 0.0f,
                float wipeMaxX = 1.0f) const;
};

}  // namespace vcut
