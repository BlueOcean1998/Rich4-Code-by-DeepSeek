#include "flc.h"

#include <cstring>

namespace r4 {

namespace {

uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

struct Reader {
    const uint8_t *p = nullptr;
    const uint8_t *end = nullptr;

    bool has(size_t n) const { return (size_t)(end - p) >= n; }
    uint8_t u8() { return *p++; }
    uint16_t u16() { uint16_t v = rd16(p); p += 2; return v; }
};

} // namespace

bool decodeFlc(const uint8_t *data, size_t size, FlcAnimation &out) {
    out = FlcAnimation();
    if (!data || size < 0x80) return false;
    if (rd16(data + 4) != 0xAF12) return false;
    const int frames = rd16(data + 6);
    const int width = rd16(data + 8);
    const int height = rd16(data + 10);
    const uint32_t delay = rd32(data + 0x10);
    if (frames <= 0 || frames > 4096 || width <= 0 || height <= 0 || width > 4096 || height > 4096) return false;

    out.width = width;
    out.height = height;
    out.frameCount = frames;
    out.delayMs = delay ? delay : 100;

    std::vector<uint8_t> canvas((size_t)width * height, 0);
    uint32_t palette[256];
    for (auto &c : palette) c = 0;

    size_t pos = 0x80;
    int decoded = 0;
    for (int guard = 0; decoded < frames && pos + 6 <= size && guard < frames * 8 + 64; ++guard) {
        const uint32_t blockSize = rd32(data + pos);
        const uint16_t magic = rd16(data + pos + 4);
        if (blockSize < 6) break;
        if (magic != 0xF1FA) {
            if (blockSize > size - pos) break;
            pos += blockSize;
            continue;
        }
        if (pos + 16 > size) break;
        const int chunks = rd16(data + pos + 6);
        if (blockSize > size - pos) break;
        const size_t frameEnd = pos + blockSize;
        size_t cp = pos + 16;
        for (int c = 0; c < chunks && cp + 6 <= frameEnd; ++c) {
            const uint32_t chunkSize = rd32(data + cp);
            const uint16_t type = rd16(data + cp + 4);
            if (chunkSize < 6 || cp + chunkSize > frameEnd) break;
            Reader r{data + cp + 6, data + cp + chunkSize};
            cp += chunkSize;

            if (type == 4) { // COLOR_256
                if (!r.has(2)) continue;
                const int packets = r.u16();
                for (int i = 0; i < packets; ++i) {
                    if (!r.has(2)) break;
                    const int skip = r.u8();
                    int count = r.u8();
                    if (count == 0) count = 256;
                    if (!r.has((size_t)count * 3)) break;
                    for (int k = 0; k < count; ++k) {
                        const int idx = (skip + k) & 255;
                        const uint32_t rr = r.u8(), gg = r.u8(), bb = r.u8();
                        palette[idx] = 0xFF000000u | (rr << 16) | (gg << 8) | bb;
                    }
                }
            } else if (type == 7) { // DELTA_FLC
                if (!r.has(2)) continue;
                const int lines = r.u16();
                int line = 0;
                int x = 0;
                int lineDone = 0;
                while (lineDone < lines && r.has(2)) {
                    const uint16_t word = r.u16();
                    if ((word & 0xC000) == 0xC000) {
                        const int n = (0x10000 - (int)word) & 0xFFFF;
                        line += n;
                        x = 0;
                        if (line >= height) break;
                        continue;
                    }
                    if (word & 0x8000) {
                        line++;
                        x = 0;
                        lineDone++;
                        continue;
                    }
                    int ops = word;
                    x = 0;
                    for (int op = 0; op < ops; ++op) {
                        if (!r.has(2)) break;
                        const int skip = r.u8();
                        int cnt = r.u8();
                        x += skip;
                        if (line < 0 || line >= height) break;
                        if (x >= width) break;
                        if (cnt < 0x80) {
                            const int pixels = cnt * 2;
                            if (!r.has((size_t)pixels)) break;
                            for (int k = 0; k < pixels; ++k) {
                                const uint8_t v = r.u8();
                                if (x < width) { canvas[(size_t)line * width + x] = v; ++x; }
                            }
                        } else {
                            const int pairs = 256 - cnt;
                            if (!r.has(2)) break;
                            const uint8_t a = r.u8(), b = r.u8();
                            for (int k = 0; k < pairs; ++k) {
                                if (x < width) { canvas[(size_t)line * width + x] = a; ++x; }
                                if (x < width) { canvas[(size_t)line * width + x] = b; ++x; }
                            }
                        }
                    }
                    line++;
                    x = 0;
                    lineDone++;
                }
            } else if (type == 12) { // LC
                if (!r.has(4)) continue;
                const int skipLines = r.u16();
                const int lines = r.u16();
                int line = skipLines;
                for (int l = 0; l < lines && line < height; ++l, ++line) {
                    if (!r.has(1)) break;
                    int ops = r.u8();
                    int x = 0;
                    for (int op = 0; op < ops; ++op) {
                        if (!r.has(2)) break;
                        const int skip = r.u8();
                        const int cnt = r.u8();
                        x += skip;
                        if (x >= width) break;
                        if (cnt < 0x80) {
                            if (!r.has((size_t)cnt)) break;
                            for (int k = 0; k < cnt; ++k) {
                                const uint8_t v = r.u8();
                                if (x < width) {
                                    if (v != 0) canvas[(size_t)line * width + x] = v;
                                    ++x;
                                }
                            }
                        } else {
                            const int n = 256 - cnt;
                            if (!r.has(1)) break;
                            const uint8_t v = r.u8();
                            if (v != 0) {
                                for (int k = 0; k < n && x < width; ++k, ++x)
                                    canvas[(size_t)line * width + x] = v;
                            } else {
                                x += n;
                            }
                        }
                    }
                }
            } else if (type == 15) { // BRUN
                for (int line = 0; line < height; ++line) {
                    if (!r.has(1)) break;
                    r.u8(); // packets-in-line byte (ignored)
                    int x = 0;
                    while (x < width) {
                        if (!r.has(1)) break;
                        const int op = r.u8();
                        if (op == 0) break;
                        if (op <= 0x80) {
                            if (!r.has(1)) break;
                            const uint8_t v = r.u8();
                            if (v != 0) {
                                for (int k = 0; k < op && x < width; ++k, ++x)
                                    canvas[(size_t)line * width + x] = v;
                            } else {
                                x += op;
                            }
                        } else {
                            const int n = 256 - op;
                            if (!r.has((size_t)n)) break;
                            for (int k = 0; k < n && x < width; ++k) {
                                const uint8_t v = r.u8();
                                if (v != 0) canvas[(size_t)line * width + x] = v;
                                ++x;
                            }
                        }
                    }
                }
            } else if (type == 16) { // COPY
                for (size_t k = 0; k < (size_t)width * height; ++k) {
                    if (!r.has(1)) break;
                    const uint8_t v = r.u8();
                    if (v != 0) canvas[k] = v;
                }
            }
            // Other chunk types (18 = Rich4 private, etc.) are skipped.
        }

        Image img;
        img.resize(width, height, 0);
        for (size_t k = 0; k < (size_t)width * height; ++k) {
            const uint8_t v = canvas[k];
            img.px[k] = v ? palette[v] : 0u;
        }
        out.frames.push_back(std::move(img));
        ++decoded;
        pos = frameEnd;
    }
    return decoded == frames;
}

} // namespace r4
