#include "ground.h"

#include <cstring>

namespace r4 {

static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }

bool Ground::decode(const uint8_t *data, size_t size) {
    if (!data || size < 16 + 512 || std::memcmp(data, "GND\0", 4) != 0) return false;
    int tw = rd16(data + 4), th = rd16(data + 6);
    if (tw <= 0 || th <= 0 || tw > 4096 || th > 4096) return false;
    // +8: u32 tileCount (tw*th), +12: u32 0, +16: 256 RGB555 palette entries.
    const size_t palOff = 16;
    size_t idxOff = palOff + 512;
    size_t pixOff = idxOff + (size_t)tw * th * 2;
    size_t tileBytes = 32 * 32;
    size_t tiles = (size_t)tw * th;
    if (pixOff + tiles * tileBytes > size) return false;

    uint32_t pal[256];
    for (int i = 0; i < 256; ++i) pal[i] = rgb555ToArgb(rd16(data + palOff + i * 2));

    tilesW = tw;
    tilesH = th;
    width = tw * 32;
    height = th * 32;
    px.assign((size_t)width * height, 0);

    for (int ty = 0; ty < th; ++ty) {
        for (int tx = 0; tx < tw; ++tx) {
            uint16_t tile = rd16(data + idxOff + ((size_t)ty * tw + tx) * 2);
            if ((size_t)tile >= tiles) continue;
            const uint8_t *tp = data + pixOff + (size_t)tile * tileBytes;
            for (int y = 0; y < 32; ++y) {
                uint32_t *dst = &px[(size_t)(ty * 32 + y) * width + tx * 32];
                const uint8_t *src = tp + y * 32;
                for (int x = 0; x < 32; ++x) dst[x] = pal[src[x]];
            }
        }
    }
    return true;
}

} // namespace r4
