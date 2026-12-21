#pragma once
#include <cstddef>
#include <cstdint>

// Decompresses a Rich4 MKF resource stream (src, compressed bytes) into
// dst (buf_size = uncompressed size). The stream format is the original
// game's private LZ-style bitstream; see mkf_decompress.cpp.
void mkf_decompress(void *dst, const void *src, size_t buf_size);
