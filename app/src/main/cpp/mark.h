// The marker itself: a small ring on the ground, or a ring with a pointer at the edge.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

constexpr uint32_t MARK_YELLOW = 0xFFDC28, MARK_BLUE = 0x3C9CFF;

inline void markBlend(uint16_t& px, uint32_t rgb, float a) {
    if (a <= 0) return;
    if (a > 1) a = 1;
    float r = float(px >> 11) / 31 * 255, g = float(px >> 5 & 63) / 63 * 255, b = float(px & 31) / 31 * 255;
    r += (float(rgb >> 16 & 255) - r) * a; g += (float(rgb >> 8 & 255) - g) * a; b += (float(rgb & 255) - b) * a;
    px = uint16_t(int(r * 31 / 255 + .5f) << 11 | int(g * 63 / 255 + .5f) << 5 | int(b * 31 / 255 + .5f));
}

// sx, sy are in a 256 x 224 picture; hi-res frames are scaled. bottom: last line that is free of the
// game's own display. dot: the plain small ring for map screens, never moved to the edge.
inline void drawMark(uint16_t* fb, int w, int h, int pitch, float sx, float sy, uint32_t rgb, uint32_t time,
                     float scale = 1.f, float bottom = 210, bool dot = false, float top = 10) {
    if (w < 256 || h < 200) return;
    float kx = w / 256.f, ky = h > 300 ? 2.f : 1.f;
    const float L = 10, R = 246, T = top, B = bottom, midY = (T + B) / 2;
    bool off = !dot && (sx < L || sx > R || sy < T || sy > B);
    float cx = sx, cy = sy;
    if (off) {                                       // slide along the line from the middle to the edge
        float dx = sx - 128, dy = sy - midY, t = 1;
        if (dx > 0) t = std::min(t, (R - 128) / dx); else if (dx < 0) t = std::min(t, (L - 128) / dx);
        if (dy > 0) t = std::min(t, (B - midY) / dy); else if (dy < 0) t = std::min(t, (T - midY) / dy);
        cx = 128 + dx * t; cy = midY + dy * t;
    }
    float pulse = 0.5f + 0.5f * std::sin(float(time) * 0.10f);
    float rx = (off ? 3.6f : dot ? 3.5f + pulse : 6.f + pulse) * scale, ry = off || dot ? rx : rx * 0.72f;
    float ax = sx - cx, ay = sy - cy, al = std::max(0.001f, std::sqrt(ax * ax + ay * ay));
    ax /= al; ay /= al;
    const int ext = 11;
    for (int py = int((cy - ext) * ky); py <= int((cy + ext) * ky); py++) {
        if (py < 0 || py >= h) continue;
        for (int px = int((cx - ext) * kx); px <= int((cx + ext) * kx); px++) {
            if (px < 0 || px >= w) continue;
            float x = (px + .5f) / kx - cx, y = (py + .5f) / ky - cy;
            float e = std::sqrt(x * x / (rx * rx) + y * y / (ry * ry));
            float d = std::fabs(e - 1.f) * std::min(rx, ry);
            uint16_t& p = fb[py * pitch + px];
            markBlend(p, 0x101010, (1.9f - d) * 0.75f);
            if (e < 1) markBlend(p, rgb, 0.12f + 0.10f * pulse);
            markBlend(p, rgb, 1.25f - d);
            if (off) {
                float u = x * ax + y * ay, v = std::fabs(-x * ay + y * ax), tip = rx + 5.5f;
                float in = std::min(u - rx - 1.2f, (tip - u) * 0.85f - v);
                markBlend(p, 0x101010, (in + 1.1f) * 0.75f);
                markBlend(p, rgb, in + 0.5f);
            }
        }
    }
}
