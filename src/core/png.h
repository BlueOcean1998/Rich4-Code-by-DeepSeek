#pragma once
// Minimal PNG writer (uncompressed deflate blocks) for screenshots / debugging.
#include <cstdint>
#include <string>
#include <vector>

namespace r4 {

// `px` is w*h ARGB (0xAARRGGBB, alpha 0 transparent or 255 opaque).
bool writePng(const std::string &path, int w, int h, const std::vector<uint32_t> &px);

} // namespace r4
