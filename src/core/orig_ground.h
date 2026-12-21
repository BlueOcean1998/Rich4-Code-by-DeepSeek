#pragma once
// M1.48: original ground rendering (Rich4.exe fcn_0040829d cell loop,
// fcn_004557a1 quad fill, fcn_0045596a edge scan converter).
// Integer 16.16 fixed point; order table 0x473610; projection table 0x46ccf0.
#include "ground.h"
#include "projection.h"

#include <cmath>
#include <cstdint>

namespace r4 {

namespace orig_ground_detail {

struct ScanState {
    int32_t minX[480], maxX[480];
    int32_t uL[480], vL[480], uR[480], vR[480];
    int32_t minY;
    int32_t clipX0, clipY0, clipX1, clipY1; // [x0,x1) x [y0,y1)
    int32_t minXSentinel = (int32_t)0x7fff0000;
};

// fcn_0045596a: add one quad edge (corners packed (x<<16)|y, UV start/end
// packed (u<<16)|v, delta packed (du<<16)|dv) to the per-scanline edge arrays.
inline void addEdge(ScanState &s, int32_t uvStart, int32_t uvEnd, int32_t cA, int32_t cB, int32_t delta) {
    int16_t yA = (int16_t)(cA & 0xffff), yB = (int16_t)(cB & 0xffff);
    const int sdy = (int)yB - (int)yA; // original bp (signed); negative when reversed
    if (sdy == 0) return;
    const bool reversed = sdy < 0;
    if (reversed) {
        int32_t t = cA; cA = cB; cB = t;
        uvStart = uvEnd;
    }
    yA = (int16_t)(cA & 0xffff);
    yB = (int16_t)(cB & 0xffff);
    if ((int)yB <= s.clipY0) return;
    if ((int)yA >= s.clipY1) return;
    if ((int)yA < s.minY) {
        int ax = yA;
        if (ax < s.clipY0) ax = s.clipY0;
        s.minY = ax;
    }
    int32_t u = uvStart & (int32_t)0xffff0000;
    int32_t v = (int32_t)((uint32_t)uvStart << 16);
    const int32_t dyAbs = reversed ? -sdy : sdy;
    // Original divides by the signed y difference (negative for reversed edges);
    // this flips the sign of the slopes for upward edges.
    int32_t du = (delta & (int32_t)0xffff0000) / sdy;
    u = (u & (int32_t)0xffff0000) | ((du < 0) ? 0xffffu : 0u);
    int32_t dv = ((int32_t)((uint32_t)(delta & 0xffff) << 16)) / sdy;
    v = (v & (int32_t)0xffff0000) | ((dv < 0) ? 0xffffu : 0u);
    int32_t x = cA & (int32_t)0xffff0000;
    int32_t xEnd = cB & (int32_t)0xffff0000;
    // fcn_0045596a negates ebp (the y difference) after the signed du/dv
    // divisions, so the x slope is divided by the positive |dy|.
    int32_t dx = (xEnd - x) / dyAbs;
    int32_t ys = yA;
    int32_t height = dyAbs;
    if ((int)ys < s.clipY0) {
        int shift = s.clipY0 - (int)ys;
        height -= shift;
        x += shift * dx;
        u += shift * du;
        v += shift * dv;
        ys = s.clipY0;
    }
    if ((int)yB > s.clipY1) {
        int cut = (int)yB - s.clipY1;
        height -= cut;
    }
    if (height <= 0) return;
    if (ys < 0 || ys + height > 480) {
        // Clip defensively (original relies on the 0..480 window).
        if (ys < 0) { int sh = -ys; height -= sh; x += sh * dx; u += sh * du; v += sh * dv; ys = 0; }
        if (ys + height > 480) height = 480 - ys;
        if (height <= 0) return;
    }
    if (!reversed) {
        // dy > 0: right-hand arrays (0x487ff0 / 0x488770)
        for (int k = 0; k < height; ++k) {
            int y = ys + k;
            if (x < s.minX[y]) { s.minX[y] = x; s.uR[y] = u; s.vR[y] = v; }
            if (x > s.maxX[y]) { s.maxX[y] = x; s.uR[y] = u; s.vR[y] = v; }
            x += dx; u += du; v += dv;
        }
    } else {
        // dy < 0 (swapped): left-hand arrays (0x4870f0 / 0x487870)
        for (int k = 0; k < height; ++k) {
            int y = ys + k;
            if (x < s.minX[y]) { s.minX[y] = x; s.uL[y] = u; s.vL[y] = v; }
            if (x > s.maxX[y]) { s.maxX[y] = x; s.uL[y] = u; s.vL[y] = v; }
            x += dx; u += du; v += dv;
        }
    }
}

} // namespace orig_ground_detail

// Render the whole ground as the original does (M1.51: any zoom level; the
// zoom is the remake's own feature and simply scales the projected corners
// around the original view centre (220,260); at zoom 1.0 the result is
// exactly the M1.48 output):
// for every rotation order-table entry (cellCol,cellRow) build the 4 projected
// corners from the G table + camera fraction, rasterise the textured quad
// (32x32 tile, wrap) into fb (0xFFRRGGBB) clipped to [clipX0,clipX1) x [clipY0,clipY1).
// For zoom >= 1.0 the original 304-cell order table covers the view.  For
// zoom < 1.0 the view shows more than the 29x29 table window and more than the
// order table, so every map cell is enumerated and tablePoint()'s affine
// extrapolation is used for cells outside the table window.
inline void renderOriginalGround(uint32_t *fb, int fbW, int fbH, const Ground &ground,
                                 int rotation, int camXi, int camYi, int fracX, int fracY,
                                 int clipX0, int clipY0, int clipX1, int clipY1, double zoom = 1.0) {
    const ProjectionTable &t = projectionTable();
    if (!t.loaded || !fb || ground.width <= 0 || ground.height <= 0) return;
    (void)fracX;
    (void)fracY;
    const int rot = ((rotation % 8) + 8) % 8;
    const int cellCols = ground.width / 32, cellRows = ground.height / 32;
    const int camCellX = camXi >> 5, camCellY = camYi >> 5;
    const bool unscaled = (zoom == 1.0);
    Projection proj;
    proj.setRotation(rot);
    proj.zoom = zoom;

    orig_ground_detail::ScanState s;
    s.clipX0 = clipX0; s.clipX1 = clipX1; s.clipY0 = clipY0; s.clipY1 = clipY1;

    // Screen position (16.16 fixed x, integer y) of world point (X,Y);
    // tablePoint adds the camera fraction (cell corners are multiples of 32 so
    // their own fraction is zero).
    auto corner = [&](int X, int Y) -> int32_t {
        double ox = 0.0, oy = 0.0;
        proj.tablePoint(camXi, camYi, X, Y, ox, oy);
        if (unscaled) {
            const int x = (int)(220.0 + ox), y = (int)(260.0 + oy);
            return (int32_t)(((uint32_t)(x & 0xffff) << 16) | (uint32_t)(y & 0xffff));
        }
        const double fx = 220.0 + zoom * ox;
        const double fy = 260.0 + zoom * oy;
        const int32_t x16 = (int32_t)std::lround(fx * 65536.0);
        const int32_t yInt = (int32_t)std::lround(fy);
        return (int32_t)(((uint32_t)x16 & 0xffff0000u) | ((uint32_t)yInt & 0xffffu));
    };

    auto drawCell = [&](int col, int row) {
        const int32_t c0 = corner(col * 32, row * 32);
        const int32_t c1 = corner((col + 1) * 32, row * 32);
        const int32_t c2 = corner((col + 1) * 32, (row + 1) * 32);
        const int32_t c3 = corner(col * 32, (row + 1) * 32);
        const int y0 = (int)(int16_t)(c0 & 0xffff), y1 = (int)(int16_t)(c1 & 0xffff);
        const int y2 = (int)(int16_t)(c2 & 0xffff), y3 = (int)(int16_t)(c3 & 0xffff);
        int yLo = std::min(std::min(y0, y1), std::min(y2, y3));
        int yHi = std::max(std::max(y0, y1), std::max(y2, y3));
        yLo = std::max(yLo, clipY0);
        yHi = std::min(yHi, std::min(clipY1, 480) - 1);
        if (yLo > yHi) return;
        for (int y = yLo; y <= yHi; ++y) {
            s.minX[y] = s.minXSentinel;
            s.maxX[y] = (int32_t)0x80000000;
        }
        s.minY = 0x7fff;
        orig_ground_detail::addEdge(s, 0x000000, 0x1f0000, c0, c1, 0x200000);
        orig_ground_detail::addEdge(s, 0x1f0000, 0x1f001f, c1, c2, 0x000020);
        orig_ground_detail::addEdge(s, 0x1f001f, 0x00001f, c2, c3, 0xffe00000);
        orig_ground_detail::addEdge(s, 0x00001f, 0x000000, c3, c0, 0x0000ffe0);
        if (s.minY == 0x7fff) return;
        const uint32_t *tileBase = &ground.px[(size_t)(row * 32) * ground.width + col * 32];
        int y = s.minY;
        for (; y <= yHi && y < 480; ++y) {
            int32_t mn = s.minX[y], mx = s.maxX[y];
            if (mn == s.minXSentinel) break;
            s.minX[y] = s.minXSentinel;
            s.maxX[y] = (int32_t)0x80000000;
            int xL = mn >> 16, xR = mx >> 16;
            int width = xR - xL;
            if (width == 0) continue;
            if (xR <= clipX0) continue;
            if (xL >= clipX1) continue;
            int32_t uL = s.uL[y], vL = s.vL[y], uR = s.uR[y], vR = s.vR[y];
            int32_t du = (uR - uL) / width;
            int32_t dv = (vR - vL) / width;
            int count = width;
            int startX = xL;
            if (xL < clipX0) {
                int shift = clipX0 - xL;
                count -= shift;
                uL += shift * du;
                vL += shift * dv;
                startX = clipX0;
            }
            if (xR > clipX1) count -= (xR - clipX1);
            if (count <= 0) continue;
            if (startX < 0) { count += startX; uL += (-startX) * du; vL += (-startX) * dv; startX = 0; }
            if (startX + count > fbW) count = fbW - startX;
            if (count <= 0) continue;
            uint32_t *dst = fb + (size_t)y * fbW + startX;
            int32_t u = uL, v = vL;
            for (int i = 0; i < count; ++i) {
                int ix = (int)(((uint32_t)u >> 16) & 31u);
                int iy = (int)(((uint32_t)v >> 16) & 31u);
                dst[i] = tileBase[(size_t)iy * ground.width + ix];
                u += du;
                v += dv;
            }
        }
    };

    if (zoom >= 1.0) {
        for (int k = 0; k < 304; ++k) {
            const int drow = t.order[rot][k][0];
            if (drow == -128) break;
            const int dcol = t.order[rot][k][1];
            const int col = camCellX + dcol, row = camCellY + drow;
            if (col < 0 || col >= cellCols || row < 0 || row >= cellRows) continue;
            drawCell(col, row);
        }
    } else {
        for (int row = 0; row < cellRows; ++row)
            for (int col = 0; col < cellCols; ++col)
                drawCell(col, row);
    }
}

} // namespace r4
