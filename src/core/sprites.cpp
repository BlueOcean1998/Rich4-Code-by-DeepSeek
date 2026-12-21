#include "sprites.h"

#include <cstring>

namespace r4 {

bool decodeSpriteFrame(const uint8_t *raw, size_t rawSize, const SpriteSet &set, int frame, Image &out,
                       int32_t pal255) {
    if (!raw || !set.valid || frame < 0 || frame >= (int)set.frames.size()) return false;
    const SpriteFrame &f = set.frames[frame];
    uint32_t off = set.frameOffsets[frame];
    int w = f.width, h = f.height;
    if (w <= 0 || h <= 0 || (size_t)off > rawSize) return false;
    size_t pixels = (size_t)w * h;
    if ((size_t)off + pixels > rawSize) return false; // both formats need >= 1 byte/pixel
    out.resize(w, h, kTransparent);

    if (set.isSmp) {
        // 16-bit RGB555, color 0 = transparent.
        if ((size_t)off + pixels * 2 > rawSize || f.pixelBytes < pixels * 2) return false;
        const uint8_t *p = raw + off;
        for (size_t k = 0; k < pixels; ++k) {
            uint16_t v = (uint16_t)(p[k * 2] | (p[k * 2 + 1] << 8));
            out.px[k] = (v == 0) ? kTransparent : rgb555ToArgb(v);
        }
        return true;
    }

    // SPR: 8-bit palette indices; 256-entry RGB555 palette at startOffset.
    size_t palOff = set.startOffset;
    if (palOff + 512 > rawSize) return false;
    uint16_t pal[256];
    for (int i = 0; i < 256; ++i)
        pal[i] = (uint16_t)(raw[palOff + i * 2] | (raw[palOff + i * 2 + 1] << 8));
    if (pal255 >= 0) pal[255] = rgb24To555((uint32_t)pal255);
    const uint8_t *p = raw + off;
    for (size_t k = 0; k < pixels; ++k) {
        uint8_t idx = p[k];
        out.px[k] = (idx == 0) ? kTransparent : rgb555ToArgb(pal[idx]);
    }
    return true;
}

} // namespace r4
