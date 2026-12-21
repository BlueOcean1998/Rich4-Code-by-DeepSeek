#pragma once
// SPR / SMP sprite resource decoding.
#include "gfx.h"
#include "mkf.h"

#include <cstdint>
#include <vector>

namespace r4 {

// Owns the decompressed bytes of a SPR/SMP resource plus its parsed layout.
struct SpriteResource {
    std::vector<uint8_t> raw;
    SpriteSet set;
    bool valid = false;
};

// Decodes one frame of a SPR/SMP resource into an ARGB image. Transparent
// pixels have alpha 0, all others alpha 255 (color-keyed, as the original).
//   pal255: when >= 0, palette entry 255 (the owner-outline color of building
//           sprites) is replaced by this 0x00RRGGBB color.
bool decodeSpriteFrame(const uint8_t *raw, size_t rawSize, const SpriteSet &set, int frame, Image &out,
                       int32_t pal255 = -1);

} // namespace r4
