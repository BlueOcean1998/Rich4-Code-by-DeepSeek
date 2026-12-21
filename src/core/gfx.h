#pragma once
// Minimal software raster helpers for the Rich4 reconstruction.
// Pixel format: 0xAARRGGBB, but only alpha 0 (transparent) and 255 (opaque)
// are used - the original game draws color-keyed sprites without blending.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace r4 {

constexpr uint32_t kTransparent = 0x00000000u;
constexpr uint32_t kOpaque = 0xFF000000u;

inline uint32_t argb(uint32_t rgb) { return kOpaque | (rgb & 0x00FFFFFFu); }

// RGB555 (the game's native 16-bit color) -> 0xFFRRGGBB.
inline uint32_t rgb555ToArgb(uint16_t v) {
    uint32_t r = (uint32_t)((v >> 10) & 31) * 255u / 31u;
    uint32_t g = (uint32_t)((v >> 5) & 31) * 255u / 31u;
    uint32_t b = (uint32_t)(v & 31) * 255u / 31u;
    return kOpaque | (r << 16) | (g << 8) | b;
}

// 0x00RRGGBB -> RGB555. The original uses the top 5 bits of each channel.
inline uint16_t rgb24To555(uint32_t rgb) {
    uint16_t r = (uint16_t)((rgb >> 19) & 31);
    uint16_t g = (uint16_t)((rgb >> 11) & 31);
    uint16_t b = (uint16_t)((rgb >> 3) & 31);
    return (uint16_t)((r << 10) | (g << 5) | b);
}

struct Image {
    int w = 0, h = 0;
    std::vector<uint32_t> px;

    void resize(int w_, int h_, uint32_t fill = 0) {
        w = w_;
        h = h_;
        px.assign((size_t)(w > 0 && h > 0 ? (size_t)w * h : 0), fill);
    }
    bool empty() const { return w <= 0 || h <= 0; }
    uint32_t &at(int x, int y) { return px[(size_t)y * w + x]; }
    uint32_t at(int x, int y) const { return px[(size_t)y * w + x]; }
};

struct Rect {
    int x = 0, y = 0, w = 0, h = 0;
    bool contains(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

struct Framebuffer {
    int w = 0, h = 0;
    std::vector<uint32_t> px;

    void resize(int w_, int h_, uint32_t fill = kOpaque) {
        w = w_;
        h = h_;
        px.assign((size_t)w * h, fill);
    }
    void clear(uint32_t c = kOpaque) { std::fill(px.begin(), px.end(), c); }

    void fillRect(int x, int y, int rw, int rh, uint32_t c) {
        int x0 = std::max(0, x), y0 = std::max(0, y);
        int x1 = std::min(w, x + rw), y1 = std::min(h, y + rh);
        for (int yy = y0; yy < y1; ++yy)
            for (int xx = x0; xx < x1; ++xx) px[(size_t)yy * w + xx] = c;
    }

    // Alpha-blended rectangle fill (colour is 0xAARRGGBB).
    void fillRectBlend(int x, int y, int rw, int rh, uint32_t c) {
        uint32_t a = (c >> 24) & 255u;
        if (a == 0) return;
        if (a >= 255) {
            fillRect(x, y, rw, rh, kOpaque | (c & 0x00FFFFFFu));
            return;
        }
        int x0 = std::max(0, x), y0 = std::max(0, y);
        int x1 = std::min(w, x + rw), y1 = std::min(h, y + rh);
        uint32_t inv = 255u - a;
        uint32_t sr = (c >> 16) & 255u, sg = (c >> 8) & 255u, sb = c & 255u;
        for (int yy = y0; yy < y1; ++yy) {
            for (int xx = x0; xx < x1; ++xx) {
                uint32_t &d = px[(size_t)yy * w + xx];
                uint32_t r = (sr * a + ((d >> 16) & 255u) * inv) / 255u;
                uint32_t g = (sg * a + ((d >> 8) & 255u) * inv) / 255u;
                uint32_t b = (sb * a + (d & 255u) * inv) / 255u;
                d = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
    }

    void setPixel(int x, int y, uint32_t c) {
        if (x >= 0 && y >= 0 && x < w && y < h) px[(size_t)y * w + x] = c;
    }

    // Draws an Image with its top-left at (dx,dy). Transparent source pixels are
    // skipped; opaque pixels overwrite the destination. Clipped to `clip`
    // (clipped against the framebuffer as well).
    void blit(const Image &img, int dx, int dy, Rect clip = Rect{0, 0, 0, 0}) {
        if (img.w <= 0 || img.h <= 0) return;
        int cx0 = clip.w > 0 ? clip.x : 0;
        int cy0 = clip.h > 0 ? clip.y : 0;
        int cx1 = clip.w > 0 ? clip.x + clip.w : w;
        int cy1 = clip.h > 0 ? clip.y + clip.h : h;
        cx0 = std::max(cx0, 0);
        cy0 = std::max(cy0, 0);
        cx1 = std::min(cx1, w);
        cy1 = std::min(cy1, h);
        int x0 = std::max(dx, cx0), y0 = std::max(dy, cy0);
        int x1 = std::min(dx + img.w, cx1), y1 = std::min(dy + img.h, cy1);
        for (int yy = y0; yy < y1; ++yy) {
            const uint32_t *src = &img.px[(size_t)(yy - dy) * img.w + (x0 - dx)];
            uint32_t *dst = &px[(size_t)yy * w + x0];
            int n = x1 - x0;
            for (int i = 0; i < n; ++i) {
                uint32_t c = src[i];
                if (c >> 24) dst[i] = c;
            }
        }
    }

    // Alpha-blended blit: used for GDI text coverage masks (source alpha is the
    // glyph coverage; the source RGB is the text colour). Alpha 255 overwrites,
    // alpha 0 skips; intermediate alpha blends against the destination.
    void blitBlend(const Image &img, int dx, int dy, Rect clip = Rect{0, 0, 0, 0}) {
        if (img.w <= 0 || img.h <= 0) return;
        int cx0 = clip.w > 0 ? clip.x : 0;
        int cy0 = clip.h > 0 ? clip.y : 0;
        int cx1 = clip.w > 0 ? clip.x + clip.w : w;
        int cy1 = clip.w > 0 ? clip.y + clip.h : h;
        cx0 = std::max(cx0, 0);
        cy0 = std::max(cy0, 0);
        cx1 = std::min(cx1, w);
        cy1 = std::min(cy1, h);
        int x0 = std::max(dx, cx0), y0 = std::max(dy, cy0);
        int x1 = std::min(dx + img.w, cx1), y1 = std::min(dy + img.h, cy1);
        for (int yy = y0; yy < y1; ++yy) {
            const uint32_t *src = &img.px[(size_t)(yy - dy) * img.w + (x0 - dx)];
            uint32_t *dst = &px[(size_t)yy * w + x0];
            int n = x1 - x0;
            for (int i = 0; i < n; ++i) {
                uint32_t c = src[i];
                uint32_t a = c >> 24;
                if (a == 0) continue;
                if (a >= 255) { dst[i] = c; continue; }
                uint32_t d = dst[i];
                uint32_t inv = 255 - a;
                uint32_t r = (((c >> 16) & 255) * a + ((d >> 16) & 255) * inv) / 255;
                uint32_t g = (((c >> 8) & 255) * a + ((d >> 8) & 255) * inv) / 255;
                uint32_t b = ((c & 255) * a + (d & 255) * inv) / 255;
                dst[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
    }

    // Nearest-neighbour scaled blit (used by the viewer's zoom; scale=1 uses blit).
    void blitScaled(const Image &img, int dx, int dy, double scale, Rect clip = Rect{0, 0, 0, 0}) {
        if (img.w <= 0 || img.h <= 0 || scale <= 0) return;
        if (scale == 1.0) { blit(img, dx, dy, clip); return; }
        int dw = (int)std::lround(img.w * scale), dh = (int)std::lround(img.h * scale);
        if (dw <= 0 || dh <= 0) return;
        int cx0 = clip.w > 0 ? clip.x : 0;
        int cy0 = clip.h > 0 ? clip.y : 0;
        int cx1 = clip.w > 0 ? clip.x + clip.w : w;
        int cy1 = clip.h > 0 ? clip.y + clip.h : h;
        cx0 = std::max(cx0, 0);
        cy0 = std::max(cy0, 0);
        cx1 = std::min(cx1, w);
        cy1 = std::min(cy1, h);
        int x0 = std::max(dx, cx0), y0 = std::max(dy, cy0);
        int x1 = std::min(dx + dw, cx1), y1 = std::min(dy + dh, cy1);
        for (int yy = y0; yy < y1; ++yy) {
            int sy = (int)std::floor((yy - dy) / scale);
            if (sy < 0) sy = 0;
            if (sy >= img.h) sy = img.h - 1;
            uint32_t *dst = &px[(size_t)yy * w + x0];
            for (int xx = x0; xx < x1; ++xx) {
                int sx = (int)std::floor((xx - dx) / scale);
                if (sx < 0) sx = 0;
                if (sx >= img.w) sx = img.w - 1;
                uint32_t c = img.px[(size_t)sy * img.w + sx];
                if (c >> 24) dst[xx - x0] = c;
            }
        }
    }

    // Copies a sub-rectangle of `img` (source pixels sx,sy,sw,sh) to (dx,dy),
    // skipping transparent pixels (used for partial progress bars).
    void blitPart(const Image &img, int dx, int dy, int sx, int sy, int sw, int sh, Rect clip = Rect{0, 0, 0, 0}) {
        if (img.w <= 0 || img.h <= 0 || sw <= 0 || sh <= 0) return;
        sx = std::max(0, sx);
        sy = std::max(0, sy);
        sw = std::min(sw, img.w - sx);
        sh = std::min(sh, img.h - sy);
        if (sw <= 0 || sh <= 0) return;
        int cx0 = clip.w > 0 ? clip.x : 0;
        int cy0 = clip.h > 0 ? clip.y : 0;
        int cx1 = clip.w > 0 ? clip.x + clip.w : w;
        int cy1 = clip.h > 0 ? clip.y + clip.h : h;
        cx0 = std::max(cx0, 0);
        cy0 = std::max(cy0, 0);
        cx1 = std::min(cx1, w);
        cy1 = std::min(cy1, h);
        int x0 = std::max(dx, cx0), y0 = std::max(dy, cy0);
        int x1 = std::min(dx + sw, cx1), y1 = std::min(dy + sh, cy1);
        for (int yy = y0; yy < y1; ++yy) {
            for (int xx = x0; xx < x1; ++xx) {
                uint32_t c = img.px[(size_t)(sy + yy - dy) * img.w + (sx + xx - dx)];
                if (c >> 24) px[(size_t)yy * w + xx] = c;
            }
        }
    }
};

} // namespace r4
