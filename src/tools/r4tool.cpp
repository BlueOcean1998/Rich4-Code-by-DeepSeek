// r4tool: command line companion for inspecting / exporting Rich4 MKF assets.
#include "../core/mkf.h"
#include "../core/fsutil.h"
#include "../core/flc.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

using namespace r4;

static uint32_t crc32(const uint8_t *d, size_t n) {
    static uint32_t table[256];
    static bool inited = false;
    if (!inited) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : (c >> 1);
            table[i] = c;
        }
        inited = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < n; ++i) c = table[(c ^ d[i]) & 0xFF] ^ (c >> 8);
    return c ^ 0xFFFFFFFFu;
}
static uint32_t adler32(const uint8_t *d, size_t n) {
    uint32_t a = 1, b = 0;
    for (size_t i = 0; i < n; ++i) {
        a = (a + d[i]) % 65521;
        b = (b + a) % 65521;
    }
    return (b << 16) | a;
}
static void be32(std::vector<uint8_t> &v, uint32_t x) {
    v.push_back(x >> 24); v.push_back(x >> 16); v.push_back(x >> 8); v.push_back(x);
}
static void pngChunk(std::vector<uint8_t> &out, const char *type, const std::vector<uint8_t> &data) {
    be32(out, (uint32_t)data.size());
    size_t tstart = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    uint32_t c = crc32(out.data() + tstart, 4 + data.size());
    be32(out, c);
}
static bool writePng(const std::string &path, int w, int h, const std::vector<uint8_t> &rgba) {
    if (w <= 0 || h <= 0) return false;
    std::vector<uint8_t> raw;
    raw.reserve((size_t)h * (1 + (size_t)w * 4));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba.begin() + (size_t)y * w * 4, rgba.begin() + (size_t)(y + 1) * w * 4);
    }
    std::vector<uint8_t> z;
    z.push_back(0x78); z.push_back(0x01);
    size_t pos = 0;
    while (pos < raw.size()) {
        size_t n = raw.size() - pos;
        if (n > 65535) n = 65535;
        z.push_back(pos + n >= raw.size() ? 1 : 0); // BFINAL, stored
        z.push_back((uint8_t)(n & 0xFF)); z.push_back((uint8_t)(n >> 8));
        z.push_back((uint8_t)(~n & 0xFF)); z.push_back((uint8_t)((~n >> 8) & 0xFF));
        z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
        pos += n;
    }
    be32(z, adler32(raw.data(), raw.size()));

    std::vector<uint8_t> out = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    std::vector<uint8_t> ihdr;
    be32(ihdr, (uint32_t)w); be32(ihdr, (uint32_t)h);
    ihdr.push_back(8); ihdr.push_back(6); ihdr.push_back(0); ihdr.push_back(0); ihdr.push_back(0);
    pngChunk(out, "IHDR", ihdr);
    pngChunk(out, "IDAT", z);
    pngChunk(out, "IEND", {});
    FILE *f = openFileUtf8(path, L"wb");
    if (!f) return false;
    std::fwrite(out.data(), 1, out.size(), f);
    std::fclose(f);
    return true;
}

static inline void rgb555(uint16_t v, uint8_t *rgba) {
    uint8_t r = (uint8_t)(((v >> 10) & 31) * 255 / 31);
    uint8_t g = (uint8_t)(((v >> 5) & 31) * 255 / 31);
    uint8_t b = (uint8_t)((v & 31) * 255 / 31);
    rgba[0] = r; rgba[1] = g; rgba[2] = b; rgba[3] = v ? 255 : 0;
}

static void usage() {
    std::printf(
        "r4tool commands:\n"
        "  info <mkf> [limit]                 list resource table\n"
        "  res <mkf> <idx> <out.bin>          dump decompressed resource\n"
        "  png <mkf> <idx> <outdir> [maxFrames] export SPR/SMP frames as PNG\n"
        "  pngall <mkf> <outdir> [first] [last] export every SPR/SMP resource\n"
        "  flc <mkf> <idx> <outdir> [maxFrames] export FLC/FLI frames as PNG\n"
        "  raw <mkf> <idx> <out.png> <width> [bpp=16] export raw image resource\n");
}

static bool exportSprite(const MkfArchive &a, int idx, const std::string &outdir, int maxFrames) {
    std::vector<uint8_t> buf;
    if (!a.readResource(idx, buf)) { std::printf("resource %d read failed\n", idx); return false; }
    SpriteSet s = parseSpriteSet(buf.data(), buf.size());
    if (!s.valid) {
        std::printf("resource %d is not SPR/SMP or invalid (size=%zu, head=%.4s)\n", idx, buf.size(), (const char *)buf.data());
        return false;
    }
    uint32_t start = (uint32_t)buf[8] | ((uint32_t)buf[9] << 8) | ((uint32_t)buf[10] << 16) | ((uint32_t)buf[11] << 24);
    int count = 0;
    for (size_t i = 0; i < s.frames.size() && (maxFrames <= 0 || (int)i < maxFrames); ++i) {
        const SpriteFrame &fr = s.frames[i];
        uint32_t off = s.frameOffsets[i];
        uint32_t bytes = fr.pixelBytes;
        if (fr.width <= 0 || fr.height <= 0) { std::printf("  frame %zu: bad dims %dx%d\n", i, fr.width, fr.height); continue; }
        size_t pixels = (size_t)fr.width * fr.height;
        std::vector<uint8_t> rgba(pixels * 4, 0);
        if (bytes >= pixels * 2) {
            const uint8_t *p = buf.data() + off;
            for (size_t k = 0; k < pixels; ++k) {
                uint16_t v = (uint16_t)(p[k * 2] | (p[k * 2 + 1] << 8));
                rgb555(v, &rgba[k * 4]);
            }
        } else if (bytes >= pixels) {
            // 8-bit palette indexed: palette (256 * RGB555) lives at start_offset for SPR
            const uint8_t *pal = nullptr;
            if (!s.isSmp && (size_t)start + 512 <= buf.size()) pal = buf.data() + start;
            for (size_t k = 0; k < pixels; ++k) {
                uint8_t idxp = buf[off + k];
                uint16_t v = 0;
                if (pal) v = (uint16_t)(pal[idxp * 2] | (pal[idxp * 2 + 1] << 8));
                rgb555(v, &rgba[k * 4]);
            }
        } else {
            std::printf("  frame %zu: unsupported pixelBytes=%u for %dx%d\n", i, bytes, fr.width, fr.height);
            continue;
        }
        char name[64];
        std::snprintf(name, sizeof name, "/frame-%03zu.png", i);
        if (writePng(outdir + name, fr.width, fr.height, rgba)) ++count;
    }
    std::printf("resource %d: %zu frames (%dx%d first), exported %d\n", idx, s.frames.size(),
                s.frames.empty() ? 0 : s.frames[0].width, s.frames.empty() ? 0 : s.frames[0].height, count);
    return true;
}

int wmain(int argc, wchar_t **wargv) {
    // Convert wide (UTF-16) arguments to UTF-8 so openFileUtf8 works with
    // non-ASCII paths regardless of the active code page.
    std::vector<std::string> argStore;
    std::vector<char *> argPtrs;
    argStore.reserve((size_t)argc);
    for (int i = 0; i < argc; ++i) argStore.push_back(wideToUtf8(wargv[i]));
    for (auto &s : argStore) argPtrs.push_back(s.data());
    char **argv = argPtrs.data();

    if (argc < 2) { usage(); return 1; }
    std::string cmd = argv[1];
    if (cmd == "info" && argc >= 3) {
        MkfArchive a;
        std::string err;
        if (!a.open(argv[2], &err)) { std::printf("%s\n", err.c_str()); return 1; }
        int limit = argc >= 4 ? std::atoi(argv[3]) : a.resourceCount();
        std::printf("%s: %d resources\n", argv[2], a.resourceCount());
        for (int i = 0; i < a.resourceCount() && i < limit; ++i) {
            MkfResourceInfo r = a.resourceInfo(i);
            std::printf("[%3d] off=%8u unc=%8u stored=%8u imgOff=%8u imgSize=%8u\n",
                        i, r.fileOffset, r.uncompressedSize, r.storedSize, r.imageDataOffset, r.imageDataSize);
        }
        return 0;
    }
    if (cmd == "res" && argc >= 5) {
        MkfArchive a; std::string err;
        if (!a.open(argv[2], &err)) { std::printf("%s\n", err.c_str()); return 1; }
        std::vector<uint8_t> buf;
        if (!a.readResource(std::atoi(argv[3]), buf)) { std::printf("read failed\n"); return 1; }
        FILE *f = openFileUtf8(argv[4], L"wb");
        if (!f) { std::printf("cannot write\n"); return 1; }
        std::fwrite(buf.data(), 1, buf.size(), f);
        std::fclose(f);
        std::printf("wrote %zu bytes\n", buf.size());
        return 0;
    }
    if (cmd == "png" && argc >= 5) {
        MkfArchive a; std::string err;
        if (!a.open(argv[2], &err)) { std::printf("%s\n", err.c_str()); return 1; }
        return exportSprite(a, std::atoi(argv[3]), argv[4], argc >= 6 ? std::atoi(argv[5]) : 0) ? 0 : 1;
    }
    if (cmd == "flc" && argc >= 5) {
        MkfArchive a; std::string err;
        if (!a.open(argv[2], &err)) { std::printf("%s\n", err.c_str()); return 1; }
        std::vector<uint8_t> buf;
        if (!a.readResource(std::atoi(argv[3]), buf)) { std::printf("read failed\n"); return 1; }
        FlcAnimation flc;
        if (!decodeFlc(buf.data(), buf.size(), flc)) {
            std::printf("not a valid FLC (size=%zu, magic=%02X%02X)\n", buf.size(),
                        buf.size() > 5 ? buf[5] : 0, buf.size() > 4 ? buf[4] : 0);
            return 1;
        }
        int maxFrames = argc >= 6 ? std::atoi(argv[5]) : 0;
        int exported = 0;
        for (size_t i = 0; i < flc.frames.size() && (maxFrames <= 0 || (int)i < maxFrames); ++i) {
            const Image &im = flc.frames[i];
            std::vector<uint8_t> rgba((size_t)im.w * im.h * 4, 0);
            for (size_t k = 0; k < im.px.size(); ++k) {
                uint32_t p = im.px[k];
                rgba[k * 4 + 0] = (uint8_t)((p >> 16) & 255);
                rgba[k * 4 + 1] = (uint8_t)((p >> 8) & 255);
                rgba[k * 4 + 2] = (uint8_t)(p & 255);
                rgba[k * 4 + 3] = (uint8_t)((p >> 24) & 255);
            }
            char name[64];
            std::snprintf(name, sizeof name, "/frame-%03zu.png", i);
            if (writePng(std::string(argv[4]) + name, im.w, im.h, rgba)) ++exported;
        }
        std::printf("FLC %dx%d %d frames delay=%ums, exported %d\n", flc.width, flc.height,
                    flc.frameCount, flc.delayMs, exported);
        return 0;
    }
    if (cmd == "pngall" && argc >= 4) {
        MkfArchive a; std::string err;
        if (!a.open(argv[2], &err)) { std::printf("%s\n", err.c_str()); return 1; }
        int first = argc >= 5 ? std::atoi(argv[4]) : 0;
        int last = argc >= 6 ? std::atoi(argv[5]) : a.resourceCount() - 1;
        for (int i = first; i <= last && i < a.resourceCount(); ++i) {
            std::vector<uint8_t> buf;
            if (!a.readResource(i, buf)) continue;
            if (buf.size() < 4) continue;
            if (std::memcmp(buf.data(), "SPR\0", 4) && std::memcmp(buf.data(), "SMP\0", 4)) continue;
            char dir[512];
            std::snprintf(dir, sizeof dir, "%s/res-%03d", argv[3], i);
            std::string mk = std::string("mkdir \"") + dir + "\" >nul 2>nul";
            std::system(mk.c_str());
            exportSprite(a, i, dir, 0);
        }
        return 0;
    }
    if (cmd == "gnd" && argc >= 5) {
        MkfArchive a; std::string err;
        if (!a.open(argv[2], &err)) { std::printf("%s\n", err.c_str()); return 1; }
        std::vector<uint8_t> buf;
        if (!a.readResource(std::atoi(argv[3]), buf)) { std::printf("read failed\n"); return 1; }
        if (buf.size() < 16 + 512 || std::memcmp(buf.data(), "GND\0", 4)) { std::printf("not GND\n"); return 1; }
        int tw = buf[4] | (buf[5] << 8), th = buf[6] | (buf[7] << 8);
        int W = tw * 32, H = th * 32;
        size_t palOff = 16;
        size_t idxOff = palOff + 512;
        size_t pixOff = idxOff + (size_t)tw * th * 2;
        size_t tileBytes = 32 * 32;
        if (pixOff + tileBytes * (size_t)tw * th > buf.size()) { std::printf("GND truncated (need %zu have %zu)\n", pixOff + tileBytes * (size_t)tw * th, buf.size()); return 1; }
        int scale = argc >= 6 ? std::atoi(argv[5]) : 4;
        if (scale < 1) scale = 1;
        int ow = W / scale, oh = H / scale;
        std::vector<uint8_t> rgba((size_t)ow * oh * 4, 0);
        for (int ty = 0; ty < th; ++ty) for (int tx = 0; tx < tw; ++tx) {
            uint16_t tile = (uint16_t)(buf[idxOff + ((size_t)ty * tw + tx) * 2] | (buf[idxOff + ((size_t)ty * tw + tx) * 2 + 1] << 8));
            const uint8_t *tp = buf.data() + pixOff + (size_t)tile * tileBytes;
            for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
                int px = tx * 32 + x, py = ty * 32 + y;
                if ((px % scale) || (py % scale)) continue;
                int ox = px / scale, oy = py / scale;
                uint8_t idx = tp[y * 32 + x];
                uint16_t c = (uint16_t)(buf[palOff + idx * 2] | (buf[palOff + idx * 2 + 1] << 8));
                uint8_t *d = &rgba[((size_t)oy * ow + ox) * 4];
                d[0] = (uint8_t)(((c >> 10) & 31) * 255 / 31);
                d[1] = (uint8_t)(((c >> 5) & 31) * 255 / 31);
                d[2] = (uint8_t)((c & 31) * 255 / 31);
                d[3] = 255;
            }
        }
        bool ok = writePng(argv[4], ow, oh, rgba);
        std::printf("GND %dx%d tiles (%dx%d px), scale %d -> %s\n", tw, th, W, H, scale, ok ? "ok" : "fail");
        return ok ? 0 : 1;
    }
    if (cmd == "raw" && argc >= 6) {
        MkfArchive a; std::string err;
        if (!a.open(argv[2], &err)) { std::printf("%s\n", err.c_str()); return 1; }
        std::vector<uint8_t> buf;
        if (!a.readResource(std::atoi(argv[3]), buf)) { std::printf("read failed\n"); return 1; }
        int width = std::atoi(argv[5]);
        int bpp = argc >= 7 ? std::atoi(argv[6]) : 16;
        int height = (int)(buf.size() / ((size_t)width * (bpp / 8)));
        std::vector<uint8_t> rgba((size_t)width * height * 4, 0);
        if (bpp == 16) {
            for (int k = 0; k < width * height; ++k) {
                uint16_t v = (uint16_t)(buf[k * 2] | (buf[k * 2 + 1] << 8));
                rgb555(v, &rgba[k * 4]);
            }
        }
        std::printf("%zu bytes -> %dx%d @%dbpp\n", buf.size(), width, height, bpp);
        return writePng(argv[4], width, height, rgba) ? 0 : 1;
    }
    usage();
    return 1;
}
