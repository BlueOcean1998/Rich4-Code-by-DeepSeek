#pragma once
// Board projection: world pixel coordinates -> screen (440x440 view, centre 220,260).
// M1.36: exact original lookup-table projection (table at Rich4.exe VA 0x46ccf0 /
// matrix at 0x474910, loaded at runtime from the original executable).  If the
// table cannot be loaded (or a point lies beyond the +-14 cell window) the
// continuous affine approximation is used; see
// docs/rules/08-sprites-and-board-rendering.md section 4.2/4.3.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "fsutil.h"

namespace r4 {

struct ProjectionTable {
    bool loaded = false;
    // [rotation][row][col][0]=gy, [1]=gx  (row = tile-y difference + 14, col = tile-x difference + 14)
    int16_t g[8][29][29][2] = {};
    int8_t m[8][4] = {};
    // Ground draw order (Rich4.exe VA 0x473610, 8 rotations x 0x260 bytes):
    // pairs of signed bytes [drow][dcol] relative to the camera cell, 0x80 terminates.
    int8_t order[8][304][2] = {};
};

inline ProjectionTable &projectionTable() {
    static ProjectionTable table;
    return table;
}

// Reads the projection tables exported by r4extract:
//   g[8][29][29][2] int16 (26912 bytes), m[8][4] int8 (32 bytes),
//   ground order[8][304][2] int8 (4864 bytes) = 31808 bytes total.
inline bool loadProjectionTableRaw(const std::string &binPath) {
    ProjectionTable &table = projectionTable();
    table.loaded = false;
    FILE *f = openFileUtf8(binPath, L"rb");
    if (!f) return false;
    const size_t kGSize = 8u * 0xd24u;
    const size_t kMSize = 32u;
    const size_t kOSize = 8u * 0x260u;
    std::vector<unsigned char> buf(kGSize + kMSize + kOSize);
    const size_t got = std::fread(buf.data(), 1, buf.size(), f);
    std::fclose(f);
    if (got != buf.size()) return false;
    std::memcpy(table.g, buf.data(), kGSize);
    std::memcpy(table.m, buf.data() + kGSize, kMSize);
    std::memcpy(table.order, buf.data() + kGSize + kMSize, kOSize);
    table.loaded = true;
    return true;
}

// Reads the projection tables out of the original Rich4.exe (PE32).
inline bool loadProjectionTable(const std::string &exePath) {
    ProjectionTable &table = projectionTable();
    table.loaded = false;
    FILE *f = openFileUtf8(exePath, L"rb");
    if (!f) return false;
    std::vector<unsigned char> buf;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    if (sz <= 0) {
        std::fclose(f);
        return false;
    }
    buf.resize((size_t)sz);
    std::fseek(f, 0, SEEK_SET);
    size_t got = std::fread(buf.data(), 1, buf.size(), f);
    std::fclose(f);
    if (got != buf.size() || buf.size() < 0x200) return false;
    auto u16 = [&](size_t o) -> uint32_t { return (uint32_t)buf[o] | ((uint32_t)buf[o + 1] << 8); };
    auto u32 = [&](size_t o) -> uint32_t {
        return (uint32_t)buf[o] | ((uint32_t)buf[o + 1] << 8) | ((uint32_t)buf[o + 2] << 16) | ((uint32_t)buf[o + 3] << 24);
    };
    if (buf[0] != 'M' || buf[1] != 'Z') return false;
    uint32_t pe = u32(0x3c);
    if ((uint64_t)pe + 24 > buf.size() || std::memcmp(&buf[pe], "PE\0\0", 4) != 0) return false;
    uint32_t nsec = u16(pe + 6);
    uint32_t optSize = u16(pe + 20);
    size_t secBase = (size_t)pe + 24 + optSize;
    auto rvaToOff = [&](uint32_t rva, uint32_t need, size_t &off) -> bool {
        for (uint32_t i = 0; i < nsec; ++i) {
            size_t s = secBase + (size_t)i * 40;
            if (s + 40 > buf.size()) return false;
            uint32_t vsize = u32(s + 8), va = u32(s + 12), rawSize = u32(s + 16), rawPtr = u32(s + 20);
            uint32_t span = std::max(vsize, rawSize);
            if (rva >= va && rva - va < span) {
                uint32_t delta = rva - va;
                if ((uint64_t)rawPtr + delta + need > buf.size()) return false;
                off = (size_t)rawPtr + delta;
                return true;
            }
        }
        return false;
    };
    size_t gOff = 0, mOff = 0, oOff = 0;
    const uint32_t kGSize = 8u * 0xd24u;
    if (!rvaToOff(0x6ccf0u, kGSize, gOff)) return false;
    if (!rvaToOff(0x74910u, 32u, mOff)) return false;
    if (!rvaToOff(0x73610u, 8u * 0x260u, oOff)) return false;
    std::memcpy(table.g, &buf[gOff], kGSize);
    std::memcpy(table.m, &buf[mOff], 32);
    std::memcpy(table.order, &buf[oOff], 8u * 0x260u);
    table.loaded = true;
    return true;
}

struct Projection {
    int rotation = 0;
    double cosA = 1.0, sinA = 0.0;
    double zoom = 1.0; // 1.0 = original scale
    static constexpr double kScale = 1.2175;
    static constexpr double kSquash = 0.7071;
    static constexpr double kCenterX = 220.0;
    static constexpr double kCenterY = 260.0;

    void setRotation(int r) {
        rotation = ((r % 8) + 8) % 8;
        double th = (-22.5 + 45.0 * rotation) * 3.14159265358979323846 / 180.0;
        cosA = std::cos(th);
        sinA = std::sin(th);
    }

    static inline int asr5(int v) { return v >= 0 ? (v >> 5) : -((-v + 31) >> 5); }

    // Sub-cell fractional offset in original pixels: frac(X,Y).
    inline void fracOffset(int rot, int X, int Y, int &fx, int &fy) const {
        const ProjectionTable &t = projectionTable();
        const int8_t *mm = t.m[rot & 7];
        int ux = X & 31, uy = Y & 31;
        fx = asr5((int)mm[0] * ux) + asr5((int)mm[2] * uy);
        fy = asr5((int)mm[1] * ux) + asr5((int)mm[3] * uy);
    }

    // Exact original table projection for integer world/camera pixels.
    // Beyond the 29x29 table window the affine step is extrapolated from the
    // clamped table cell so zoomed-out views (extra feature) stay continuous.
    inline void tablePoint(int camXi, int camYi, int X, int Y, double &ox, double &oy) const {
        const ProjectionTable &t = projectionTable();
        int col = (X >> 5) - (camXi >> 5) + 14;
        int row = (Y >> 5) - (camYi >> 5) + 14;
        int cc = std::clamp(col, 0, 28);
        int rr = std::clamp(row, 0, 28);
        int fcX = 0, fcY = 0, fpX = 0, fpY = 0;
        fracOffset(rotation, camXi, camYi, fcX, fcY);
        fracOffset(rotation, X, Y, fpX, fpY);
        ox = (double)t.g[rotation][rr][cc][1] + fcX - fpX;
        oy = (double)t.g[rotation][rr][cc][0] + fcY - fpY;
        if (col != cc || row != rr) {
            double dx = (double)(col - cc) * 32.0, dy = (double)(row - rr) * 32.0;
            double a = kScale;
            ox += a * (cosA * dx - sinA * dy);
            oy += kSquash * a * (sinA * dx + cosA * dy);
        }
    }

    // Double-precision detailed screen position using the table when available.
    inline void projectPoint(double camX, double camY, int X, int Y, double &sx, double &sy) const {
        const ProjectionTable &t = projectionTable();
        if (t.loaded) {
            int CX = (int)std::lround(camX), CY = (int)std::lround(camY);
            double ox = 0.0, oy = 0.0;
            tablePoint(CX, CY, X, Y, ox, oy);
            sx = kCenterX + zoom * ox;
            sy = kCenterY + zoom * oy;
            return;
        }
        double dx = (double)X - camX, dy = (double)Y - camY;
        sx = kCenterX + zoom * kScale * (dx * cosA - dy * sinA);
        sy = kCenterY + zoom * kSquash * kScale * (dx * sinA + dy * cosA);
    }

    // Camera is the world point shown at the view centre.
    inline void worldToScreen(double camX, double camY, double wx, double wy, int &sx, int &sy) const {
        const ProjectionTable &t = projectionTable();
        if (t.loaded) {
            int X = (int)std::lround(wx), Y = (int)std::lround(wy);
            double fx = 0.0, fy = 0.0;
            projectPoint(camX, camY, X, Y, fx, fy);
            sx = (int)std::lround(fx);
            sy = (int)std::lround(fy);
            return;
        }
        double dx = wx - camX, dy = wy - camY;
        double px = zoom * kScale * (dx * cosA - dy * sinA);
        double py = zoom * kSquash * kScale * (dx * sinA + dy * cosA);
        sx = (int)std::lround(kCenterX + px);
        sy = (int)std::lround(kCenterY + py);
    }

    inline void screenToWorld(double camX, double camY, double sx, double sy, double &wx, double &wy) const {
        double u = (sx - kCenterX) / (zoom * kScale);
        double v = (sy - kCenterY) / (zoom * kSquash * kScale);
        wx = camX + u * cosA + v * sinA;
        wy = camY - u * sinA + v * cosA;
    }
};

} // namespace r4
