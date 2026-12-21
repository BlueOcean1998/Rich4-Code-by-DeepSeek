#pragma once
// GND ground-image resources (map.mkf resources 0, 2, 4, ...).
// Layout: "GND\0", u16 tilesW, u16 tilesH, u32 tileCount(tilesW*tilesH),
// u32 0; at offset 16: 256 RGB555 palette entries; at 16+512:
// u16 tilesW*tilesH tile indices (row-major); then tilesW*tilesH tiles of
// 32x32 8-bit palette indices.
#include "gfx.h"

#include <cstdint>
#include <vector>

namespace r4 {

struct Ground {
    int tilesW = 0, tilesH = 0;
    int width = 0, height = 0; // pixels (tilesW*32, tilesH*32)
    std::vector<uint32_t> px;  // 0xFFRRGGBB, fully opaque

    bool decode(const uint8_t *data, size_t size);
};

} // namespace r4
