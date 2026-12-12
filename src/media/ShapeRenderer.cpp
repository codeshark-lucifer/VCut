#include "media/ShapeRenderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace vcut {

namespace {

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

float sdPolygon(float px, float py, const float* vx, const float* vy, int n) {
    float d2 = (px - vx[0]) * (px - vx[0]) + (py - vy[0]) * (py - vy[0]);
    float s = 1.0f;
    for (int i = 0, j = n - 1; i < n; j = i, ++i) {
        const float ex = vx[j] - vx[i];
        const float ey = vy[j] - vy[i];
        const float wx = px - vx[i];
        const float wy = py - vy[i];
        const float ee = ex * ex + ey * ey;
        const float proj = ee > 1e-8f ? std::clamp((wx * ex + wy * ey) / ee, 0.0f, 1.0f) : 0.0f;
        const float bx = wx - ex * proj;
        const float by = wy - ey * proj;
        d2 = std::min(d2, bx * bx + by * by);

        const bool c0 = (py >= vy[i]);
        const bool c1 = (py < vy[j]);
        const bool c2 = (ex * wy > ey * wx);
        if ((c0 && c1 && c2) || (!c0 && !c1 && !c2)) s *= -1.0f;
    }
    return s * std::sqrt(d2);
}

struct PolygonCache {
    std::array<float, 10> vx{};
    std::array<float, 10> vy{};
    int count = 0;
};

PolygonCache buildPolygon(ShapeKind kind, float hw, float hh) {
    PolygonCache p;
    if (kind == ShapeKind::Triangle) {
        p.count = 3;
        p.vx = {0.0f, hw, -hw};
        p.vy = {-hh, hh, hh};
    } else if (kind == ShapeKind::Star) {
        p.count = 10;
        constexpr double kPi = 3.14159265358979323846;
        for (int i = 0; i < 10; ++i) {
            const double ang = -kPi * 0.5 + i * (kPi / 5.0);
            const double rFrac = (i % 2 == 0) ? 1.0 : 0.42;
            p.vx[i] = static_cast<float>(std::cos(ang) * hw * rFrac);
            p.vy[i] = static_cast<float>(std::sin(ang) * hh * rFrac);
        }
    } else if (kind == ShapeKind::Arrow) {
        p.count = 7;
        const float sy = hh * 0.42f;
        const float headX = hw * 0.15f;
        p.vx = {-hw, headX, headX, hw, headX, headX, -hw};
        p.vy = {-sy, -sy, -hh, 0.0f, hh, sy, sy};
    }
    return p;
}

float evalShapeSdf(ShapeKind kind, float x, float y, float hw, float hh, float cornerR,
                   const PolygonCache& poly) {
    if (kind == ShapeKind::Rectangle) {
        const float qx = std::fabs(x) - (hw - cornerR);
        const float qy = std::fabs(y) - (hh - cornerR);
        return std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f)) +
               std::min(std::max(qx, qy), 0.0f) - cornerR;
    }
    if (kind == ShapeKind::Circle) {
        if (std::fabs(hw - hh) < 0.5f) return std::hypot(x, y) - hw;
        const float u = x / hw;
        const float v = y / hh;
        const float k0 = std::hypot(u, v);
        if (k0 < 1e-6f) return -std::min(hw, hh);
        const float k1 = std::hypot(x / (hw * hw), y / (hh * hh));
        return k0 * (k0 - 1.0f) / std::max(k1, 1e-6f);
    }
    return sdPolygon(x, y, poly.vx.data(), poly.vy.data(), poly.count);
}

}  // namespace

ShapeRenderer::Box ShapeRenderer::measure(const ShapeOverlay& overlay, int dstW, int dstH,
                                          float scale, float posX, float posY) const {
    if (dstW <= 0 || dstH <= 0) return {};
    const float sf = overlayScaleFactor(dstW, dstH, scale);
    const int w = std::max(4, static_cast<int>(std::lround(overlay.width * sf)));
    const int h = std::max(4, static_cast<int>(std::lround(overlay.height * sf)));
    const int cx = static_cast<int>(std::lround(dstW * (0.5f + posX)));
    const int cy = static_cast<int>(std::lround(dstH * (0.5f + posY)));
    return {cx - w / 2, cy - h / 2, w, h};
}

void ShapeRenderer::render(const ShapeOverlay& overlay, int dstW, int dstH, float scale, float posX,
                           float posY, float opacity, uint8_t* rgba, float wipeMinX,
                           float wipeMaxX) const {
    if (!rgba || dstW <= 0 || dstH <= 0 || opacity <= 0.001f) return;

    const float sf = overlayScaleFactor(dstW, dstH, scale);
    const Box box = measure(overlay, dstW, dstH, scale, posX, posY);
    const float hw = std::max(2.0f, box.w * 0.5f);
    const float hh = std::max(2.0f, box.h * 0.5f);
    const float cx = box.x + hw;
    const float cy = box.y + hh;

    const float borderW = std::max(0.0f, overlay.borderWidth * sf);
    const float halfBw = borderW * 0.5f;
    const float cornerR = std::clamp(overlay.cornerRadius * sf, 0.0f, std::min(hw, hh));
    const PolygonCache poly = buildPolygon(overlay.kind, hw, hh);

    const float shadowOff = overlay.shadow ? std::max(3.0f, 10.0f * sf) : 0.0f;
    const float shadowBlur = overlay.shadow ? std::max(3.0f, 12.0f * sf) : 0.0f;
    const int margin =
        static_cast<int>(std::ceil(halfBw + 2.0f + (overlay.shadow ? shadowOff + shadowBlur : 0.0f)));

    const int clipX0 = std::clamp(static_cast<int>(std::floor(wipeMinX * dstW)), 0, dstW);
    const int clipX1 = std::clamp(static_cast<int>(std::ceil(wipeMaxX * dstW)), 0, dstW);
    const int xStart = std::max(clipX0, box.x - margin);
    const int xEnd = std::min(clipX1, box.x + box.w + margin);
    const int yStart = std::max(0, box.y - margin);
    const int yEnd = std::min(dstH, box.y + box.h + margin);
    if (xEnd <= xStart || yEnd <= yStart) return;

    const uint8_t fr = static_cast<uint8_t>(std::clamp(overlay.fillColor[0], 0.0f, 1.0f) * 255.0f);
    const uint8_t fg = static_cast<uint8_t>(std::clamp(overlay.fillColor[1], 0.0f, 1.0f) * 255.0f);
    const uint8_t fb = static_cast<uint8_t>(std::clamp(overlay.fillColor[2], 0.0f, 1.0f) * 255.0f);
    const uint8_t br =
        static_cast<uint8_t>(std::clamp(overlay.borderColor[0], 0.0f, 1.0f) * 255.0f);
    const uint8_t bg =
        static_cast<uint8_t>(std::clamp(overlay.borderColor[1], 0.0f, 1.0f) * 255.0f);
    const uint8_t bb =
        static_cast<uint8_t>(std::clamp(overlay.borderColor[2], 0.0f, 1.0f) * 255.0f);

    const float fillAlpha = std::clamp(overlay.fillOpacity * opacity, 0.0f, 1.0f);
    const float borderAlpha = std::clamp(overlay.borderOpacity * opacity, 0.0f, 1.0f);

    for (int y = yStart; y < yEnd; ++y) {
        const float py = (y + 0.5f) - cy;
        uint8_t* dst = rgba + (static_cast<std::size_t>(y) * dstW + xStart) * 4;
        for (int x = xStart; x < xEnd; ++x, dst += 4) {
            const float px = (x + 0.5f) - cx;

            if (overlay.shadow) {
                const float sdS =
                    evalShapeSdf(overlay.kind, px - shadowOff, py - shadowOff, hw, hh, cornerR,
                                 poly) -
                    halfBw;
                if (sdS < shadowBlur) {
                    const float t = std::clamp(1.0f - (sdS + shadowBlur * 0.25f) / shadowBlur, 0.0f,
                                               1.0f);
                    blendPixel(dst, 0, 0, 0, t * t * 0.45f * opacity);
                }
            }

            const float d = evalShapeSdf(overlay.kind, px, py, hw, hh, cornerR, poly);
            if (fillAlpha > 0.001f) {
                const float fillCov = std::clamp(0.5f - d, 0.0f, 1.0f);
                if (fillCov > 0.001f) blendPixel(dst, fr, fg, fb, fillAlpha * fillCov);
            }
            if (halfBw > 0.1f && borderAlpha > 0.001f) {
                const float bCov = std::clamp(halfBw + 0.5f - std::fabs(d), 0.0f, 1.0f);
                if (bCov > 0.001f) blendPixel(dst, br, bg, bb, borderAlpha * bCov);
            }
        }
    }
}

}  // namespace vcut
