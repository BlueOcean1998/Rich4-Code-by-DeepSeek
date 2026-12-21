#pragma once
// Decoder for the original game's FLI/FLC animation resources
// (Panel.mkf / Data.mkf resources whose header magic is 0xAF12).
#include "gfx.h"

#include <cstdint>
#include <vector>

namespace r4 {

struct FlcAnimation {
    int width = 0;
    int height = 0;
    int frameCount = 0;
    uint32_t delayMs = 100;
    std::vector<Image> frames; // RGBA; palette index 0 is transparent
};

// Decodes every frame of a FLC resource. Returns false if the header is not
// a valid FLC animation or if the data is truncated.
bool decodeFlc(const uint8_t *data, size_t size, FlcAnimation &out);

} // namespace r4
