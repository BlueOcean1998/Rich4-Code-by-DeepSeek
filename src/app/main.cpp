// Rich4 reconstuction - milestone 0.1: board viewer.
// Opens the original game archives and renders the board (ground, map sprites,
// UI panels) with a rotatable / zoomable / pannable view.
#define SDL_MAIN_HANDLED
#include <SDL.h>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <mmsystem.h>
#endif
#include <cmath>
#include <cstdio>
#include <ctime>

#include "core/assets.h"
#include "core/audio.h"
#include "core/cutscene.h"
#include "core/fsutil.h"
#include "core/gfx.h"
#include "core/ground.h"
#include "core/mapdata.h"
#include "core/orig_ground.h"
#include "core/png.h"
#include "core/projection.h"
#include "core/text.h"
#include "game/board.h"
#include "game/holidays.h"
#include "game/minigame.h"
#include "game/slotmachine.h"
#include "helpdata.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace r4;

static constexpr int kScreenW = 640, kScreenH = 480;
static constexpr int kViewX = 0, kViewY = 40, kViewW = 440, kViewH = 440;

static void prepareConsoleWindow() {
#ifdef _WIN32
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (hIn && hIn != INVALID_HANDLE_VALUE) {
        DWORD mode = 0;
        if (GetConsoleMode(hIn, &mode))
            SetConsoleMode(hIn, (mode & ~ENABLE_QUICK_EDIT_MODE) | ENABLE_EXTENDED_FLAGS);
    }
    HWND con = GetConsoleWindow();
    if (con) {
        DWORD pids[4] = {};
        DWORD n = GetConsoleProcessList(pids, 4);
        if (n == 1) ShowWindow(con, SW_HIDE); // 双击启动时隐藏开发控制台；脚本/终端共享控制台时保留
    }
#endif
}

// M2.93：原版窗口使用游戏目录内的 Rich4.ico（32×32）；用 Win32 解码 ICO 后交给 SDL。
#ifdef _WIN32
static bool setWindowIconFromIco(SDL_Window *win, const std::string &path) {
    int wlen = MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, nullptr, 0);
    if (wlen <= 0) return false;
    std::wstring wpath((size_t)wlen, L'\0');
    if (MultiByteToWideChar(CP_UTF8, 0, path.c_str(), -1, wpath.data(), wlen) <= 0) return false;
    HICON icon = (HICON)LoadImageW(nullptr, wpath.c_str(), IMAGE_ICON, 0, 0, LR_LOADFROMFILE);
    if (!icon) return false;
    ICONINFO ii{};
    if (!GetIconInfo(icon, &ii)) {
        DestroyIcon(icon);
        return false;
    }
    BITMAP bm{};
    if (!ii.hbmColor || GetObject(ii.hbmColor, sizeof(bm), &bm) == 0) {
        if (ii.hbmColor) DeleteObject(ii.hbmColor);
        if (ii.hbmMask) DeleteObject(ii.hbmMask);
        DestroyIcon(icon);
        return false;
    }
    const int w = bm.bmWidth, h = bm.bmHeight;
    bool ok = false;
    if (w > 0 && h > 0) {
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        std::vector<uint32_t> pixels((size_t)w * (size_t)h);
        HDC dc = GetDC(nullptr);
        if (dc && GetDIBits(dc, ii.hbmColor, 0, (UINT)h, pixels.data(), &bmi, DIB_RGB_COLORS)) {
            bool anyAlpha = false;
            for (uint32_t px : pixels)
                if ((px >> 24) != 0) { anyAlpha = true; break; }
            if (!anyAlpha && ii.hbmMask) {
                // 部分 32bpp ICO 的颜色位图 alpha 为 0，透明度保存在 1bpp AND 掩码中（1=透明）。
                BITMAPINFO maskInfo{};
                maskInfo.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
                maskInfo.bmiHeader.biWidth = w;
                maskInfo.bmiHeader.biHeight = -h;
                maskInfo.bmiHeader.biPlanes = 1;
                maskInfo.bmiHeader.biBitCount = 1;
                maskInfo.bmiHeader.biCompression = BI_RGB;
                const size_t stride = (((size_t)w + 31) / 32) * 4;
                std::vector<uint8_t> mask(stride * (size_t)h, 0);
                if (GetDIBits(dc, ii.hbmMask, 0, (UINT)h, mask.data(), &maskInfo, DIB_RGB_COLORS)) {
                    for (int y = 0; y < h; ++y)
                        for (int x = 0; x < w; ++x) {
                            const bool transparent =
                                (mask[(size_t)y * stride + (size_t)(x / 8)] & (0x80u >> (x & 7))) != 0;
                            pixels[(size_t)y * (size_t)w + (size_t)x] =
                                (pixels[(size_t)y * (size_t)w + (size_t)x] & 0x00FFFFFFu) |
                                (transparent ? 0u : 0xFF000000u);
                        }
                }
            }
            SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormatFrom(
                pixels.data(), w, h, 32, w * 4, SDL_PIXELFORMAT_ARGB8888);
            if (surface) {
                SDL_SetWindowIcon(win, surface);
                SDL_FreeSurface(surface);
                ok = true;
            }
        }
        if (dc) ReleaseDC(nullptr, dc);
    }
    DeleteObject(ii.hbmColor);
    if (ii.hbmMask) DeleteObject(ii.hbmMask);
    DestroyIcon(icon);
    return ok;
}
#endif

// M3.34: default to the project's self-contained asset tree.  Search next to
// the executable, its parent (build\rich4.exe -> project\assets) and the
// current directory; --game-dir still overrides for legacy or custom roots.
static bool regularFileReadable(const std::string &path) {
    FILE *f = openFileUtf8(path, L"rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

static std::string defaultAssetRoot() {
    std::vector<std::string> roots;
#ifdef _WIN32
    wchar_t buf[MAX_PATH * 4];
    DWORD n = GetModuleFileNameW(nullptr, buf, (DWORD)(sizeof(buf) / sizeof(buf[0])));
    if (n > 0 && n < (DWORD)(sizeof(buf) / sizeof(buf[0]))) {
        std::wstring p(buf, n);
        const size_t slash = p.find_last_of(L"\\/");
        if (slash != std::wstring::npos) {
            std::wstring dir = p.substr(0, slash);
            char tmp[4096];
            int len = WideCharToMultiByte(CP_UTF8, 0, dir.c_str(), -1, tmp, (int)sizeof(tmp), nullptr, nullptr);
            if (len > 0) {
                std::string d(tmp, (size_t)len - 1);
                roots.push_back(d + "\\assets");
                roots.push_back(d + "\\..\\assets");
                roots.push_back(d + "\\..\\..\\assets");
            }
        }
    }
    n = GetCurrentDirectoryW((DWORD)(sizeof(buf) / sizeof(buf[0])), buf);
    if (n > 0 && n < (DWORD)(sizeof(buf) / sizeof(buf[0]))) {
        char tmp[4096];
        int len = WideCharToMultiByte(CP_UTF8, 0, buf, -1, tmp, (int)sizeof(tmp), nullptr, nullptr);
        if (len > 0) roots.push_back(std::string(tmp, (size_t)len - 1) + "\\assets");
    }
#endif
    for (const std::string &r : roots) {
        if (regularFileReadable(r + "\\archives\\data\\index.tsv")) return r;
    }
    if (!roots.empty()) return roots[0];
    std::error_code ec;
    std::filesystem::path cwd = std::filesystem::current_path(ec);
    return (cwd / "assets").string();
}

struct ViewState {
    int rot = 0;
    double zoom = 1.0; // M1.37: original default scale (was 0.45)
    double camX = 1152.0, camY = 1152.0;
};

struct Drawable {
    const Image *img = nullptr;
    int dx = 0, dy = 0;
    double scale = 1.0;
    uint32_t key = 0;
    int instance = 0;
    int infoId = 0; // M1.53: 地图点选资讯 ID（0 = 不参与）
    bool ice = false; // 冬眠卡：原版把精灵调色板转成冰蓝灰（08 §3.6）
};

static void addSprite(std::vector<Drawable> &out, Assets &assets, const Projection &proj, double camX, double camY,
                      Archive a, int res, int frame, double wx, double wy, uint32_t layer, int32_t ownerRgb,
                      int instance = 0, int infoId = 0, double screenOffX = 0, double screenOffY = 0,
                      bool ice = false, bool sortByScreen = false) {
    const MkfArchive &ar = assets.archive(a);
    if (res < 0 || res >= ar.resourceCount()) return;
    const Image *img = assets.frame(a, res, frame, ownerRgb);
    if (!img) return;
    const SpriteFrame *fi = assets.frameInfo(a, res, frame);
    if (!fi) return;
    const double sc = proj.zoom;
    int sx, sy;
    proj.worldToScreen(camX, camY, wx, wy, sx, sy);
    // 08 §3.5：附着物偏移表是屏幕像素偏移（不是世界坐标偏移），必须投影后再加。
    sx += (int)std::lround(screenOffX * sc);
    sy += (int)std::lround(screenOffY * sc);
    int dw = (int)std::lround(img->w * sc), dh = (int)std::lround(img->h * sc);
    // Cull generously around the view.
    if (sx < kViewX - dw - 64 || sx > kViewX + kViewW + dw + 64 || sy < kViewY - dh - 64 ||
        sy > kViewY + kViewH + dh + 64)
        return;
    Drawable d;
    d.img = img;
    d.dx = sx - (int)std::lround(fi->anchorX * sc);
    d.dy = sy - (int)std::lround(fi->anchorY * sc);
    d.scale = sc;
    // Draw order: ((int)Y << 4 & 0xFFF0) | layer. (int)Y&0x3FF == Y>>4 & 0x3FF via world Y>>4... original uses Y pixel integer.
    // 08 §3.5：附着在玩家身上的神明/炸弹按“屏幕 y（含偏移）”排序，而不是世界 y，
    // 否则旋转镜头后神明会被固定在角色身后一层，出现穿插层级错误。
    int yi = sortByScreen ? sy : (int)std::floor(wy);
    d.key = (uint32_t)((((yi & 0x3FF) << 4) & 0xFFF0) | (layer & 0xF));
    d.instance = instance;
    d.infoId = infoId;
    d.ice = ice;
    out.push_back(d);
}

// 08-sprites-and-board-rendering.md §3.6：冬眠（+54 ≠ 0）时把当前精灵调色板换为
// 冰蓝灰——灰度 (R+G+B+0x28)>>2 写入 R、G，B 固定为最大值，保留透明像素。
static uint32_t frostPixel(uint32_t c) {
    if ((c >> 24) == 0) return c;
    const uint32_t r = (c >> 16) & 255u;
    const uint32_t g = (c >> 8) & 255u;
    const uint32_t b = c & 255u;
    uint32_t gray = (r + g + b + 0x28u) >> 2;
    if (gray > 255u) gray = 255u;
    return (c & 0xFF000000u) | (gray << 16) | (gray << 8) | 0xFFu;
}

static void blitDrawable(Framebuffer &fb, const Drawable &d, Rect clip) {
    if (!d.ice) {
        fb.blitScaled(*d.img, d.dx, d.dy, d.scale, clip);
        return;
    }
    Image frozen = *d.img;
    for (uint32_t &c : frozen.px) c = frostPixel(c);
    fb.blitScaled(frozen, d.dx, d.dy, d.scale, clip);
}

// Return the pickable instance under logical screen point (lx,ly) for the active target tool;
// also reports the instance's world position. 0 = nothing within reach.
static bool instancePos(const Game &game, const MapData &map, int inst, double &x, double &y) {
    if (inst >= 2001 && inst < 4000) {
        int idx = inst - 2000;
        if (idx < 1 || idx >= (int)game.lands().size()) return false;
        x = game.lands()[(size_t)idx].x;
        y = game.lands()[(size_t)idx].y;
        return true;
    }
    if (inst >= 4001 && inst < 6000) {
        int idx = inst - 4000;
        if (idx < 1 || idx >= (int)game.facilities().size()) return false;
        x = game.facilities()[(size_t)idx].x;
        y = game.facilities()[(size_t)idx].y;
        return true;
    }
    if (inst >= 0x8000 && (inst & 0xff) != 0) {
        int k = 0;
        while (k < 8 && !(inst & (1 << k))) ++k;
        if (k >= game.numPlayers()) return false;
        x = game.player(k).x;
        y = game.player(k).y;
        return true;
    }
    if (inst >= 0x8000) {
        int oi = ((inst & 0x7fff) >> 8) - 1;
        const auto &objs = game.objects();
        if (oi < 0 || oi >= (int)objs.size()) return false;
        const MapObject &o = objs[(size_t)oi];
        if (o.host >= 0 && o.host < game.numPlayers()) {
            x = game.player(o.host).x;
            y = game.player(o.host).y;
            return true;
        }
        if (o.node < 1 || o.node >= (int)map.nodes.size()) return false;
        x = map.nodes[(size_t)o.node].x;
        y = map.nodes[(size_t)o.node].y;
        return true;
    }
    if (inst >= 1 && inst < (int)map.nodes.size()) {
        x = map.nodes[(size_t)inst].x;
        y = map.nodes[(size_t)inst].y;
        return true;
    }
    return false;
}

static int pickInstanceAt(const Game &game, const MapData &map, const ViewState &st, const Projection &proj,
                          double lx, double ly, double &wx, double &wy) {
    if (!game.pickActive()) return 0;
    double bestD = 30.0, bestX = 0, bestY = 0;
    int bestInst = 0;
    for (int inst : game.pickCandidates()) {
        double x = 0, y = 0;
        if (!instancePos(game, map, inst, x, y)) continue;
        int sx = 0, sy = 0;
        proj.worldToScreen(st.camX, st.camY, x, y, sx, sy);
        if (sx < kViewX || sx >= kViewX + kViewW || sy < kViewY || sy >= kViewY + kViewH) continue;
        double d = std::hypot((double)sx - lx, (double)sy - ly);
        if (d < bestD) {
            bestD = d;
            bestInst = inst;
            bestX = x;
            bestY = y;
        }
    }
    if (bestInst) {
        wx = bestX;
        wy = bestY;
    }
    return bestInst;
}

// M1.55：地图点选器的边缘自动卷动（原版 fcn_00445e4d：鼠标移入视图边缘 → SetTimer(50ms)，
// 首拍速度 8+4=12、每拍 +4 至上限 64；方向表 0x4751b0 为 16.16 的 8 向向量并叠加当前旋转；
// 相机夹 220..2084。计时期间忽略点击/右键（WM_202/WM_205 先判断计时器）。
static int gPickEdgeDir = 0;      // 0 无，1 上，2 左，3 下，4 右
static int gPickScrollSpeed = 8;
static bool gPickScrollActive = false;
static bool gPickPrevActive = false;
static double gPickScrollAcc = 0.0;

static int pickEdgeDirAt(float lx, float ly) {
    // 原版 loc_0044609b 判定顺序与条件：x == 0 → 左；x >= 440 → 右；y <= 40 → 上；y == 479 → 下
    if (lx == 0.0f) return 2;
    if (lx >= 440.0f) return 4;
    if (ly <= 40.0f) return 1;
    if (ly == 479.0f) return 3;
    return 0;
}
static void pickEdgeUpdate(int dir) {
    if (dir != 0) {
        if (!gPickScrollActive) {
            gPickScrollActive = true;
            gPickEdgeDir = dir;
            gPickScrollSpeed = 8;
            gPickScrollAcc = 0.0;
        }
    } else if (gPickScrollActive) {
        gPickScrollActive = false;
        gPickEdgeDir = 0;
        gPickScrollSpeed = 8;
        gPickScrollAcc = 0.0;
    }
}
static void pickScrollTick(ViewState &st) {
    if (!gPickScrollActive || gPickEdgeDir == 0) return;
    if (gPickScrollSpeed <= 64) gPickScrollSpeed += 4; // 首拍即 12，上限 64
    static const int32_t kDir[8][2] = {{0, -65536}, {-46341, -46341}, {-65536, 0}, {-46341, 46341},
                                       {0, 65536},  {46341, 46341},   {65536, 0},  {46341, -46341}};
    const int idx = ((gPickEdgeDir * 2 + st.rot) - 2) & 7;
    auto ashift16 = [](int64_t v) -> int { return v >= 0 ? (int)(v >> 16) : -(int)((-v + 65535) >> 16); };
    st.camX += ashift16((int64_t)gPickScrollSpeed * kDir[idx][0]);
    st.camY += ashift16((int64_t)gPickScrollSpeed * kDir[idx][1]);
    st.camX = std::clamp(st.camX, 220.0, 2084.0);
    st.camY = std::clamp(st.camY, 220.0, 2084.0);
}
static void pickScrollAdvance(ViewState &st, double dt) {
    if (!gPickScrollActive) return;
    gPickScrollAcc += dt;
    while (gPickScrollAcc >= 0.05) {
        gPickScrollAcc -= 0.05;
        pickScrollTick(st);
    }
}
static void pickScrollReset() {
    gPickScrollActive = false;
    gPickEdgeDir = 0;
    gPickScrollSpeed = 8;
    gPickScrollAcc = 0.0;
}

// M1.56：原版软件鼠标指针（Data#0 43 帧光标图集，原版 fcn_004020fa/004021f8/00402250）
// 帧：41 常态箭头(0x29)、42 忙(0x2a)、5 不可(X)、11 目标准星；边缘卷动方向 34/40/38/36（上/左/下/右）。
static std::string cursorTestArg; // --cursor-test <x,y>:<shape>
static std::string cursorPickArg; // --cursor-pick <x,y>：按点选上下文推导光标形状（测试）
static std::string cursorWindowArg; // --cursor-window-test bank[:0|1]|lottery（测试）
static std::string cursorStockCardArg; // --cursor-stockcard-test <ms>（测试）
static bool gStockCardCursorWas = false;
static unsigned long gStockCardCursorBase = 0;
static int cursorShapeForEdgeDir(int dir) {
    switch (dir) {
    case 1: return 34;
    case 2: return 40;
    case 3: return 38;
    case 4: return 36;
    default: return 41;
    }
}
// M1.61：小游戏光标按原版（13-mini-games §1.3/§1.5）：企鹅玩中帧 42、气球玩中帧 9..11（25ms/帧）、
// 喜从天降不改；进入游戏前/结束阶段恢复箭头 41。
static int minigameCursorShape(const MiniGame &mg, unsigned long elapsedMs) {
    if (!mg.active() || mg.debugStage() != 2) return 41;
    if (mg.kind() == 6) return 42;
    if (mg.kind() == 7) return 9 + (int)((elapsedMs / 25UL) % 3UL);
    return 41;
}
// M1.63：紅卡/黑卡选股窗口光标动画（原版 fcn_00444f25 / fcn_0044503f）：
// fcn_004021f8(0x0c, 15, 10) → Data#0 帧 12..26，每 10 tick（50ms）一帧循环；选完恢复箭头 41（0x29,1,0）。
static int stockCardCursorShape(unsigned long elapsedMs) {
    return 12 + (int)((elapsedMs / 50UL) % 15UL);
}
// M3.06：喜从天降原版鼠标甩动跳边（rich4_small_games.asm fcn_00413248）。
// 每个 50ms 逻辑拍比较“上次记录 x - 当前 x”：>8（向左甩）→光标移到 0 并记为 0；
// <-8（向右甩）→光标移到 639 并记为 639；未触发跳边时记录值不变。
static int giftMouseWarpTarget(int storedX, int cursorX) {
    const int d = storedX - cursorX;
    if (d > 8) return 0;
    if (d < -8) return 639;
    return -1;
}
static void drawSoftwareCursor(Framebuffer &fb, Assets &assets, int mx, int my, int shape) {
    const Image *img = assets.frame(Archive::Data, 0, shape);
    const SpriteFrame *fi = assets.frameInfo(Archive::Data, 0, shape);
    if (!img || !fi) return;
    fb.blit(*img, mx - (int)fi->anchorX, my - (int)fi->anchorY);
}

// M1.57：点选有效目标的光标形状由点选上下文推导（原版 fcn_00446ae8 flags 高 2 字节 XOR）：
// 卡/道具目标 0x0e0cxxxx→2；路障 0x1→0；地雷 0x10001→1；定時炸彈 0x20001→2；飛彈 0x300c0→3；
// 核子飛彈 0x400c0→4；機器工人 0x2090006→11；傳送機源 0x1200036→33、目的地 0x209xxxx→11；建设选地→11。
static int cursorShapeForPick(const Game &game) {
    if (game.pickCard() != 0) {
        // 搶奪卡選目標不使用定時炸彈游標，改為一般目標十字游標
        if (game.pickCard() == 13) return 11;
        return 2;
    }
    if (game.pickStage() > 0) return 11;
    switch (game.pickTool()) {
    case 2: return 0;   // 路障
    case 3: return 1;   // 地雷
    case 4: return 2;   // 定時炸彈
    case 7: return 3;   // 飛彈
    case 11: return 33; // 傳送機源选择（0x1200036 → 33）
    case 13: return 4;  // 核子飛彈
    default: return 11; // 機器工人 / 建设服务选地 / 其他
    }
}

// M1.62：其余原版窗口光标（Data#0）：ATM 窗口 fcn_00436ef8 可贷款时手形 27（原版 +0x3c==0）；
// 乐透选号窗口 fcn_0042f7fc 红笔 28。返回 0 表示不覆盖默认箭头 41。
static int windowCursorShapeFor(int askKind, bool bankStopDays) {
    if (askKind == (int)Game::AskKind::BankAtm) return bankStopDays ? 0 : 27;
    if (askKind == (int)Game::AskKind::Lottery) return 28;
    return 0;
}

// M3.18：银行大厅按钮有效性（09 §7.7）：暂停放款时不能申请贷款，没有贷款时不能还款。
static bool bankLobbyLoanAllowed(const PlayerState &p) { return p.bankStopDays == 0; }
static bool bankLobbyRepayAllowed(const PlayerState &p) { return p.loan > 0; }

// M1.67：原版拍卖 7 按钮命中（rich4_ui_auction.asm loc_0043bb86）：
// 0=PASS, 1..5=+100/+500/+1000/+5000/+10000, 6=Give up；
// x∈[363,450)，中心 y 表 0x475b84 = {133,181,229,277,325,373,421}，半高 19。
static int auctionButtonAt(double lx, double ly) {
    static const int cy[7] = {133, 181, 229, 277, 325, 373, 421};
    if (lx < 363 || lx >= 450) return -1;
    for (int k = 0; k < 7; ++k)
        if (ly >= cy[k] - 19 && ly < cy[k] + 19) return k;
    return -1;
}

// --- text helpers (ink based positioning: textImage has a 2px transparent pad) ---
static void drawTextLeft(Framebuffer &fb, const std::string &s, int px, uint32_t rgb, int x, int y, bool bold = false,
                         int spacing = 0) {
    const Image &t = textImage(s, px, rgb, bold, spacing);
    fb.blitBlend(t, x - 2, y - 2);
}

static void drawTextRight(Framebuffer &fb, const std::string &s, int px, uint32_t rgb, int xRight, int yTop,
                          bool bold = false, int spacing = 0) {
    const Image &t = textImage(s, px, rgb, bold, spacing);
    fb.blitBlend(t, xRight - (t.w - 2), yTop - 2);
}

// Centers the text ink box on (cx, cy); with topAnchored the ink top is at cy.
static void drawTextCentered(Framebuffer &fb, const std::string &s, int px, uint32_t rgb, int cx, int cy,
                             bool bold = false, int spacing = 0, bool topAnchored = false) {
    const Image &t = textImage(s, px, rgb, bold, spacing);
    int x = cx - t.w / 2;
    int y = topAnchored ? cy - 2 : cy - t.h / 2;
    fb.blitBlend(t, x, y);
}

// 描边居中文字（09 §3.2 flags 6：节假日/星期日的红字带 0x101010 描边，平时白描边）。
static void drawTextCenteredOutlined(Framebuffer &fb, const std::string &s, int px, uint32_t rgb, uint32_t outline,
                                     int cx, int cy, bool bold = false) {
    const Image &t = textImage(s, px, rgb, bold, 0);
    const Image &o = textImage(s, px, outline, bold, 0);
    const int x = cx - t.w / 2;
    const int y = cy - t.h / 2;
    static const int dx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static const int dy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};
    for (int k = 0; k < 8; ++k) fb.blitBlend(o, x + dx[k], y + dy[k]);
    fb.blitBlend(t, x, y);
}

static void drawTextBlock(Framebuffer &fb, const std::string &text, int px, uint32_t rgb, uint32_t shadow, int cx,
                          int cy, bool bold) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        if (nl == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    int lineH = 0;
    std::vector<const Image *> imgs, shadows;
    for (const auto &ln : lines) {
        const Image &t = textImage(ln, px, rgb, bold, 0);
        const Image &s = textImage(ln, px, shadow, bold, 0);
        imgs.push_back(&t);
        shadows.push_back(&s);
        lineH = std::max(lineH, t.h - 4);
    }
    lineH += 2;
    int totalH = lineH * (int)lines.size() - 2;
    int y = cy - totalH / 2;
    for (size_t i = 0; i < lines.size(); ++i) {
        const Image &t = *imgs[i];
        int x = cx - t.w / 2;
        fb.blitBlend(*shadows[i], x + 1, y - 1);
        fb.blitBlend(t, x, y - 2);
        y += lineH;
    }
}

// 左上对齐的多行文字（原版 _rich4_draw_text 在命运卡正文处使用 flags=0 左对齐）。
static void drawTextTopLeft(Framebuffer &fb, const std::string &text, int px, uint32_t rgb, uint32_t shadow, int x,
                            int y) {
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        const std::string line = text.substr(start, nl == std::string::npos ? std::string::npos : nl - start);
        const Image &t = textImage(line, px, rgb, false, 0);
        const Image &sh = textImage(line, px, shadow, false, 0);
        fb.blitBlend(sh, x + 1, y - 1);
        fb.blitBlend(t, x, y - 2);
        if (nl == std::string::npos) break;
        y += t.h + 2;
        start = nl + 1;
    }
}

// 多行文字按行居中（行距 = px + gap），用于乐透开奖气泡/爆炸文字。
static void drawLinesCentered(Framebuffer &fb, const std::string &text, int px, uint32_t rgb, int cx, int cy,
                              int gap = 4, bool bold = false) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        if (nl == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    const int lineH = px + gap;
    const int total = lineH * (int)lines.size();
    int y = cy - total / 2 + lineH / 2;
    for (const auto &ln : lines) {
        if (!ln.empty()) drawTextCentered(fb, ln, px, rgb, cx, y, bold);
        y += lineH;
    }
}

// --- 财神/穷神拉霸界面（M0.28，06 §5.7）---
struct SlotUiState {
    bool active = false;
    bool human = false;
    bool big = false;
    int god = 0;
    int waitFrames = 0;
    bool pulled = false;
    int pull = 39;
    int frame = 0;
    int fakePos[4] = {0, 0, 0, 0};
    Uint64 lastMs = 0;
    std::string infoText;
    SlotRun run;
};

static void slotBlitAnchored(Framebuffer &fb, Assets &assets, Archive a, int res, int frame, double x, double y) {
    const Image *img = assets.frame(a, res, frame);
    const SpriteFrame *fi = assets.frameInfo(a, res, frame);
    if (img && fi) fb.blit(*img, (int)std::lround(x) - fi->anchorX, (int)std::lround(y) - fi->anchorY);
}

static void blitFrameSubAnchored(Framebuffer &fb, Assets &assets, Archive a, int res, int frame,
                                 double x, double y, int sx, int sy, int w, int h) {
    const Image *img = assets.frame(a, res, frame);
    const SpriteFrame *fi = assets.frameInfo(a, res, frame);
    if (img && fi)
        fb.blitPart(*img, (int)std::lround(x) - fi->anchorX, (int)std::lround(y) - fi->anchorY, sx, sy, w, h);
}

// M1.84：拍卖师/礼仪小姐脸部补丁动画（rich4.asm fcn_0043a2dd WM_TIMER 77358-77748）。
// 原版字节 [0x48c4ae]：低 4 位阶段 0/1/2；位 4-5 = 拍卖师小补丁序号；位 6-7 = 礼仪小姐小补丁序号。
// [0x48c4ad] 为说话/闲置脸部补丁的倒计数（100ms 一拍）。
struct AuctionFaceState {
    unsigned int rng = 1u;
    int phase = 0;
    int aIdx = 0;
    int hIdx = 0;
    int countdown = 0;
    int patchA = -1;   // 0..3 = {26,27,26,裁剪帧25}
    int patchH = -1;   // 0..3 = {18,19,18,裁剪帧17}
    int facePatch = 0; // 1=帧28,2=帧29,3=帧22,4=帧23
    double acc = 0.0;
    unsigned int nextRand() {
        rng = rng * 0x41C64E6Du + 0x3039u;
        return (rng >> 16) & 0x7FFFu;
    }
    void reset() { *this = AuctionFaceState(); }
    void tick(bool speechActive, bool speaking) {
        if (phase == 0) {
            const int t = (int)(nextRand() >> 10);
            if (t == 0) phase = 1;
            else if (t == 1) phase = 2;
        } else if (phase == 1) {
            // 原版 77387：说话中不处理阶段 1（拍卖师小补丁）
            if (!speaking) {
                patchA = aIdx;
                if (++aIdx >= 4) { aIdx = 0; phase = 0; }
            }
        } else if (phase == 2) {
            patchH = hIdx;
            if (++hIdx >= 4) { hIdx = 0; phase = 0; }
        }
        if (!(speechActive || countdown != 0)) return;
        if (countdown != 0) {
            if (--countdown == 0) facePatch = speaking ? 3 : 1; // 说话=帧22，非说话=帧28
        } else if ((int)(nextRand() >> 11) < 4) {
            facePatch = speaking ? 4 : 2; // 说话=帧23，非说话=帧29
            countdown = (int)(nextRand() & 7u) + 1;
        }
    }
    void advance(double dt, bool speechActive, bool speaking) {
        acc += dt;
        while (acc >= 0.1) { acc -= 0.1; tick(speechActive, speaking); }
    }
};
static AuctionFaceState gAuctionFace;
// M1.97：原版拍賣師說話狀態 [0x48c4b0] 只在狀態 9（成交訊息，stage==1）置 1、狀態 10（恭喜訊息，stage==2）置 0，
// 與語音是否仍在播放無關（rich4.asm 77270/77327）。
static bool auctionSpeakingNow(const Game &game) {
    return game.auctionOpen() && !game.auctionRunning() && game.auctionResult() == 1 && game.auctionResultStage() == 1;
}
// 臉部補丁動畫的「訊息/語音顯示中」條件：原版 fcn_0044ef3b 檢查 [0x4762c4]（fcn_0044ecb6 顯示訊息期間 ~2s）
static bool auctionSpeechActiveNow(const Game &game) {
    return game.auctionSpeechTimer() > 0.0 || (game.auctionOpen() && !game.auctionRunning() && game.auctionResultStage() >= 1);
}
// M1.85：測試鉤子 --auction-speaking（強制說話狀態，供截圖/無頭驗證）
static bool gAuctionSpeakForced = false;

// 原版 fcn_00440706 的四段拉霸讯息（ref_004652a9/c1/d1/e7，Big5 原文以“...”结尾）。
static const char *slotTextForGod(int god) {
    switch (god) {
    case 1: return "小財神附身\n\n向所有對手收...";
    case 2: return "大財神附身\n\n送您...";
    case 5: return "小窮神附身\n\n付給每個人...";
    case 6: return "大窮神附身\n\n損失...";
    default: return "";
    }
}

static void renderSlotUi(Framebuffer &fb, Assets &assets, const SlotUiState &s) {
    if (!s.active) return;
    const int m = s.big ? 0 : 1; // 0 = 四轮 193x183, 1 = 三轮 156x183
    // 讯息框（Data#517.5 锚点 (220,140)）
    slotBlitAnchored(fb, assets, Archive::Data, 517, 5, 220, 140);
    const bool showResult = s.pulled && s.run.result >= 0 && s.frame >= s.run.result;
    const std::string txt = showResult ? (std::to_string(s.run.amount) + "\u5143") : s.infoText;
    drawTextBlock(fb, txt, 16, 0xF0F0F0, 0x101010, 220, 140, true);
    // 机身
    slotBlitAnchored(fb, assets, Archive::Panel, 67, m, 220, 320);
    // 转轮条：位置 2k = 数字 k 居中
    const int xsBig[4] = {145, 182, 219, 256};
    const int xsSmall[3] = {163, 200, 237};
    int pos[4] = {0, 0, 0, 0};
    if (s.pulled && !s.run.reels.empty()) {
        int idx = std::clamp(s.frame, 0, (int)s.run.reels.size() - 1);
        for (int r = 0; r < 4; ++r) pos[r] = s.run.reels[(size_t)idx][r];
    } else {
        for (int r = 0; r < 4; ++r) pos[r] = s.fakePos[r];
    }
    if (s.big) {
        for (int r = 0; r < 4; ++r) {
            const int fr = 4 + (pos[r] % 20);
            const SpriteFrame *fi = assets.frameInfo(Archive::Panel, 67, fr);
            if (fi) fb.fillRect(xsBig[r] - fi->anchorX, 320 - fi->anchorY, fi->width, fi->height, argb(0x000000));
            slotBlitAnchored(fb, assets, Archive::Panel, 67, fr, xsBig[r], 320);
        }
    } else {
        for (int r = 1; r < 4; ++r) {
            const int fr = 4 + (pos[r] % 20);
            const SpriteFrame *fi = assets.frameInfo(Archive::Panel, 67, fr);
            if (fi) fb.fillRect(xsSmall[r - 1] - fi->anchorX, 320 - fi->anchorY, fi->width, fi->height, argb(0x000000));
            slotBlitAnchored(fb, assets, Archive::Panel, 67, fr, xsSmall[r - 1], 320);
        }
    }
    // 拉杆：拉下时换 #67.3，到 leverUp 帧弹回
    const bool leverDown = s.pulled && s.run.leverUp >= 0 && s.frame < s.run.leverUp;
    slotBlitAnchored(fb, assets, Archive::Panel, 67, leverDown ? 3 : 2, s.big ? 317 : 298, 240);
}

// --- 转盘界面（M1.00，02 §4.4 / 09 §6.5）---
struct WheelRun {
    int kind = 0, start = 0, stop = 0;
    std::vector<int> cells;
    int result = -1, end = 0, cell = 0, value = 0;
};

static WheelRun runWheel(int kind, int start, int stop) {
    static const signed char cells[4][12] = {
        {1, -1, 0, -1, 1, -1, 2, -1, 3, -1, 2, -1},
        {-1, -1, 1, -1, -1, 4, -1, 3, -1, -1, 2, -1},
        {1, -1, 6, -1, 5, -1, 4, -1, 3, -1, 2, -1},
        {5, -1, 3, -1, 30, -1, 20, -1, 15, -1, 10, -1},
    };
    const int k = kind & 3;
    WheelRun r;
    r.kind = k;
    r.start = ((start % 12) + 12) % 12;
    r.stop = std::max(1, stop);
    int c = r.start, state = 1, last = 0, pace = 1, left = 3, held = 0;
    for (int f = 0;; ++f) {
        if (state == 1 && f >= r.stop) state = 2;
        if (state == 1) c = (c + 1) % 12;
        else if (state == 2) { state = 3; last = f; pace = 1; left = 3; }
        else if (state == 3) {
            if (f - last == pace) {
                c = (c + 1) % 12;
                last = f;
                if (--left == 0) { left = 3; ++pace; }
                if (pace >= 5 && cells[k][c] >= 0) { state = 5; r.result = f; held = 0; }
            }
        } else if (state == 5) {
            if (++held == 40) state = 6;
        }
        r.cells.push_back(c);
        if (state == 6) { r.end = f; r.cell = c; r.value = cells[k][c]; break; }
    }
    return r;
}

static std::string wheelLine(int kind, const std::string &name) {
    static const char *const tmpl[4] = {"%s\n\n送您出國旅遊...", "%s的旅館\n\n請進來休息...",
                                        "%s的購物中心\n\n您的消費倍數為...", "%s\n\n您的投保天數為..."};
    char buf[512];
    std::snprintf(buf, sizeof(buf), tmpl[kind & 3], name.c_str());
    return buf;
}

struct WheelUiState {
    bool active = false;
    int kind = 0;
    std::string name;
    int start = 0;
    int stop = 39;
    WheelRun run;
    int frame = 0;
    bool pressed = false;
    bool human = false;
    Uint64 lastMs = 0;
    int shotCell = -1; // 截图测试强制显示的格
    bool shotPressed = false;
};

static void renderWheelUi(Framebuffer &fb, Assets &assets, const WheelUiState &s) {
    if (!s.active) return;
    const int k = s.kind & 3;
    int cell = 0;
    if (s.shotCell >= 0) cell = s.shotCell;
    else if (!s.run.cells.empty()) cell = s.run.cells[(size_t)std::min(s.frame, s.run.end)];
    else cell = (s.start + s.frame + 1) % 12;
    cell = ((cell % 12) + 12) % 12;
    slotBlitAnchored(fb, assets, Archive::Data, 517, 5, 220, 140);
    drawTextBlock(fb, wheelLine(k, s.name), 16, 0xF0F0F0, 0x101010, 220, 140, true);
    slotBlitAnchored(fb, assets, Archive::Panel, 68 + k, 2 + cell, 220, 320);
    const bool pressed = s.shotCell >= 0 ? s.shotPressed : s.pressed;
    slotBlitAnchored(fb, assets, Archive::Panel, 68 + k, pressed ? 1 : 0, 265, 230);
}

// ===================== 查询（玩家资料）界面 M0.31（09-ui-layout.md §7.10） =====================
struct InfoPropRow {
    std::string name, stage, price, fee, lease;
    bool facility = false;
};
struct InfoUiState {
    bool open = false;
    int player = 0;
    int page = 0;   // 0 資產 / 1 地產 / 2 股票
    int filter = 0; // 0 全部 / 1 住宅區 / 2 商業區 / 3 房屋 / 4 連鎖店
    int scroll = 0; // 地产页首行（每页 10 行）
    int press = -1; // M0.85 按下帧：0..2 分类按钮、3 EXIT、4 上翻页、5 下翻页
    int hover = -1; // M0.95 悬停目标：100+i 玩家页签、199 EXIT、200+p 分类、300+f 筛选、400 上翻页、401 下翻页
};

// align: 0 = ink 左边在 x，1 = 居中于 x，2 = ink 右边在 x；cy 为 ink 垂直中心。
static void infoText(Framebuffer &fb, const std::string &s, int px, uint32_t rgb, int x, int cy, int align,
                     bool bold = false, bool shadow = false) {
    auto put = [&](uint32_t col, int dx, int dy) {
        const Image &t = textImage(s, px, col, bold, 0);
        int tx = (align == 0) ? x - 2 : (align == 1 ? x - t.w / 2 : x - (t.w - 2));
        int ty = cy - t.h / 2 + dy;
        fb.blitBlend(t, tx + dx, ty);
    };
    if (shadow) put(0x101010, 1, 1);
    put(rgb, 0, 0);
}

static std::vector<InfoPropRow> buildInfoRows(const Game &game, int pi, int filter) {
    std::vector<InfoPropRow> rows;
    const int me = pi + 1;
    const int PI = game.priceIndex();
    static const char *const kStages[6] = {"空地", "平房", "店舖", "商場", "商業大樓", "摩天大樓"};
    static const char *const kFacNames[5] = {"公園", "旅館", "購物中心", "加油站", "研究所"};
    auto lease = [](uint32_t e) -> std::string {
        if (!e) return "無限期";
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%02d/%d/%d", (int)((e >> 16) & 0xFF) % 100, (int)((e >> 8) & 0xFF),
                      (int)(e & 0xFF));
        return buf;
    };
    int chainCount = 0;
    for (const auto &l : game.lands())
        if (l.owner == me && l.isChain) ++chainCount;
    if (filter != 2) {
        for (const auto &l : game.lands()) {
            if (l.owner != me) continue;
            if (filter == 3 && (!l.level || l.isChain)) continue;
            if (filter == 4 && !l.isChain) continue;
            InfoPropRow r;
            r.name = big5ToUtf8(l.name);
            r.stage = l.isChain ? "連鎖店" : kStages[std::min<int>(l.level, 5)];
            r.price = formatCurrency((long long)(l.price + (int)l.level * (int)l.buildCost) * PI);
            long long fee = l.isChain ? (long long)chainCount * 2000 * PI
                                      : (long long)l.toll[std::min<int>(l.level, 5)] * PI;
            r.fee = formatCurrency(fee);
            r.lease = lease(l.expire);
            r.facility = false;
            rows.push_back(std::move(r));
        }
    }
    if (filter == 0 || filter == 2) {
        for (const auto &f : game.facilities()) {
            if (f.owner != me) continue;
            InfoPropRow r;
            r.name = big5ToUtf8(f.name);
            if (f.level > 0) {
                r.stage = kFacNames[std::min<int>(f.type, 4)];
                if (f.level > 1) r.stage += " " + std::to_string(f.level) + "級";
            } else {
                r.stage = "空地";
            }
            r.price = formatCurrency((long long)f.landPrice * PI);
            r.fee = formatCurrency((long long)f.fee[std::min<int>(f.level, 5)] * PI);
            r.lease = lease(f.expire);
            r.facility = true;
            rows.push_back(std::move(r));
        }
    }
    return rows;
}

// M2.31：原版 rich4_ui_player_info_view.asm WM_KEYDOWN 只在 page==1（地產頁）時
// 比對 cfg+66/+68（熱鍵 25/26），替換 [0x48c284]=5/6 再 PostMessage(WM_LBUTTONUP)，
// 由 fcn_004225a3(field, direction) 執行滾動：
//   direction 2（熱鍵 25，向上）：scroll==0 時不變，否則 scroll-=10
//   direction 1（熱鍵 26，向下）：scroll+11 > count 時不變，否則 scroll+=10
// 原版不處理 ESC、數字鍵、1..3 頁籤切換，也不播放音效。
static int infoUiPropRowCount(const Game &game, const InfoUiState &ui) {
    return (int)buildInfoRows(game, ui.player, std::clamp(ui.filter, 0, 4)).size();
}
static void infoUiScrollPage(const Game &game, InfoUiState &ui, bool up) {
    if (up) {
        if (ui.scroll > 0) ui.scroll = std::max(0, ui.scroll - 10);
    } else {
        if (ui.scroll + 11 <= infoUiPropRowCount(game, ui)) ui.scroll += 10;
    }
}
static bool infoUiKeyAction(const Game &game, InfoUiState &ui, int hkAct) {
    if (!ui.open || ui.page != 1) return false;
    if (hkAct == 25) { infoUiScrollPage(game, ui, true); return true; }
    if (hkAct == 26) { infoUiScrollPage(game, ui, false); return true; }
    return false;
}

// ===================== 地图点选资讯框 M1.53（09-ui-layout.md §6.4 / fcn_00417559） =====================
struct MapInfoLine { std::string text; int dy = 0; };
struct MapInfoState {
    bool active = false;
    int x = 0, y = 0; // 点击点（逻辑屏幕坐标）
    int frame = 0;    // Data#517 帧 0..3：bit0 下方变体 / bit1 右侧变体
    std::vector<MapInfoLine> lines;
};
static MapInfoState gMapInfo;
static bool gMapInfoPending = false;
static int gMapInfoPendingX = 0, gMapInfoPendingY = 0;
static int gMapInfoPendingId = -1; // --map-info-id 强制对象（解码测试用，-1 = 用点击命中）
struct MapHit {
    bool circle = false;
    int id = 0;
    const Image *img = nullptr;
    int dx = 0, dy = 0;
    double scale = 1.0;
    int cx = 0, cy = 0, r = 0;
};
static std::vector<MapHit> gMapHits;
// M1.58：被动卡「選擇嫁禍對象」对话框（09 §6.5 / fcn_00440e1a）——
// Data#518 第 (候选数−2) 帧居中于 (220,320)，各格 Data#2 角色立绘 72×72 于 (12+80k,12)；
// 标题区为 §6.1 讯息框 Data#517.5 @(220,140)。
static int gJiaHuoDemoPlayers = 0; // --jiahuo-test 2..4：候选人数演示（不依赖真实询问状态）
static bool gJiaHuoTestPrint = false;
static bool gJiaHuoAskArg = false; // --jiahuo-ask：进入真实「選擇嫁禍對象」询问状态（测试）
static std::string gJiaHuoClickArg; // --jiahuo-click <x,y>：按真实对话框格命中并选择（测试）
static bool gPassiveInfoArg = false; // --passive-info：打印被动卡询问状态（测试）
static std::string gJiaHuoHoverArg; // --jiahuo-hover <x,y>：命中格悬停高亮（测试）
static int jiaHuoPickCellAt(Assets &assets, int nCells, double lx, double ly) {
    if (nCells < 2 || nCells > 4) return -1;
    const int f = std::clamp(nCells - 2, 0, 2);
    const SpriteFrame *ri = assets.frameInfo(Archive::Data, 518, f);
    if (!ri) return -1;
    const int left = 220 - ri->anchorX, top = 320 - ri->anchorY;
    const int x = (int)lx - (left + 12), y = (int)ly - (top + 12);
    if (x < 0 || y < 0 || y >= 72 || x >= 80 * nCells) return -1;
    const int k = x / 80;
    if (left + 12 + 80 * k + 72 > left + ri->width || top + 12 + 72 > top + ri->height) return -1;
    return k;
}

static std::string mapInfoOwnerName(const Game &game, int ownerPlus1) {
    if (ownerPlus1 < 1 || ownerPlus1 > game.numPlayers()) return std::string();
    return kCharacterNames[game.player(ownerPlus1 - 1).character];
}

// 09 §6.4：行 dy 为相对首行中心（原版基址 ebx = 42 或 −96）的偏移。
static void buildMapInfoLines(const Game &game, const MapData &map, int id, std::vector<MapInfoLine> &out) {
    out.clear();
    static const char *const kLandNames[6] = {"空  地", "平  房", "店  舖", "商  場", "商業大樓", "摩天大樓"};
    static const char *const kLevelNames[6] = {"０級", "一級", "二級", "三級", "四級", "五級"};
    static const char *const kFacNames[5] = {"公  園", "旅  館", "購物中心", "加油站", "研究所"};
    auto add = [&](const std::string &s, int dy) {
        if (!s.empty()) out.push_back({s, dy});
    };
    if (id >= 1 && id < 2000) {
        if (id < (int)map.nodes.size()) add(big5ToUtf8(map.nodes[(size_t)id].name), 27);
        return;
    }
    if (id >= 2000 && id < 4000) {
        const int idx = id - 2000;
        if (idx < 1 || idx >= (int)game.lands().size()) return;
        const Land &l = game.lands()[(size_t)idx];
        const int lv = std::clamp<int>(l.level, 0, 5);
        const long long PI = game.priceIndex();
        if (l.owner) add(mapInfoOwnerName(game, l.owner), 0);
        add(l.isChain ? std::string("連鎖店") : std::string(kLandNames[lv]), 18);
        add(kLevelNames[lv], 36);
        if (!l.owner) {
            add(formatCurrency((long long)l.toll[lv]), 54);
        } else if (l.isChain) {
            int count = 0;
            for (const auto &o : game.lands())
                if (o.owner == l.owner && o.isChain) ++count;
            add(formatCurrency(2000LL * PI) + "×" + std::to_string(count), 54);
        } else {
            long long total = 0;
            for (const auto &o : game.lands())
                if (!o.isChain && o.owner == l.owner && std::string(o.name) == std::string(l.name))
                    total += (long long)o.toll[std::clamp<int>(o.level, 0, 5)] * PI;
            add(formatCurrency(total), 54);
        }
        return;
    }
    if (id >= 4000 && id < 6000) {
        const int idx = id - 4000;
        if (idx < 1 || idx >= (int)game.facilities().size()) return;
        const Facility &f = game.facilities()[(size_t)idx];
        const int lv = std::clamp<int>(f.level, 0, 5);
        const int type = std::clamp<int>(f.type, 0, 4);
        const long long PI = game.priceIndex();
        if (f.owner) add(mapInfoOwnerName(game, f.owner), 0);
        if (f.level == 0) {
            add("空  地", 27);
            return;
        }
        if (type == 0) {
            add(kFacNames[0], 27);
            return;
        }
        if (type == 3) {
            add(kFacNames[3], 27);
            add("×1000", 54);
            return;
        }
        add(kFacNames[type], 18);
        add(kLevelNames[lv], 36);
        if (type == 4) {
            if (f.researchTurns != 0 && f.researchItem >= 1 && f.researchItem <= 13) add(kToolNames[f.researchItem], 54);
        } else {
            add("×" + std::to_string((long long)f.fee[lv] * PI), 54);
        }
        return;
    }
    if (id >= 6000 && id < 8000) {
        const int idx = id - 6000;
        const auto &comms = game.commercials();
        if (idx < 1 || idx >= (int)comms.size()) return;
        const Commercial &cm = comms[(size_t)idx];
        if (cm.controller) add(mapInfoOwnerName(game, cm.controller), 0);
        add(big5ToUtf8(cm.name), 27);
        add("餘股:" + std::to_string(cm.raw30), 54);
        return;
    }
    if (id >= 8000 && id < 10000) {
        const int idx = id - 8000;
        if (idx < 1 || idx >= (int)map.landscapes.size()) return;
        add(big5ToUtf8(map.landscapes[(size_t)idx].name), 27);
        return;
    }
    if ((id & 0x8000) == 0) return;
    if ((id & 0xff) != 0) {
        for (int i = 0; i < 4; ++i) {
            if ((id & (1 << i)) && i < game.numPlayers()) {
                add(kCharacterNames[game.player(i).character], 25);
                break;
            }
        }
        return;
    }
    const int slot = ((id >> 8) & 0x7f) - 1;
    if (slot < 0 || slot >= (int)game.objects().size()) return;
    const MapObject &o = game.objects()[(size_t)slot];
    if (o.type >= 1 && o.type <= 15) add(kGodNames[o.type], 25);
    else if (o.type >= 16 && o.type <= 18) add(kToolNames[o.type - 14], 25);
}

static int mapInfoPickAt(int mx, int my) {
    for (auto it = gMapHits.rbegin(); it != gMapHits.rend(); ++it) {
        const MapHit &h = *it;
        if (h.circle) {
            const double dx = mx - h.cx, dy = my - h.cy;
            if (dx * dx + dy * dy <= (double)h.r * h.r) return h.id;
        } else if (h.img) {
            const int ix = (int)std::floor((mx - h.dx) / h.scale);
            const int iy = (int)std::floor((my - h.dy) / h.scale);
            if (ix < 0 || iy < 0 || ix >= h.img->w || iy >= h.img->h) continue;
            if ((h.img->px[(size_t)iy * h.img->w + ix] & 0xFF000000u) != 0) return h.id;
        }
    }
    return 0;
}

static void mapInfoHide() {
    gMapInfo.active = false;
    gMapInfo.lines.clear();
}

static bool mapInfoShowAt(const Game &game, const MapData &map, int id, int mx, int my) {
    if (id == 0) {
        mapInfoHide();
        return false;
    }
    std::vector<MapInfoLine> lines;
    buildMapInfoLines(game, map, id, lines);
    if (lines.empty()) {
        mapInfoHide();
        return false;
    }
    gMapInfo.active = true;
    gMapInfo.x = mx;
    gMapInfo.y = my;
    const int localY = my - 40;
    gMapInfo.frame = (localY >= 116 ? 1 : 0) + (mx > 251 ? 2 : 0);
    gMapInfo.lines = std::move(lines);
    return true;
}

static void renderMapInfo(Framebuffer &fb, Assets &assets) {
    if (!gMapInfo.active || gMapInfo.lines.empty()) return;
    const Image *img = assets.frame(Archive::Data, 517, gMapInfo.frame);
    const SpriteFrame *fi = assets.frameInfo(Archive::Data, 517, gMapInfo.frame);
    if (img && fi) fb.blit(*img, gMapInfo.x - fi->anchorX, gMapInfo.y - fi->anchorY);
    const int cx = gMapInfo.x + ((gMapInfo.frame & 2) ? -103 : 103);
    const int baseY = gMapInfo.y + ((gMapInfo.frame & 1) ? -96 : 42);
    for (const auto &ln : gMapInfo.lines)
        infoText(fb, ln.text, 16, 0xF0F0F0, cx, baseY + ln.dy, 1, true, true);
}

// 附身神明 → Panel#9 帧号（原版表 0x475464：惡犬/礼物/宝箱无像；土地公 23、死神 24）
static const int kGodInfoFrame[16] = {0, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 0, 23, 0, 0, 24};

// M3.29：原版进入银行大厅时账户卡停在 x=640 屏外；仅打开贷款/还款数量键盘后按 50ms/40px
// 滑入到 x=440，关闭后滑回。无头截图由 --bank-prompt/--bank-card-dx 显式设定。
static int gBankCardDx = 200;
// 右侧大面板分页（M0.91）：0 资金 / 1 地产 / 2 股票 / 3 其他，每名玩家独立记忆
static int gPanelPage[12] = {0};

static void renderInfoUi(Framebuffer &fb, Assets &assets, const Game &game, const InfoUiState &ui) {
    if (!ui.open) return;
    const int np = std::max(1, game.numPlayers());
    const int pi = std::clamp(ui.player, 0, np - 1);
    const int page = std::clamp(ui.page, 0, 2);
    const PlayerState &p = game.player(pi);
    const Image *bg = assets.frame(Archive::Panel, 9, page);
    if (bg) fb.blit(*bg, 0, 0);

    // 顶部玩家页签
    for (int i = 0; i < np; ++i) {
        const int x = 16 + 88 * i;
        const Image *tab = assets.frame(Archive::Panel, 9, i == pi ? 3 : 4);
        if (tab) fb.blit(*tab, x, i == pi ? 14 : 15);
        infoText(fb, kCharacterNames[game.player(i).character], 20, 0x101010, x + 44, 30, 1);
    }
    // 头像 (60,100) 与附身神明 (60,188) + 天数
    slotBlitAnchored(fb, assets, Archive::Map, 27 + p.character, 0, 60, 100);
    if (p.godId > 0 && p.godId < 16) {
        int gf = kGodInfoFrame[p.godId];
        if (gf > 0) slotBlitAnchored(fb, assets, Archive::Panel, 9, gf, 60, 188);
        infoText(fb, std::to_string(p.godDays & 0x7F) + "天", 16, 0x101010, 60, 234, 1);
    }
    // 左侧分类按钮
    static const char *const kPageNames[3] = {"資產", "地產", "股票"};
    for (int i = 0; i < 3; ++i) {
        if (ui.press == i) {
            const Image *pr = assets.frame(Archive::Panel, 9, 12);
            if (pr) fb.blit(*pr, 12, 282 + 64 * i);
        }
        infoText(fb, kPageNames[i], 20, i == page ? 0xFFFFFF : 0xC0C0C0, 60 + (ui.press == i ? 1 : 0),
                 302 + 64 * i + (ui.press == i ? 1 : 0), 1, true, true);
    }
    // EXIT（锚点居中 (547,23)）
    slotBlitAnchored(fb, assets, Archive::Panel, 9, ui.press == 3 ? 6 : 5, 547, 23);

    if (page == 0) {
        const int me = pi + 1;
        long long landsOwned = 0, facOwned = 0, chain = 0, houses = 0, facBuilt = 0, companies = 0;
        for (const auto &l : game.lands()) {
            if (l.owner != me) continue;
            ++landsOwned;
            if (l.isChain) ++chain;
            else if (l.level > 0) ++houses;
        }
        for (const auto &f : game.facilities()) {
            if (f.owner != me) continue;
            ++facOwned;
            if (f.level > 0) ++facBuilt;
        }
        for (const auto &c : game.commercials())
            if (c.controller == me) ++companies;
        // 标签（原版进入时写 20px 黑字，09-ui-layout §7.10）
        static const char *const kLeftLabels[4] = {"現金", "存款", "貸款", "總資產"};
        static const char *const kRightLabels[4] = {"股票", "點券", "保險", "企業"};
        static const char *const kCountLabels[4] = {"土  地", "連鎖店", "房  屋", "設  施"};
        for (int i = 0; i < 4; ++i) infoText(fb, kLeftLabels[i], 20, 0x101010, 176, 88 + 48 * i, 0);
        for (int i = 0; i < 4; ++i) infoText(fb, kRightLabels[i], 20, 0x101010, 466, 88 + 48 * i, 0);
        for (int i = 0; i < 4; ++i) infoText(fb, kCountLabels[i], 20, 0x101010, 170, 296 + 48 * i, 2);
        // 数值（28 px 右对齐，09-ui-layout §7.10）
        infoText(fb, formatCurrency(p.cash), 28, 0x101010, 330, 88, 2);
        infoText(fb, formatCurrency(p.deposit), 28, 0x101010, 330, 136, 2);
        infoText(fb, formatCurrency(p.loan), 28, 0x101010, 330, 184, 2);
        infoText(fb, formatCurrency(game.wealth(pi)), 28, 0x101010, 330, 232, 2);
        infoText(fb, formatCurrency(game.stockValue(pi)), 28, 0x101010, 602, 88, 2);
        infoText(fb, formatNumber(p.points), 28, 0x101010, 602, 136, 2);
        infoText(fb, std::to_string(p.insuranceDays & 0x7F) + "天", 28, 0x101010, 602, 184, 2);
        infoText(fb, "×" + formatNumber(companies), 28, 0x101010, 602, 232, 2);
        infoText(fb, "×" + formatNumber(landsOwned + facOwned), 28, 0x101010, 250, 296, 2);
        infoText(fb, "×" + formatNumber(chain), 28, 0x101010, 250, 344, 2);
        infoText(fb, "×" + formatNumber(houses), 28, 0x101010, 250, 392, 2);
        infoText(fb, "×" + formatNumber(facBuilt), 28, 0x101010, 250, 440, 2);
        // 道具网格（300,281 起，横 72 纵 32，5/行）：图标 Panel#74 于 (x-16,y)，×N 右对齐 (x+30,y)
        int k = 0;
        for (int id = 1; id <= 13; ++id) {
            int n = p.tools[id];
            if (n <= 0) continue;
            int x = 300 + 72 * (k % 5), y = 281 + 32 * (k / 5);
            slotBlitAnchored(fb, assets, Archive::Panel, 74, id - 1, x - 16, y);
            infoText(fb, "×" + std::to_string(n), 16, 0xFFFFFF, x + 30, y, 2, false, true);
            ++k;
        }
        // 卡片名（300,385 起同一网格）
        k = 0;
        for (int s = 0; s < 15; ++s) {
            int id = p.cards[s];
            if (id <= 0 || id > 30) continue;
            int x = 300 + 72 * (k % 5), y = 385 + 32 * (k / 5);
            infoText(fb, kCardNames[id], 16, 0xFFFFFF, x, y, 1, false, true);
            ++k;
        }
    } else if (page == 1) {
        static const char *const kFilters[5] = {"全部", "住宅區", "商業區", "房屋", "連鎖店"};
        // 底图第 1 格默认带橙色高亮；未选「全部」时把该格复原为普通页签（复制第 2 格纹理）。
        if (bg && ui.filter != 0) {
            for (int y = 64; y < 97; ++y)
                for (int x = 0; x < 75; ++x)
                    if (y < bg->h && 195 + x < bg->w && 120 + x < fb.w && y < fb.h)
                        fb.px[(size_t)y * fb.w + (120 + x)] = bg->at(195 + x, y);
        }
        for (int i = 0; i < 5; ++i) {
            if (i == ui.filter) {
                const Image *sel = assets.frame(Archive::Panel, 9, 11);
                if (sel) fb.blit(*sel, 120 + 75 * i, 64);
            }
            infoText(fb, kFilters[i], 16, 0x101010, 157 + 75 * i, 80, 1, i == ui.filter);
        }
        infoText(fb, "地  名", 16, 0x101010, 168, 114, 1);
        infoText(fb, "開發狀況", 16, 0x101010, 264, 114, 1);
        infoText(fb, "價  格", 16, 0x101010, 394, 114, 2);
        infoText(fb, "收  費", 16, 0x101010, 490, 114, 2);
        infoText(fb, "租  期", 16, 0x101010, 540, 114, 1);
        const std::vector<InfoPropRow> rows = buildInfoRows(game, pi, std::clamp(ui.filter, 0, 4));
        const int maxScroll = rows.empty() ? 0 : (int)((rows.size() - 1) / 10) * 10;
        const int scroll = std::clamp(ui.scroll, 0, maxScroll);
        if (rows.empty()) {
            infoText(fb, "沒有地產", 16, 0x101010, 340, 160, 1);
        }
        for (int r = 0; r < 10; ++r) {
            int idx = scroll + r;
            if (idx >= (int)rows.size()) break;
            const InfoPropRow &row = rows[(size_t)idx];
            const uint32_t col = row.facility ? 0x1010F0 : 0x101010;
            const int cy = 144 + 32 * r;
            infoText(fb, row.name, 16, col, 168, cy, 1);
            infoText(fb, row.stage, 16, col, 264, cy, 1);
            infoText(fb, row.price, 16, col, 394, cy, 2);
            infoText(fb, row.fee, 16, col, 490, cy, 2);
            infoText(fb, row.lease, 16, col, 540, cy, 1);
        }
        if (ui.press == 4) {
            const Image *up = assets.frame(Archive::Panel, 9, 7);
            if (up) fb.blit(*up, 595, 370);
        } else if (ui.press == 5) {
            const Image *dn = assets.frame(Archive::Panel, 9, 8);
            if (dn) fb.blit(*dn, 595, 418);
        }
    } else {
        infoText(fb, "股  票", 16, 0x101010, 204, 70, 1);
        infoText(fb, "張  數", 16, 0x101010, 333, 70, 1);
        infoText(fb, "市  值", 16, 0x101010, 476, 70, 1);
        const auto &stocks = game.stocks();
        for (int i = 0; i < 12 && i < (int)stocks.size(); ++i) {
            const PlayerStock &ps = game.playerStock(pi, i);
            const uint32_t col = ps.shares > 0 ? 0x101010 : 0x707070;
            const int cy = 100 + 32 * i;
            infoText(fb, stocks[(size_t)i].name, 16, col, 204, cy, 1);
            infoText(fb, formatNumber(ps.shares), 16, col, 384, cy, 2);
            long long v = (long long)((double)ps.shares * stocks[(size_t)i].price);
            infoText(fb, formatCurrency(v), 16, col, 536, cy, 2);
        }
    }
}

// ---------------------------------------------------------------------------
// 每月银行结算报告（M0.32，09-ui-layout.md §7.12、02 §8.5）
// 原版：每月换月时必弹；小姐台词 + 存款牌 + 悲情人物 / 冠军舞台颁奖。
// 这里用脚本化的 beat 序列复现画面与节奏（点击/任意键=结束当前一步）；
// 庆祝 FLC（Data#416+2c / 417+2c）以静态停顿代替；眼/嘴补丁动画见 M1.21。
// ---------------------------------------------------------------------------
struct MonthStep {
    int phase = 0;        // 0 场景（入场/存款栏） 1 舞台
    int pose = 19;        // 小姐帧：19/24/32/37/38/42/45
    int balloon = 0;      // 0 无 1 粉方框 3 蓝圆框 4 橘心形
    int spot = -1;        // 聚光灯照到的行（存活顺序）
    int stats = 0;        // 0 无 1 悲情原因板 2 冠军原因板
    int away = -1;        // 庆祝动画时空着的行
    bool plaques = false; // 右侧存款牌
    bool laugh = false;   // 右侧小人用大笑帧 49+3c
    std::string text;
    double wait = 0.0;    // 本步自动前进的秒数；点击/按键立即前进
    int voice = 0;        // Speaking.mkf 语音号（0 无）
    int sfx = 0;          // Effect.mkf 音效号（0 无）
};

struct MonthUiState {
    bool active = false;
    r4::MonthReport report;
    int n = 0;
    int character[4] = {0, 0, 0, 0};
    std::vector<MonthStep> steps;
    int step = 0;
    double wait = 0.0;
    double stepTime = 0.0; // 当前步已过时间（角色 FLC 帧计时）
    int playedStep = -1;   // 已播放语音/音效的步序号
    // M1.21 脸部动画（09 §7.12、rich4_monthly_settlement.asm 100ms 定时器）：
    // 对应原版 0x48c42c（眼状态）/0x48c42b（嘴开合计时），每 100ms 一拍。
    double faceAcc = 0.0;              // 计时器累计（秒）
    int facePose = -1;                 // 上次 tick 的姿势索引 0..6
    unsigned char eyeState = 0;        // 0x48c42c：低 4 位动作 1 眨/2 换眼神，bit4-5 步，bit6 换眼神标记
    int eyeOverlay = -1;               // 当前叠加的眼睛帧（-1=无）
    int eyeOverlayPose = -1;           // 该叠加帧所属姿势
    unsigned char mouthTimer = 0;      // 0x48c42b
    int mouthOverlay = -1;             // 当前叠加的嘴帧（-1=无；pose0 的“自身像素”也算无）
    int mouthOverlayPose = -1;
    unsigned int faceRng = 0x1F2E3D4Cu; // 自有 LCG（与原版 libc rand 不同，见已知差异）
};

static const int kMonthRowY[5][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {120, 360, 0, 0}, {100, 240, 380, 0}, {60, 180, 300, 420}};
static const int kMonthStageX[5][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {407, 490, 0, 0}, {324, 407, 490, 0}, {324, 407, 490, 573}};
static const int kMonthSpotX[5][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {334, 414, 0, 0}, {259, 334, 414, 0}, {259, 334, 414, 494}};
static const int kMonthSpotFrame[5][4] = {{0, 0, 0, 0}, {0, 0, 0, 0}, {16, 17, 0, 0}, {15, 16, 17, 0}, {15, 16, 17, 18}};
// 冠军/悲情角色 FLC（Data#416+2c / 417+2c）左上角相对舞台 X 的偏移（09 §7.12 表 0x475a03/07/0b）
static const int kMonthFlcChamp[12][2] = {{-50, -94}, {-48, -97}, {-38, -97}, {-31, -61}, {-41, -87}, {-44, -76},
                                          {-36, -100}, {-50, -89}, {-51, -90}, {-31, -60}, {-103, -188}, {-40, -75}};
static const int kMonthFlcUnlucky[12][2] = {{-77, -148}, {-48, -90}, {-50, -87}, {-64, -109}, {-42, -77}, {-31, -60},
                                            {-36, -103}, {-50, -87}, {-51, -92}, {-51, -95}, {-39, -87}, {-40, -75}};
// 09 §7.12 / fcn_00450ced: flags 高字节是 FLC 播放次数（0 表示播放 1 次）
static const unsigned char kMonthFlcChampRepeats[12] = {6, 4, 6, 6, 4, 4, 6, 4, 4, 4, 4, 4};
static const unsigned char kMonthFlcUnluckyRepeats[12] = {1, 6, 6, 3, 6, 2, 6, 1, 1, 3, 6, 4};

static bool monthUiStart(MonthUiState &ui, const Game &game, Assets &assets) {
    if (!game.monthReportOpen()) return false;
    ui = MonthUiState();
    ui.active = true;
    ui.report = game.monthReport();
    for (int pi = 0; pi < game.numPlayers() && ui.n < 4; ++pi) {
        const PlayerState &p = game.player(pi);
        if (!p.active) continue;
        ui.character[ui.n++] = p.character;
    }
    if (ui.n <= 0) {
        ui.active = false;
        return false;
    }
    const bool anim = ui.report.animation;
    const int unl = ui.report.unlucky, champ = ui.report.champion;
    auto nameOf = [&](int row) -> std::string {
        int ch = ui.character[std::max(0, std::min(3, row))] % 12;
        return kCharacterNames[ch];
    };
    auto add = [&](MonthStep s) { ui.steps.push_back(std::move(s)); };
    auto flcWait = [&](bool unlucky, int ch) -> double {
        ch %= 12;
        const int res = (unlucky ? 417 : 416) + 2 * ch;
        const int repeats = unlucky ? kMonthFlcUnluckyRepeats[ch] : kMonthFlcChampRepeats[ch];
        const FlcAnimation *fa = assets.flc(Archive::Data, res);
        if (!fa || fa->frames.empty() || fa->delayMs <= 0) return 1.6;
        return (double)fa->frames.size() * (double)fa->delayMs * (double)std::max(1, repeats) / 1000.0;
    };
    MonthStep base;
    if (anim) {
        MonthStep s = base;
        s.balloon = 1;
        s.text = "各位客戶辛苦了！\n又到了每月銀行\n結算的日子。";
        s.voice = 92;
        s.wait = 2.0;
        add(s);
    }
    {
        MonthStep s = base;
        s.pose = 24;
        s.balloon = 1;
        s.text = "大富翁銀行將\n根據您的存款，\n加發１０％的儲金利息。";
        s.voice = 93;
        s.wait = 2.0;
        add(s);
    }
    {
        MonthStep s = base;
        s.pose = 24;
        s.laugh = true;
        s.plaques = true;
        // 09 §7.12 step3：动画关 3 秒后结束；动画开在 2 秒后重画舞台、再 1 秒进入悲情/冠军。
        s.wait = anim ? 2.0 : 3.0;
        add(s);
    }
    if (anim) {
        {
            MonthStep s = base;
            s.phase = 1;
            s.pose = 19;
            s.wait = 1.0;
            add(s);
        }
        if (unl >= 0 && unl != champ) {
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 32;
                s.balloon = 1;
                s.text = "本月悲情人物是．．。";
                s.voice = 95;
                s.sfx = 27;
                s.wait = 2.0;
                add(s);
            }
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 37;
                s.spot = unl;
                s.balloon = 1;
                s.text = nameOf(unl);
                s.voice = 96 + ui.character[std::max(0, std::min(3, unl))] % 12;
                s.sfx = 60;
                s.wait = 2.0;
                add(s);
            }
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 32;
                s.spot = unl;
                s.stats = 1;
                s.away = unl;
                s.wait = flcWait(true, ui.character[std::max(0, std::min(3, unl))]);
                add(s);
            }
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 38;
                s.spot = unl;
                s.stats = 1;
                s.away = unl;
                s.balloon = 3;
                s.text = "別灰心，\n再加油喔！";
                s.voice = 108;
                s.wait = 2.0;
                add(s);
            }
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 19;
                s.wait = 1.0;
                add(s);
            }
        }
        if (champ >= 0) {
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 38;
                s.balloon = 1;
                s.text = "本月冠軍是．．。";
                s.voice = 109;
                s.sfx = 27;
                s.wait = 2.0;
                add(s);
            }
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 42;
                s.spot = champ;
                s.balloon = 1;
                s.text = nameOf(champ);
                s.voice = 110 + ui.character[std::max(0, std::min(3, champ))] % 12;
                s.sfx = 28;
                s.wait = 2.0;
                add(s);
            }
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 42;
                s.spot = champ;
                s.stats = 2;
                s.away = champ;
                s.wait = flcWait(false, ui.character[std::max(0, std::min(3, champ))]);
                add(s);
            }
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 45;
                s.spot = champ;
                s.stats = 2;
                s.away = champ;
                s.balloon = 4;
                s.text = "其他人還要\n更努力喔！";
                s.voice = 122;
                s.wait = 2.0;
                add(s);
            }
            {
                MonthStep s = base;
                s.phase = 1;
                s.pose = 45;
                s.wait = 1.0;
                add(s);
            }
        }
    }
    ui.step = 0;
    ui.wait = ui.steps[0].wait;
    return true;
}

static void monthUiUpdate(MonthUiState &ui, double dt, bool clicked, Game &game, r4::Audio &audio) {
    if (!ui.active) return;
    ui.stepTime += dt;
    if (clicked) ui.wait = 0.0;
    else ui.wait -= dt;
    while (ui.active && ui.wait <= 0.0) {
        if (audio.voiceBusy()) { ui.wait = 0.0; break; } // 开着音效时要等语音播完（09 §7.12）
        ++ui.step;
        if (ui.step >= (int)ui.steps.size()) {
            ui.active = false;
            while (game.monthReportOpen()) game.advanceMonthReport();
            break;
        }
        ui.wait = ui.steps[(size_t)ui.step].wait;
        ui.stepTime = 0.0;
        // 新的一步整帧重画（原版用整帧覆盖表面）：旧眼/嘴补丁清除
        ui.facePose = -1;
        ui.eyeOverlay = -1;
        ui.eyeOverlayPose = -1;
        ui.mouthOverlay = -1;
        ui.mouthOverlayPose = -1;
    }
}

// 按步骤播放月结报告语音/音效（12-audio.md、09 §7.12）；切步时调用。
static void monthUiAudio(MonthUiState &ui, r4::Audio &audio) {
    // 月结不在进行时不碰语音：角色反应/新闻/命运等语音同样走音频引擎的语音通道。
    if (!ui.active) return;
    if (ui.playedStep == ui.step) return;
    ui.playedStep = ui.step;
    const MonthStep &s = ui.steps[(size_t)ui.step];
    if (s.sfx > 0) audio.playSfx(s.sfx);
    if (s.voice > 0) audio.playVoice(s.voice);
    else audio.stopVoice();
}

// ---- M1.21 月结小姐脸部动画（09 §7.12、rich4_monthly_settlement.asm 0x439196 起）----
// 姿势索引（原版 0x48c42d）0..6 与小姐整帧、脸区补丁坐标：
static const int kMonthPoseFrames[7] = {19, 24, 32, 37, 38, 42, 45};
static const int kMonthEyeX[7] = {76, 103, 87, -1, 83, -1, -1};
static const int kMonthEyeY[7] = {120, 120, 118, -1, 123, -1, -1};
static const int kMonthMouthX[7] = {76, 103, 87, -1, -1, 90, -1};
static const int kMonthMouthY[7] = {160, 155, 161, -1, -1, 134, -1};

static int monthPoseIndex(int poseFrame) {
    for (int i = 0; i < 7; ++i)
        if (kMonthPoseFrames[i] == poseFrame) return i;
    return -1;
}

// 原版用 libc rand()；这里用固定种子的 LCG，rand() 取 (seed>>16)&0x7fff 以贴近 32 位 rand 的用法。
static unsigned monthFaceRand(MonthUiState &ui) {
    ui.faceRng = ui.faceRng * 1103515245u + 12345u;
    return (ui.faceRng >> 16) & 0x7fffu;
}

// 一拍（100ms）：眼睛动作 + 嘴动作，逐条对应原版定时器分支。
static void monthFaceTick(MonthUiState &ui) {
    if (!ui.active || ui.steps.empty()) return;
    const MonthStep &s = ui.steps[(size_t)std::max(0, std::min((int)ui.steps.size() - 1, ui.step))];
    const int pose = monthPoseIndex(s.pose);
    if (pose != ui.facePose) {
        // 换姿势时原版整帧重画，旧补丁被覆盖；计时器状态保留（原版不清理 0x48c42c/42b）。
        ui.facePose = pose;
        ui.eyeOverlay = -1;
        ui.eyeOverlayPose = -1;
        ui.mouthOverlay = -1;
        ui.mouthOverlayPose = -1;
    }
    // 眼睛：若无动作，rand()>>10 == 0 开始眨眼，== 1 开始换眼神
    if ((ui.eyeState & 0x0f) == 0) {
        const unsigned r = monthFaceRand(ui) >> 10;
        if (r == 0) ui.eyeState |= 1;
        else if (r == 1) ui.eyeState |= 2;
    }
    const int act = ui.eyeState & 0x0f;
    if (act != 0 && pose >= 0 && pose <= 4) {
        static const int kBlink[5][3] = {{21, 20, 21}, {28, 27, 28}, {34, 33, 34}, {0, 0, 0}, {39, 40, 39}};
        if (pose == 0 || pose == 2 || pose == 4) {
            if (act == 1) {
                const int step = (ui.eyeState & 0x30) >> 4;
                if (step == 3) {
                    ui.eyeState = 0;
                    ui.eyeOverlay = -1;
                    ui.eyeOverlayPose = -1;
                } else {
                    ui.eyeOverlay = kBlink[pose][step];
                    ui.eyeOverlayPose = pose;
                    ui.eyeState = (unsigned char)(ui.eyeState + 0x10);
                }
            } else {
                ui.eyeState = 0; // pose0/2/4 不支持换眼神
            }
        } else if (pose == 1) {
            if (act == 1) {
                const int step = (ui.eyeState & 0x30) >> 4;
                if (step == 3) {
                    ui.eyeState = 0;
                    ui.eyeOverlay = 25; // 还原画帧 25
                    ui.eyeOverlayPose = 1;
                } else {
                    ui.eyeOverlay = kBlink[1][step]; // 28,27,28
                    ui.eyeOverlayPose = 1;
                    ui.eyeState = (unsigned char)(ui.eyeState + 0x10);
                }
            } else if (act == 2) {
                const unsigned r = monthFaceRand(ui) & 1;
                const int cur = (ui.eyeState >> 6) & 3;
                if ((int)r != cur) {
                    ui.eyeOverlay = 25 + (int)r;
                    ui.eyeOverlayPose = 1;
                    ui.eyeState = (unsigned char)((ui.eyeState | (r << 6)) & 0x40);
                } else {
                    ui.eyeState = (unsigned char)(ui.eyeState & 0x40);
                }
            }
        } else {
            ui.eyeState = 0; // pose3（32/37/38/42 无眼补丁的 37）清除动作
        }
    }
    // 嘴：只在对话显示中或嘴还没合上时动作
    const bool dialog = s.balloon != 0 && !s.text.empty();
    if (!dialog && ui.mouthTimer == 0) return;
    int closeFrame = -1, openFrame = -1;
    switch (pose) {
        case 0: closeFrame = 23; openFrame = 22; break;
        case 1: closeFrame = 29; openFrame = 30; break;
        case 2: closeFrame = 36; openFrame = 35; break;
        case 5: closeFrame = 43; openFrame = 44; break;
        default: return; // 姿势 3/4/6 无嘴补丁
    }
    if (ui.mouthTimer != 0) {
        --ui.mouthTimer;
        if (ui.mouthTimer == 0) {
            ui.mouthOverlay = closeFrame;
            ui.mouthOverlayPose = pose;
        }
    } else if ((monthFaceRand(ui) >> 11) < 4) {
        if (pose == 0) {
            if (monthFaceRand(ui) & 1) {
                ui.mouthOverlay = openFrame; // 帧 22
                ui.mouthOverlayPose = 0;
            } else {
                ui.mouthOverlay = -1; // 用帧 19 自身像素：基帧即可
                ui.mouthOverlayPose = -1;
            }
        } else {
            ui.mouthOverlay = openFrame;
            ui.mouthOverlayPose = pose;
        }
        ui.mouthTimer = (unsigned char)((monthFaceRand(ui) & 7) + 1);
    }
}

static void monthUiFaceUpdate(MonthUiState &ui, double dt) {
    if (!ui.active) return;
    ui.faceAcc += dt;
    while (ui.faceAcc >= 0.1) {
        ui.faceAcc -= 0.1;
        monthFaceTick(ui);
    }
}

// ---- M1.22 乐透选号女郎脸部动画（09 §7.8、rich4_ui_letou.asm 0x42fa2f 起 100ms 定时器）----
struct LotFaceState {
    bool active = false;
    double acc = 0.0;
    unsigned rng = 0x1F2E3D4Cu; // 固定 LCG（不参与游戏 RNG）
    unsigned char eyeState = 0; // 原版 0x48c350：低 4 位步进，高 4 位帧序号
    unsigned char mouthTimer = 0; // 原版 0x48c34c
    int eyeFrame = -1; // 当前叠加的眼部补丁帧（Panel#12 帧 3/4），-1 表示还原
    int mouthFrame = -1; // 当前嘴部补丁帧（帧 5/6），-1 表示还原
};
static LotFaceState gLotFace;

static unsigned lotFaceRand(LotFaceState &s) {
    s.rng = s.rng * 1103515245u + 12345u;
    return (s.rng >> 16) & 0x7fffu;
}

static void lotFaceReset(LotFaceState &s) {
    s.acc = 0.0;
    s.rng = 0x1F2E3D4Cu;
    s.eyeState = 0;
    s.mouthTimer = 0;
    s.eyeFrame = -1;
    s.mouthFrame = -1;
}

// 一拍（100ms）：眨眼帧表 {3,4,3}（原版 0x475660）后第 4 拍还原；嘴在说话中或倒计时未到时随机开合
static void lotFaceTick(LotFaceState &s, bool talking) {
    static const int kBlinkFrames[3] = {3, 4, 3};
    if ((s.eyeState & 0x0f) == 0) {
        if ((lotFaceRand(s) >> 10) == 0) s.eyeState |= 1; // 1/32 开始眨眼；本拍不画
    } else if ((s.eyeState & 0x0f) == 1) {
        const int step = (s.eyeState & 0xf0) >> 4;
        if (step < 3) {
            s.eyeFrame = kBlinkFrames[step];
            s.eyeState = (unsigned char)(s.eyeState + 0x10);
        } else {
            s.eyeFrame = -1; // 第 4 拍还原
            s.eyeState = 0;
        }
    }
    if (!talking && s.mouthTimer == 0) return;
    if (s.mouthTimer != 0) {
        --s.mouthTimer;
        if (s.mouthTimer == 0) s.mouthFrame = -1; // 倒计时到 → 还原
    } else if ((lotFaceRand(s) >> 11) < 4) {
        s.mouthFrame = 5 + (int)(lotFaceRand(s) & 1);
        const unsigned m = lotFaceRand(s) & 7;
        s.mouthTimer = (unsigned char)(m != 0 ? m : 1);
    }
}

static void lotFaceUpdate(LotFaceState &s, double dt, bool talking) {
    s.acc += dt;
    while (s.acc >= 0.1) {
        s.acc -= 0.1;
        lotFaceTick(s, talking);
    }
}

static void monthTextBlock(Framebuffer &fb, const std::string &text, int px, uint32_t rgb, int cx, int cy) {
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        if (nl == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    const int lineH = px + 8;
    int y = cy - (lineH * (int)lines.size()) / 2 + lineH / 2;
    for (const auto &ln : lines) {
        drawTextCentered(fb, ln, px, rgb, cx, y);
        y += lineH;
    }
}

static void renderMonthReport(Framebuffer &fb, Assets &assets, const MonthUiState &ui) {
    if (!ui.active || ui.steps.empty()) return;
    const MonthStep &s = ui.steps[(size_t)std::max(0, std::min((int)ui.steps.size() - 1, ui.step))];
    const MonthReport &rep = ui.report;
    const int n = std::max(2, std::min(4, ui.n));
    const auto &rowY = kMonthRowY[n];
    const auto &stageX = kMonthStageX[n];
    const auto &spotX = kMonthSpotX[n];
    const auto &spotFrame = kMonthSpotFrame[n];
    auto panel = [&](int frame) -> const Image * { return assets.frame(Archive::Panel, 25, frame); };
    auto anchored = [&](int frame, double x, double y) {
        const Image *img = panel(frame);
        const SpriteFrame *fi = assets.frameInfo(Archive::Panel, 25, frame);
        if (!img) return;
        if (fi) fb.blit(*img, (int)std::lround(x) - fi->anchorX, (int)std::lround(y) - fi->anchorY);
        else fb.blit(*img, (int)std::lround(x) - img->w / 2, (int)std::lround(y) - img->h / 2);
    };
    // 背景（帧 0，整屏不透明）
    if (const Image *bg = panel(0)) fb.blit(*bg, 0, 0);
    // 舞台聚光灯（不透明，先于小人）
    if (s.phase == 1 && s.spot >= 0 && s.spot < n) {
        if (const Image *sp = panel(spotFrame[s.spot])) fb.blit(*sp, spotX[s.spot], 0);
    }
    // 小人与存款牌
    if (s.phase == 0) {
        for (int k = 0; k < ui.n; ++k) {
            anchored((s.laugh ? 49 : 47) + 3 * (ui.character[k] % 12), 600, rowY[k]);
        }
        if (s.plaques) {
            for (int k = 0; k < ui.n; ++k) {
                const int px0 = 360, py0 = rowY[k] - 36;
                if (const Image *pl = panel(11 + k)) fb.blit(*pl, px0, py0);
                const int ch = ui.character[k] % 12;
                (void)ch;
                drawTextLeft(fb, "存款：", 18, 0x101010, px0 + 4, py0 + 6);
                drawTextRight(fb, formatCurrency(rep.depositBefore[k]), 18, 0x101010, px0 + 154, py0 + 6);
                drawTextLeft(fb, "利息：", 18, 0x101010, px0 + 4, py0 + 46);
                if (rep.hasLoan[k]) drawTextRight(fb, "貸款中", 18, 0xFF0000, px0 + 154, py0 + 46);
                else drawTextRight(fb, formatCurrency(rep.interest[k]), 18, 0x101010, px0 + 154, py0 + 46);
            }
        }
    } else {
        for (int k = 0; k < ui.n; ++k) {
            if (k == s.away) continue;
            const int f = 47 + 3 * (ui.character[k] % 12);
            const Image *img = panel(f);
            const SpriteFrame *fi = assets.frameInfo(Archive::Panel, 25, f);
            if (!img) continue;
            const int ay = fi ? fi->anchorY : img->h / 2;
            anchored(f, stageX[k], 330 - img->h + ay);
        }
        if (s.stats != 0) {
            if (const Image *st = panel(2)) fb.blit(*st, 440 - st->w / 2, 405 - st->h / 2);
            const char *labels[4];
            std::string values[4];
            if (s.stats == 1) {
                labels[0] = "\u7372\u734E\u539F\u56E0\uFF1A";
                labels[1] = "\u672C\u6708\u610F\u5916\u640D\u5931\uFF1A";
                labels[2] = "\u672C\u6708\u610F\u5916\u4E4B\u8CA1\uFF1A";
                labels[3] = "\u672C\u6708\u5012\u6973\u5929\u6578\uFF1A";
                values[0] = "";
                values[1] = formatCurrency(rep.uLoss);
                values[2] = formatCurrency(rep.uGain);
                values[3] = formatNumber(rep.uDays) + "\u5929";
            } else {
                labels[0] = "\u7372\u734E\u539F\u56E0\uFF1A";
                labels[1] = "\u73FE\u91D1\uFF1A";
                labels[2] = "\u5B58\u6B3E\uFF1A";
                labels[3] = "\u7E3D\u8CC7\u7522\uFF1A";
                values[0] = "";
                values[1] = formatCurrency(rep.cCash);
                values[2] = formatCurrency(rep.cBank);
                values[3] = formatCurrency(rep.cWealth);
            }
            for (int k = 0; k < 4; ++k) {
                const int y = 370 + 18 * k;
                drawTextLeft(fb, labels[k], 16, 0x101010, 320, y);
                if (!values[k].empty()) drawTextRight(fb, values[k], 16, 0x101010, 560, y);
            }
        }
        // 冠军/悲情角色庆祝 FLC（Data#416+2c 冠军 / 417+2c 悲情，循环播放）
        if (s.away >= 0 && s.away < ui.n && s.stats != 0) {
            const int ch = ui.character[s.away] % 12;
            const int res = (s.stats == 1 ? 417 : 416) + 2 * ch;
            if (const FlcAnimation *fa = assets.flc(Archive::Data, res)) {
                if (!fa->frames.empty()) {
                    const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 100;
                    const int fi = (int)(ui.stepTime * 1000.0 / delay) % (int)fa->frames.size();
                    const int dx = (s.stats == 1 ? kMonthFlcUnlucky : kMonthFlcChamp)[ch][0];
                    const int dy = (s.stats == 1 ? kMonthFlcUnlucky : kMonthFlcChamp)[ch][1];
                    fb.blit(fa->frames[(size_t)fi], stageX[s.away] + dx, 330 + dy);
                }
            }
        }
    }
    // 小姐（左上角坐标）。09 §7.12 step6：冠军 FLC 这一步原版不重画小姐（播放期间左侧小姐消失）。
    if ((s.phase == 0 || s.phase == 1) && s.stats != 2) {
        int px = 24, py = 70;
        switch (s.pose) {
            case 19: px = 24; py = 70; break;
            case 24: px = 28; py = 70; break;
            case 32: px = 35; py = 67; break;
            case 37: px = 0; py = 89; break;
            case 38: px = 17; py = 65; break;
            case 42: px = 27; py = 64; break;
            case 45: px = 6; py = 60; break;
            default: break;
        }
        if (const Image *cl = panel(s.pose)) fb.blit(*cl, px, py);
        // M1.21 眼/嘴补丁（整帧不透明拷贝，坐标见 09 §7.12 动画表）
        const int pidx = monthPoseIndex(s.pose);
        if (pidx >= 0) {
            if (ui.eyeOverlayPose == pidx && ui.eyeOverlay >= 0 && kMonthEyeX[pidx] >= 0) {
                if (const Image *p = panel(ui.eyeOverlay)) fb.blit(*p, kMonthEyeX[pidx], kMonthEyeY[pidx]);
            }
            if (ui.mouthOverlayPose == pidx && ui.mouthOverlay >= 0 && kMonthMouthX[pidx] >= 0) {
                if (const Image *p = panel(ui.mouthOverlay)) fb.blit(*p, kMonthMouthX[pidx], kMonthMouthY[pidx]);
            }
        }
    }
    // 对话框
    if (s.balloon != 0) {
        const int f = s.balloon;
        const Image *b = panel(f);
        if (b) {
            int bx = 190, by = 10;
            int dx = 0, dy = 20;
            if (f == 1) { dy = -30; }
            else if (f == 4) { bx = 213; by = 37; dx = 0; dy = 20; }
            fb.blit(*b, bx, by);
            monthTextBlock(fb, s.text, 20, 0x101010, bx + b->w / 2 + dx, by + b->h / 2 + dy);
        }
    }
}

// 全屏小地图（工具列「地图」，09-ui-layout.md §7.9）：
// map#(16+gmap).1（400x400）不透明画在 (20,60)，工具列与右侧面板保持不动；
// 地产/设施/企业标记用 Data#517.26..29（方块/菱形，奇偶由朝向决定），按主人颜色填充，
// 缩放 11392/65536；每名上场玩家头像第 5 帧（30x27，锚点 (15,13)）画在缩放坐标。
// ===================== 托管 AI 设置面板（M1.44，07 §3.1 / Panel#77 / rich4_ui_ai_settings.asm） =====================
// 原版 fcn_0041e594 / fcn_0041dda9 / fcn_0041db91 / fcn_0041da61：
// 面板 435x355 画在 (102,62)；四个槽列出人类玩家（含托管中）；点击「確定」才把草稿写回玩家状态。
struct AiUiSlot {
    int player = -1;   // 玩家号（-1 = 空槽）
    int control = 0;   // bit0 人类 / bit2 托管中（原版玩家记录 +0x15）
    int flags = 0;     // bit0 使用卡片 / bit1 使用道具（原版玩家记录 +0x16）
    int temper = 0;
    int cashPct = 0;
    int stockPct = 0;
};

struct AiUiState {
    bool open = false;
    AiUiSlot slot[4];
    int sel = 0;
    int zone = 0;       // 0 无 / 1 页签 / 2..12 控件 / 13,14 滑块（原版 0x48be54）
    int press = 0;      // 按下态（7..12）仅用于渲染；原版无悬停
};

// 原版 ref_004752ae 热区表（屏幕坐标 x0,y0,x1,y1；zone 2..14，判定为严格不等式）。
static const int kAiZoneRect[15][4] = {
    {280, 100, 300, 130}, {0, 195, 227, 259},
    {287, 106, 383, 124}, {287, 137, 383, 155},
    {287, 194, 383, 212}, {287, 226, 383, 244}, {287, 259, 383, 277},
    {298, 328, 309, 350}, {392, 328, 403, 350},
    {298, 361, 309, 383}, {392, 361, 403, 383},
    {479, 159, 519, 215}, {479, 247, 519, 303},
    {310, 327, 390, 351}, {310, 360, 390, 384},
};
// 原版 ref_004752b8：个性红点 y（屏幕）。
static const int kAiTemperDotY[3] = {195, 227, 259};

// 原版 fcn_0041e594：装入人类玩家草稿（control&1）。
static void aiUiLoad(AiUiState &ui, const Game &game, int /*pi*/) {
    for (int i = 0; i < 4; ++i) ui.slot[i] = AiUiSlot();
    ui.sel = 0;
    ui.zone = 0;
    ui.press = 0;
    int n = 0;
    for (int pi = 0; pi < game.numPlayers() && n < 4; ++pi) {
        if (!game.isHumanPlayer(pi)) continue;
        const PlayerState &p = game.player(pi);
        AiUiSlot &s = ui.slot[n];
        s.player = pi;
        s.control = 1 | (p.autopilot ? 4 : 0);
        s.flags = (p.aiUseCard ? 1 : 0) | (p.aiUseTool ? 2 : 0);
        s.temper = p.aiTemper;
        s.cashPct = p.aiCashPct;
        s.stockPct = p.aiStockPct;
        if (pi == game.current()) ui.sel = n;
        ++n;
    }
}

// 原版 fcn_0041dda9 命中：先页签（已占槽，返回 100+i），再热区表 zone 2..14。
static int aiUiHit(const AiUiState &ui, double mx, double my) {
    for (int i = 0; i < 4; ++i) {
        if (ui.slot[i].player < 0) continue;
        if (mx > 110 && mx < 226 && my > 70 + 83 * i && my < 153 + 83 * i) return 100 + i;
    }
    for (int z = 2; z <= 14; ++z)
        if (mx > kAiZoneRect[z][0] && mx < kAiZoneRect[z][2] && my > kAiZoneRect[z][1] && my < kAiZoneRect[z][3])
            return z;
    return 0;
}

static void aiUiSliderValue(AiUiState &ui, double x) {
    if (ui.sel < 0 || ui.sel >= 4) return;
    const int v = (int)(x - 310.0) / 8 * 10; // 原版 loc_0041de44：C 截断除
    if (ui.zone == 13) ui.slot[ui.sel].cashPct = std::clamp(v, 0, 100);
    else if (ui.zone == 14) ui.slot[ui.sel].stockPct = std::clamp(v, 0, 100);
}

// 原版 WM_LBUTTONDOWN / WM_LBUTTONDBLCLK（loc_0041de95）
static void aiUiMouseDown(AiUiState &ui, double mx, double my) {
    const int h = aiUiHit(ui, mx, my);
    if (h >= 100) {
        const int i = h - 100;
        if (i == ui.sel) ui.slot[i].control ^= 4;
        ui.sel = i;
        ui.zone = 1;
        return;
    }
    if (h == 0) return;
    ui.zone = h;
    if (h >= 7 && h <= 12) ui.press = h;
    if (h == 13 || h == 14) aiUiSliderValue(ui, mx);
}

// 原版 WM_MOUSEMOVE：仅滑块区 13/14 更新数值
static void aiUiMouseMove(AiUiState &ui, double mx) {
    if (ui.zone == 13 || ui.zone == 14) aiUiSliderValue(ui, mx);
}

// 原版 WM_LBUTTONUP（loc_0041e0b1）
static void aiUiMouseUp(AiUiState &ui, Game &game) {
    const int z = ui.zone;
    ui.zone = 0;
    ui.press = 0;
    if (z == 0 || ui.sel < 0 || ui.sel >= 4) return;
    AiUiSlot &s = ui.slot[ui.sel];
    if (s.player < 0) return;
    if (z == 2) s.flags ^= 1;
    else if (z == 3) s.flags ^= 2;
    else if (z >= 4 && z <= 6) s.temper = z - 4;
    else if (z == 7) s.cashPct = s.cashPct > 10 ? s.cashPct - 10 : 0;
    else if (z == 8) s.cashPct = s.cashPct < 90 ? s.cashPct + 10 : 100;
    else if (z == 9) s.stockPct = s.stockPct > 10 ? s.stockPct - 10 : 0;
    else if (z == 10) s.stockPct = s.stockPct < 90 ? s.stockPct + 10 : 100;
    else if (z == 11) {
        for (const AiUiSlot &q : ui.slot) {
            if (q.player < 0) continue;
            game.setAiConfig(q.player, q.temper, (q.flags & 1) != 0, (q.flags & 2) != 0, q.cashPct, q.stockPct);
            game.setAutopilot(q.player, (q.control & 4) != 0);
        }
        ui.open = false;
    } else if (z == 12) {
        ui.open = false;
    }
}

static uint32_t paletteDim555(uint32_t c, int level);

static void renderAiSetup(Framebuffer &fb, Assets &assets, const Game &game, const AiUiState &ui) {
    if (!ui.open) return;
    const int X = 102, Y = 62;
    const Image *bg = assets.frame(Archive::Panel, 77, 0);
    if (bg) fb.blit(*bg, X, Y);
    // 原版 fcn_00456418：把帧的锚点放到屏幕坐标 (sx,sy)。
    auto put = [&](int fr, int sx, int sy) {
        const Image *img = assets.frame(Archive::Panel, 77, fr);
        const SpriteFrame *fi = assets.frameInfo(Archive::Panel, 77, fr);
        if (img && fi) fb.blit(*img, sx - fi->anchorX, sy - fi->anchorY);
    };
    // 原版标签烘进 frame0（20/16px 粗体白字黑影，墨迹中心对齐）。
    auto centered = [&](const std::string &s, int px, bool bold, uint32_t rgb, uint32_t shadow, int cx, int cy) {
        drawTextCentered(fb, s, px, shadow, cx + 1, cy + 1, bold, 0, false);
        drawTextCentered(fb, s, px, rgb, cx, cy, bold, 0, false);
    };
    auto rightVC = [&](const std::string &s, int px, uint32_t rgb, uint32_t shadow, int xr, int cy) {
        const Image &t = textImage(s, px, rgb, true, 0);
        const Image &ts = textImage(s, px, shadow, true, 0);
        const int xInk = xr - (t.w - 4);
        const int yInk = cy - (t.h - 4) / 2;
        fb.blitBlend(ts, xInk - 2 + 1, yInk - 2 + 1);
        fb.blitBlend(t, xInk - 2, yInk - 2);
    };
    auto leftVC = [&](const std::string &s, int px, uint32_t rgb, uint32_t shadow, int xl, int cy) {
        const Image &t = textImage(s, px, rgb, true, 0);
        const Image &ts = textImage(s, px, shadow, true, 0);
        const int yInk = cy - (t.h - 4) / 2;
        fb.blitBlend(ts, xl - 2 + 1, yInk - 2 + 1);
        fb.blitBlend(t, xl - 2, yInk - 2);
    };
    // 原版 align3 竖排（每字一行，20px 常规黑字，行距 21，墨迹中心 (cx,cy)）。
    auto vertical = [&](const std::string &s, int px, uint32_t rgb, int cx, int cy) {
        const std::wstring w = utf8ToWide(s);
        if (w.empty()) return;
        const int step = px + 1;
        const Image &t0 = textImage(utf8FromWide(std::wstring(1, w[0])), px, rgb, false, 0);
        const int total = (int)(w.size() - 1) * step + (t0.h - 4);
        int yInk = cy - total / 2;
        for (wchar_t c : w) {
            if (c == L' ') { yInk += step; continue; }
            const Image &t = textImage(utf8FromWide(std::wstring(1, c)), px, rgb, false, 0);
            fb.blitBlend(t, cx - t.w / 2, yInk - 2);
            yInk += step;
        }
    };
    centered("託管AI", 20, true, 0xF0F0F0, 0x101010, X + 173, Y + 26);
    centered("個  性", 20, true, 0xF0F0F0, 0x101010, X + 173, Y + 114);
    centered("資金運用比例", 20, true, 0xF0F0F0, 0x101010, X + 249, Y + 246);
    centered("使用卡片", 16, true, 0xF0F0F0, 0x101010, X + 244, Y + 53);
    centered("使用道具", 16, true, 0xF0F0F0, 0x101010, X + 244, Y + 84);
    centered("乖寶寶", 16, true, 0xF0F0F0, 0x101010, X + 244, Y + 141);
    centered("普通人", 16, true, 0xF0F0F0, 0x101010, X + 244, Y + 173);
    centered("大老奸", 16, true, 0xF0F0F0, 0x101010, X + 244, Y + 206);
    rightVC("現金", 16, 0xF0F0F0, 0x101010, X + 191, Y + 277);
    rightVC("股票", 16, 0xF0F0F0, 0x101010, X + 191, Y + 310);
    leftVC("存款", 16, 0xF0F0F0, 0x101010, X + 305, Y + 277);
    leftVC("資金", 16, 0xF0F0F0, 0x101010, X + 305, Y + 310);
    vertical("確定", 20, 0x101010, X + 397, Y + 125);
    vertical("取消", 20, 0x101010, X + 397, Y + 213);
    // 槽：普通页签 + 头像（原版 entry 烘进 frame0；选中槽改 frame1）；托管中红点画在所有已选槽上
    for (int i = 0; i < 4; ++i) {
        const AiUiSlot &s = ui.slot[i];
        if (s.player < 0) continue;
        const PlayerState &p = game.player(s.player);
        put(i == ui.sel ? 1 : 2, 110, 70 + 83 * i);
        put(6 + p.character, 182, 110 + 83 * i);
        if (s.control & 4) put(3, 121, 106 + 83 * i);
    }
    // 选中槽：使用卡片 / 使用道具 / 个性 红点
    if (ui.sel >= 0 && ui.sel < 4 && ui.slot[ui.sel].player >= 0) {
        const AiUiSlot &s = ui.slot[ui.sel];
        if (s.flags & 1) put(3, 288, 107);
        if (s.flags & 2) put(3, 288, 139);
        put(3, 288, kAiTemperDotY[std::clamp(s.temper, 0, 2)]);
    }
    // 原版 fcn_0041da61：先用不带滑块的 frame0 区域恢复 80x57，再按 10% 一格画红条
    if (bg) fb.blitPart(*bg, 310, 327, 208, 265, 80, 57);
    if (ui.sel >= 0 && ui.sel < 4 && ui.slot[ui.sel].player >= 0) {
        const AiUiSlot &s = ui.slot[ui.sel];
        for (int i = 0; i < 10; ++i) {
            if (s.cashPct > i * 10) fb.fillRect(311 + 8 * i, 328, 7, 22, argb(0xFF0000));
            if (s.stockPct > i * 10) fb.fillRect(311 + 8 * i, 361, 7, 22, argb(0xFF0000));
        }
    }
    // 按下态：7..10 画箭头按下帧（4/5），11/12 画暗色填充
    if (ui.press >= 7 && ui.press <= 10) {
        const int x0 = kAiZoneRect[ui.press][0], y0 = kAiZoneRect[ui.press][1];
        put(((ui.press - 7) & 1) ? 5 : 4, x0 + 1, y0 + 1);
    } else if (ui.press == 11 || ui.press == 12) {
        // M1.72：原版 rich4_ui_ai_settings.asm:607 以 fcn_004552e7(-12) 压暗 40×56 按钮
        const int rx = kAiZoneRect[ui.press][0], ry = kAiZoneRect[ui.press][1];
        for (int yy = ry; yy < ry + 56 && yy < fb.h; ++yy)
            for (int xx = std::max(rx, 0); xx < rx + 40 && xx < fb.w; ++xx) {
                uint32_t &p = fb.px[(size_t)yy * fb.w + (size_t)xx];
                p = paletteDim555(p, -12);
            }
    }
}

// ===================== 交易公布栏（M0.34，规则 02 §11） =====================
struct TradeUiState {
    bool open = false;
    int viewer = 0;
    int tab = 0;
    int scroll = 0;
    int hoverTab = -1;
    int hoverRow = -1;
    int hoverBtn = 0; // 1 EXIT / 2 上翻 / 3 下翻
    std::string status;
    uint32_t statusUntil = 0;
    // 人类挂牌价格输入（02 §11.3：“請輸入欲拍賣的價格（市價：%d元）”）
    bool priceOpen = false;
    int priceKind = 0;
    int priceItem = 0;
    int priceShares = 0;
    int priceMarket = 0;
    long long priceBuf = 0;
    // M1.64：原版主面板（Panel#73）状态
    bool sellList = false; // 上架子列表（点道具/SALE 区进入）
    int hoverIcon = -1;    // 挂牌图标格悬停：player*7+slot
    // M1.65：原版挂牌详情子窗口（rich4_ui_sale.asm fcn_0042704e）
    int detailPlayer = -1; // 详情窗口卖家
    int detailSlot = -1;   // 详情窗口挂牌位
    int detailHover = 0;   // 1 撤件/購買、2 EXIT
    int detailPress = 0;   // M1.79：详情窗按钮按下态（fcn_0042704e WM_201：1 撤件/購買、2 EXIT）
    bool detailConfirm = false; // 他人挂牌：Data#440 购买确认
    int detailConfirmHover = 0; // 0 無 / 1 YES / 2 NO
    int pressBtn = 0;      // M1.74：按下态 1 SALE / 2 EXIT / 100+挂牌图标格列表 idx（player*7+slot）
    int hoverSub = 0;      // M1.74：SALE 分类弹出格悬停 1..4（0 無）
    // M1.76：SALE 分类子窗口（原版 rich4_ui_sale.asm fcn_004267a4/fcn_00426c2e）
    bool saleMenu = false; // SALE 分类弹出（Panel#73 帧 17 2×2）常驻打开
    int subWin = 0;        // 子窗口类型：3=道具上架（帧 3） 4=卡片上架（帧 4）
    int subHover = -1;     // 子窗口悬停格 0..14（5×3）
    int sellKind = 0;      // 上架列表过滤：0 全部 / 1 股票 / 2 地产设施（子按钮 1/2）
    // M1.77：股票/地产上架子窗口（原版 fcn_004258c1 / fcn_0042608f / fcn_00424aea）
    int subTab = 0;        // 地产窗页签：0 全部 / 1 住宅區 / 2 商業區 / 3 房  屋 / 4 連鎖店
    int subScroll = 0;     // 地产窗滚动起行（页 11 行）
    int subBtn = 0;        // M1.78：子窗口按钮按下态：1 关闭 / 2 上页 / 3 下页（松开执行）
    int subHoverBtn = 0;   // M1.78：按钮悬停：仅股票窗 X（1）
    int subPress = 0;      // M1.78：道具/卡片窗按下态：0 無 / 100 X 按钮 / 格 idx+1（1..15）
    int subHoverRow = -1;  // 子窗口行悬停 0..（-1 無）
};

// M1.77：交易公布栏股票/地产上架子窗口的键盘输入流程（原版 fcn_00453544 数量键盘 +
// fcn_00424502 提示框）：股票=先张数后价格；地产=直接价格。gKeypadPurpose 3/4。
static std::string gTradePrompt;  // 提示框文本（空=不显示）
static int gTradeInputKind = 0;   // 1 股票 / 2 地产
static int gTradeInputItem = 0;   // 股票槽号 / 地产引用
static int gTradeInputShares = 0; // 股票张数（第一步结果）
static int gTradeInputMarket = 0; // 市价（第一步结果）
static int gTradeCommitSerial = 0; // 无头同步用：每次键盘提交/取消递增
static std::string gTradeNotice;   // M1.78：fcn_00424502 底部提示（公佈欄已滿；原版 fcn_004528b9 等待 1500ms）
static uint32_t gTradeNoticeUntil = 0;
static void tradeOpenKeypad(int purpose, long long maxVal);

struct TradeUiEntry {
    bool listed = false;
    int slot = -1;
    int kind = 0; // 1 股票 2 地产 3 道具 4 卡片
    int item = 0;
    int shares = 0;
    int price = 0;
    int ageDays = 0;
};

// 交易公布栏命中测试（世界坐标）：EXIT / 玩家页签 / 滚动按钮 / 列表行
static void tradeUiHit(double lx, double ly, int n, int &tab, int &row, int &btn) {
    tab = -1;
    row = -1;
    btn = 0;
    if (lx >= 518 && lx < 590 && ly >= 74 && ly < 132) {
        btn = 1;
        return;
    }
    for (int i = 0; i < n && i < 4; ++i)
        if (lx >= 28 && lx < 96 && ly >= 145 + 56 * i && ly < 193 + 56 * i) {
            tab = i;
            return;
        }
    if (lx >= 458 && lx < 492 && ly >= 150 && ly < 178) {
        btn = 2;
        return;
    }
    if (lx >= 458 && lx < 492 && ly >= 186 && ly < 214) {
        btn = 3;
        return;
    }
    if (lx >= 100 && lx < 452 && ly >= 150 && ly < 150 + 6 * 36) row = (int)((ly - 150) / 36);
}

// 构造某玩家公布栏的条目：已上架优先；查看自己是把未上架资产（市价）也列出来。
static void tradeUiEntries(const Game &game, int viewer, int tab, std::vector<TradeUiEntry> &out) {
    out.clear();
    const int np = game.numPlayers();
    if (tab < 0 || tab >= np) return;
    auto listedOf = [&](int kind, int item, TradeUiEntry &e) {
        for (int s = 0; s < 7; ++s) {
            const TradeSlot &t = game.tradeSlot(tab, s);
            if (t.kind == kind && t.item == item) {
                e.listed = true;
                e.slot = s;
                e.kind = kind;
                e.item = item;
                e.shares = t.shares;
                e.price = t.price;
                e.ageDays = t.ageDays;
                return true;
            }
        }
        return false;
    };
    for (int s = 0; s < 7; ++s) {
        const TradeSlot &t = game.tradeSlot(tab, s);
        if (t.kind == 0) continue;
        TradeUiEntry e;
        e.listed = true;
        e.slot = s;
        e.kind = t.kind;
        e.item = t.item;
        e.shares = t.shares;
        e.price = t.price;
        e.ageDays = t.ageDays;
        out.push_back(e);
    }
    if (tab != viewer) return;
    const PlayerState &p = game.player(tab);
    for (int si = 0; si < (int)game.stocks().size() && si < 12; ++si) {
        int sh = game.playerStock(tab, si).shares;
        if (sh <= 0) continue;
        TradeUiEntry e;
        if (listedOf(1, si, e)) continue;
        e.kind = 1;
        e.item = si;
        e.shares = sh;
        e.price = sh * game.stocks()[(size_t)si].price;
        out.push_back(e);
    }
    for (int li = 1; li < (int)game.lands().size(); ++li) {
        const Land &L = game.lands()[(size_t)li];
        if (L.owner != tab + 1) continue;
        TradeUiEntry e;
        if (listedOf(2, 2000 + li, e)) continue;
        e.kind = 2;
        e.item = 2000 + li;
        e.price = (L.price + L.level * L.buildCost) * game.priceIndex();
        out.push_back(e);
    }
    for (int fi = 1; fi < (int)game.facilities().size(); ++fi) {
        const Facility &F = game.facilities()[(size_t)fi];
        if (F.owner != tab + 1) continue;
        TradeUiEntry e;
        if (listedOf(2, 4000 + fi, e)) continue;
        e.kind = 2;
        e.item = 4000 + fi;
        e.price = (F.landPrice + F.level * F.fee[0]) * game.priceIndex();
        out.push_back(e);
    }
    for (int id = 1; id <= 13; ++id) {
        if (p.tools[id] <= 0) continue;
        TradeUiEntry e;
        if (listedOf(3, id, e)) continue;
        e.kind = 3;
        e.item = id;
        e.price = r4::toolPrice(id) * 100 * game.priceIndex();
        out.push_back(e);
    }
    std::vector<int> cardIds;
    for (int s = 0; s < 15; ++s) {
        int id = p.cards[s];
        if (id >= 1 && id <= 30 && std::find(cardIds.begin(), cardIds.end(), id) == cardIds.end()) cardIds.push_back(id);
    }
    for (int id : cardIds) {
        TradeUiEntry e;
        if (listedOf(4, id, e)) continue;
        e.kind = 4;
        e.item = id;
        e.price = r4::cardPrice(id) * 100 * game.priceIndex();
        out.push_back(e);
    }
}

static std::string tradeUiRowText(const Game &game, const TradeUiEntry &e) {
    char buf[240];
    const char *tag = e.listed ? "  [\u639B\u724C]" : "";
    if (e.kind == 1) {
        std::string name = (e.item >= 0 && e.item < (int)game.stocks().size())
                               ? game.stocks()[(size_t)e.item].name
                               : std::string("?");
        std::snprintf(buf, sizeof buf, "\u80A1\u7968  %s  %d\u5F35  %d\u5143%s", name.c_str(), e.shares, e.price, tag);
        return buf;
    }
    if (e.kind == 2) {
        if (e.item > 2000 && e.item < 4000 && e.item - 2000 < (int)game.lands().size()) {
            const Land &L = game.lands()[(size_t)(e.item - 2000)];
            std::snprintf(buf, sizeof buf, "\u571F\u5730  %s  Lv%d  %d\u5143%s", big5ToUtf8(L.name).c_str(),
                          (int)L.level, e.price, tag);
        } else if (e.item > 4000 && e.item < 6000 && e.item - 4000 < (int)game.facilities().size()) {
            const Facility &F = game.facilities()[(size_t)(e.item - 4000)];
            std::snprintf(buf, sizeof buf, "\u8A2D\u65BD  %s  Lv%d  %d\u5143%s", big5ToUtf8(F.name).c_str(),
                          (int)F.level, e.price, tag);
        } else {
            return "?";
        }
        return buf;
    }
    if (e.kind == 3) {
        std::snprintf(buf, sizeof buf, "\u9053\u5177  %s  %d\u5143%s",
                      (e.item >= 1 && e.item <= 13) ? r4::kToolNames[e.item] : "?", e.price, tag);
        return buf;
    }
    std::snprintf(buf, sizeof buf, "\u5361\u7247  %s  %d\u5143%s",
                  (e.item >= 1 && e.item <= 30) ? r4::kCardNames[e.item] : "?", e.price, tag);
    return buf;
}

static bool tradeCharIsFemale(int character) {
    return character == 3 || character == 5 || character == 7 || character == 8 || character == 9 || character == 11;
}

// M1.64：原版交易公布栏主面板热区（rich4_ui_sale.asm fcn_00427c21 点选区）
// 返回 1=道具/SALE 区、2=EXIT 区、100+player*7+slot=挂牌图标格、0=其它
static int tradeBoardHit(const Game &game, double lx, double ly) {
    if (lx > 464 && lx < 536 && ly > 74 && ly < 114) return 1;
    if (lx > 536 && lx < 608 && ly > 74 && ly < 114) return 2;
    if (lx > 104 && lx < 104 + 72 * 7 && ly > 114) {
        const int n = game.numPlayers();
        for (int i = 0; i < n && i < 4; ++i)
            for (int b = 0; b < 7; ++b) {
                const int x0 = 104 + 72 * b, y0 = 114 + 72 * i;
                if (lx >= x0 && lx < x0 + 72 && ly >= y0 && ly < y0 + 72 && game.tradeSlot(i, b).kind != 0)
                    return 100 + i * 7 + b;
            }
    }
    return 0;
}

// M1.76：SALE 分类弹出 2×2 子格（rich4_ui_sale.asm WM_200：col=(x-0x1d9)/63、row=(y-0x7d)/39）
// 返回 1..4（1 股票 / 2 地产设施 / 3 道具 / 4 卡片），0=不在子格内
static int tradeSaleSubAt(double lx, double ly) {
    if (lx <= 473 || lx >= 599 || ly <= 125 || ly >= 203) return 0;
    const int col = (int)((lx - 473) / 63.0);
    const int row = (int)((ly - 125) / 39.0);
    if (col < 0 || col > 1 || row < 0 || row > 1) return 0;
    return col * 2 + row + 1;
}

// M1.76：道具/卡片上架窗口（Panel#73 帧 3/4，窗口左上 (140,160)，格 72×32，5×3）
// 命中区 x∈(140,500)、y∈(192,288)，col=(x-140)/72、row=(y-192)/32、idx=row*5+col
static int tradeSubWinCellAt(double lx, double ly) {
    if (lx <= 140 || lx >= 500 || ly <= 192 || ly >= 288) return -1;
    const int col = (int)((lx - 140) / 72.0);
    const int row = (int)((ly - 192) / 32.0);
    if (col < 0 || col > 4 || row < 0 || row > 2) return -1;
    return row * 5 + col;
}

// 构造子窗口格子内容（按原版顺序：道具 1..13 数量>0 依次填入；卡片按 15 个卡槽顺序填入）
static void tradeSubWinItems(const Game &game, int subWin, int out[15], int &count) {
    count = 0;
    for (int i = 0; i < 15; ++i) out[i] = 0;
    const PlayerState &p = game.player(game.current());
    if (subWin == 3) {
        for (int id = 1; id <= 13 && count < 15; ++id)
            if (p.tools[id] > 0) out[count++] = id;
    } else if (subWin == 4) {
        for (int s = 0; s < 15 && count < 15; ++s) {
            const int id = p.cards[s];
            if (id >= 1 && id <= 30) out[count++] = id;
        }
    }
}

// M1.77：股票窗行列表（fcn_004258c1：12 槽中持股>0 的按槽号顺序紧凑排列）
static void tradeSubWinStockRows(const Game &game, std::vector<int> &out) {
    out.clear();
    for (int s = 0; s < 12; ++s)
        if (game.playerStock(game.current(), s).shares > 0) out.push_back(s);
}

// M1.77：地产窗行列表（fcn_00423b27 collect_player_estates 跳表：tab 0 土地+设施 /
// 1 土地 / 2 设施 / 3 土地 level!=0&&isChain==0 / 4 土地 level!=0&&isChain!=0；土地 2000+i、设施 4000+i）
static void tradeSubWinEstateRows(const Game &game, int tab, std::vector<int> &out) {
    out.clear();
    const int me = game.current() + 1;
    const auto &lands = game.lands();
    const auto &facs = game.facilities();
    if (tab != 2) {
        for (int i = 1; i < (int)lands.size(); ++i) {
            const Land &l = lands[(size_t)i];
            if (l.owner != me) continue;
            if (tab == 3 && (!l.level || l.isChain)) continue;
            if (tab == 4 && (!l.level || !l.isChain)) continue;
            out.push_back(2000 + i);
        }
    }
    if (tab == 0 || tab == 2) {
        for (int i = 1; i < (int)facs.size(); ++i)
            if (facs[(size_t)i].owner == me) out.push_back(4000 + i);
    }
}

// M2.30：原版地产上架子窗口（fcn_0042608f）WM_KEYDOWN（loc_004266aa）只处理熱鍵 25/26：
// 向上換頁 → fcn_00424aea(kind, 2)（scroll-11，仅 scroll>0），向下換頁 → fcn_00424aea(kind, 1)
// （scroll+11，仅 scroll+11<total）；頁面切換無音效。
static void tradeSubWinEstatePage(const Game &game, TradeUiState &ui, bool next) {
    std::vector<int> refs;
    tradeSubWinEstateRows(game, ui.subTab, refs);
    const int total = (int)refs.size();
    if (next) {
        if (ui.subScroll + 11 < total) ui.subScroll += 11;
    } else {
        if (ui.subScroll > 0) ui.subScroll = std::max(0, ui.subScroll - 11);
    }
    ui.subHoverRow = -1;
}

static bool tradeSubWinHotkey(const Game &game, TradeUiState &ui, int hkAction) {
    if (ui.subWin != 2 || (hkAction != 25 && hkAction != 26)) return false;
    tradeSubWinEstatePage(game, ui, hkAction == 26);
    return true;
}

// M1.77：股票窗（帧 1 @(152,32) 336×416）：关闭 X 帧 18 @(463,38)，热区 (463..484, 38..59)；
// 行区 (152..488, 64..448)，行高 32（最多 12 行）。
static int tradeSubWinStockRowAt(double lx, double ly) {
    if (lx <= 152 || lx >= 488 || ly <= 64 || ly >= 448) return -1;
    return (int)((ly - 64) / 32.0);
}

// M1.77：地产窗（帧 2 @(112,32) 416×416）：页签 (112..512, 32..64) 每格 80 宽；
// 右列按钮 (511..528)：33..51 关闭 / 65..95 上页 / 97..127 下页；行区 (112..511, 96..448)，11 行。
static int tradeSubWinEstateRowAt(double lx, double ly) {
    if (lx <= 112 || lx >= 511 || ly <= 96 || ly >= 448) return -1;
    return (int)((ly - 96) / 32.0);
}
static int tradeSubWinEstateTabAt(double lx, double ly) {
    if (lx <= 112 || lx >= 512 || ly <= 32 || ly >= 64) return -1;
    return std::clamp((int)((lx - 112) / 80.0), 0, 4);
}
static int tradeSubWinEstateBtnAt(double lx, double ly) {
    if (lx <= 511 || lx >= 528) return 0;
    if (ly >= 33 && ly < 51) return 1;
    if (ly >= 65 && ly < 95) return 2;
    if (ly >= 97 && ly < 127) return 3;
    return 0;
}

// M1.77：fcn_00424502 提示框（Panel#73 帧 5 @(227,42 或 227,196)，16px 黑字居中于 (320,y+44)）
static void renderTradePromptBox(Framebuffer &fb, Assets &assets, const std::string &prompt, int y) {
    if (prompt.empty()) return;
    if (const Image *box = assets.frame(Archive::Panel, 73, 5)) fb.blit(*box, 227, y);
    drawLinesCentered(fb, prompt, 16, 0x101010u, 320, y + 44, 4, true);
}
static void renderTradePrompt(Framebuffer &fb, Assets &assets, const std::string &prompt) {
    renderTradePromptBox(fb, assets, prompt, 42);
}

// M1.65：挂牌详情子窗口（fcn_0042704e）：Panel#73 帧 7(股票 192x256)/8(地产 192x288)/6(道具·卡片 192x224) 居中
static int tradeDetailFrame(int kind) { return kind == 1 ? 7 : (kind == 2 ? 8 : 6); }
static void tradeDetailGeom(int kind, int &left, int &top, int &btnY, int &frame) {
    frame = tradeDetailFrame(kind);
    const int h = frame == 8 ? 288 : (frame == 7 ? 256 : 224);
    left = (kScreenW - 192) / 2;
    top = (kScreenH - h) / 2;
    btnY = frame == 7 ? 0xec : (frame == 8 ? 0x109 : 0xcb);
}
static int tradeDetailButtonAt(const TradeUiState &ui, const Game &game, double lx, double ly) {
    if (ui.detailPlayer < 0 || ui.detailSlot < 0) return 0;
    const TradeSlot &t = game.tradeSlot(ui.detailPlayer, ui.detailSlot);
    if (t.kind == 0 || t.kind > 4) return 0;
    int left, top, btnY, frame;
    tradeDetailGeom(t.kind, left, top, btnY, frame);
    if (ly > top + btnY - 12 && ly < top + btnY + 12) {
        if (lx > left + 0x10 && lx < left + 0x58) return 1;
        if (lx > left + 0x68 && lx < left + 0xb0) return 2;
    }
    return 0;
}
static void tradeDetailLines(const Game &game, const TradeSlot &t, std::vector<std::string> &out) {
    static const char *const kTdLandNames[6] = {"空  地", "平  房", "店  舖", "商  場", "商業大樓", "摩天大樓"};
    static const char *const kTdLevelNames[6] = {"０級", "一級", "二級", "三級", "四級", "五級"};
    static const char *const kTdFacNames[5] = {"公  園", "旅  館", "購物中心", "加油站", "研究所"};
    out.clear();
    char b[256];
    if (t.kind == 1) {
        const Stock *st = (t.item >= 0 && t.item < (int)game.stocks().size()) ? &game.stocks()[(size_t)t.item] : nullptr;
        out.push_back(st ? st->name : std::string("?"));
        std::snprintf(b, sizeof b, "\u6301\u6709\u5F35\u6578\uFF1A%d \u5F35", (int)t.shares);
        out.push_back(b);
        std::snprintf(b, sizeof b, "\u5E02\u50F9\uFF1A%s\u5143",
                      formatCurrency((long long)t.shares * (st ? (long long)st->price : 0)).c_str());
        out.push_back(b);
        std::snprintf(b, sizeof b, "\u552E\u50F9\uFF1A%s\u5143", formatCurrency((long long)t.price).c_str());
        out.push_back(b);
    } else if (t.kind == 2) {
        if (t.item > 2000 && t.item < 4000 && t.item - 2000 < (int)game.lands().size()) {
            const Land &L = game.lands()[(size_t)(t.item - 2000)];
            out.push_back(big5ToUtf8(L.name));
            out.push_back(L.isChain ? "\u9023\u9396\u5E97" : std::string(kTdLandNames[std::min<int>(5, L.level)]));
            out.push_back(kTdLevelNames[std::min<int>(5, L.level)]);
            std::snprintf(b, sizeof b, "\u5E02\u50F9\uFF1A%s\u5143",
                          formatCurrency((long long)(L.price + (int)L.level * (int)L.buildCost) * game.priceIndex()).c_str());
            out.push_back(b);
            std::snprintf(b, sizeof b, "\u552E\u50F9\uFF1A%s\u5143", formatCurrency((long long)t.price).c_str());
            out.push_back(b);
        } else if (t.item > 4000 && t.item < 6000 && t.item - 4000 < (int)game.facilities().size()) {
            const Facility &F = game.facilities()[(size_t)(t.item - 4000)];
            out.push_back(std::string(kTdFacNames[std::clamp<int>((int)F.type, 0, 4)]));
            out.push_back(big5ToUtf8(F.name));
            out.push_back(kTdLevelNames[std::min<int>(5, F.level)]);
            std::snprintf(b, sizeof b, "\u5E02\u50F9\uFF1A%s\u5143",
                          formatCurrency((long long)(F.landPrice + F.level * F.fee[0]) * game.priceIndex()).c_str());
            out.push_back(b);
            std::snprintf(b, sizeof b, "\u552E\u50F9\uFF1A%s\u5143", formatCurrency((long long)t.price).c_str());
            out.push_back(b);
        }
    } else if (t.kind == 3) {
        out.push_back((t.item >= 1 && t.item <= 13) ? std::string(r4::kToolNames[t.item]) : std::string("?"));
        std::snprintf(b, sizeof b, "\u5E02\u50F9\uFF1A%s\u5143",
                      formatCurrency((long long)r4::toolPrice(t.item) * 100 * game.priceIndex()).c_str());
        out.push_back(b);
        std::snprintf(b, sizeof b, "\u552E\u50F9\uFF1A%s\u5143", formatCurrency((long long)t.price).c_str());
        out.push_back(b);
    } else if (t.kind == 4) {
        out.push_back((t.item >= 1 && t.item <= 30) ? std::string(r4::kCardNames[t.item]) : std::string("?"));
        std::snprintf(b, sizeof b, "\u5E02\u50F9\uFF1A%s\u5143",
                      formatCurrency((long long)r4::cardPrice(t.item) * 100 * game.priceIndex()).c_str());
        out.push_back(b);
        std::snprintf(b, sizeof b, "\u552E\u50F9\uFF1A%s\u5143", formatCurrency((long long)t.price).c_str());
        out.push_back(b);
    }
}

// M1.80：原版 _rich4_ui_yesno（fcn_0045367e）Data#440 确认条 96×48：左半 YES / 右半 NO，外部 0
static int yesNoStripHoverAt(int left, int top, double lx, double ly) {
    if (lx < left || lx >= left + 96 || ly < top || ly >= top + 48) return 0;
    return (lx < left + 48) ? 1 : 2;
}

static void tradeHoverUpdate(TradeUiState &ui, const Game &game, double lx, double ly, Audio *audio) {
    if (!ui.open || ui.priceOpen) return;
    if (ui.detailPlayer >= 0) {
        if (ui.detailConfirm) {
            // M1.80：原版 fcn_0045367e WM_200：移入/切换 YES↔NO 播 UI[0]；移出确认条不播、悬停归 0
            const int nh = yesNoStripHoverAt(272, 216, lx, ly);
            if (nh != ui.detailConfirmHover) {
                if (nh != 0 && audio) audio->playSfx(0);
                ui.detailConfirmHover = nh;
            }
        }
        // M1.79：原版 fcn_0042704e 无 WM_200 悬停，按钮仅在按下时内陷（fcn_00451b9e）
        else ui.detailHover = 0;
        ui.hoverBtn = 0;
        ui.hoverIcon = -1;
        ui.hoverTab = -1;
        ui.hoverRow = -1;
        return;
    }
    if (ui.subWin != 0) {
        ui.hoverBtn = 0;
        ui.hoverIcon = -1;
        ui.hoverTab = -1;
        ui.hoverRow = -1;
        ui.hoverSub = 0;
        ui.subHoverBtn = 0;
        ui.subHoverRow = -1;
        if (ui.subWin == 1) {
            // M1.77：股票窗（fcn_004258c1 WM_200）：关闭 X 或行白色 1px 框
            if (lx >= 463 && lx < 484 && ly >= 38 && ly < 59) {
                ui.subHoverBtn = 1;
                return;
            }
            std::vector<int> rows;
            tradeSubWinStockRows(game, rows);
            const int r = tradeSubWinStockRowAt(lx, ly);
            ui.subHoverRow = (r >= 0 && r < (int)rows.size()) ? r : -1;
            return;
        }
        if (ui.subWin == 2) {
            // M1.77/78：地产窗（fcn_0042608f WM_200）：仅行白色 1px 框（399×32）；右侧按钮无悬停
            std::vector<int> refs;
            tradeSubWinEstateRows(game, ui.subTab, refs);
            const int total = (int)refs.size();
            const int scroll = std::clamp(ui.subScroll, 0, std::max(0, total - 11));
            const int visible = std::min(11, total - scroll);
            const int r = tradeSubWinEstateRowAt(lx, ly);
            ui.subHoverRow = (r >= 0 && r < visible) ? r : -1;
            return;
        }
        // M1.78：道具/卡片上架子窗口原版无 WM_200 hover（高亮只在左键按下态）
        ui.subHover = -1;
        return;
    }
    if (ui.sellList) {
        int tab = -1, row = -1, btn = 0;
        tradeUiHit(lx, ly, game.numPlayers(), tab, row, btn);
        ui.hoverTab = tab;
        ui.hoverRow = row;
        ui.hoverBtn = btn;
        ui.hoverIcon = -1;
        return;
    }
    const int h = tradeBoardHit(game, lx, ly);
    ui.hoverBtn = (h == 2) ? 2 : 0;
    ui.hoverIcon = (h >= 100) ? h - 100 : -1;
    ui.hoverTab = -1;
    ui.hoverRow = -1;
    ui.hoverSub = 0;
    if (ui.pressBtn == 1 || ui.saleMenu) ui.hoverSub = tradeSaleSubAt(lx, ly);
}

// 上架子列表（点道具/SALE 区打开）：只列当前玩家未挂牌资产，沿用旧列表的翻页/价格输入
static void renderTradeSellList(Framebuffer &fb, Assets &assets, const Game &game, const TradeUiState &ui) {
    std::vector<TradeUiEntry> all;
    tradeUiEntries(game, ui.viewer, ui.viewer, all);
    std::vector<TradeUiEntry> es;
    for (const TradeUiEntry &e : all)
        if (!e.listed && (ui.sellKind == 0 || e.kind == ui.sellKind)) es.push_back(e);
    const int np = std::max(1, game.numPlayers());
    fb.fillRectBlend(30, 86, 560, 316, 0xC0202018u);
    drawTextLeft(fb, "\u9078\u64C7\u8981\u4E0A\u67B6\u7684\u8CC7\u7522", 13, 0xF8F0C8u, 44, 96);
    for (int i = 0; i < np; ++i) {
        const int tx = 400 + 44 * i;
        if (ui.tab == i) fb.fillRectBlend(tx, 86, 30, 26, 0xC0FFE060u);
        drawTextCentered(fb, std::to_string(i + 1), 14, 0xF0F0F0u, tx + 15, 98, true);
    }
    const int maxScroll = std::max(0, (int)es.size() - 6);
    const int scroll = std::clamp(ui.scroll, 0, maxScroll);
    for (int r = 0; r < 6; ++r) {
        const int ry = 150 + 36 * r;
        const int idx = scroll + r;
        if (idx >= (int)es.size()) break;
        if (ui.hoverRow == r) fb.fillRectBlend(100, ry, 352, 34, 0x60FFE060u);
        drawTextLeft(fb, tradeUiRowText(game, es[(size_t)idx]), 13, 0xC8F0FFu, 108, ry + 8);
    }
    if (es.empty()) drawTextCentered(fb, "\uFF08\u6C92\u6709\u53EF\u4E0A\u67B6\u7684\u8CC7\u7522\uFF09", 14, 0xF0F0F0u, 276, 240);
    for (int bi = 0; bi < 2; ++bi) {
        const int by = bi == 0 ? 150 : 186;
        fb.fillRectBlend(458, by, 34, 28, ui.hoverBtn == 2 + bi ? 0x90FFE060u : 0x70203040u);
        drawTextCentered(fb, bi == 0 ? "^" : "v", 16, 0xFFFFFFu, 475, by + 14, true);
    }
    char pb[64];
    std::snprintf(pb, sizeof pb, "%d-%d/%d", es.empty() ? 0 : scroll + 1,
                  std::min((int)es.size(), scroll + 6), (int)es.size());
    drawTextLeft(fb, pb, 12, 0xE0E0E0u, 456, 222);
    if (ui.hoverBtn == 1) fb.fillRectBlend(518, 74, 72, 58, 0x60FFE060u);
    // M2.43：原版上架列表沒有自創操作提示
}

// M1.77：股票上架窗（fcn_004258c1）：帧 1 @(152,32)；行仅画持股>0 的槽，紧凑排列（16px 白字阴影）：
// 名居中 x=200，持股数右对齐 x=332，市值右对齐 x=478（trunc(shares*price)）；悬停行为白色 1px 框
// (152, 64+32r, 336, 32)；关闭 X 帧 18 @(463,38)。
// M1.78：原版 fcn_00451b9e 按下态；M1.81 修正为原版精确语义：
// 行 r-1 的 x..x+w-2 像素整段复制到行 r 的 x+1..x+w-1（自底行向上处理，无回卷），
// 顶行与左列（自第二行起）按 paletteDim555(-16) 压暗（fcn_004552e7 -16）；
// 右列与左列保留原像素（原版先备份右列/末行，位移循环不触碰它们）。
static void tradePressedEffect(Framebuffer &fb, int x, int y, int w, int h) {
    if (w <= 1 || h <= 1) return;
    if (x < 0 || y < 0 || x + w > fb.w || y + h > fb.h) return;
    const size_t stride = (size_t)fb.w;
    for (int yy = h - 1; yy >= 1; --yy)
        std::memmove(&fb.px[(size_t)(y + yy) * stride + x + 1], &fb.px[(size_t)(y + yy - 1) * stride + x],
                     (size_t)(w - 1) * sizeof(uint32_t));
    for (int xx = 0; xx < w; ++xx)
        fb.px[(size_t)y * stride + x + xx] = paletteDim555(fb.px[(size_t)y * stride + x + xx], -16);
    for (int yy = 1; yy < h; ++yy)
        fb.px[(size_t)(y + yy) * stride + x] = paletteDim555(fb.px[(size_t)(y + yy) * stride + x], -16);
}

static void renderTradeSubWinStock(Framebuffer &fb, Assets &assets, const Game &game, const TradeUiState &ui) {
    if (const Image *bg = assets.frame(Archive::Panel, 73, 1)) fb.blit(*bg, 152, 32);
    std::vector<int> rows;
    tradeSubWinStockRows(game, rows);
    for (int r = 0; r < (int)rows.size() && r < 12; ++r) {
        const int s = rows[(size_t)r];
        const PlayerStock &ps = game.playerStock(game.current(), s);
        const Stock *st = (s < (int)game.stocks().size()) ? &game.stocks()[(size_t)s] : nullptr;
        const int cy = 80 + 32 * r;
        if (st) infoText(fb, st->name, 16, 0xF0F0F0u, 200, cy, 1, true, true);
        infoText(fb, formatCurrency((long long)ps.shares), 16, 0xF0F0F0u, 332, cy, 2, true, true);
        infoText(fb, formatCurrency((long long)((double)ps.shares * (st ? st->price : 0.0))), 16, 0xF0F0F0u, 478, cy,
                 2, true, true);
    }
    if (ui.subHoverBtn == 1)
        if (const Image *x = assets.frame(Archive::Panel, 73, 18)) fb.blit(*x, 463, 38);
    if (ui.subHoverRow >= 0 && ui.subHoverRow < (int)rows.size()) {
        const int y = 64 + 32 * ui.subHoverRow;
        fb.fillRect(152, y, 336, 1, argb(0xFFFFFFFF));
        fb.fillRect(152, y + 31, 336, 1, argb(0xFFFFFFFF));
        fb.fillRect(152, y, 1, 32, argb(0xFFFFFFFF));
        fb.fillRect(487, y, 1, 32, argb(0xFFFFFFFF));
    }
}

// M1.77：地产上架窗（fcn_0042608f + fcn_00424aea）：帧 2 @(112,32)；帧 19 页签高亮
// @(112+80*tab,32)，20px 黑粗体页签（全部/住宅區/商業區/房  屋/連鎖店）居中于 (152+80tab,48)；
// 11 行：y 中心 112+32r；5 列 x=147(名居中)/231(类型居中)/352(售价右对齐)/424(费用右对齐)/471(状态居中)；
// 土地：类型=連鎖店或等级名，费用=连锁链数*2000*PI 或 同级同名非连锁地租之和*PI，售价=(price+level*buildCost)*PI；
// 设施：类型=空地或设施名，售价=(landPrice+level*fee[0])*PI，费用=(type!=0&&level!=0)?fee[level]*PI:0；
// 状态=expire（"%02d/%d/%d" 年%100/月/日）或 "無限期"；行悬停白色 1px 框 (112,96+32r,399,32)。
static void renderTradeSubWinEstate(Framebuffer &fb, Assets &assets, const Game &game, const TradeUiState &ui) {
    if (const Image *bg = assets.frame(Archive::Panel, 73, 2)) fb.blit(*bg, 112, 32);
    if (const Image *hl = assets.frame(Archive::Panel, 73, 19)) fb.blit(*hl, 112 + 80 * ui.subTab, 32);
    static const char *const kTabs[5] = {"全  部", "住宅區", "商業區", "房  屋", "連鎖店"};
    for (int t = 0; t < 5; ++t) infoText(fb, kTabs[t], 20, 0x101010u, 152 + 80 * t, 48, 1, true, false);
    static const char *const kStages[6] = {"空  地", "平  房", "店  舖", "商  場", "商業大樓", "摩天大樓"};
    static const char *const kFacNames[5] = {"公  園", "旅  館", "購物中心", "加油站", "研究所"};
    auto lease = [](uint32_t e) -> std::string {
        if (!e) return "無限期";
        char buf[32];
        std::snprintf(buf, sizeof(buf), "%02d/%d/%d", (int)((e >> 16) & 0xFF) % 100, (int)((e >> 8) & 0xFF),
                      (int)(e & 0xFF));
        return buf;
    };
    std::vector<int> refs;
    tradeSubWinEstateRows(game, ui.subTab, refs);
    const int total = (int)refs.size();
    const int scroll = std::clamp(ui.subScroll, 0, std::max(0, total - 11));
    const int visible = std::min(11, std::max(0, total - scroll));
    const int PI = game.priceIndex();
    int chainCount = 0;
    for (const auto &l : game.lands())
        if (l.owner == game.current() + 1 && l.isChain) ++chainCount;
    for (int r = 0; r < visible; ++r) {
        const int ref = refs[(size_t)(scroll + r)];
        const int cy = 112 + 32 * r;
        std::string name, type, priceStr, feeStr, leaseStr;
        if (ref < 4000) {
            const Land &L = game.lands()[(size_t)(ref - 2000)];
            name = big5ToUtf8(L.name);
            type = L.isChain ? "連鎖店" : std::string(kStages[std::min<int>(5, L.level)]);
            priceStr = formatCurrency((long long)(L.price + (int)L.level * (int)L.buildCost) * PI);
            long long fee = L.isChain ? (long long)chainCount * 2000 * PI
                                      : (long long)game.calcLandToll((int)L.owner, L.name) * PI;
            feeStr = formatCurrency(fee);
            leaseStr = lease(L.expire);
        } else {
            const Facility &F = game.facilities()[(size_t)(ref - 4000)];
            name = big5ToUtf8(F.name);
            type = F.level == 0 ? "空  地" : std::string(kFacNames[std::clamp<int>((int)F.type, 0, 4)]);
            priceStr = formatCurrency((long long)(F.landPrice + F.level * F.fee[0]) * PI);
            const long long fee = (F.type != 0 && F.level != 0) ? (long long)F.fee[std::min<int>(5, F.level)] * PI : 0;
            feeStr = formatCurrency(fee);
            leaseStr = lease(F.expire);
        }
        infoText(fb, name, 16, 0xF0F0F0u, 147, cy, 1, true, true);
        infoText(fb, type, 16, 0xF0F0F0u, 231, cy, 1, true, true);
        infoText(fb, priceStr, 16, 0xF0F0F0u, 352, cy, 2, true, true);
        infoText(fb, feeStr, 16, 0xF0F0F0u, 424, cy, 2, true, true);
        infoText(fb, leaseStr, 16, 0xF0F0F0u, 471, cy, 1, true, true);
    }
    // M1.78：原版 WM_201 按下态：fcn_00451b9e 内陷（rect 为右/下开区间，按下由 tradeUiMouseDown 记录）
    if (ui.subBtn == 1) tradePressedEffect(fb, 512, 33, 15, 17);
    else if (ui.subBtn == 2) tradePressedEffect(fb, 512, 65, 15, 30);
    else if (ui.subBtn == 3) tradePressedEffect(fb, 512, 97, 15, 30);
    if (ui.subHoverRow >= 0 && ui.subHoverRow < visible) {
        const int y = 96 + 32 * ui.subHoverRow;
        fb.fillRect(112, y, 399, 1, argb(0xFFFFFFFF));
        fb.fillRect(112, y + 31, 399, 1, argb(0xFFFFFFFF));
        fb.fillRect(112, y, 1, 32, argb(0xFFFFFFFF));
        fb.fillRect(510, y, 1, 32, argb(0xFFFFFFFF));
    }
}

// M1.76：道具/卡片上架子窗口（rich4_ui_sale.asm fcn_004267a4 / fcn_00426c2e）：
// Panel#73 帧 3（道具）/帧 4（卡片）于 (140,160)；5×3 格（格 72×32，x=140+72c、y=192+32r）：
// 道具画 Panel#74 帧 tool-1 于 (160+72c,208+32r) + 数量 %d 右对齐于 (206+72c,208+32r)；
// 卡片把卡名居中画在 (176+72c,208+32r)；悬停格 fcn_00451b9e 按下框 (141+72c,193+32r,70×30)
static void renderTradeSubWin(Framebuffer &fb, Assets &assets, const Game &game, const TradeUiState &ui) {
    if (ui.subWin == 1) {
        renderTradeSubWinStock(fb, assets, game, ui);
        return;
    }
    if (ui.subWin == 2) {
        renderTradeSubWinEstate(fb, assets, game, ui);
        return;
    }
    if (ui.subWin != 3 && ui.subWin != 4) return;
    if (const Image *bg = assets.frame(Archive::Panel, 73, ui.subWin)) fb.blit(*bg, 140, 160);
    int items[15], n = 0;
    tradeSubWinItems(game, ui.subWin, items, n);
    const PlayerState &p = game.player(game.current());
    auto textRightVC = [&](const std::string &s, int px, uint32_t rgb, int xr, int cy, bool bold) {
        const Image &t = textImage(s, px, rgb, bold, 0);
        fb.blitBlend(t, xr - (t.w - 2), cy - t.h / 2);
    };
    for (int i = 0; i < n && i < 15; ++i) {
        const int col = i % 5, row = i / 5;
        if (ui.subWin == 3) {
            if (const Image *ic = assets.frame(Archive::Panel, 74, items[i] - 1))
                fb.blit(*ic, 160 + 72 * col, 208 + 32 * row);
            char cnt[16];
            std::snprintf(cnt, sizeof cnt, "%d", (int)p.tools[items[i]]);
            textRightVC(cnt, 16, 0xF0F0F0u, 206 + 72 * col, 208 + 32 * row, true);
        } else {
            drawTextCentered(fb, r4::kCardNames[items[i]], 16, 0xF0F0F0u, 176 + 72 * col, 208 + 32 * row, true);
        }
    }
    // M1.78：原版按下态（fcn_00451b9e）——按下格 rect (141+72c,193+32r)-(211+72c,223+32r) 或
    // X 按钮 rect (429,161)-(499,191)；原版无悬停高亮、无点窗外关闭
    if (ui.subPress == 100) tradePressedEffect(fb, 429, 161, 70, 30);
    else if (ui.subPress >= 1 && ui.subPress <= 15) {
        const int pi = ui.subPress - 1;
        const int col = pi % 5, row = pi / 5;
        tradePressedEffect(fb, 141 + 72 * col, 193 + 32 * row, 70, 30);
    }
}

// M1.65：原版挂牌详情子窗口（fcn_0042704e）：帧居中、顶部右侧种类图标、卖家名、
// 详情文字、底部「撤 件/購 買」+ 烘焙 EXIT、悬停黄框、他人购买 Data#440 确认
static void renderTradeDetail(Framebuffer &fb, Assets &assets, const Game &game, const TradeUiState &ui) {
    if (ui.detailPlayer < 0 || ui.detailSlot < 0) return;
    const TradeSlot &t = game.tradeSlot(ui.detailPlayer, ui.detailSlot);
    if (t.kind == 0 || t.kind > 4) return;
    int left, top, btnY, frame;
    tradeDetailGeom(t.kind, left, top, btnY, frame);
    if (const Image *bg = assets.frame(Archive::Panel, 73, frame)) fb.blit(*bg, left, top);
    const bool female = tradeCharIsFemale(game.player(ui.detailPlayer).character);
    if (const Image *ic = assets.frame(Archive::Panel, 73, 8 + t.kind + (female ? 0 : 4)))
        fb.blit(*ic, left + 0x70, top + 6);
    drawTextCentered(fb, kCharacterNames[game.player(ui.detailPlayer).character], 16, 0xFFFFFFu, left + 0x3a,
                     top + 0x28, true);
    std::vector<std::string> lines;
    tradeDetailLines(game, t, lines);
    static const int kRowY[3][5] = {{0x5c, 0x7a, 0x98, 0, 0}, {0x5c, 0x7c, 0x9c, 0xbc, 0}, {0x5c, 0x7c, 0x9c, 0xbc, 0xdc}};
    const int ri = frame == 7 ? 1 : (frame == 8 ? 2 : 0);
    for (size_t i = 0; i < lines.size() && i < 5; ++i)
        drawTextCentered(fb, lines[i], 14, 0xF0F0F0u, left + 0x60, top + kRowY[ri][i], true);
    const bool own = ui.detailPlayer == game.current();
    drawTextCentered(fb, own ? "\u64A4 \u4EF6" : "\u8CFC \u8CB7", 16, 0xFFFFFFu, left + 0x34, top + btnY, true);
    // M1.79：原版 fcn_0042704e WM_201：命中按钮后 fcn_00451b9e 内陷（rect 左/上/右/下开区间），松开恢复
    if (ui.detailPress == 1) tradePressedEffect(fb, left + 0x10, top + btnY - 12, 72, 24);
    else if (ui.detailPress == 2) tradePressedEffect(fb, left + 0x68, top + btnY - 12, 72, 24);
    if (ui.detailConfirm) {
        // 原版 _rich4_ui_yesno(0x140,0xf0)：居中 (320,240)
        const int f = ui.detailConfirmHover == 1 ? 1 : (ui.detailConfirmHover == 2 ? 2 : 0);
        if (const Image *img = assets.frame(Archive::Data, 440, f)) fb.blit(*img, 272, 216);
    }
}

static void renderTradeUi(Framebuffer &fb, Assets &assets, const Game &game, const TradeUiState &ui) {
    const int n = game.numPlayers();
    if (const Image *bg = assets.frame(Archive::Panel, 73, 0)) fb.blit(*bg, 22, 66);
    // M1.64：玩家头像（原版入口以 fcn_004562a5 画在 (0x2c, 0x54+0x48i)）
    for (int i = 0; i < n && i < 4; ++i) {
        const int ch = game.player(i).character;
        const Image *face = assets.frame(Archive::Data, 2, ch);
        const SpriteFrame *fi = assets.frameInfo(Archive::Data, 2, ch);
        if (face && fi) fb.blit(*face, 44 - fi->anchorX, 84 + 72 * i - fi->anchorY);
    }
    // M1.64：挂牌图标格（fcn_004249c2：帧 8+种类+4×性别，x=0x68+0x48b, y=0x72+0x48i）
    for (int i = 0; i < n && i < 4; ++i) {
        const bool female = tradeCharIsFemale(game.player(i).character);
        for (int b = 0; b < 7; ++b) {
            const TradeSlot &t = game.tradeSlot(i, b);
            if (t.kind == 0) continue;
            if (const Image *ic = assets.frame(Archive::Panel, 73, 8 + t.kind + (female ? 0 : 4)))
                fb.blit(*ic, 104 + 72 * b, 114 + 72 * i);
        }
    }
    // M1.74：原版按下态（rich4_ui_sale.asm WM_201/WM_200）：SALE 72×40 -12 并在 (464,116) 画出
    // 分类弹出帧 17（2×2 图标），子格悬停 62×38 -12；EXIT 72×40 -12；挂牌图标格 72×72 -12。
    auto dimRect = [&](int x0, int y0, int w, int h2, int lv) {
        for (int yy = std::max(0, y0); yy < std::min(fb.h, y0 + h2); ++yy)
            for (int xx = std::max(0, x0); xx < std::min(fb.w, x0 + w); ++xx)
                fb.px[(size_t)yy * fb.w + (size_t)xx] = paletteDim555(fb.px[(size_t)yy * fb.w + (size_t)xx], lv);
    };
    if (ui.pressBtn == 1 || ui.saleMenu) {
        dimRect(464, 74, 72, 40, -12);
        if (const Image *f17 = assets.frame(Archive::Panel, 73, 17)) fb.blit(*f17, 464, 116);
        if (ui.hoverSub >= 1 && ui.hoverSub <= 4) {
            const int sidx = ui.hoverSub - 1;
            dimRect(473 + 63 * (sidx / 2), 125 + 39 * (sidx & 1), 62, 38, -12);
        }
    } else if (ui.pressBtn == 2) {
        dimRect(536, 74, 72, 40, -12);
    }
    if (ui.pressBtn >= 100) {
        const int hi = ui.pressBtn - 100;
        const int pi = hi / 7, sl = hi % 7;
        if (pi < n && sl < 7 && game.tradeSlot(pi, sl).kind != 0)
            dimRect(104 + 72 * sl, 114 + 72 * pi, 72, 72, -12);
    }
    if (!ui.status.empty() && SDL_GetTicks() < ui.statusUntil)
        drawTextLeft(fb, ui.status, 13, 0xF0F0F0u, 44, 392);
    if (ui.sellList) renderTradeSellList(fb, assets, game, ui);
    if (ui.subWin != 0) renderTradeSubWin(fb, assets, game, ui);
    renderTradePrompt(fb, assets, gTradePrompt);
    if (!gTradeNotice.empty()) {
        if (SDL_GetTicks() >= gTradeNoticeUntil) gTradeNotice.clear();
        else renderTradePromptBox(fb, assets, gTradeNotice, 196);
    }
    if (ui.priceOpen) {
        // 02 §11.3：人类挂牌价自行输入（市价仅作参考，无上下限检查）
        const Image *box = assets.frame(Archive::Data, 517, 5);
        const SpriteFrame *bi = assets.frameInfo(Archive::Data, 517, 5);
        if (box && bi) fb.blit(*box, 220 - bi->anchorX, 140 - bi->anchorY);
        drawTextBlock(fb, "\u8ACB\u8F38\u5165\u6B32\u62CD\u8CE3\u7684\u50F9\u683C", 16, 0xF0F0F0, 0x101010, 220, 108, true);
        char mb[64];
        std::snprintf(mb, sizeof mb, "\uFF08\u5E02\u50F9\uFF1A%d\u5143\uFF09", ui.priceMarket);
        drawTextBlock(fb, mb, 16, 0xFFFFE060, 0x101010, 220, 134, true);
        char vb[32];
        std::snprintf(vb, sizeof vb, "%lld", ui.priceBuf);
        drawTextBlock(fb, vb, 26, 0xFFFFFF, 0x101010, 220, 170, true);
        // M2.43：原版輸入框沒有自創操作提示
    }
    if (ui.detailPlayer >= 0) renderTradeDetail(fb, assets, game, ui);
}

// M1.80：详情窗购买确认条 YES/NO（原版 fcn_0045367e → 返回后 fcn_0042704e 处理购买）；NO 仅关闭确认条
static void tradeDetailConfirmResolve(Game &game, TradeUiState &ui, bool yes) {
    if (!yes) return;
    const int pi = ui.detailPlayer, sl = ui.detailSlot;
    int rc = game.tradeBuy(game.current(), pi, sl);
    auto setStatus = [&](const std::string &s) {
        ui.status = s;
        ui.statusUntil = SDL_GetTicks() + 2000;
    };
    if (rc == 0) setStatus("\u6210\u4EA4\uFF01");
    else if (rc == 1) setStatus("\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF01");
    else if (rc == 2) setStatus("\u9053\u5177\u6B04\u5DF2\u6EFF");
    else if (rc == 3) setStatus("\u5361\u7247\u6B04\u5DF2\u6EFF");
    else setStatus("\u7121\u6CD5\u8CFC\u8CB7");
    // M1.79：原版 fcn_004255da 返回 1 才 fcn_004247d5 + PostMessage 0x205 关窗；
    // 失败（资金不足/栏位已满/其它）窗口保留，仅清按下态
    if (rc == 0) {
        ui.detailPlayer = -1;
        ui.detailSlot = -1;
        ui.detailHover = 0;
    }
    ui.detailPress = 0;
}

// 点击公布栏（M1.64 原版 Panel#73 主面板）：道具/SALE 区打开上架子列表、EXIT 关闭、挂牌图标格下架/购买
static void tradeUiClick(Game &game, TradeUiState &ui, double lx, double ly, Audio *audio) {
    if (!gTradeNotice.empty()) { gTradeNotice.clear(); return; } // M1.78：等待提示被首个事件打断（fcn_004528b9）
    if (ui.priceOpen) return; // 价格输入对话框期间忽略点击（Enter 确认 / 右键取消）
    auto setStatus = [&](const std::string &s) {
        ui.status = s;
        ui.statusUntil = SDL_GetTicks() + 2000;
    };
    if (ui.detailPlayer >= 0) {
        // M1.79：原版 fcn_0042704e 按按下态执行（松开时 state!=0 才动作；不复查松开位置）
        if (ui.detailConfirm) {
            // M1.80：原版 fcn_0045367e WM_202：按悬停判定（0 不動作、1 YES、2 NO），播 UI[2]/UI[4]
            const int hover = ui.detailConfirmHover;
            if (hover == 0) return; // 确认条外松开：原版不关窗（hover==0 直接返回）
            ui.detailConfirm = false;
            ui.detailConfirmHover = 0;
            const bool yes = hover == 1;
            if (audio) audio->playSfx(yes ? 2 : 4);
            tradeDetailConfirmResolve(game, ui, yes);
            return;
        }
        const int pressed = ui.detailPress;
        ui.detailPress = 0;
        if (pressed == 2) {
            ui.detailPlayer = -1;
            ui.detailSlot = -1;
            ui.detailHover = 0;
            return;
        }
        if (pressed == 1) {
            const int pi = ui.detailPlayer, sl = ui.detailSlot;
            if (pi == game.current()) {
                game.tradeRemove(pi, sl);
                setStatus("\u5DF2\u4E0B\u67B6");
                ui.detailPlayer = -1;
                ui.detailSlot = -1;
                ui.detailHover = 0;
            } else {
                ui.detailConfirm = true;
                ui.detailConfirmHover = 0;
            }
            return;
        }
        return;
    }
    if (ui.subWin != 0) {
        // M1.77：股票/地产上架子窗口
        if (ui.subWin == 1) {
            if ((lx >= 463 && lx < 484 && ly >= 38 && ly < 59) || ui.subHoverBtn == 1) {
                ui.subWin = 0;
                ui.subBtn = 0;
                ui.subHoverBtn = 0;
                ui.subHoverRow = -1;
                return;
            }
            std::vector<int> rows;
            tradeSubWinStockRows(game, rows);
            const int r = tradeSubWinStockRowAt(lx, ly);
            if (r < 0 || r >= (int)rows.size()) return;
            const int s = rows[(size_t)r];
            const int shares = game.playerStock(game.current(), s).shares;
            if (shares <= 0) return;
            // 原版 fcn_004258c1 WM_202：提示「請輸入欲賣出的張數」→ 数量键盘（0..持股数）
            gTradeInputKind = 1;
            gTradeInputItem = s;
            gTradeInputShares = 0;
            gTradePrompt = "請輸入欲賣出的張數";
            tradeOpenKeypad(3, shares);
            return;
        }
        if (ui.subWin == 2) {
            // M1.78：按钮为左键按下态（tradeUiMouseDown 记录 ui.subBtn），松开时（原版 WM_202）执行；
            // 页签在按下时已切换（原版 WM_201），松开不再检测页签。
            const int btn = ui.subBtn;
            ui.subBtn = 0;
            if (btn == 1) {
                ui.subWin = 0;
                ui.subBtn = 0;
                ui.subHoverBtn = 0;
                ui.subHoverRow = -1;
                ui.subTab = 0;
                ui.subScroll = 0;
                return;
            }
            if (btn == 2 || btn == 3) {
                // 下页 btn3 = fcn_00424aea mode 1；上页 btn2 = mode 2（与热键共用分页逻辑）
                tradeSubWinEstatePage(game, ui, btn == 3);
                return;
            }
            std::vector<int> refs;
            tradeSubWinEstateRows(game, ui.subTab, refs);
            const int total = (int)refs.size();
            const int scroll = std::clamp(ui.subScroll, 0, std::max(0, total - 11));
            const int visible = std::min(11, std::max(0, total - scroll));
            const int r = tradeSubWinEstateRowAt(lx, ly);
            if (r < 0 || r >= visible) return;
            const int ref = refs[(size_t)(scroll + r)];
            long long market = 0;
            if (ref < 4000) {
                const Land &L = game.lands()[(size_t)(ref - 2000)];
                market = (long long)(L.price + (int)L.level * (int)L.buildCost) * game.priceIndex();
            } else {
                const Facility &F = game.facilities()[(size_t)(ref - 4000)];
                market = (long long)(F.landPrice + F.level * F.fee[0]) * game.priceIndex();
            }
            market = std::clamp<long long>(market, 0, 2000000000LL);
            gTradeInputKind = 2;
            gTradeInputItem = ref;
            gTradeInputShares = 0;
            gTradeInputMarket = (int)market;
            char mb[128];
            std::snprintf(mb, sizeof mb, "請輸入欲拍賣的價格\n\n（市價：%d元）", (int)market);
            gTradePrompt = mb;
            tradeOpenKeypad(4, market * 10);
            return;
        }
        // M1.78：道具/卡片上架子窗口（原版 WM_201 设按下态，WM_202 松开执行；无 hover、无点窗外关闭）
        const int pressed = ui.subPress;
        ui.subPress = 0;
        ui.subHover = -1;
        ui.hoverSub = 0;
        if (pressed == 100) {
            // 原版 X 按钮 rect (429,161)-(499,191)：松开即关闭窗口（PostMessage 0x205）
            ui.subWin = 0;
            ui.subBtn = 0;
            ui.subHoverBtn = 0;
            return;
        }
        if (pressed >= 1 && pressed <= 15) {
            const int c = pressed - 1;
            int items[15], n = 0;
            tradeSubWinItems(game, ui.subWin, items, n);
            if (c < n && items[c] != 0) {
                const int id = items[c];
                const int kind = ui.subWin == 3 ? 3 : 4;
                long long market = (long long)(kind == 3 ? r4::toolPrice(id) : r4::cardPrice(id)) * 100 *
                                   game.priceIndex();
                market = std::clamp<long long>(market, 0, 2000000000LL);
                // 原版 fcn_00424502(0x463eb3 市价) → fcn_00453544(市价×10) → tradeAdd(kind 3/4) + 关窗
                gTradeInputKind = kind;
                gTradeInputItem = id;
                gTradeInputShares = 0;
                gTradeInputMarket = (int)market;
                char mb[128];
                std::snprintf(mb, sizeof mb, "請輸入欲拍賣的價格\n\n（市價：%d元）", (int)market);
                gTradePrompt = mb;
                tradeOpenKeypad(4, market * 10);
            }
        }
        return;
    }
    // M1.78：SALE 分类弹出为按下态（WM_201 设 pressBtn=1/saleMenu），松开在子格上投递 0x40e+sub
    // （原版 WM_202 loc_004281d4）；松开在其它位置只关闭弹出（loc_0042836b）
    if (ui.pressBtn == 1) {
        const int sub = tradeSaleSubAt(lx, ly);
        ui.pressBtn = 0;
        ui.saleMenu = false;
        ui.hoverSub = 0;
        if (sub >= 1) {
            if (sub == 1 || sub == 2) {
                // M1.77：股票（sub 1）/地产（sub 2）改走原版 Panel#73 帧 1/frame 2 子窗口
                ui.subWin = sub;
                ui.subHover = -1;
                ui.subTab = 0;
                ui.subScroll = 0;
                ui.subBtn = 0;
                ui.subHoverBtn = 0;
                ui.subPress = 0;
                ui.subHoverRow = -1;
            } else if (sub == 3 || sub == 4) {
                ui.subWin = sub;
                ui.subHover = -1;
                ui.subPress = 0;
            } else {
                ui.sellList = true;
                ui.sellKind = sub;
                ui.viewer = game.current();
                ui.tab = game.current();
                ui.scroll = 0;
                ui.status.clear();
            }
            return;
        }
        return;
    }
    if (ui.sellList) {
        int tab, row, btn;
        tradeUiHit(lx, ly, game.numPlayers(), tab, row, btn);
        if (btn == 1) {
            ui.sellList = false;
            ui.sellKind = 0;
            ui.scroll = 0;
            return;
        }
        if (tab >= 0) {
            ui.viewer = tab;
            ui.tab = tab;
            ui.scroll = 0;
            ui.status.clear();
            return;
        }
        if (btn == 2) {
            ui.scroll = std::max(0, ui.scroll - 1);
            return;
        }
        if (btn == 3) {
            ++ui.scroll;
            return;
        }
        if (row < 0) return;
        std::vector<TradeUiEntry> all, es;
        tradeUiEntries(game, ui.viewer, ui.viewer, all);
        for (const TradeUiEntry &e : all)
            if (!e.listed && (ui.sellKind == 0 || e.kind == ui.sellKind)) es.push_back(e);
        const int idx = ui.scroll + row;
        if (idx < 0 || idx >= (int)es.size()) return;
        const TradeUiEntry &e = es[(size_t)idx];
        // 人类自行输入挂牌价（02 §11.3；默认带入市价供修改）
        ui.priceOpen = true;
        ui.priceKind = e.kind;
        ui.priceItem = e.item;
        ui.priceShares = e.shares;
        ui.priceMarket = e.price;
        ui.priceBuf = e.price;
        return;
    }
    // M1.78：主面板松开按 WM_201 记录的按下态执行（原版 WM_202 loc_0042820a/loc_00428296）
    const int pressed = ui.pressBtn;
    ui.pressBtn = 0;
    ui.saleMenu = false;
    ui.hoverSub = 0;
    if (pressed == 2) {
        ui.open = false;
        ui.subWin = 0;
        ui.subHover = -1;
        ui.subHoverRow = -1;
        ui.subBtn = 0;
        ui.subHoverBtn = 0;
        ui.subPress = 0;
        ui.sellKind = 0;
        return;
    }
    if (pressed >= 100) {
        const int pi = (pressed - 100) / 7, sl = (pressed - 100) % 7;
        ui.detailPlayer = pi;
        ui.detailSlot = sl;
        ui.detailHover = 0;
        ui.detailPress = 0;
        ui.detailConfirm = false;
        ui.detailConfirmHover = 0;
        ui.hoverIcon = -1;
        ui.hoverBtn = 0;
    }
}

// M1.78：原版 WM_201/203 左键按下（rich4_ui_sale.asm）：主面板 SALE→popup(0x48c2ca=1)/EXIT→state 2/
// 图标→100+7p+s；地产窗页签按下即切换、右侧按钮记按下态（松开执行）；道具/卡片窗按下格/X 设按下态；
// 股票窗无按下态（行/X 由悬停态驱动，松开处理）。
static void tradeUiMouseDown(Game &game, TradeUiState &ui, double lx, double ly) {
    if (!ui.open) return;
    if (!gTradeNotice.empty()) { gTradeNotice.clear(); return; } // fcn_004528b9 等待被打断
    if (ui.priceOpen) return;
    if (ui.detailPlayer >= 0) {
        // M1.79：原版 fcn_0042704e WM_201：命中按钮记录按下态并内陷；Data#440 确认期间不接输入
        if (!ui.detailConfirm) ui.detailPress = tradeDetailButtonAt(ui, game, lx, ly);
        return;
    }
    if (ui.subWin != 0) {
        if (ui.subWin == 2) {
            const int tab = tradeSubWinEstateTabAt(lx, ly);
            if (tab >= 0) {
                if (tab != ui.subTab) {
                    ui.subTab = tab;
                    ui.subScroll = 0;
                }
                ui.subBtn = 0;
                ui.subHoverRow = -1;
                return;
            }
            const int b = tradeSubWinEstateBtnAt(lx, ly);
            if (b >= 1) ui.subBtn = b;
            return;
        }
        if (ui.subWin == 3 || ui.subWin == 4) {
            ui.subPress = 0;
            if (lx > 428 && lx < 500 && ly > 160 && ly < 192) {
                ui.subPress = 100; // X 按钮（rect 429,161,70,30）
                return;
            }
            if (lx > 140 && lx < 500 && ly > 192 && ly < 288) {
                const int idx = tradeSubWinCellAt(lx, ly);
                if (idx >= 0 && idx < 15) {
                    int items[15], n = 0;
                    tradeSubWinItems(game, ui.subWin, items, n);
                    if (idx < n && items[idx] != 0) ui.subPress = idx + 1;
                }
            }
            return;
        }
        return; // 股票窗（1）：按下无状态
    }
    if (ui.sellList) return;
    const int h = tradeBoardHit(game, lx, ly);
    if (h == 1) {
        // 道具/SALE 区：第 7 槽已占 → 公佈欄已滿（原版 WM_201：fcn_00424502 + fcn_004528b9(1500)）
        if (game.tradeSlot(game.current(), 6).kind != 0) {
            gTradeNotice = "公佈欄已滿\n\n請先撤件！";
            gTradeNoticeUntil = SDL_GetTicks() + 1500;
            ui.pressBtn = 0;
            ui.saleMenu = false;
            return;
        }
        ui.sellKind = 0;
        ui.saleMenu = true;
        ui.pressBtn = 1;
        ui.hoverSub = tradeSaleSubAt(lx, ly);
        return;
    }
    if (h == 2) {
        ui.pressBtn = 2;
        return;
    }
    if (h >= 100) {
        ui.pressBtn = h;
        return;
    }
    ui.pressBtn = 0;
    ui.saleMenu = false;
    ui.hoverSub = 0;
}

// --- 系統選項面板（M0.36，09 §7.11 / 07 §6） ---
static std::string g_optionsCfgPath = "rich4_saves\\RICH4.CFG";

// ---- 快捷鍵（M0.57，07-characters-ai-savefile.md §6）：RICH4.CFG +16..+71 為 {vk, mod(0x11=Ctrl)}×28 ----
static const int kHotkeyCount = 28;
static const unsigned char kHotkeyDefault[28][2] = {
    {0x26, 0}, {0x27, 0}, {0x28, 0}, {0x25, 0}, {0x0D, 0}, {0x1B, 0}, {0x09, 0}, {0x09, 0}, {0x59, 0}, {0x4E, 0},
    {0x20, 0}, {0x44, 0}, {0x57, 0}, {0x58, 0}, {0x43, 0}, {0x45, 0}, {0x46, 0}, {0x4D, 0}, {0xBC, 0}, {0xBE, 0},
    {0x41, 0}, {0x56, 0}, {0x53, 0}, {0x4C, 0}, {0x48, 0}, {0x21, 0}, {0x22, 0}, {0x51, 0x11},
};
static const char *kHotkeyNames[28] = {
    "游標上移", "游標右移", "游標下移", "游標左移", "確定執行", "取消指令", "切換選項", "切換視窗組", "是<YES>", "否<NO>",
    "前進指令", "選擇骰子數", "股市", "交易", "卡片", "道具", "查詢", "地圖", "地圖向左旋轉", "地圖向右旋轉",
    "託管", "系統", "SAVE GAME", "LOAD GAME", "輔助說明", "向上換頁", "向下換頁", "結束程式",
};

struct OptionsUiState {
    bool open = false;
    int mode = 0;        // 0 标题选项（日期更改/熱鍵設定/遊戲說明），1 游戏内系統（重新遊戲/認輸投降/結束遊戲）
    int resultAction = 0; // 0 無，1 重新遊戲→回標題，2 結束遊戲→退出程式
    int speed = 2;     // +0 遊戲速度 0..2（慢/中/快；原版零售 RICH4.CFG 为最快 2）
    int animation = 1; // +1 動畫過程 0/1
    int music = 4;     // +2 音樂音量 0..4
    int sfx = 4;       // +3 音效音量 0..4
    int autosave = 1;  // +4 自動存檔 0/1
    int view = 1;      // +5 視窗組 0..2（0 日曆 / 1 小地圖 / 2 組合，原版預設 1）
    int calendar = 0;  // +12 日曆子頁 0 = 日視圖 / 1 = 月視圖
    bool dateOpen = false; // 日期設定對話框（Data#3.2）開啟中
    int dateYear = 2010, dateMonth = 1, dateDay = 1;
    int datePress = -1; // M1.38 日期框按下碼（原版 [0x474d78]：0..7 熱區，-1 無）
    int pressHZ = -1;   // M1.39 選項面板按下熱區（原版 [0x474d74]：0..15，-1 無）
    unsigned char hotkeys[28][2] = {};
    unsigned char hkBackup[28][2] = {};
    bool hkOpen = false;   // 快捷鍵表（Data#3.1）開啟中
    bool hkListen = false; // 等待按下新按鍵
    int hkSel = -1;
    bool hkFlash = false;  // M1.32 監聽中鍵格白塊閃爍（M1.34：原版 SetTimer 250ms xor 0x48bbaa）
    unsigned int hkFlashNext = 0;
    unsigned char hkOld[2] = {}; // M1.33：進入監聽時保存該項舊值（原版 [0x48bb8c]）
    int hkPress = 0; // M1.34 按下態：1..14 左列 / 16..29 右列（原版 [0x48bb9e]），0x64/0x65/0x66 三按鈕
    int confirm = 0;      // M1.35 是/否確認（原版 _rich4_ui_yesno）：1 重新遊戲 / 2 認輸投降 / 3 結束遊戲
    int confirmHover = 0; // M1.35 確認條懸停：0 無 / 1 YES / 2 NO
    bool helpRequest = false; // M1.35 遊戲說明（原版 _rich4_ui_help_entry）
    int hover = -1;    // 熱區 0..15（相對選項面板）
    int preview = -1;  // 曲目試聽 0..7（八首背景曲 Rich08/Rich16..22，見 fcn_00454d91）
    std::string notice;
    int noticeUntil = 0;
};

// 熱區表（相對選項面板左上 147,59；取自原版 rich4.exe 0x474b92）
static const int kOptHZ[16][4] = {
    {81, 17, 128, 33},    {89, 81, 152, 97},    {89, 113, 152, 129},  {227, 14, 327, 49},
    {227, 68, 327, 103},  {227, 119, 327, 154}, {18, 226, 177, 345},  {194, 314, 256, 344},
    {266, 314, 328, 344}, {98, 50, 113, 65},    {66, 82, 81, 97},     {66, 114, 81, 129},
    {98, 146, 113, 161},  {217, 214, 324, 236}, {217, 246, 324, 268}, {217, 278, 324, 300},
};

static void optionsDefaults(OptionsUiState &o) {
    // M3.20：原版源码默认 1，但原版零售安装的 RICH4.CFG 首字节为 2（最快）；
    // 为避免首次运行比用户原版体验慢一档，这里按零售配置默认最快。
    o.speed = 2;
    o.animation = 1;
    o.music = 4;
    o.sfx = 4;
    o.autosave = 1;
    o.view = 1;
    o.calendar = 0;
    o.dateOpen = false;
    o.dateYear = 2010;
    o.dateMonth = 1;
    o.dateDay = 1;
    o.datePress = -1;
    o.pressHZ = -1;
    std::memcpy(o.hotkeys, kHotkeyDefault, sizeof o.hotkeys);
    std::memcpy(o.hkBackup, kHotkeyDefault, sizeof o.hkBackup);
    o.hkOpen = false;
    o.hkListen = false;
    o.hkSel = -1;
    o.hkFlash = false;
    o.hkFlashNext = 0;
    o.hkOld[0] = o.hkOld[1] = 0;
    o.hkPress = 0;
    o.confirm = 0;
    o.confirmHover = 0;
    o.helpRequest = false;
    o.preview = -1;
    o.hover = -1;
    o.notice.clear();
    o.noticeUntil = 0;
}

static void optionsLoadConfig(OptionsUiState &o) {
    optionsDefaults(o);
    std::ifstream f(g_optionsCfgPath, std::ios::binary);
    if (!f) return;
    unsigned char b[72] = {};
    f.read(reinterpret_cast<char *>(b), (std::streamsize)sizeof b);
    if (f.gcount() < 8) return;
    if (b[0] <= 2) o.speed = b[0];
    o.animation = b[1] != 0 ? 1 : 0;
    if (b[2] <= 4) o.music = b[2];
    if (b[3] <= 4) o.sfx = b[3];
    o.autosave = b[4] != 0 ? 1 : 0;
    if (b[5] <= 2) o.view = b[5];
    o.calendar = (b[12] != 0) ? 1 : 0;
    if (f.gcount() >= 12) {
        const int dd = b[8], mm = b[9], yy = (int)b[10] | ((int)b[11] << 8);
        if (dd >= 1 && dd <= 31 && mm >= 1 && mm <= 12 && yy >= 1998 && yy <= 2100) {
            o.dateYear = yy;
            o.dateMonth = mm;
            o.dateDay = dd;
        }
    }
    if (f.gcount() >= 72) {
        for (int i = 0; i < kHotkeyCount; ++i) {
            const unsigned char vk = b[16 + i * 2];
            if (vk != 0) {
                o.hotkeys[i][0] = vk;
                o.hotkeys[i][1] = b[16 + i * 2 + 1];
            }
        }
    }
}

static void optionsSaveConfig(const OptionsUiState &o) {
    std::error_code ec;
    std::filesystem::path p(g_optionsCfgPath);
    if (p.has_parent_path()) std::filesystem::create_directories(p.parent_path(), ec);
    unsigned char b[72] = {};
    std::ifstream in(g_optionsCfgPath, std::ios::binary);
    if (in) in.read(reinterpret_cast<char *>(b), (std::streamsize)sizeof b);
    b[0] = (unsigned char)o.speed;
    b[1] = (unsigned char)o.animation;
    b[2] = (unsigned char)o.music;
    b[3] = (unsigned char)o.sfx;
    b[4] = (unsigned char)o.autosave;
    b[5] = (unsigned char)o.view;
    b[8] = (unsigned char)std::clamp(o.dateDay, 1, 31);
    b[9] = (unsigned char)std::clamp(o.dateMonth, 1, 12);
    b[10] = (unsigned char)(o.dateYear & 0xFF);
    b[11] = (unsigned char)((o.dateYear >> 8) & 0xFF);
    b[12] = (unsigned char)o.calendar;
    for (int i = 0; i < kHotkeyCount; ++i) {
        b[16 + i * 2] = o.hotkeys[i][0];
        b[16 + i * 2 + 1] = o.hotkeys[i][1];
    }
    std::ofstream out(g_optionsCfgPath, std::ios::binary | std::ios::trunc);
    if (out) out.write(reinterpret_cast<const char *>(b), (std::streamsize)sizeof b);
}

static int optionsHit(double lx, double ly) {
    const double x = lx - 147.0, y = ly - 59.0;
    if (x < 0 || y < 0 || x >= 347.0 || y >= 363.0) return -1;
    for (int i = 0; i < 16; ++i)
        if (x >= kOptHZ[i][0] && x < kOptHZ[i][2] && y >= kOptHZ[i][1] && y < kOptHZ[i][3]) return i;
    return -1;
}

// ---- 快捷鍵表（M0.57）：按鍵名稱、SDL sym → 原版虛擬鍵 ----
static int hotkeySymToVk(SDL_Keycode sym) {
    if (sym >= SDLK_a && sym <= SDLK_z) return 0x41 + (int)(sym - SDLK_a);
    if (sym >= SDLK_0 && sym <= SDLK_9) return 0x30 + (int)(sym - SDLK_0);
    if (sym >= SDLK_F1 && sym <= SDLK_F12) return 0x70 + (int)(sym - SDLK_F1);
    switch (sym) {
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return 0x0D;
    case SDLK_ESCAPE: return 0x1B;
    case SDLK_TAB: return 0x09;
    case SDLK_SPACE: return 0x20;
    case SDLK_UP: return 0x26;
    case SDLK_RIGHT: return 0x27;
    case SDLK_DOWN: return 0x28;
    case SDLK_LEFT: return 0x25;
    case SDLK_PAGEUP: return 0x21;
    case SDLK_PAGEDOWN: return 0x22;
    case SDLK_COMMA: return 0xBC;
    case SDLK_PERIOD: return 0xBE;
    case SDLK_BACKSPACE: return 0x08;
    default: return -1;
    }
}

// M1.33：原版 78 项键表（Rich4.exe 0x47edfa；名称来自键表字符串指针）
static std::string hotkeyVkName(unsigned char vk) {
    if (vk >= 0x41 && vk <= 0x5A) return std::string(1, (char)vk);
    if (vk >= 0x30 && vk <= 0x39) return std::string(1, (char)vk);
    if (vk >= 0x70 && vk <= 0x7B) return "F" + std::to_string(vk - 0x70 + 1);
    switch (vk) {
    case 0x08: return "BS";
    case 0x09: return "TAB";
    case 0x0D: return "ENTER";
    case 0x11: return "CTRL-";
    case 0x1B: return "ESC";
    case 0x20: return "SPACE";
    case 0x21: return "PG UP";
    case 0x22: return "PG DN";
    case 0x23: return "END";
    case 0x24: return "HOME";
    case 0x25: return "\xE2\x86\x90"; // ←
    case 0x26: return "\xE2\x86\x91"; // ↑
    case 0x27: return "\xE2\x86\x92"; // →
    case 0x28: return "\xE2\x86\x93"; // ↓
    case 0x2D: return "INS";
    case 0x6A: return "*";
    case 0x6B: return "+";
    case 0x6D: return "-";
    case 0x6F: return "/";
    case 0xBA: return ";";
    case 0xBB: return "=";
    case 0xBC: return "<";
    case 0xBD: return "-";
    case 0xBE: return ">";
    case 0xBF: return "?";
    case 0xC0: return "~";
    case 0xDB: return "[";
    case 0xDC: return "\\";
    case 0xDD: return "]";
    case 0xDE: return "'";
    default: return "";
    }
}

static bool hotkeyVkAllowed(unsigned char vk) { return !hotkeyVkName(vk).empty(); }

static std::string hotkeyKeyName(unsigned char vk, unsigned char mod) {
    // 原版 fcn_00410158：按 mod、vk 依次查表拼名；空键/未知键不显示
    std::string s;
    if (mod != 0) s = hotkeyVkName(mod);
    if (vk != 0) s += hotkeyVkName(vk);
    return s;
}

static int hotkeyScancodeToVk(SDL_Scancode sc) {
    if (sc >= SDL_SCANCODE_A && sc <= SDL_SCANCODE_Z) return 0x41 + (int)(sc - SDL_SCANCODE_A);
    if (sc >= SDL_SCANCODE_1 && sc <= SDL_SCANCODE_9) return 0x31 + (int)(sc - SDL_SCANCODE_1);
    if (sc == SDL_SCANCODE_0) return 0x30;
    if (sc >= SDL_SCANCODE_F1 && sc <= SDL_SCANCODE_F12) return 0x70 + (int)(sc - SDL_SCANCODE_F1);
    switch (sc) {
    case SDL_SCANCODE_BACKSPACE: return 0x08;
    case SDL_SCANCODE_TAB: return 0x09;
    case SDL_SCANCODE_RETURN:
    case SDL_SCANCODE_KP_ENTER: return 0x0D;
    case SDL_SCANCODE_LCTRL:
    case SDL_SCANCODE_RCTRL: return 0x11;
    case SDL_SCANCODE_ESCAPE: return 0x1B;
    case SDL_SCANCODE_SPACE: return 0x20;
    case SDL_SCANCODE_PAGEUP: return 0x21;
    case SDL_SCANCODE_PAGEDOWN: return 0x22;
    case SDL_SCANCODE_END: return 0x23;
    case SDL_SCANCODE_HOME: return 0x24;
    case SDL_SCANCODE_LEFT: return 0x25;
    case SDL_SCANCODE_UP: return 0x26;
    case SDL_SCANCODE_RIGHT: return 0x27;
    case SDL_SCANCODE_DOWN: return 0x28;
    case SDL_SCANCODE_INSERT: return 0x2D;
    case SDL_SCANCODE_KP_MULTIPLY: return 0x6A;
    case SDL_SCANCODE_KP_PLUS: return 0x6B;
    case SDL_SCANCODE_KP_MINUS: return 0x6D;
    case SDL_SCANCODE_KP_DIVIDE: return 0x6F;
    case SDL_SCANCODE_SEMICOLON: return 0xBA;
    case SDL_SCANCODE_EQUALS: return 0xBB;
    case SDL_SCANCODE_COMMA: return 0xBC;
    case SDL_SCANCODE_MINUS: return 0xBD;
    case SDL_SCANCODE_PERIOD: return 0xBE;
    case SDL_SCANCODE_SLASH: return 0xBF;
    case SDL_SCANCODE_GRAVE: return 0xC0;
    case SDL_SCANCODE_LEFTBRACKET: return 0xDB;
    case SDL_SCANCODE_BACKSLASH: return 0xDC;
    case SDL_SCANCODE_RIGHTBRACKET: return 0xDD;
    case SDL_SCANCODE_APOSTROPHE: return 0xDE;
    default: return 0;
    }
}

// M1.33：进入监听：保存旧值并把该项清 0（原版 loc_00411804）
static void hotkeyStartListen(OptionsUiState &o, int idx) {
    if (idx < 0 || idx >= kHotkeyCount) return;
    o.hkSel = idx;
    o.hkOld[0] = o.hotkeys[idx][0];
    o.hkOld[1] = o.hotkeys[idx][1];
    o.hotkeys[idx][0] = 0;
    o.hotkeys[idx][1] = 0;
    o.hkListen = true;
    o.hkFlash = false;
    o.hkFlashNext = 0;
}

// M1.33：按键捕获（原版 loc_0041183b）：表外键忽略；Ctrl→0x1100 继续监听；
// 普通键按位或入当前项，若与其他项重复则忽略并继续监听，否则写入并停止监听。
static bool hotkeyCaptureVk(OptionsUiState &o, int vk) {
    if (!o.hkListen || o.hkSel < 0 || o.hkSel >= kHotkeyCount) return false;
    if (vk <= 0 || vk > 0xFF || !hotkeyVkAllowed((unsigned char)vk)) return false;
    if (vk == 0x11) {
        o.hotkeys[o.hkSel][0] = 0;
        o.hotkeys[o.hkSel][1] = 0x11;
        return true;
    }
    const unsigned char w0 = (unsigned char)(o.hotkeys[o.hkSel][0] | (unsigned char)vk);
    const unsigned char w1 = o.hotkeys[o.hkSel][1];
    for (int i = 0; i < kHotkeyCount; ++i) {
        if (i == o.hkSel) continue;
        if (o.hotkeys[i][0] == w0 && o.hotkeys[i][1] == w1) return true; // 重复键：忽略，继续监听
    }
    o.hotkeys[o.hkSel][0] = w0;
    o.hotkeys[o.hkSel][1] = w1;
    o.hkListen = false;
    o.hkFlash = false;
    o.hkFlashNext = 0;
    return true;
}

// M1.33：快捷鍵窗口右键（原版 loc_00411915）：监听中恢复旧键并保持窗口；否则关闭窗口（不写配置）
static void hotkeyRightClick(OptionsUiState &o) {
    if (!o.hkOpen) return;
    if (o.hkListen) {
        if (o.hkSel >= 0 && o.hkSel < kHotkeyCount) {
            o.hotkeys[o.hkSel][0] = o.hkOld[0];
            o.hotkeys[o.hkSel][1] = o.hkOld[1];
        }
        o.hkListen = false;
    } else {
        o.hkOpen = false;
        o.hkSel = -1;
    }
    o.hkFlash = false;
    o.hkFlashNext = 0;
}

// M1.34：快捷鍵窗口左鍵按下（原版 loc_004113d9）：只記錄按下碼並播放原版音效，
// 實際動作在左鍵鬆開時才執行（原版 loc_0041170f）。鍵格在監聽中忽略（原版 [0x48bba6] 非零）。
static void hotkeyUiMouseDown(OptionsUiState &o, double lx, double ly, Audio *audio, bool audioOn) {
    if (!o.hkOpen) return;
    const int X = 156, Y = 72;
    const int x = (int)lx - X, y = (int)ly - Y;
    if (x < 0 || y < 0 || x >= 328 || y >= 336) return;
    auto snd = [&](int idx) {
        if (audio && audioOn) audio->playSfx(idx);
    };
    if (y >= 281 && y < 311) { // 原版按鈕列 y 0x119..0x137
        if (x >= 17 && x < 87) { // 原始設定
            o.hkPress = 0x64;
            snd(1);
        } else if (x >= 130 && x < 200) { // 取消
            o.hkPress = 0x65;
            snd(4); // 原版 ref_00482332→Effect#4
        } else if (x >= 242 && x < 312) { // 確定
            o.hkPress = 0x66;
            snd(2);
        }
        return;
    }
    if (y >= 25 && y < 25 + 14 * 16 && !o.hkListen) {
        const int r = (y - 25) / 16;
        if (x >= 105 && x < 160 && r < 14) {
            o.hkPress = r + 1;
            snd(1);
        } else if (x >= 257 && x < 312 && r < 14) {
            o.hkPress = 14 + r + 1;
            snd(1);
        }
    }
}

// M1.34：快捷鍵窗口左鍵鬆開（原版 loc_0041170f）：64=回預設並停止監聽（窗口保留），
// 65=取消（還原並關窗），66=寫入設定並關窗，1..29=進入該項監聽（原版 loc_00411804）。
static void hotkeyUiMouseUp(OptionsUiState &o) {
    if (!o.hkOpen || o.hkPress == 0) return;
    const int code = o.hkPress;
    o.hkPress = 0;
    o.hkFlash = false;
    o.hkFlashNext = 0;
    if (code == 0x64) {
        std::memcpy(o.hotkeys, kHotkeyDefault, sizeof o.hotkeys);
        o.hkListen = false;
        o.hkSel = -1;
        return;
    }
    if (code == 0x65) {
        // M1.70：原版 WM_LBUTTONUP(0x65) 只关闭窗口、不还原内存热键（本会话内已捕获的新键继续生效，不写配置）
        o.hkOpen = false;
        o.hkListen = false;
        o.hkSel = -1;
        return;
    }
    if (code == 0x66) {
        optionsSaveConfig(o);
        o.hkOpen = false;
        o.hkListen = false;
        o.hkSel = -1;
        return;
    }
    if (code >= 1 && code <= kHotkeyCount) hotkeyStartListen(o, code - 1);
}

static int hotkeyAction(const OptionsUiState &o, SDL_Keycode sym, Uint16 mod) {
    const int vk = hotkeySymToVk(sym);
    if (vk < 0) return -1;
    const unsigned char m = (mod & KMOD_CTRL) ? 0x11 : 0;
    for (int i = 0; i < kHotkeyCount; ++i)
        if (o.hotkeys[i][0] == vk && o.hotkeys[i][1] == m) return i;
    return -1;
}

static SDL_Scancode hotkeyVkToScancode(unsigned char vk) {
    if (vk >= 0x41 && vk <= 0x5A) return (SDL_Scancode)(SDL_SCANCODE_A + (vk - 0x41));
    if (vk >= 0x30 && vk <= 0x39) return (SDL_Scancode)(SDL_SCANCODE_0 + (vk - 0x30));
    switch (vk) {
    case 0x26: return SDL_SCANCODE_UP;
    case 0x27: return SDL_SCANCODE_RIGHT;
    case 0x28: return SDL_SCANCODE_DOWN;
    case 0x25: return SDL_SCANCODE_LEFT;
    case 0x20: return SDL_SCANCODE_SPACE;
    case 0x0D: return SDL_SCANCODE_RETURN;
    case 0x1B: return SDL_SCANCODE_ESCAPE;
    case 0x09: return SDL_SCANCODE_TAB;
    case 0x21: return SDL_SCANCODE_PAGEUP;
    case 0x22: return SDL_SCANCODE_PAGEDOWN;
    case 0xBC: return SDL_SCANCODE_COMMA;
    case 0xBE: return SDL_SCANCODE_PERIOD;
    default: return SDL_SCANCODE_UNKNOWN;
    }
}

static bool hotkeyHeld(const OptionsUiState &o, int action) {
    if (action < 0 || action >= kHotkeyCount) return false;
    const SDL_Scancode sc = hotkeyVkToScancode(o.hotkeys[action][0]);
    if (sc == SDL_SCANCODE_UNKNOWN) return false;
    const Uint8 *ks = SDL_GetKeyboardState(nullptr);
    if (!ks[sc]) return false;
    const bool wantCtrl = o.hotkeys[action][1] == 0x11;
    const bool ctrl = (SDL_GetModState() & KMOD_CTRL) != 0;
    return wantCtrl == ctrl;
}

static void renderHotkeyDialog(Framebuffer &fb, Assets &assets, const OptionsUiState &o) {
    const int X = 156, Y = 72;
    if (const Image *img = assets.frame(Archive::Data, 3, 1)) fb.blit(*img, X, Y);
    auto put = [&](const std::string &s, int px, uint32_t rgb, int cx, int cy) {
        bool ascii = true;
        for (unsigned char c : s)
            if (c >= 0x80) { ascii = false; break; }
        // 本机 GDI 的 FW_BOLD 找不到中文字形时只会画 tofu，中文改用常规字重 + 右移 1px 假粗体
        const Image &sh = textImage(s, px, 0x101010u, ascii, 0);
        const Image &fg = textImage(s, px, rgb, ascii, 0);
        const int ox = cx - fg.w / 2, oy = cy - fg.h / 2;
        fb.blitBlend(sh, ox + 1, oy + 1);
        fb.blitBlend(fg, ox, oy);
        if (!ascii) fb.blitBlend(fg, ox + 1, oy);
    };
    // M1.31：原版富4鍵表（_rich4_ui_options_entry 2820-2845 行动名 + fcn_00410158 键名）：
    // 行 14 笔/列 16px 间距，左列 x=62/132、右列 x=208/284，y=33+16*row，12px 粗体+黑影居中；
    // 键名 0..7 白、8..27 黄 (0xF0F000)；聆听中的键格以闪白块覆盖。
    const bool selValid = o.hkListen && o.hkSel >= 0 && o.hkSel < kHotkeyCount;
    if (selValid && o.hkFlash) {
        // M1.32：原版計時器 (rich4_ui_options.asm 2048-2100) 以 (x-26,y-7) 起 53×13 白塊覆蓋鍵格
        const bool right = o.hkSel >= 14;
        const int row = right ? o.hkSel - 14 : o.hkSel;
        fb.fillRect(X + (right ? 284 : 132) - 26, Y + 33 + 16 * row - 7, 53, 13, 0xF0F0F0u);
    }
    // M1.82：按下態改用原版 fcn_00451b9e 精確效果（右/下開區間矩形，內容右/下移 1px + 頂列/左列壓暗 -16；
    // rich4.asm 22031-22255 的快捷鍵表按下熱區與 main.cpp M1.34 矩形一致）
    auto pressedRect = [&](int rx, int ry, int rw, int rh) { tradePressedEffect(fb, rx, ry, rw, rh); };
    if (o.hkPress != 0) {
        if (o.hkPress == 0x64) pressedRect(X + 17, Y + 281, 70, 30);
        else if (o.hkPress == 0x65) pressedRect(X + 130, Y + 281, 70, 30);
        else if (o.hkPress == 0x66) pressedRect(X + 242, Y + 281, 70, 30);
        else if (o.hkPress >= 1 && o.hkPress <= 14)
            pressedRect(X + 105, Y + 25 + 16 * (o.hkPress - 1), 55, 15);
        else if (o.hkPress >= 16 && o.hkPress <= 29)
            pressedRect(X + 257, Y + 25 + 16 * (o.hkPress - 16), 55, 15);
    }
    for (int i = 0; i < kHotkeyCount; ++i) {
        const bool right = i >= 14;
        const int row = right ? i - 14 : i;
        const int ay = Y + 33 + 16 * row;
        put(kHotkeyNames[i], 12, 0xF0F0F0u, X + (right ? 208 : 62), ay);
        const bool flashCell = selValid && o.hkSel == i && o.hkFlash;
        const std::string keyName = hotkeyKeyName(o.hotkeys[i][0], o.hotkeys[i][1]);
        if (!keyName.empty())
            put(keyName, 12, flashCell ? 0x000000u : (i < 8 ? 0xF0F0F0u : 0xF0F000u),
                X + (right ? 284 : 132), ay);
    }
    // 底部三按鈕文字（原版 _rich4_ui_options_entry 2797-2811：15px 黑字居中）
    put("原始設定", 15, 0x000000u, X + 52, Y + 296);
    put("取 消", 15, 0x000000u, X + 165, Y + 296);
    put("確 定", 15, 0x000000u, X + 278, Y + 296);
}

// M1.38：日期設定對話框（原版 rich4_ui_options.asm fcn_0040ff4b / fcn_00410ac3 / fcn_004119e3）
static bool dateIsLeapYear(int y) { return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0); }
static int dateDaysInMonth(int y, int m) {
    static const int d[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    if (m < 1 || m > 12) return 30;
    return (m == 2 && dateIsLeapYear(y)) ? 29 : d[m - 1];
}
static int dateWeekday(int y, int m, int d) { // 0=週日 .. 6=週六
    static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) y -= 1;
    return ((y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7 + 7) % 7;
}
// 原版 0x474ce8：日期框 8 個熱區（相對 199×220 對話框）：月上/下、年上/下、系統/取消/確定、日曆
static const int kDateHZ[8][4] = {
    {74, 21, 90, 31}, {74, 31, 90, 41}, {160, 21, 176, 31}, {160, 31, 176, 41},
    {9, 180, 64, 210}, {72, 180, 127, 210}, {134, 180, 189, 210}, {15, 70, 181, 177},
};
static const char *kDateMonths[13] = {"", "一月", "二月", "三月", "四月", "五月", "六月",
                                      "七月", "八月", "九月", "十月", "十一月", "十二月"};
static const char *kDateButtons[3] = {"系 統", "取 消", "確 定"};
static const int kDateButtonCx[3] = {38, 101, 163};

static void renderDateDialog(Framebuffer &fb, Assets &assets, const OptionsUiState &o) {
    const int X = 221, Y = 130; // 原版 (0x140 - frame.w/2, 0xf0 - frame.h/2)
    if (const Image *img = assets.frame(Archive::Data, 3, 2)) fb.blit(*img, X, Y);
    // 左框 = 月份名（原版 0x474cd4/0x474cd6），右框 = 年份（0x474cd8/0x474cda）；15px 黑字居中
    drawTextCentered(fb, kDateMonths[std::clamp(o.dateMonth, 1, 12)], 15, 0x101010u, X + 48, Y + 32);
    drawTextCentered(fb, std::to_string(o.dateYear), 15, 0x101010u, X + 133, Y + 30);
    // 日曆：首日 (28 + 23*weekday, 80)，每格 +23x / +18y，到 x==166 換行（原版 loc_00410073）
    const int dim = dateDaysInMonth(o.dateYear, o.dateMonth);
    const int wd = dateWeekday(o.dateYear, o.dateMonth, 1);
    int cx = X + 28 + 23 * wd;
    int cy = Y + 80;
    for (int d = 1; d <= dim; ++d) {
        if (d == o.dateDay) {
            fb.fillRect(cx - 10, cy - 6, 20, 16, 0xFF51916Cu); // 原版 0x51916c 選中日底色
            drawTextCentered(fb, std::to_string(d), 15, 0xFFFFFFu, cx, cy);
        } else {
            drawTextCentered(fb, std::to_string(d), 15, 0x101010u, cx, cy);
        }
        if (cx == X + 166) { cx = X + 28; cy += 18; } else cx += 23;
    }
    // 底部三按鈕：常態文字（原版入口 fcn_004119e3 烘進 frame2）；按下態疊 frame14（56×31）+ 文字 +1px
    for (int b = 0; b < 3; ++b) {
        const int rx = X + kDateHZ[4 + b][0], ry = Y + kDateHZ[4 + b][1];
        if (o.datePress == 4 + b) {
            if (const Image *btn = assets.frame(Archive::Data, 3, 14)) fb.blit(*btn, rx, ry);
            drawTextCentered(fb, kDateButtons[b], 15, 0x101010u, X + kDateButtonCx[b] + 1, Y + 196 + 1);
        } else {
            drawTextCentered(fb, kDateButtons[b], 15, 0x101010u, X + kDateButtonCx[b], Y + 196);
        }
    }
    // 月/年箭頭按下圖：上箭頭 rect0/2 → frame12，下箭頭 rect1/3 → frame13（原版 +0x9c/+0xa8）
    for (int i = 0; i < 4; ++i) {
        if (o.datePress != i) continue;
        const Image *ar = assets.frame(Archive::Data, 3, (i == 0 || i == 2) ? 12 : 13);
        if (ar) fb.blit(*ar, X + kDateHZ[i][0], Y + kDateHZ[i][1]);
    }
}

static void renderOptionsUi(Framebuffer &fb, Assets &assets, const OptionsUiState &o, const Game *game) {
    if (!o.open) return;
    (void)game;
    const int PX = 147, PY = 59;
    if (const Image *bg = assets.frame(Archive::Data, 3, 0)) fb.blit(*bg, PX, PY);
    // M1.30：原版 Data#3.10/11（177×174）按 mode 贴到帧 0 的 (168,2)，含右侧三格图标
    if (const Image *modeImg = assets.frame(Archive::Data, 3, 10 + std::clamp(o.mode, 0, 1)))
        fb.blit(*modeImg, PX + 168, PY + 2);
    // M1.39：原版按下態（fcn_004105f4）：三功能列按下疊 Data#3.6（101×36，透明底米色邊框）
    if (o.pressHZ >= 3 && o.pressHZ <= 5) {
        if (const Image *f6 = assets.frame(Archive::Data, 3, 6))
            fb.blit(*f6, PX + kOptHZ[o.pressHZ][0], PY + kOptHZ[o.pressHZ][1]);
    }
    // 原版 10 个静态标签（rich4.exe 0x474a54[0..9] / 0x474b38 前 10 行；15px 黑，字距 1）
    auto optLabel = [&](const std::string &s, int lx, int ly, int align) {
        const Image &t = textImage(s, 15, 0x000000u, false, 1);
        if (align == 5)
            fb.blitBlend(t, PX + lx - 2, PY + ly - t.h / 2); // 左对齐垂直居中
        else
            fb.blitBlend(t, PX + lx - t.w / 2, PY + ly - t.h / 2); // 居中对齐
    };
    optLabel("遊戲速度", 14, 25, 5);
    optLabel("動畫過程", 14, 58, 5);
    optLabel("音 樂", 14, 90, 5);
    optLabel("音 效", 14, 122, 5);
    optLabel("自動存檔", 14, 155, 5);
    optLabel("樂  曲", 49, 202, 2);
    optLabel("視  窗", 209, 202, 2);
    optLabel("日、月曆", 286, 226, 2);
    optLabel("縮小地圖", 286, 258, 2);
    optLabel("組合畫面", 286, 290, 2);
    // 原版读数标记（fcn_0040fd49）：选中格叠 Data#3.5（15×16 高亮纹理）、开关/单选叠 Data#3.9（15×15 红点）
    const Image *hl = assets.frame(Archive::Data, 3, 5);
    const Image *dot = assets.frame(Archive::Data, 3, 9);
    if (hl)
        for (int i = 0; i <= std::clamp(o.speed, 0, 2); ++i) fb.blit(*hl, PX + 81 + 16 * i, PY + 17);
    if (dot && o.animation) fb.blit(*dot, PX + 98, PY + 50);
    if (hl && o.music > 0)
        for (int i = 0; i < std::min(o.music, 4); ++i) fb.blit(*hl, PX + 89 + 16 * i, PY + 81);
    if (dot && o.music > 0) fb.blit(*dot, PX + 66, PY + 82);
    if (hl && o.sfx > 0)
        for (int i = 0; i < std::min(o.sfx, 4); ++i) fb.blit(*hl, PX + 89 + 16 * i, PY + 113);
    if (dot && o.sfx > 0) fb.blit(*dot, PX + 66, PY + 114);
    if (dot && o.autosave) fb.blit(*dot, PX + 98, PY + 146);
    if (dot) {
        static const int kViewDotY[3] = {218, 250, 281};
        fb.blit(*dot, PX + 218, PY + kViewDotY[std::clamp(o.view, 0, 2)]);
    }
    // 曲目清單（fcn_0040fc57）：原版 8 首名，12px 白字黑描边（字距 1），x=26 左对齐垂直居中 y=233+15i；播放中行红框
    static const char *kSongNames[8] = {
        "1.星際總動員", "2.重回侏儸紀", "3.夢幻伊甸園", "4.打拼為將來",
        "5.椰林風情畫", "6.浪漫月世界", "7.熱情的夏夜", "8.漫步星空下"};
    for (int r = 0; r < 8; ++r) {
        const int lyc = 233 + 15 * r;
        if (o.preview == r) {
            const uint32_t c = 0xFF0000u;
            fb.fillRect(PX + 18, PY + 226 + 15 * r, 160, 1, c);
            fb.fillRect(PX + 18, PY + 226 + 15 * r + 13, 160, 1, c);
            fb.fillRect(PX + 18, PY + 226 + 15 * r, 1, 14, c);
            fb.fillRect(PX + 177, PY + 226 + 15 * r, 1, 14, c);
        }
        const Image &t = textImage(kSongNames[r], 12, 0xF0F0F0u, true, 1);
        const Image &sh = textImage(kSongNames[r], 12, 0x101010u, true, 1);
        fb.blitBlend(sh, PX + 26 + 1 - 2, PY + lyc - t.h / 2 + 1);
        fb.blitBlend(t, PX + 26 - 2, PY + lyc - t.h / 2);
    }
    // 右侧三功能格（原版 a54[mode*3+12..14] 画在 Data#3.(10+mode) 内 (108,31/85/136) → 面板 (276,33/87/138)）
    if (o.mode == 1) {
        optLabel("重新遊戲", 276, 33, 2);
        optLabel("認輸投降", 276, 87, 2);
        optLabel("結束遊戲", 276, 138, 2);
    } else {
        optLabel("日期更改", 276, 33, 2);
        optLabel("熱鍵設定", 276, 87, 2);
        optLabel("遊戲說明", 276, 138, 2);
    }
    // M1.39：原版正常態用 Data#3.0 自帶按鈕框；fcn_004106c1 僅在按下時貼 Data#3.3（取消）/3.4（確定）
    if (o.pressHZ == 7) {
        if (const Image *bca = assets.frame(Archive::Data, 3, 3)) fb.blit(*bca, PX + 194, PY + 314);
    } else if (o.pressHZ == 8) {
        if (const Image *bok = assets.frame(Archive::Data, 3, 4)) fb.blit(*bok, PX + 266, PY + 314);
    }
    {
        const Image &t1 = textImage("取 消", 20, 0x000000u, false, 1);
        const Image &t2 = textImage("確 定", 20, 0x000000u, false, 1);
        fb.blitBlend(t1, PX + 224 - t1.w / 2, PY + 328 - t1.h / 2);
        fb.blitBlend(t2, PX + 296 - t2.w / 2, PY + 328 - t2.h / 2);
    }
    if (!o.notice.empty() && (int)SDL_GetTicks() < o.noticeUntil)
        drawTextBlock(fb, o.notice, 12, 0xF8F0C0, 0x101010, 320, 450, false);
    if (o.dateOpen) renderDateDialog(fb, assets, o);
    if (o.hkOpen) renderHotkeyDialog(fb, assets, o);
    if (o.confirm != 0) {
        // M1.35：原版 _rich4_ui_yesno（Data#440，96×48，3 帧：常态/YES/NO），居中 (320,200)
        const int f = o.confirmHover == 1 ? 1 : (o.confirmHover == 2 ? 2 : 0);
        if (const Image *img = assets.frame(Archive::Data, 440, f)) fb.blit(*img, 272, 176);
    }
}

static void optionsUiCancel(OptionsUiState &o, Audio *audio, bool audioOn) {
    optionsLoadConfig(o);
    o.open = false;
    o.hover = -1;
    o.preview = -1;
    if (audio && audioOn) {
        audio->setMusicVolume(o.music);
        audio->setSfxVolume(o.sfx);
    }
}

// M1.35：選項面板按下/鬆開模型（原版 rich4_ui_options.asm fcn_004103a3 / fcn_0045367e）。
// 原版沒有 WM_MOUSEMOVE 熱區高亮：0..15 在左鍵按下即動作，鬆開只處理 3..8，
// 3..5 在 mode1 進入是/否確認（_rich4_ui_yesno），在 mode0 開啟日期/快捷鍵/說明子窗口。
static void optionsConfirmResolve(OptionsUiState &o, bool yes, Game *game, Audio *audio, bool audioOn) {
    (void)audio;
    (void)audioOn;
    const int act = o.confirm;
    o.confirm = 0;
    o.confirmHover = 0;
    if (!yes) return;
    if (act == 1) {
        // 重新遊戲：fcn_00411aa3 今日日期寫回設定 → 回標題主選單
        std::time_t t = std::time(nullptr);
        std::tm lt{};
        localtime_s(&lt, &t);
        o.dateYear = lt.tm_year + 1900;
        o.dateMonth = lt.tm_mon + 1;
        o.dateDay = lt.tm_mday;
        optionsSaveConfig(o);
        o.resultAction = 1;
        o.open = false;
        o.hover = -1;
        o.preview = -1;
        o.notice.clear();
    } else if (act == 2) {
        // 認輸投降（_rich4_player_surrender）
        if (game && game->surrenderCurrent()) {
            o.open = false;
            o.hover = -1;
            o.preview = -1;
            o.notice.clear();
        }
    } else if (act == 3) {
        // 結束遊戲：fcn_00411b46 寫設定並結束程式
        optionsSaveConfig(o);
        o.resultAction = 2;
        o.open = false;
        o.hover = -1;
        o.preview = -1;
        o.notice.clear();
    }
}

static void optionsConfirmHoverAt(OptionsUiState &o, double lx, double ly, Audio *audio, bool audioOn) {
    if (o.confirm == 0) return;
    int nh = 0;
    if (ly >= 176 && ly < 224) {
        if (lx >= 272 && lx < 320) nh = 1;
        else if (lx >= 320 && lx < 368) nh = 2;
    }
    if (nh != o.confirmHover) {
        if (nh != 0 && audio && audioOn) audio->playSfx(0);
        o.confirmHover = nh;
    }
}

// M1.38：日期設定對話框左鍵按下（原版 loc_00410bc8）：只記錄按下碼（[0x474d78]）並播
// 音效（系統=UI[1]→Effect#1、取消=UI[3]→Effect#4、確定=UI[2]→Effect#2）；日曆格在按下時立即改日期（原版 loc_00410e78）。
// 月/年箭頭、三按鈕的動作在鬆開時才執行（原版 loc_00410f3d）。
static void optionsUiDateMouseDown(OptionsUiState &o, double lx, double ly, Audio *audio, bool audioOn) {
    const int x = (int)lx - 221, y = (int)ly - 130;
    o.datePress = -1;
    if (x < 0 || y < 0 || x >= 199 || y >= 220) return;
    int idx = -1;
    for (int i = 0; i < 8; ++i)
        if (x >= kDateHZ[i][0] && x < kDateHZ[i][2] && y >= kDateHZ[i][1] && y < kDateHZ[i][3]) { idx = i; break; }
    if (idx < 0) return;
    o.datePress = idx;
    auto snd = [&](int id) { if (audio && audioOn) audio->playSfx(id); };
    if (idx == 0 || idx == 1 || idx == 2 || idx == 3) { snd(1); return; } // 月/年箭頭
    if (idx == 4) { snd(1); return; }                                     // 系統（今日）
    if (idx == 5) { snd(4); return; }                                     // 取消（原版 ref_00482332→Effect#4）
    if (idx == 6) { snd(2); return; }                                     // 確定
    if (idx == 7) { // 日曆：以日號中心 ±10x / ±8y 命中，立即改寫日（原版只改 byte0）
        snd(1);
        const int dim = dateDaysInMonth(o.dateYear, o.dateMonth);
        const int wd = dateWeekday(o.dateYear, o.dateMonth, 1);
        int cx = 28 + 23 * wd, cy = 80;
        for (int d = 1; d <= dim; ++d) {
            if (x >= cx - 10 && x < cx + 10 && y >= cy - 8 && y < cy + 8) { o.dateDay = d; break; }
            if (cx == 166) { cx = 28; cy += 18; } else cx += 23;
        }
    }
}

// M1.38：日期設定對話框左鍵鬆開（原版 loc_00410f3d）：0 月-1（1→12）、1 月+1（12→1）、
// 2 年-1（不低於 1998）、3 年+1、4 系統=今日、5 取消（回傳 -1 關窗）、6 確定（回傳日期並關窗）。
// 7（日曆格）鬆開無動作。原版不校正日數（例如 1/31 → 2 月仍保留 31，2/31 不畫選中格）。
static void optionsUiDateMouseUp(OptionsUiState &o, Game *game) {
    const int idx = o.datePress;
    o.datePress = -1;
    if (idx < 0 || idx > 6) return;
    switch (idx) {
    case 0: o.dateMonth = (o.dateMonth <= 1) ? 12 : o.dateMonth - 1; break;
    case 1: o.dateMonth = (o.dateMonth >= 12) ? 1 : o.dateMonth + 1; break;
    case 2:
        if (o.dateYear > 1998) --o.dateYear;
        break;
    case 3: ++o.dateYear; break;
    case 4: {
        std::time_t t = std::time(nullptr);
        std::tm lt{};
        localtime_s(&lt, &t);
        o.dateYear = lt.tm_year + 1900;
        o.dateMonth = lt.tm_mon + 1;
        o.dateDay = lt.tm_mday;
        break;
    }
    case 5: o.dateOpen = false; break; // 取消：不寫入日期
    case 6:
        if (game) game->debugSetDate(o.dateYear, o.dateMonth, o.dateDay);
        o.dateOpen = false;
        break;
    default: break;
    }
}

// M1.38：日期對話框右鍵（原版 WM_RBUTTONUP → loc_0041104c）：取消關閉，回傳 -1，不播音效。
static void optionsUiDateCancel(OptionsUiState &o) {
    o.dateOpen = false;
    o.datePress = -1;
}

static void optionsUiMouseDown(OptionsUiState &o, double lx, double ly, Game *game, Audio *audio, bool audioOn) {
    if (o.hkOpen || o.confirm != 0) return;
    if (o.dateOpen) {
        optionsUiDateMouseDown(o, lx, ly, audio, audioOn);
        return;
    }
    const int hz = optionsHit(lx, ly);
    if (hz < 0) {
        o.pressHZ = -1;
        return;
    }
    o.pressHZ = hz;
    const int rx = (int)lx - 147, ry = (int)ly - 59;
    auto snd = [&](int id) {
        if (audio && audioOn) audio->playSfx(id);
    };
    switch (hz) {
    case 0: snd(1); o.speed = std::clamp((rx - 81) / 16, 0, 2); break;
    case 1:
        snd(1);
        o.music = std::clamp((rx - 89) / 16, 0, 3) + 1;
        break;
    case 2:
        snd(1);
        o.sfx = std::clamp((rx - 89) / 16, 0, 3) + 1;
        break;
    case 3: case 4: case 5: snd(1); break; // 按下只播音；動作在鬆開時
    case 6:
        if (o.music == 0) snd(3); // 原版 fcn_00410668：音樂關閉時播錯誤音
        else {
            o.preview = std::clamp((ry - 226) / 15, 0, 7);
            // 原版 fcn_00454d91：曲目列表播放的是八首背景曲（Rich08/Rich16..22），
            // 不是 midi01..08 的主题音乐。先结束当前主题，再切到所选背景曲。
            if (audio && audioOn) {
                audio->setTheme(0);
                audio->playBackground(o.preview + 1);
            }
        }
        break;
    case 7: snd(4); break; // 取消按下音 UI[4]
    case 8: snd(2); break; // 確定按下音 UI[2]
    case 9: snd(1); o.animation ^= 1; break;
    case 10:
        snd(1);
        o.music = (o.music == 0) ? 4 : 0;
        break;
    case 11:
        snd(1);
        o.sfx = (o.sfx == 0) ? 4 : 0;
        break;
    case 12: snd(1); o.autosave ^= 1; break;
    case 13: case 14: case 15: snd(1); o.view = hz - 13; break;
    default: break;
    }
}

static void optionsUiMouseUp(OptionsUiState &o, double lx, double ly, Game *game, Audio *audio, bool audioOn) {
    o.pressHZ = -1;
    if (o.hkOpen) return;
    if (o.confirm != 0) {
        // M1.49：原版 fcn_0045367e 在左鍵鬆開時按「懸停」判定（hover 0 不執行；
        // YES → UI[2]，NO → UI[3]，對應本專案 playSfx 2 / 4）
        (void)lx;
        (void)ly;
        if (o.confirmHover == 1) {
            if (audio && audioOn) audio->playSfx(2);
            optionsConfirmResolve(o, true, game, audio, audioOn);
        } else if (o.confirmHover == 2) {
            if (audio && audioOn) audio->playSfx(4);
            optionsConfirmResolve(o, false, game, audio, audioOn);
        }
        return;
    }
    if (o.dateOpen) {
        optionsUiDateMouseUp(o, game);
        return;
    }
    const int hz = optionsHit(lx, ly);
    if (hz < 3 || hz > 8) return;
    if (o.mode == 1) {
        if (hz >= 3 && hz <= 5) {
            o.confirm = hz - 2; // 3 重新遊戲→1，4 認輸投降→2，5 結束遊戲→3
            o.confirmHover = 0;
            return;
        }
        // M3.33：游戏内选项同样保留「取消 / 确定」按钮（09 §7.2 仅 3..5 改为系统菜单确认）。
        if (hz == 7) {
            o.preview = -1;
            optionsUiCancel(o, audio, audioOn);
            return;
        }
        if (hz == 8) {
            optionsSaveConfig(o);
            if (game) game->setAnimationEnabled(o.animation != 0);
            if (game) game->setSpeedIndex(o.speed);
            if (audio && audioOn) {
                audio->setMusicVolume(o.music);
                audio->setSfxVolume(o.sfx);
            }
            o.open = false;
            o.hover = -1;
            o.preview = -1;
            o.notice.clear();
        }
        return;
    }
    switch (hz) {
    case 3:
        if (game) {
            o.dateYear = game->dateYear();
            o.dateMonth = game->dateMonth();
            o.dateDay = game->dateDay();
            o.datePress = -1;
            o.dateOpen = true;
        }
        break;
    case 4:
        std::memcpy(o.hkBackup, o.hotkeys, sizeof o.hotkeys);
        o.hkOpen = true;
        o.hkListen = false;
        o.hkSel = -1;
        o.hkPress = 0;
        break;
    case 5:
        o.helpRequest = true; // 遊戲說明：_rich4_ui_help_entry(-1,-1)
        break;
    case 7:
        o.preview = -1;
        optionsUiCancel(o, audio, audioOn);
        break;
    case 8:
        optionsSaveConfig(o);
        if (game) game->setAnimationEnabled(o.animation != 0);
        if (game) game->setSpeedIndex(o.speed);
        if (audio && audioOn) {
            audio->setMusicVolume(o.music);
            audio->setSfxVolume(o.sfx);
        }
        o.open = false;
        o.hover = -1;
        o.preview = -1;
        o.notice.clear();
        break;
    default: break;
    }
}

// 測試/相容包裝：一次按下+鬆開（原版「點擊」）
static void optionsUiClick(OptionsUiState &o, double lx, double ly, Game *game, Audio *audio, bool audioOn) {
    optionsUiMouseDown(o, lx, ly, game, audio, audioOn);
    optionsUiMouseUp(o, lx, ly, game, audio, audioOn);
}

// M1.49：原版 fcn_0045367e 右鍵鬆開 = 否（播 UI[3] 並關閉確認框）；其餘照舊
static void optionsUiRightClick(OptionsUiState &o, Game *game, Audio *audio, bool audioOn) {
    if (o.confirm != 0) {
        if (audio && audioOn) audio->playSfx(4);
        optionsConfirmResolve(o, false, game, audio, audioOn);
    } else if (o.dateOpen) {
        optionsUiDateCancel(o);
    } else if (o.hkOpen) {
        hotkeyRightClick(o);
    } else {
        optionsUiCancel(o, audio, audioOn);
    }
}

// --- 說明視窗（M0.42，Help.mkf / rich4_ui_help_entry） ---
// 章節與子題名取自原版 rich4.exe 資料表（helpdata.h，UTF-8）；
// 正文為 Help.mkf 資源 1..99（Big5，以 0x00 分行）。
struct HelpUiState {
    bool open = false;
    int chapter = 0;
    int sub = 0;
    int subScroll = 0;
    int page = 0;
    int lastRes = -1;
    int hover = -1; // M0.95 悬停目标：100+i 章、200+i 子题
    int hoverHit = -1; // M2.01：原版六矩形懸停索引
    int pressHit = -1; // M2.01：原版按下態（2 上捲 / 3 下捲 / 4 上一頁 / 5 下一頁）
    bool pagerVisible = false; // M2.14：原版 [0x48c5ec]，正文有分頁時顯示/允許翻頁箭頭
    std::vector<std::string> lines; // 當前子題的換行後正文行
    std::vector<int> pageStarts; // M2.14：各頁起始行索引（原版 '@' 或 14 行分頁）
};

static const int kHelpX = 120, kHelpY = 40, kHelpW = 400, kHelpH = 400;
static const int kHelpSubRows = 8;
static const int kHelpTextRows = 14; // 原版 fcn_0044dfb4：esi 0..0xd 共 14 行

static std::string helpSubName(int chapter, int sub) {
    if (chapter < 0 || chapter >= 8) return std::string();
    const int idx = r4help::kHelpSubOffset[chapter] + sub;
    if (idx < 0 || idx >= 99) return std::string();
    return r4help::kHelpSubtopics[idx];
}

static int helpTextPageCount(const HelpUiState &h) {
    return h.pageStarts.empty() ? 1 : (int)h.pageStarts.size();
}

static void helpUiLoadText(HelpUiState &h, Assets &assets) {
    const int res = r4help::kHelpChapterStart[h.chapter] + h.sub;
    if (h.lastRes == res) return;
    h.lastRes = res;
    h.page = 0;
    h.lines.clear();
    h.pageStarts.clear();
    h.pageStarts.push_back(0);
    h.pagerVisible = false;
    std::vector<uint8_t> data;
    if (!assets.archive(Archive::Help).readResource(res, data)) return;
    std::string cur;
    // M2.14：原版 fcn_0044dfb4 以 NUL 分行直接繪字（不按 12 欄折行、保留內部空行與 '@' 標記行）
    for (uint8_t b : data) {
        if (b == 0) {
            h.lines.push_back(big5ToUtf8(cur.c_str()));
            cur.clear();
        } else {
            cur.push_back((char)b);
        }
    }
    if (!cur.empty()) h.lines.push_back(big5ToUtf8(cur.c_str()));

    auto isMarker = [&h](int i) {
        return i >= 0 && i < (int)h.lines.size() && !h.lines[i].empty() && h.lines[i][0] == '@';
    };
    // 原版 fcn_0044dd9f 的前翻邏輯：目前頁起點往後畫滿 14 行或遇到 '@' 即為下一頁起點
    auto nextPage = [&](int start, bool *pager) -> int {
        const int n = (int)h.lines.size();
        int p = start;
        if (p < n && isMarker(p)) ++p;
        int count = 0;
        while (p < n) {
            ++p;
            ++count;
            if (p < n && isMarker(p)) {
                if (pager) *pager = true;
                return p;
            }
            if (count >= kHelpTextRows) {
                if (pager) *pager = true;
                return (p < n) ? p : -1;
            }
            if (p >= n) break;
        }
        if (pager) *pager = false;
        return -1;
    };
    bool pager = false;
    int s = 0;
    int ns = nextPage(0, &pager);
    h.pagerVisible = pager;
    while (ns >= 0 && ns > s) {
        h.pageStarts.push_back(ns);
        s = ns;
        ns = nextPage(s, nullptr);
    }
}

static void helpUiOpen(HelpUiState &h, Assets &assets) {
    h.open = true;
    h.chapter = 0;
    h.sub = 0;
    h.subScroll = 0;
    h.page = 0;
    h.lastRes = -1;
    h.hoverHit = -1;
    h.pressHit = -1;
    h.lines.clear();
    helpUiLoadText(h, assets);
}

static void helpUiSelectChapter(HelpUiState &h, Assets &assets, int ch) {
    h.chapter = std::clamp(ch, 0, 7);
    h.sub = 0;
    h.subScroll = 0;
    h.page = 0;
    h.lastRes = -1;
    helpUiLoadText(h, assets);
}

static void helpUiSelectSub(HelpUiState &h, Assets &assets, int si) {
    const int count = r4help::kHelpChapterCount[h.chapter];
    if (si < 0 || si >= count) return;
    h.sub = si;
    h.page = 0;
    h.lastRes = -1;
    helpUiLoadText(h, assets);
}

static void helpUiEnsureVisible(HelpUiState &h) {
    const int count = r4help::kHelpChapterCount[h.chapter];
    const int maxScroll = std::max(0, count - kHelpSubRows);
    if (h.sub < h.subScroll) h.subScroll = h.sub;
    if (h.sub >= h.subScroll + kHelpSubRows) h.subScroll = h.sub - kHelpSubRows + 1;
    h.subScroll = std::clamp(h.subScroll, 0, maxScroll);
}

static void renderHelpUi(Framebuffer &fb, Assets &assets, const HelpUiState &h) {
    if (!h.open) return;
    if (const Image *bg = assets.frame(Archive::Help, 0, 0)) fb.blit(*bg, kHelpX, kHelpY);
    auto blitHelp = [&](int frame, int x, int y) {
        // M2.01：Help.mkf 資源 0 為 12 幀面板（幀 0 框架、1..11 高亮/按鈕/箭頭）
        if (const Image *img = assets.frame(Archive::Help, 0, frame)) fb.blit(*img, x, y);
    };
    // M2.01：左欄 8 個章節（原版 frame1 高亮，12px 0x101010 居中）
    for (int i = 0; i < 8; ++i) {
        if (i == h.chapter) blitHelp(1, kHelpX + 26, kHelpY + 58 + 36 * i);
        drawTextCentered(fb, r4help::kHelpChapters[i], 12, 0x101010u, kHelpX + 59, kHelpY + 73 + 36 * i, false);
    }
    // 中欄：章節標題 + 8 行 34px 子題清單（frame2 未選 / frame3 選中，15px 0x101010 居中）
    drawTextCentered(fb, r4help::kHelpChapters[h.chapter], 12, 0x101010u, kHelpX + 140, kHelpY + 57, false);
    const int count = r4help::kHelpChapterCount[h.chapter];
    const int off = r4help::kHelpSubOffset[h.chapter];
    for (int r = 0; r < kHelpSubRows; ++r) {
        const int idx = h.subScroll + r;
        if (idx >= count) break;
        blitHelp(idx == h.sub ? 3 : 2, kHelpX + 108, kHelpY + 78 + 34 * r);
        drawTextCentered(fb, r4help::kHelpSubtopics[off + idx], 15, 0x101010u, kHelpX + 150, kHelpY + 94 + 34 * r, false);
    }
    if (count > 8) {
        blitHelp(h.pressHit == 2 ? 6 : 4, kHelpX + 170, kHelpY + 43);
        blitHelp(h.pressHit == 3 ? 7 : 5, kHelpX + 170, kHelpY + 59);
    }
    // 右欄：子題題頭 15px + 正文 12px（原版每頁最多 14 行、行距 18）＋分頁時畫箭頭 frame8/9（按壓 10/11）
    drawTextCentered(fb, helpSubName(h.chapter, h.sub), 15, 0x101010u, kHelpX + 270, kHelpY + 63, false);
    const int pages = helpTextPageCount(h);
    const int pg = std::clamp(h.page, 0, pages - 1);
    int li = (pg < (int)h.pageStarts.size()) ? h.pageStarts[pg] : 0;
    auto isMarker = [&h](int i) {
        return i >= 0 && i < (int)h.lines.size() && !h.lines[i].empty() && h.lines[i][0] == '@';
    };
    if (isMarker(li)) ++li;
    for (int r = 0; r < kHelpTextRows; ++r) {
        if (li >= (int)h.lines.size() || isMarker(li)) break;
        drawTextLeft(fb, h.lines[(size_t)li], 12, 0x101010u, kHelpX + 232, kHelpY + 90 + 18 * r);
        ++li;
    }
    if (h.pagerVisible) {
        blitHelp(h.pressHit == 4 ? 10 : 8, kHelpX + 322, kHelpY + 48);
        blitHelp(h.pressHit == 5 ? 11 : 9, kHelpX + 343, kHelpY + 48);
    }
}

// M2.01：原版說明窗口六個命中矩形（rich4_ui_help.asm 0x476254；右/下為開區間）
static int helpHitAt(double lx, double ly) {
    const double rx = lx - kHelpX, ry = ly - kHelpY;
    static const int kHit[6][4] = {
        {22, 38, 91, 361},   // 0 章節
        {104, 78, 196, 361}, // 1 子題清單
        {170, 43, 192, 58},  // 2 子題上捲
        {170, 59, 192, 74},  // 3 子題下捲
        {322, 48, 345, 80},  // 4 正文上一頁
        {343, 48, 366, 80},  // 5 正文下一頁
    };
    for (int i = 0; i < 6; ++i)
        if (rx >= kHit[i][0] && rx < kHit[i][2] && ry >= kHit[i][1] && ry < kHit[i][3]) return i;
    return -1;
}

static void helpUiClick(double lx, double ly, HelpUiState &h, Assets &assets) {
    const int hit = helpHitAt(lx, ly);
    h.hoverHit = hit;
    const double ry = ly - kHelpY;
    if (hit == 0) {
        for (int ch = 0; ch < 8; ++ch) {
            if (ry >= 58 + 36 * ch && ry < 91 + 36 * ch) {
                helpUiSelectChapter(h, assets, ch);
                break;
            }
        }
    } else if (hit == 1) {
        const int count = r4help::kHelpChapterCount[h.chapter];
        const int rows = std::min(kHelpSubRows, count - h.subScroll);
        for (int r = 0; r < rows; ++r) {
            if (ry >= 78 + 34 * r && ry < 111 + 34 * r) {
                helpUiSelectSub(h, assets, h.subScroll + r);
                break;
            }
        }
    } else if (hit >= 2 && hit <= 5) {
        h.pressHit = hit; // 原版按壓態：鬆開才執行動作
    }
}

// M2.01：原版說明窗口鬆開動作（上/下捲 8 行並同步選中子題；上一頁/下一頁）
static bool helpUiMouseUp(HelpUiState &h, Assets &assets) {
    const int ph = h.pressHit;
    h.pressHit = -1;
    if (ph < 2 || ph > 5) return false;
    const int count = r4help::kHelpChapterCount[h.chapter];
    if (ph == 2 || ph == 3) {
        if (count <= 8) return false;
        if (ph == 2) {
            if (h.subScroll <= 0) return false;
            const int delta = std::min(8, h.subScroll);
            h.subScroll -= delta;
            h.sub = std::max(0, h.sub - delta);
        } else {
            const int maxScroll = count - 8;
            if (h.subScroll >= maxScroll) return false;
            const int delta = std::min(8, maxScroll - h.subScroll);
            h.subScroll += delta;
            h.sub = std::min(count - 1, h.sub + 8);
        }
    } else {
        if (!h.pagerVisible) return false; // 原版 loc_0044ea1b 先檢查 [0x48c5ec]
        const int pages = helpTextPageCount(h);
        h.page = std::clamp(h.page + (ph == 5 ? 1 : -1), 0, pages - 1);
    }
    return true;
}

static void helpUiHover(double lx, double ly, HelpUiState &h) {
    // M2.06：原版說明窗口回調（rich4_ui_help.asm）無 WM_MOUSEMOVE 音效，只在點擊命中六矩形時播 UI[1]、右鍵關閉播 UI[3]
    h.hoverHit = helpHitAt(lx, ly);
}

static void drawFullMap(Framebuffer &fb, Assets &assets, const MapData &map, const Game &game, int gmap) {
    const Image *bg = assets.frame(Archive::Map, 16 + gmap, 1);
    if (!bg) return;
    fb.blit(*bg, 20, 60);
    const Rect clip = {20, 60, 400, 400};
    auto marker = [&](int frame, double wx, double wy, uint32_t color) {
        const Image *img = assets.frame(Archive::Data, 517, frame);
        const SpriteFrame *fi = assets.frameInfo(Archive::Data, 517, frame);
        if (!img || !fi) return;
        const int cx = 20 + (int)std::floor(wx * 11392.0 / 65536.0);
        const int cy = 60 + (int)std::floor(wy * 11392.0 / 65536.0);
        const int dx = cx - fi->anchorX, dy = cy - fi->anchorY;
        const uint32_t fill = 0xFF000000u | (color & 0x00FFFFFFu);
        for (int y = 0; y < img->h; ++y) {
            const int py = dy + y;
            if (py < clip.y || py >= clip.y + clip.h) continue;
            for (int x = 0; x < img->w; ++x) {
                const int pxx = dx + x;
                if (pxx < clip.x || pxx >= clip.x + clip.w) continue;
                if ((img->px[(size_t)y * img->w + x] >> 24) != 0) fb.px[(size_t)py * fb.w + pxx] = fill;
            }
        }
    };
    auto markerCharacter = [&](int owner) -> int {
        if (owner >= 1 && owner <= game.numPlayers())
            return std::clamp(game.player(owner - 1).character, 0, 11);
        return std::clamp(owner - 1, 0, 11);
    };
    const std::vector<Land> &liveLands = game.lands();
    const std::vector<Facility> &liveFacilities = game.facilities();
    const std::vector<Commercial> &liveCommercials = game.commercials();
    for (size_t i = 1; i < liveLands.size(); ++i) {
        const Land &l = liveLands[i];
        if (l.owner < 1 || l.owner > 12) continue;
        marker(26 + (l.angle & 1), l.x, l.y, kCharacterColors[markerCharacter(l.owner)]);
    }
    for (size_t i = 1; i < liveFacilities.size(); ++i) {
        const Facility &f = liveFacilities[i];
        if (f.owner < 1 || f.owner > 12) continue;
        marker(28 + (f.angle & 1), f.x, f.y, kCharacterColors[markerCharacter(f.owner)]);
    }
    for (size_t i = 1; i < liveCommercials.size(); ++i) {
        const Commercial &c = liveCommercials[i];
        if (c.controller < 1 || c.controller > 12) continue;
        marker(28 + (c.angle & 1), c.x, c.y, kCharacterColors[markerCharacter(c.controller)]);
    }
    for (int pi = 0; pi < game.numPlayers(); ++pi) {
        const PlayerState &p = game.player(pi);
        if (!p.active) continue;
        const int ch = std::max(0, std::min(11, p.character));
        const Image *img = assets.frame(Archive::Map, 27 + ch, 5);
        if (!img) continue;
        const int cx = 20 + (int)std::floor(p.x * 11392.0 / 65536.0);
        const int cy = 60 + (int)std::floor(p.y * 11392.0 / 65536.0);
        fb.blit(*img, cx - 15, cy - 13, clip);
    }
}

// Day of week (0 = Sunday) for a proleptic Gregorian date (Sakamoto's algorithm).
static int weekdayOf(int y, int m, int d) {
    static const int t[12] = {0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4};
    if (m < 3) --y;
    return (y + y / 4 - y / 100 + y / 400 + t[m - 1] + d) % 7;
}

static std::string saveSlotPath(int slot) {
    return "rich4_saves\\SAVE" + std::to_string(slot) + ".DAT";
}

// ---------------------------------------------------------------------------
// New-game setup screen (M0.24)
// ---------------------------------------------------------------------------
struct NewGameUIState {
    int numPlayersIdx = 2; // 0:2 1:3 2:4 players
    int fundIdx = 1;       // index into kFundTable
    int traffic = 0;       // 0 walk, 1 motorbike, 2 car
    int landIdx = 0;       // index into land deadline table
    int timeIdx = 0;       // index into kTimeLimitTable
    int winIdx = 0;        // index into kWinMultiplierTable
    int mapIdx = 0;        // 0..3 (stage 0)
    int chosen[4] = {-1, -1, -1, -1};
    int numChosen = 0;
    int hoverHit = -1;     // M1.26: hit-table index under the mouse (0..12), -1 none
    int hoverChar = -1;    // M1.26: 0..11 character under the mouse
    int pressed = 0;       // M1.26: pressed button hit index (1 OK, 2 EXIT, 3..8 arrow)
    int dropRow = -1;      // M1.26: open dropdown row (0..5), -1 closed
    int dropHover = -1;    // M1.26: hovered item inside the open dropdown
    int scroll = 0;        // M1.26: background scroll offset in pixels (0..639)
    bool chosenAi[4] = {false, false, false, false}; // M1.27: 自动补位（原版 selection_info 位 31 = 电脑玩家）
    bool autoFill = false; // M1.27: 按 OK 后自动补位动画进行中
    int autoTimer = 0;     // M1.27: 100ms 计时器计数（原版 0x48a3cc，计到 10 时动作）
    // M1.28: OK 后的 50ms 过渡（原版状态 2；0x48a3fc / 0x48a400 / 0x48a3e4 / 0x48a3e8 / 0x48a3ec..f8）
    bool transition = false;
    int transStep = 6;        // 0x48a3fc
    int iconStep = 4;         // 0x48a400
    int gridY = 10;           // 0x48a3e4（角色格表面 y）
    int panelX = 445;         // 0x48a3e8（设置面板表面 x）
    int iconX[4] = {0, 0, 0, 0};     // 0x48a3ec..0x48a3f8
    int iconFrame[4] = {0, 0, 0, 0}; // selection_info[slot].+4（底栏图标动画帧计数）
};

// M1.26: original new-game dialog geometry (JUMP#8 / Data#2), see rich4_new_game.asm.
struct SetupHitRect {
    int x1, y1, x2, y2;
};
static const SetupHitRect kSetupHitRects[13] = {
    {8, 15, 440, 159},    // 0: character grid
    {456, 176, 535, 215}, // 1: OK
    {544, 176, 623, 215}, // 2: EXIT
    {602, 226, 625, 250}, // 3..8: dropdown arrows
    {602, 262, 625, 286},
    {602, 298, 625, 322},
    {602, 334, 625, 358},
    {602, 370, 625, 394},
    {602, 406, 625, 430},
    {457, 31, 625, 62},   // 9..12: map rows
    {457, 63, 625, 94},
    {457, 95, 625, 126},
    {457, 127, 625, 158},
};
static const SetupHitRect kSetupDropRects[6] = {
    {561, 251, 602, 320}, {536, 287, 602, 425}, {561, 323, 602, 392},
    {536, 195, 602, 333}, {536, 231, 602, 369}, {516, 267, 602, 405},
};
static const int kSetupDropBaseFrame[6] = {5, 6, 5, 6, 6, 7};
static const int kSetupDropCount[6] = {3, 6, 3, 6, 6, 6};
static const int kSetupLabelY[6] = {228, 264, 300, 336, 372, 408};
static const int kSetupMapCheckY[4] = {20, 52, 84, 116};
// M1.28: 底栏已选玩家图标 x（原版 ref_0046cb58，按人数索引 0..2、槽位 0..3 右→左）
static const int kSetupIconX[3][4] = {{330, 110, 0, 0}, {366, 220, 74, 0}, {385, 275, 165, 55}};
static const char *const kSetupLabels[6] = {"\u904A\u6232\u4EBA\u6578", "\u7E3D \u8CC7 \u91D1",
                                            "\u884C\u9032\u65B9\u5F0F", "\u571F\u5730\u6B0A\u9650",
                                            "\u904A\u6232\u6642\u9593", "\u52DD\u5229\u689D\u4EF6"};
static const char *const kSetupNumLabel[3] = {"\u4E8C\u4EBA", "\u4E09\u4EBA", "\u56DB\u4EBA"};
static const char *const kSetupTrafficLabel[3] = {"\u6B65\u884C", "\u6A5F\u8ECA", "\u6C7D\u8ECA"};
static const char *const kSetupLandLabel[6] = {"\u7121\u9650\u671F", "\u4E8C\u5E74",      "\u4E00\u5E74",
                                                "\u516D\u500B\u6708", "\u4E09\u500B\u6708", "\u4E00\u500B\u6708"};
static const char *const kSetupTimeLabel[6] = {"\u7121\u9650\u671F", "\u4E8C\u5E74",      "\u4E00\u5E74",
                                               "\u516D\u500B\u6708", "\u4E09\u500B\u6708", "\u4E00\u500B\u6708"};

static int setupHitAt(int x, int y) {
    for (int i = 0; i < 13; ++i)
        if (x >= kSetupHitRects[i].x1 && x < kSetupHitRects[i].x2 && y >= kSetupHitRects[i].y1 &&
            y < kSetupHitRects[i].y2)
            return i;
    return -1;
}

static int setupCharAt(int x, int y) {
    if (x < 8 || x >= 440 || y < 15 || y >= 159) return -1;
    int col = (x - 8) / 72, row = (y - 15) / 72;
    if (col < 0 || col > 5 || row < 0 || row > 1) return -1;
    return row * 6 + col;
}

// M1.27：角色选择（rich4_new_game.asm loc_00405339 / loc_0040539e）：
// 未选且已选数 < 人数 → 追加到末尾（人类）；已选（非 AI）→ 从列表移除（后续槽前移）；
// 自动补位后的角色（chosenAi 位）点击不会取消（原版其状态为 AI 标记，见规则 01 §2.2）。
static void setupToggleChar(NewGameUIState &ui, int ch) {
    if (ch < 0 || ch >= 12) return;
    int order = -1;
    for (int k = 0; k < ui.numChosen; ++k)
        if (ui.chosen[k] == ch) order = k;
    if (order >= 0) {
        if (ui.chosenAi[order]) return; // 电脑玩家槽：不可手动取消
        for (int k = order; k + 1 < ui.numChosen; ++k) {
            ui.chosen[k] = ui.chosen[k + 1];
            ui.chosenAi[k] = ui.chosenAi[k + 1];
            ui.iconFrame[k] = ui.iconFrame[k + 1];
        }
        ui.chosen[--ui.numChosen] = -1;
        ui.chosenAi[ui.numChosen] = false;
        ui.iconFrame[ui.numChosen] = 0;
    } else if (ui.numChosen < ui.numPlayersIdx + 2) {
        ui.chosen[ui.numChosen] = ch;
        ui.chosenAi[ui.numChosen] = false;
        ui.iconFrame[ui.numChosen] = 0;
        ++ui.numChosen;
    }
}

// M1.27：OK 后的自动补位（rich4_new_game.asm WM_TIMER 状态 1）：
// 每 11 个 100ms tick（计数器旧值 == 10 时）动作一次——若已选数 == 人数则返回 true
// （原版此时停 100ms 定时器、改 50ms 过渡；本项目直接开始新游戏），否则从未选角色中
// rand() % 未选数 抽一个补进下一个槽并标记为电脑玩家。
static bool setupAutoFillTick(NewGameUIState &ui, unsigned &rng) {
    if (!ui.autoFill) return false;
    if (ui.autoTimer < 10) {
        ++ui.autoTimer;
        return false;
    }
    ui.autoTimer = 0;
    const int np = ui.numPlayersIdx + 2;
    if (ui.numChosen >= np) return true;
    bool used[12] = {};
    for (int k = 0; k < ui.numChosen; ++k)
        if (ui.chosen[k] >= 0 && ui.chosen[k] < 12) used[ui.chosen[k]] = true;
    int avail[12];
    int n = 0;
    for (int c = 0; c < 12; ++c)
        if (!used[c]) avail[n++] = c;
    if (n <= 0) return true;
    rng = rng * 1103515245u + 12345u;
    int pick = avail[(rng >> 16) % (unsigned)n];
    ui.chosen[ui.numChosen] = pick;
    ui.chosenAi[ui.numChosen] = true;
    ++ui.numChosen;
    return false;
}

// M1.28：底栏图标位置复位（原版 ref_0046cb58[人数索引*4 + 槽]）。
static void setupLayoutIcons(NewGameUIState &ui) {
    const int row = std::clamp(ui.numPlayersIdx, 0, 2);
    for (int i = 0; i < 4; ++i) ui.iconX[i] = kSetupIconX[row][i];
}

// M1.28：OK 自动补位完成后的过渡开始（原版 rich4_new_game.asm 状态 1 → 2，50ms 定时器）。
static void setupStartTransition(NewGameUIState &ui) {
    ui.autoFill = false;
    ui.transition = true;
    ui.transStep = 6;
    ui.iconStep = 4;
    ui.gridY = 10;
    ui.panelX = 445;
    setupLayoutIcons(ui);
}

// M1.28：50ms 过渡一拍（rich4_new_game.asm loc_00405f04）。
static void setupTransitionTick(NewGameUIState &ui) {
    ui.transStep += 2;
    if (ui.iconStep < 30) ++ui.iconStep;
    ui.gridY -= ui.transStep;
    ui.panelX += ui.transStep;
    for (int i = 0; i < 4; ++i) ui.iconX[i] += ui.iconStep;
}

// M1.28：底栏图标动画帧推进（状态 0/1 每 100ms、状态 2 每 50ms 一次）。
static void setupAdvanceIconFrames(Assets &assets, NewGameUIState &ui) {
    const int np = std::clamp(ui.numPlayersIdx + 2, 2, 4);
    for (int s = 0; s < np; ++s) {
        const int ch = ui.chosen[s];
        if (ch < 0 || ch >= 12) continue;
        const int res = 9 + ch * 3 + std::clamp(ui.traffic, 0, 2);
        const SpriteResource *sr = assets.sprite(Archive::Jump, res);
        const int nf = (sr && sr->valid) ? (int)sr->set.frames.size() : 0;
        if (nf <= 0) continue;
        ui.iconFrame[s] = (ui.iconFrame[s] + 1) % nf;
    }
}

// M1.28：fcn_0045663e 的屏幕内判定（返回 1 可见/绘制，0 完全在屏外）。
// assets 为 nullptr 时（无资源模式下 --setup-test）用近似锚点 (70,143) 128x143 判定。
static bool setupIconVisible(Assets *assets, const NewGameUIState &ui, int slot) {
    const int ch = ui.chosen[slot];
    if (ch < 0 || ch >= 12) return false;
    const int res = 9 + ch * 3 + std::clamp(ui.traffic, 0, 2);
    if (!assets) {
        const int left = ui.iconX[slot] - 70;
        return left < 640 && left + 128 > 0 && 440 - 143 < 480;
    }
    const SpriteResource *sr = assets->sprite(Archive::Jump, res);
    const int nf = (sr && sr->valid) ? (int)sr->set.frames.size() : 0;
    if (nf <= 0) return false;
    const int fr = ui.iconFrame[slot] % nf;
    const Image *im = assets->frame(Archive::Jump, res, fr);
    const SpriteFrame *fi = assets->frameInfo(Archive::Jump, res, fr);
    if (!im || !fi) return false;
    const int left = ui.iconX[slot] - fi->anchorX;
    const int top = 440 - fi->anchorY;
    return left < 640 && left + im->w > 0 && top < 480 && top + im->h > 0;
}

// M1.28：过渡结束判定——原版只检查最后一个玩家槽（[0x48a3d8 + 4*人数索引]）的图标是否完全离屏。
static bool setupTransitionFinished(Assets *assets, const NewGameUIState &ui) {
    const int np = std::clamp(ui.numPlayersIdx + 2, 2, 4);
    if (ui.chosen[np - 1] < 0) return true;
    return !setupIconVisible(assets, ui, np - 1);
}

static std::string setupWinText(int winIdx, int fundIdx) {
    int mult = kWinMultiplierTable[std::clamp(winIdx, 0, 5)];
    if (mult == 0) return "\u7121\u9650";
    return std::to_string((long long)kFundTable[std::clamp(fundIdx, 0, 5)] * mult); // 原版 "%d"：无千分位
}

static std::vector<std::string> setupOptionTexts(const NewGameUIState &ui, int row) {
    std::vector<std::string> out;
    switch (row) {
    case 0: for (int i = 0; i < 3; ++i) out.push_back(kSetupNumLabel[i]); break;
    case 1: for (int i = 0; i < 6; ++i) out.push_back(std::to_string(kFundTable[i])); break;
    case 2: for (int i = 0; i < 3; ++i) out.push_back(kSetupTrafficLabel[i]); break;
    case 3: for (int i = 0; i < 6; ++i) out.push_back(kSetupLandLabel[i]); break;
    case 4: for (int i = 0; i < 6; ++i) out.push_back(kSetupTimeLabel[i]); break;
    case 5: for (int i = 0; i < 6; ++i) out.push_back(setupWinText(i, ui.fundIdx)); break;
    default: break;
    }
    return out;
}

static void setupTextLeftVC(Framebuffer &fb, const std::string &s, int px, uint32_t rgb, int xLeft, int yCenter,
                            bool bold, uint32_t shadow) {
    const Image &t = textImage(s, px, rgb, bold, 0);
    if (shadow) {
        const Image &sh = textImage(s, px, shadow, bold, 0);
        fb.blitBlend(sh, xLeft - 2 + 1, yCenter - t.h / 2 + 1);
    }
    fb.blitBlend(t, xLeft - 2, yCenter - t.h / 2);
}

static void setupTextRightVC(Framebuffer &fb, const std::string &s, int px, uint32_t rgb, int xRight, int yCenter,
                             bool bold, uint32_t shadow) {
    const Image &t = textImage(s, px, rgb, bold, 0);
    if (shadow) {
        const Image &sh = textImage(s, px, shadow, bold, 0);
        fb.blitBlend(sh, xRight - (t.w - 2) + 1, yCenter - t.h / 2 + 1);
    }
    fb.blitBlend(t, xRight - (t.w - 2), yCenter - t.h / 2);
}

// M1.71：原版 fcn_004552e7 压暗查表（Rich4.exe 0x485d68 + level×32，每个 5bit 通道查表；
// level=-16 时表值 = floor(v5 × (31-16) / 31)），按 5bit 还原到 ARGB。
static uint32_t paletteDim555(uint32_t c, int level) {
    const int num = 31 + level;
    auto d5 = [num](uint32_t v8) {
        const uint32_t v5 = v8 >> 3;
        const uint32_t o = (num <= 0) ? 0u : (v5 * (uint32_t)num) / 31u;
        return (o << 3) | (o >> 2);
    };
    const uint32_t r = d5((c >> 16) & 0xFF);
    const uint32_t g = d5((c >> 8) & 0xFF);
    const uint32_t b = d5(c & 0xFF);
    return 0xFF000000u | (r << 16) | (g << 8) | b;
}

static uint32_t setupDimColor(uint32_t c) { return paletteDim555(c, -16); }

static void renderSetupScreen(Framebuffer &fb, Assets &assets, const NewGameUIState &ui, int group) {
    group &= 1;
    fb.clear(0xFF000000);
    // M1.26: 原版新游戏设置界面（rich4_new_game.asm）——JUMP 城市图压暗滚动 + JUMP#8 面板 + Data#2 角色格
    const Image *bg = assets.raw555(Archive::Jump, group * 4 + (ui.mapIdx & 3), 640, 480);
    if (bg && bg->w == 640 && bg->h == 480) {
        const int shift = ((ui.scroll % 640) + 640) % 640;
        for (int y = 0; y < 480; ++y) {
            const uint32_t *src = bg->px.data() + (size_t)y * 640;
            uint32_t *dst = fb.px.data() + (size_t)y * 640;
            for (int x = 0; x < 640; ++x) dst[x] = setupDimColor(src[(x + shift) % 640]);
        }
    }

    // M1.28：底栏已选玩家图标（原版 JUMP[9 + 角色*3 + 行进方式]，锚点 (iconX,440)，每拍换帧）。
    // 原版绘制顺序：背景 → 图标 → 角色格 → 设置面板（面板覆盖图标右缘）。
    const int np = std::clamp(ui.numPlayersIdx + 2, 2, 4);
    for (int s = 0; s < np; ++s) {
        const int ch = ui.chosen[s];
        if (ch < 0 || ch >= 12) continue;
        const int res = 9 + ch * 3 + std::clamp(ui.traffic, 0, 2);
        const SpriteResource *sr = assets.sprite(Archive::Jump, res);
        const int nf = (sr && sr->valid) ? (int)sr->set.frames.size() : 0;
        if (nf <= 0) continue;
        const int fr = ui.iconFrame[s] % nf;
        const Image *im = assets.frame(Archive::Jump, res, fr);
        const SpriteFrame *fi = assets.frameInfo(Archive::Jump, res, fr);
        if (!im || !fi) continue;
        fb.blit(*im, ui.iconX[s] - fi->anchorX, 440 - fi->anchorY);
    }

    // 角色格：棋盘底 JUMP#8.0 贴 (4,10)，12 名角色 Data#2 帧 ch（72x72）
    const Image *grid = assets.frame(Archive::Jump, 8, 0);
    if (grid) fb.blit(*grid, 4, ui.gridY);
    const int hoverChar = (ui.hoverHit == 0) ? ui.hoverChar : -1;
    for (int ch = 0; ch < 12; ++ch) {
        int col = ch % 6, row = ch / 6;
        int cx = 4 + col * 72 + 4, cy = ui.gridY + row * 72 + 5;
        bool sel = false;
        for (int k = 0; k < ui.numChosen; ++k)
            if (ui.chosen[k] == ch) sel = true;
        if (!sel && ch == hoverChar) continue; // 悬停未选角色单独画（右移 8,+1）
        const Image *ci = assets.frame(Archive::Data, 2, ch);
        if (!ci) continue;
        fb.blit(*ci, cx, cy);
        if (sel) { // M1.71：fcn_004552e7(-16) 原版压暗表
            for (int yy = std::max(cy, 0); yy < cy + 72 && yy < fb.h; ++yy) {
                const int x0 = std::max(cx, 0), x1 = std::min(cx + 72, fb.w);
                uint32_t *row = fb.px.data() + (size_t)yy * fb.w;
                for (int xx = x0; xx < x1; ++xx) row[xx] = paletteDim555(row[xx], -16);
            }
        }
    }
    if (hoverChar >= 0 && hoverChar < 12) {
        int col = hoverChar % 6, row = hoverChar / 6;
        int cx = 4 + col * 72 + 4, cy = ui.gridY + row * 72 + 5;
        const Image *ci = assets.frame(Archive::Data, 2, hoverChar);
        if (ci) fb.blit(*ci, cx + 8, cy + 1);
        int boxY = row == 0 ? cy + 68 : cy - 24;
        // M1.72：原版 rich4_new_game.asm:396 以 fcn_004552e7(-20) 压暗悬停角色名字框 70×20
        for (int yy = std::max(boxY, 0); yy < boxY + 20 && yy < fb.h; ++yy)
            for (int xx = std::max(cx + 5, 0); xx < cx + 75 && xx < fb.w; ++xx) {
                uint32_t &p = fb.px[(size_t)yy * fb.w + (size_t)xx];
                p = paletteDim555(p, -20);
            }
        const std::string nm = kCharacterNames[hoverChar];
        const Image &t = textImage(nm, 16, 0xF0F0F0, false, 0);
        const Image &sh = textImage(nm, 16, 0x101010, false, 0);
        fb.blitBlend(sh, cx + 40 - t.w / 2 + 1, boxY + 10 - t.h / 2 + 1);
        fb.blitBlend(t, cx + 40 - t.w / 2, boxY + 10 - t.h / 2);
    }

    // 设置面板：JUMP#8 帧 group*20+1（192x461）贴 (445,10)
    const int pxx = ui.panelX;
    const Image *panel = assets.frame(Archive::Jump, 8, group * 20 + 1);
    if (panel) fb.blit(*panel, pxx, 10);
    const Image *chk = assets.frame(Archive::Jump, 8, 8);
    if (chk) fb.blit(*chk, pxx + 150, 10 + kSetupMapCheckY[ui.mapIdx & 3]);

    // 六行设置：标签 15px 白字带黑影（左对齐、垂直居中），值 15px 黑字（右对齐、垂直居中）
    for (int r = 0; r < 6; ++r) {
        int cy = 10 + kSetupLabelY[r];
        setupTextLeftVC(fb, kSetupLabels[r], 15, 0xFFFFFF, pxx + 8, cy, true, 0x101010);
    }
    std::string vals[6];
    vals[0] = kSetupNumLabel[ui.numPlayersIdx];
    vals[1] = std::to_string(kFundTable[ui.fundIdx]); // 原版 "%d"：无千分位
    vals[2] = kSetupTrafficLabel[ui.traffic];
    vals[3] = kSetupLandLabel[ui.landIdx];
    vals[4] = kSetupTimeLabel[ui.timeIdx];
    vals[5] = setupWinText(ui.winIdx, ui.fundIdx);
    for (int r = 0; r < 6; ++r) {
        int cy = 10 + kSetupLabelY[r];
        setupTextRightVC(fb, vals[r], 15, 0x101010, pxx + 155, cy, false, 0);
    }

    // 按钮/箭头按下帧（原版 WM_LBUTTONDOWN 贴帧 2/3/4）
    if (ui.pressed >= 1 && ui.pressed <= 2) {
        const Image *pb = assets.frame(Archive::Jump, 8, ui.pressed == 1 ? 2 : 3);
        if (pb) fb.blit(*pb, pxx + (ui.pressed == 1 ? 11 : 99), 176);
    } else if (ui.pressed >= 3 && ui.pressed <= 8) {
        const Image *pb = assets.frame(Archive::Jump, 8, 4);
        if (pb) fb.blit(*pb, pxx + 157, 226 + 36 * (ui.pressed - 3));
    }

    // 下拉列表：JUMP#8 帧 {5,6,5,6,6,7} + 各行选项文字
    if (ui.dropRow >= 0 && ui.dropRow <= 5) {
        const SetupHitRect &dr = kSetupDropRects[ui.dropRow];
        const Image *db = assets.frame(Archive::Jump, 8, kSetupDropBaseFrame[ui.dropRow]);
        if (db) fb.blit(*db, dr.x1, dr.y1);
        auto opts = setupOptionTexts(ui, ui.dropRow);
        for (int i = 0; i < (int)opts.size() && i < kSetupDropCount[ui.dropRow]; ++i) {
            // M3.39：原版 fcn_0040482c 以文字顶部定位（y=y1+3+23i），
            // 高亮条贴在该行选项框内（y1+2+23i，高 20）。此前误用垂直居中函数，
            // 文字上浮约 7px，命中高亮条也画到了选项框外。
            int ty = dr.y1 + 3 + 23 * i;
            bool hl = (i == ui.dropHover);
            if (hl) fb.fillRect(dr.x1 + 2, dr.y1 + 2 + 23 * i, dr.x2 - dr.x1 - 3, 20, 0xFFAA0000u);
            if (hl) drawTextRight(fb, opts[i], 15, 0x101010, dr.x2 - 2 + 1, ty + 1, true, 0);
            drawTextRight(fb, opts[i], 15, hl ? 0xFFFFFF : 0x101010, dr.x2 - 2, ty, hl, 0);
        }
    }

}

// Builds a GameSettings from the setup UI state. Selected characters become the
// human players (slots 0..numChosen-1); remaining slots are filled with random
// unselected characters as AI. Returns false when no character is selected.
static bool buildSettingsFromUI(const NewGameUIState &ui, unsigned seed, GameSettings &gs) {
    const int np = ui.numPlayersIdx + 2;
    if (ui.numChosen < 1 || ui.numChosen > np) return false;
    gs = GameSettings();
    gs.numPlayers = np;
    bool used[12] = {};
    for (int k = 0; k < 4; ++k) {
        gs.characters[k] = 0;
        gs.isAi[k] = true;
    }
    for (int k = 0; k < ui.numChosen; ++k) {
        int c = ui.chosen[k];
        if (c < 0 || c >= 12 || used[c]) return false;
        gs.characters[k] = c;
        gs.isAi[k] = ui.chosenAi[k]; // M1.27：自动补位槽（原版 selection_info 位 31）
        used[c] = true;
    }
    unsigned s = seed ? seed : 1u;
    for (int k = ui.numChosen; k < np; ++k) {
        int avail[12];
        int n = 0;
        for (int c = 0; c < 12; ++c)
            if (!used[c]) avail[n++] = c;
        s = s * 1664525u + 1013904223u;
        int pick = avail[(s >> 16) % (unsigned)n];
        used[pick] = true;
        gs.characters[k] = pick;
        gs.isAi[k] = true;
    }
    gs.fundIndex = ui.fundIdx;
    gs.traffic = ui.traffic;
    gs.landDeadline = ui.landIdx;
    gs.timeIndex = ui.timeIdx;
    gs.winIndex = ui.winIdx;
    gs.stockGroup = ui.mapIdx & 7;
    gs.seed = s;
    return true;
}

// M0.59 角色对话气泡（15-reactions.md §1 / 09-ui-layout.md §6.3，原版 _rich4_player_say）
static void renderReactionUi(Framebuffer &fb, Assets &assets, const Game &game, const Game::Reaction &r) {
    if (r.player < 0 || r.player >= game.numPlayers()) return;
    slotBlitAnchored(fb, assets, Archive::Data, 517, 6, 220, 130);
    const PlayerState &p = game.player(r.player);
    const int face = std::clamp(r.face, 0, 3);
    slotBlitAnchored(fb, assets, Archive::Map, 27 + p.character, face + 1, 170, 130);
    const std::string &text = r.text;
    if (text.size() >= 3 && text[0] == '@' && text[1] >= '0' && text[1] <= '9' && text[2] >= '0' && text[2] <= '9') {
        const int icon = (text[1] - '0') * 10 + (text[2] - '0');
        slotBlitAnchored(fb, assets, Archive::Data, 519, std::clamp(icon - 1, 0, 20), 240, 130);
        return;
    }
    std::vector<std::string> lines;
    size_t start = 0;
    while (start <= text.size()) {
        size_t nl = text.find('\n', start);
        if (nl == std::string::npos) {
            lines.push_back(text.substr(start));
            break;
        }
        lines.push_back(text.substr(start, nl - start));
        start = nl + 1;
    }
    const int lineH = 20;
    int y = 130 - lineH * (int)lines.size() / 2 + 2;
    for (const auto &ln : lines) {
        drawTextLeft(fb, ln, 16, 0x101010, 200, y);
        y += lineH;
    }
}

static int gChairSpeech = 0; // 董事长室台词框：0 无、1 欢迎、2 周转询问、3 还款询问、4 玩笑
static int gBankHover = 0;   // 银行面板悬停：0 无、1 贷款/週轉、2 还款/歸還、3 EXIT、4 董事长室窗
static int gChairPress = 0;  // M1.23：董事长室按下按钮：0 无、1 週轉、2 歸還、3 EXIT（左键松开执行）
static Uint32 gChairSpeechStart = 0; // M1.23：董事长室台词开始时间（2000ms，fcn_0044ee18）
// M2.20：银行 ATM 交互（原版 rich4_ui_bank.asm fcn_00436ef8 / fcn_00436f9d）
// ref_00475888 的 18 个按钮矩形（已加上 ATM 面板左上角 (60,71) 的绝对坐标）。
struct AtmRect { int x1, y1, x2, y2; };
static const AtmRect kAtmRects[18] = {
    {117, 120, 197, 161}, {199, 120, 279, 161}, {281, 120, 324, 161}, {113, 208, 328, 237},
    {118, 282, 151, 299}, {157, 282, 190, 299}, {196, 282, 229, 299},
    {118, 301, 151, 318}, {157, 301, 190, 318}, {196, 301, 229, 318},
    {118, 320, 151, 337}, {157, 320, 190, 337}, {196, 320, 229, 337},
    {118, 339, 151, 356}, {157, 339, 190, 356}, {196, 339, 229, 356},
    {243, 304, 292, 329}, {235, 331, 292, 356},
};
// 0 提款页（deposit→cash）、1 存款页（cash→deposit）、2 EXIT、3 滑条、
// 4..12 鍵 7 8 9 4 5 6 1 2 3、13 C、14 0、15 退格、16 MAX、17 Enter
static const char kAtmChars[18] = {'w', 'd', 'x', 's', '7', '8', '9', '4', '5', '6', '1', '2', '3', 'c', '0', 'b', 'm', 'e'};
static int gAtmPressIdx = -1;      // 当前按下的 ATM 按钮下标（-1 无；按下画 frame(index+1)）
static bool gAtmSliderDrag = false; // 滑条拖动中（原版 zone==4 时 WM_MOUSEMOVE 持续更新）

static int atmHitIndex(int x, int y) {
    for (int i = 0; i < 18; ++i) {
        const AtmRect &r = kAtmRects[i];
        if (x >= r.x1 && x <= r.x2 && y >= r.y1 && y <= r.y2) return i;
    }
    return -1;
}
static long long atmLimit(const Game &game) {
    if (!game.asking() || game.askKind() != Game::AskKind::BankAtm) return 0;
    const PlayerState &p = game.player(game.current());
    return game.bankMode() == 0 ? (long long)p.deposit : (long long)p.cash;
}
// 原版滑条：off = x-118；off<0→0；off>=0xcc→limit；否则 (off/6+1)*(limit/34+1) 截到 limit。
static long long atmSliderAmount(int x, long long limit) {
    limit = std::max(0LL, limit);
    if (limit <= 0) return 0;
    const long long off = (long long)x - 118;
    if (off < 0) return 0;
    if (off >= 204) return limit;
    const long long v = (off / 6 + 1) * (limit / 34 + 1);
    return std::min(v, limit);
}
// 原版输入串附加：长>=10忽略；字符串为 "0" 且按下非 '0' 键时替换；超过上限截到上限。
static void atmInputDigit(long long &bankInput, int digit, long long limit) {
    if (digit < 0 || digit > 9) return;
    limit = std::max(0LL, limit);
    if (bankInput <= 0 && digit == 0) return;
    if (bankInput >= 1000000000LL) return;
    long long nv = bankInput * 10 + digit;
    if (nv > 1000000000LL) nv = 1000000000LL;
    if (nv > limit) nv = limit;
    bankInput = nv;
}
// 原版 Enter：先取款/存款（有效金额>0 时），再一律返回柜台（关闭 ATM）。
static void atmEnterConfirm(Game &game, long long &bankInput) {
    if (!game.asking() || game.askKind() != Game::AskKind::BankAtm) { bankInput = 0; return; }
    const long long lim = std::max(0LL, atmLimit(game));
    const int val = (int)std::clamp(bankInput, 0LL, std::min<long long>(lim, 2000000000LL));
    bankInput = 0;
    if (val > 0) {
        if (game.bankMode() == 0) game.bankWithdraw(val);
        else game.bankDeposit(val);
    }
    if (game.asking() && game.askKind() == Game::AskKind::BankAtm) game.bankFinishAtm();
}
// M2.27：原版 fcn_00436ef8 WM_KEYDOWN 仅映射主键盘 0x30..0x39、0x43(C)、0x4D(M)、
// 0x48(H)、0x08(Backspace)、0x0D(Enter)。小键盘数字、Delete、ESC 均未映射；
// 返回值：1=主键盘数字、2=Backspace、3=C、4=M、5=H、6=Enter，-1=未映射。
static int atmKeyCodeFromSym(SDL_Keycode sym) {
    if (sym >= SDLK_0 && sym <= SDLK_9) return 1;
    if (sym == SDLK_BACKSPACE) return 2;
    if (sym == SDLK_c) return 3;
    if (sym == SDLK_m) return 4;
    if (sym == SDLK_h) return 5;
    if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) return 6;
    return -1;
}
// 返回需播放的 Effect id（1/7/9/0），无音效为 0。
static int atmMouseDown(Game &game, long long &bankInput, int x, int y) {
    gAtmPressIdx = -1;
    gAtmSliderDrag = false;
    if (!game.asking() || game.askKind() != Game::AskKind::BankAtm) return 0;
    const int idx = atmHitIndex(x, y);
    if (idx < 0) return 0;
    if (idx == 0 || idx == 1) {
        const PlayerState &p = game.player(game.current());
        if (!(idx == 0 && p.bankStopDays != 0)) game.setBankMode(idx == 0 ? 0 : 1);
        bankInput = 0;
        return 1;
    }
    if (idx == 3) {
        gAtmPressIdx = 3;
        gAtmSliderDrag = true;
        bankInput = atmSliderAmount(x, atmLimit(game));
        return 9;
    }
    gAtmPressIdx = idx;
    return 7;
}
// 左键松开：不复查位置；执行按下时记录的按钮；返回操作均在下一帧重绘。
static void atmMouseUp(Game &game, long long &bankInput) {
    const int idx = gAtmPressIdx;
    const bool wasDrag = gAtmSliderDrag;
    gAtmPressIdx = -1;
    gAtmSliderDrag = false;
    if (!game.asking() || game.askKind() != Game::AskKind::BankAtm) return;
    if (wasDrag || idx < 2 || idx == 3 || idx > 17) return;
    const char k = kAtmChars[idx];
    const long long lim = atmLimit(game);
    if (k >= '0' && k <= '9') atmInputDigit(bankInput, k - '0', lim);
    else if (k == 'c') bankInput = 0;
    else if (k == 'b') { if (bankInput > 0) bankInput /= 10; }
    else if (k == 'm') bankInput = std::max(0LL, lim);
    else if (k == 'x') { bankInput = 0; game.bankFinishAtm(); }
    else if (k == 'e') atmEnterConfirm(game, bankInput);
}
// 滑条拖动（原版 zone==4 的 WM_MOUSEMOVE 会以当前坐标转发 WM_LBUTTONDOWN）：
// 若当前坐标仍命中滑条矩形，重算金额并播放 Effect#9（每次命中都播，不判断数值是否变化）；
// 若移入其他按钮矩形，原版转发的按下会命中该按钮并进入其按下态（松开时才执行）。
static int atmMouseDrag(Game &game, long long &bankInput, int x, int y) {
    if (!gAtmSliderDrag || !game.asking() || game.askKind() != Game::AskKind::BankAtm) return 0;
    if (atmHitIndex(x, y) < 0) return 0;
    return atmMouseDown(game, bankInput, x, y);
}
// M2.28：原版股市主窗口右鍵（rich4_ui_stock.asm:2336-2361 loc_0042b22f）：
// view==1 时仅切回 view0，无音效；view==0 时播 UI[3]（ref_00482332→Effect#4）并关闭市集。
// 股票资料子窗口（fcn_00429d65 :1651-1663）左右键松开关闭均无音效。
// 数量输入/选股/休市画面的取消保持 Effect#4（与数量键盘右键一致）。
static int stockCloseHolidayScreen(Game &game) {
    if (!game.stockClosedScreen()) return -1;
    const bool wasCard = game.stockCardMode();
    game.closeStockMarket();
    if (wasCard) {
        game.openCardPanel();
        return 3;
    }
    return 0;
}

static int stockRightClick(Game &game) {
    if (game.stockClosedScreen()) return stockCloseHolidayScreen(game);
    if (game.stockCardMode()) {
        game.stockCardCancel();
        return 4;
    }
    if (game.stockInputMode() != 0) {
        game.stockInputCancel();
        return 4;
    }
    if (game.stockView() == 2) {
        game.stockCloseInfo();
        return 0;
    }
    if (game.stockView() == 1) {
        game.stockSetView(0);
        return 0;
    }
    game.closeStockMarket();
    return 4;
}
// M1.24：通用数量输入键盘（fcn_00453544，Panel#21 128×192 + Panel#22 逐像素点击码表）
// 帧：0=键盘底、1=暗色滑条、2=MAX、3=Enter、4..15=33×17 键帽（C,0,←,7,8,9,4,5,6,1,2,3）、
// 16..25=9×19 数字 0..9（均为左上锚点）；码表：1=背景（可拖动窗口）、2..15=键、16=滑条。
struct NumKeypadUi {
    bool open = false;
    int x = 256, y = 144;
    long long maxVal = 0;
    std::string buf = "0";
    int pressed = 0;   // 0x48cac2：当前按下的掩码码
    int dragDX = 0, dragDY = 0;
};
static NumKeypadUi gKeypad;
static int gKeypadPurpose = 0; // M1.25：数量键盘用途 0=银行(贷款/还款/週轉/歸還) 1=股市買賣 2=一级市场认购
static const int kKeypadSlider[34] = {3, 6, 9, 12, 15, 19, 22, 25, 28, 31, 34, 38, 41, 44, 47, 50, 53,
                                      57, 60, 63, 66, 69, 73, 76, 79, 82, 85, 88, 92, 95, 98, 101, 104, 107};
static void keypadOpen(long long maxVal) {
    gKeypad.open = true;
    gKeypad.x = 256;
    gKeypad.y = 144;
    gKeypad.maxVal = std::max(0LL, maxVal);
    gKeypad.buf = "0";
    gKeypad.pressed = 0;
    gKeypad.dragDX = gKeypad.dragDY = 0;
}
static void keypadClose() {
    gKeypad.open = false;
    gKeypad.pressed = 0;
}
// M2.55：原版股市买/卖按钮流程（rich4_ui_stock.asm 0x42a9f9 / 0x42ac83）：
// 停牌静默；涨/跌停显示 1 秒、整体右移 100px 的原版消息框且无声；可买/卖上限为 0 时静默。
static void stockHumanBuyClick(Game &game, int slot) {
    if (slot < 0 || slot >= (int)game.stocks().size()) return;
    if (game.stockSuspended(slot)) return;
    if (game.stockStatus(slot) == 1) {
        game.pushPassiveAnnounce(0, "漲停無法買進！", 1000, 100);
        return;
    }
    game.stockOpenInput(1);
    const long long mx = game.stockInputMax();
    if (mx <= 0) {
        game.stockInputCancel();
        return;
    }
    keypadOpen(mx);
    gKeypadPurpose = 1;
}
static void stockHumanSellClick(Game &game, int slot) {
    if (slot < 0 || slot >= (int)game.stocks().size()) return;
    if (game.playerStock(game.current(), slot).shares <= 0 || game.stockSuspended(slot)) return;
    if (game.stockStatus(slot) == 3) {
        game.pushPassiveAnnounce(0, "跌停無法賣出！", 1000, 100);
        return;
    }
    game.stockOpenInput(2);
    const long long mx = game.stockInputMax();
    if (mx <= 0) {
        game.stockInputCancel();
        return;
    }
    keypadOpen(mx);
    gKeypadPurpose = 1;
}
static long long keypadValue() { return std::atoll(gKeypad.buf.c_str()); }
// 掩码码 → 按键字符（5..15 与页面数字键；'c'=清除、'b'=退格、其余数字）
static char keypadKeyChar(int code) {
    static const char t[16] = {0, 0, 0, 0, 'c', '0', 'b', '7', '8', '9', '4', '5', '6', '1', '2', '3'};
    return (code >= 0 && code < 16) ? t[code] : 0;
}
// 数字 → 掩码码（0→5, 1→13, 2→14, 3→15, 4→10, 5→11, 6→12, 7→7, 8→8, 9→9）
static int keypadDigitCode(int digit) {
    static const int m[10] = {5, 13, 14, 15, 10, 11, 12, 7, 8, 9};
    return (digit >= 0 && digit <= 9) ? m[digit] : 0;
}
// M2.24：fcn_00452c02 WM_KEYDOWN 的键位映射（仅主键盘数字 0x30..0x39、C、M、Backspace；
// Enter 与 H 由调用点单独处理）。Delete、ESC、小键盘 KP_0..9 在原版均未映射。
static int keypadKeyCodeFromSym(SDL_Keycode sym) {
    if (sym >= SDLK_0 && sym <= SDLK_9) return keypadDigitCode((int)(sym - SDLK_0));
    if (sym == SDLK_c) return 4;
    if (sym == SDLK_m) return 2;
    if (sym == SDLK_BACKSPACE) return 6;
    return -1;
}
// 键盘动作（rich4.asm 0x452b36 跳跃表；松键/键盘触发）：2=MAX、3=Enter（调用方处理）、
// 4=清除、6=退格、5/7..15=数字；缓冲区 "0" 起始、最长 9 位、超过上限即截为上限。
static void keypadApply(int code) {
    NumKeypadUi &k = gKeypad;
    if (code == 2) { k.buf = std::to_string(k.maxVal); return; }
    if (code == 4) { k.buf = "0"; return; }
    if (code == 6) {
        if (k.buf.size() > 1) k.buf.pop_back();
        else k.buf = "0";
        return;
    }
    const char d = keypadKeyChar(code);
    if (d < '0' || d > '9') return;
    if (k.buf.size() >= 9) return;
    if (k.buf == "0" && d == '0') return; // 起始 0 忽略多余前导零
    if (k.buf == "0") k.buf = std::string(1, d);
    else k.buf.push_back(d);
    if (std::atoll(k.buf.c_str()) > k.maxVal) k.buf = std::to_string(k.maxVal);
}
// 滑条：dx = 鼠标逻辑 x − 面板 x − 10；dx<=0 → "0"；dx>表[33] → 忽略；否则 value = trunc(max*i/33)
static bool keypadSliderSet(int logicalX) {
    NumKeypadUi &k = gKeypad;
    const int dx = logicalX - k.x - 10;
    if (dx <= 0) { k.buf = "0"; return true; }
    for (int i = 0; i < 34; ++i) {
        if (dx <= kKeypadSlider[i]) {
            k.buf = std::to_string((long long)((double)i / 33.0 * (double)k.maxVal));
            return true;
        }
    }
    return false;
}
// M1.77：交易公布栏键盘输入流程（原版 fcn_00453544 + fcn_00424502）：
// 股票：先输入张数（purpose 3）→ 显示「請輸入欲拍賣的價格（市價：%d元）」→ 输入价格（purpose 4）→ tradeAdd(1,..)；
// 地产：直接提示并输入价格（purpose 4）→ tradeAdd(2,..)；0 或取消只关闭键盘/提示，子窗口保留。
static void tradeOpenKeypad(int purpose, long long maxVal) {
    keypadOpen(maxVal);
    gKeypadPurpose = purpose;
}
static void tradeKeypadCommit(TradeUiState &ui, Game &game) {
    if (gKeypadPurpose == 3) {
        const long long v = std::min<long long>(keypadValue(), 2000000000LL);
        if (v <= 0) {
            keypadClose();
            gKeypadPurpose = 0;
            gTradePrompt.clear();
            gTradeInputKind = 0;
            ui.subPress = 0;
            ui.subHover = -1;
            ++gTradeCommitSerial;
            return;
        }
        const int shares =
            (int)std::min<long long>(v, game.playerStock(game.current(), gTradeInputItem).shares);
        if (shares <= 0) {
            keypadClose();
            gKeypadPurpose = 0;
            gTradePrompt.clear();
            gTradeInputKind = 0;
            ui.subPress = 0;
            ui.subHover = -1;
            ++gTradeCommitSerial;
            return;
        }
        const double price = (gTradeInputItem >= 0 && gTradeInputItem < (int)game.stocks().size())
                                 ? game.stocks()[(size_t)gTradeInputItem].price
                                 : 0.0;
        long long market = (long long)((double)shares * price); // 向零截断
        market = std::clamp<long long>(market, 0, 2000000000LL);
        gTradeInputShares = shares;
        gTradeInputMarket = (int)market;
        char mb[128];
        std::snprintf(mb, sizeof mb, "請輸入欲拍賣的價格\n\n（市價：%d元）", (int)market);
        gTradePrompt = mb;
        keypadOpen(market * 10); // 上限 = 市价×10
        gKeypadPurpose = 4;
        return;
    }
    // purpose 4：价格提交
    const long long v = keypadValue();
    if (v <= 0) {
        keypadClose();
        gTradePrompt.clear();
        gTradeInputKind = 0;
        gKeypadPurpose = 0;
        ui.subPress = 0;
        ui.subHover = -1;
        ++gTradeCommitSerial;
        return;
    }
    const int price = (int)std::min<long long>(v, 2000000000LL);
    game.tradeAdd(game.current(), gTradeInputKind, gTradeInputItem, price,
                  gTradeInputKind == 1 ? gTradeInputShares : 0);
    keypadClose();
    gKeypadPurpose = 0;
    gTradePrompt.clear();
    gTradeInputKind = 0;
    gTradeInputShares = 0;
    gTradeInputMarket = 0;
    ui.subWin = 0;
    ui.subHover = -1;
    ui.subBtn = 0;
    ui.subHoverRow = -1;
    ui.subHoverBtn = 0;
    ui.subPress = 0;
    ui.hoverSub = 0;
    ui.saleMenu = false;
    ++gTradeCommitSerial;
}
static void tradeKeypadCancel(TradeUiState &ui, Game &game) {
    (void)game;
    keypadClose();
    gKeypadPurpose = 0;
    gTradePrompt.clear();
    gTradeInputKind = 0;
    gTradeInputShares = 0;
    gTradeInputMarket = 0;
    ui.subBtn = 0;
    ui.subHoverRow = -1;
    ui.subHoverBtn = 0;
    ui.subPress = 0;
    ui.subHover = -1;
    ++gTradeCommitSerial;
}

static const std::vector<uint8_t> &keypadMask(Assets &assets) {
    static const MkfArchive *loadedFrom = nullptr;
    static std::vector<uint8_t> mask;
    const MkfArchive &ar = assets.archive(Archive::Panel);
    if (loadedFrom != &ar || mask.size() != 128u * 192u) {
        std::vector<uint8_t> raw;
        mask.assign(128u * 192u, 0);
        if (ar.readResource(22, raw) && raw.size() >= 128u * 192u)
            mask.assign(raw.begin(), raw.begin() + 128u * 192u);
        loadedFrom = &ar;
    }
    return mask;
}
static int keypadCodeAt(Assets &assets, int x, int y) {
    const NumKeypadUi &k = gKeypad;
    if (!k.open) return 0;
    const int dx = x - k.x, dy = y - k.y;
    if (dx < 0 || dy < 0 || dx >= 128 || dy >= 192) return 0;
    return (int)keypadMask(assets)[(size_t)dy * 128u + (size_t)dx];
}
// M2.23：原版 fcn_00452c02 WM_MOUSEMOVE（pressed==0x10）只在当前坐标仍命中滑条掩码 16 时
// 更新数值，且每次命中都播 Effect#9（即使数值未改变）。
static bool keypadSliderDrag(Assets &assets, int x, int y) {
    if (keypadCodeAt(assets, x, y) != 16) return false;
    keypadSliderSet(x);
    return true;
}
// 绘制：帧0 底；数字右对齐末位 (kx+107, ky+11) 步进 12（9×19，帧16+digit）；
// 暗条帧1 @ (kx+10,ky+42)，左侧按 idx 恢复亮条宽 kKeypadSlider[idx]；按下的键画帧(码) 到表原点。
static void drawNumKeypad(Framebuffer &fb, Assets &assets) {
    const NumKeypadUi &k = gKeypad;
    if (!k.open) return;
    const int kx = k.x, ky = k.y;
    const Image *f0 = assets.frame(Archive::Panel, 21, 0);
    if (!f0 || f0->w != 128 || f0->h != 192) return;
    fb.blit(*f0, kx, ky);
    const std::string ds = std::to_string(keypadValue());
    for (int i = 0; i < (int)ds.size(); ++i) {
        const int idx = (int)ds.size() - 1 - i;
        const Image *di = assets.frame(Archive::Panel, 21, 16 + (ds[(size_t)idx] - '0'));
        if (di) fb.blit(*di, kx + 107 - 12 * i, ky + 11);
    }
    if (const Image *barDark = assets.frame(Archive::Panel, 21, 1)) {
        fb.blit(*barDark, kx + 10, ky + 42);
        const long long val = keypadValue();
        if (val > 0 && k.maxVal > 0) {
            int idx = (int)std::floor((double)val / (double)k.maxVal * 33.0);
            idx = std::clamp(idx, 0, 33);
            fb.blitPart(*f0, kx + 10, ky + 42, 10, 42, kKeypadSlider[idx], 12);
        }
    }
    if (k.pressed >= 2 && k.pressed <= 15) {
        static const int rx[16] = {0, 0, 8, 64, 8, 48, 88, 8, 48, 88, 8, 48, 88, 8, 48, 88};
        static const int ry[16] = {0, 0, 63, 63, 95, 95, 95, 119, 119, 119, 143, 143, 143, 167, 167, 167};
        if (const Image *fi = assets.frame(Archive::Panel, 21, k.pressed))
            fb.blit(*fi, kx + rx[k.pressed], ky + ry[k.pressed]);
    }
}
static int gAskYesHover = -1; // M0.95 选单类问答悬停（乐透/商店/设施类型/被动选择/生日/搶奪卡）
static int gFacHoverOverride = -1; // M2.11 测试：--fac-hover <0..4> 强制设施类别选单悬停格截图
static int gDiceHover = -1; // M1.09 遙控骰子选择：悬停格 0..5
// M2.44：原版 fcn_00446774 骰面命中区（rich4_ui_use_tool.asm:1034-1062）
// 面板 Panel#72.0 @ (92,300)；点数为 i+1 的骰子位于 (104+40i,314) 30×29。
static int diceSelectCellAt(double lx, double ly) {
    if (ly >= 314 && ly < 343) {
        const int c = (int)std::floor((lx - 104.0) / 40.0);
        if (c >= 0 && c < 6 && lx >= 104 + 40 * c && lx < 134 + 40 * c) return c;
    }
    return -1;
}
// M2.46：乐透选号窗左键命中（原版 rich4_ui_letou.asm fcn_0042f7fc loc_0042fe8c：
// 闭区间 x∈[30,606]、y∈[271,463]，64px 列 / 48px 行，每行 9 格，返回号码 1..36 或 0）。
static int lotteryTicketNumberAt(double lx, double ly) {
    if (lx < 30.0 || lx > 606.0 || ly < 271.0 || ly > 463.0) return 0;
    const int col = (int)std::floor((lx - 30.0) / 64.0);
    const int row = (int)std::floor((ly - 271.0) / 48.0);
    if (col < 0 || col > 8 || row < 0 || row > 3) return 0;
    return row * 9 + col + 1;
}
static bool gLotTalking = false; // 乐透选号：语音播放中（女郎嘴型帧 5/6）
// M0.99：股市面板按钮（09 §7.6：按下效果同 §7.2——内容右下移 1 像素、上边和左边压暗）
static const int kStockBtnRect[5][4] = {
    {16, 9, 108, 30},   // 0 页签（持有股數表 / 股價表）
    {128, 9, 70, 30},   // 1 買進
    {202, 9, 70, 30},   // 2 賣出
    {276, 9, 134, 30},  // 3 上市公司資訊
    {552, 8, 71, 32},   // 4 EXIT
};
static int gStockBtnHover = -1;
static int gStockBtnPress = -1;
static int gAuctionBtnDown = -1; // M1.69：拍卖出价按钮按下索引（-1 无；0..6 = PASS/+100/+500/+1000/+5000/+10000/Give up）
// M2.29：原版拍賣窗口過程 fcn_0043a2dd（rich4_ui_auction.asm:412-451）只分派
// 0x113 timer / 0x201 左鍵按下 / 0x202 左鍵鬆開 / 0x203 雙擊 / 0x401 / 0x405 / 0x407 / 0xf paint，
// 沒有 WM_KEYDOWN(0x100)，也沒有 WM_RBUTTONUP(0x205)。因此競拍進行中 1..5/P/F 鍵盤出價與右鍵放棄
// 都不是原版行為；只有結果語音等待階段（fcn_004544f6，12-audio §3.1）可按鍵/點擊跳過語音。
static bool auctionRightClick(Game &game) {
    if (game.auctionRunning()) return false;
    if (!game.auctionSkipResultSpeech() && !game.auctionCelebrating()) game.auctionDismiss();
    gAuctionBtnDown = -1;
    return true;
}
// M1.04：卡片/道具面板按下态（松开时才选定；按下时内容右下移 1px、上/左边缘压暗 1px）
static int gPanelPressKind = 0; // 0 无 / 1 卡片面板 / 2 道具面板 / 3 生日选卡 / 4 搶奪卡片 / 5 抢夺道具 / 6 研发选单
static int gPanelPressSlot = -1;
// M1.05：卡片使用宣告（09 §7.2 第 5 步 / fcn_00441f73）——选定后先显示
// Data#517.5 讯息框 + "使用%s" + 卡片大图 Data#(570+卡号)，1500ms 或松开按键/鼠标才执行卡片函数。
static bool gCardAnnounce = false;
static int gCardAnnounceSlot = -1;
static int gCardAnnounceId = 0;
static Uint32 gCardAnnounceStart = 0;
static const Uint32 kCardAnnounceMs = 1500;
static void beginCardAnnounce(Game &game, int slot) {
    if (slot < 0 || slot >= 15 || game.current() < 0 || game.current() >= game.numPlayers()) return;
    const PlayerState &p = game.player(game.current());
    const int id = p.cards[slot];
    if (id < 1 || id > 30) return;
    // M3.44：展示「使用%s」宣告前先收起卡片面板；若卡片效果失败，由 finishCardAnnounce 恢复面板。
    game.closeCardPanel();
    gCardAnnounce = true;
    gCardAnnounceSlot = slot;
    gCardAnnounceId = id;
    gCardAnnounceStart = SDL_GetTicks();
}
static bool finishCardAnnounce(Game &game) {
    if (!gCardAnnounce) return false;
    const int slot = gCardAnnounceSlot;
    gCardAnnounce = false;
    gCardAnnounceSlot = -1;
    if (slot < 0 || slot >= 15) return false;
    if (game.current() < 0 || game.current() >= game.numPlayers()) return false;
    if (game.player(game.current()).cards[slot] <= 0) return false;
    const bool ok = game.useCardSlot(slot);
    if (!ok) {
        // M3.44：卡片效果失败时恢复卡片面板（原版宣告层结束后回到选卡界面）。
        if (!game.asking() && !game.stockOpen() && !game.gameOver()) game.openCardPanel();
    }
    return ok;
}
// M1.11：电脑使用卡片/道具的宣告画面（09 §7.2/§7.3）——事件来自 Game::takeAiAnnounceEvents()，
// 显示 1500ms（任意键/鼠标松开可提前结束），期间暂停 game.update。
static bool gAiAnnounce = false;
static int gAiAnnounceKind = 0; // 1 卡片 / 2 道具
static int gAiAnnounceId = 0;
static Uint32 gAiAnnounceStart = 0;
static const Uint32 kAiAnnounceMs = 1500;
static std::vector<std::pair<int, int>> gAiAnnouncePending;
static void beginAiAnnounce(int kind, int id) {
    gAiAnnounce = true;
    gAiAnnounceKind = kind;
    gAiAnnounceId = id;
    gAiAnnounceStart = SDL_GetTicks();
}
static void finishAiAnnounce() {
    gAiAnnounce = false;
    gAiAnnounceKind = 0;
    gAiAnnounceId = 0;
}
// M2.50：原版被动卡宣告/确认画面（09 §7.2 / fcn_00441f73、fcn_00440cac）——事件来自
// Game::takePassiveAnnounceEvents()。cardId 18..21 显示卡片宣告框+卡图+文案（1500ms、Effect#62）；
// cardId 0 显示普通消息框（1500ms、无声）。期间暂停 game.update 与反应台词，任意键/鼠标松开可提前结束。
static bool gPassiveAnnounce = false;
static int gPassiveAnnounceCardId = 0;
static std::string gPassiveAnnounceText;
static Uint32 gPassiveAnnounceStart = 0;
static Uint32 gPassiveAnnounceDurationMs = 1500;
static int gPassiveAnnounceXOffset = 0;
static int gPassiveAnnounceStyle = 0;
static int gPassiveReactionPlayer = -1;
static int gPassiveReactionPrice = 0;
static std::vector<Game::PassiveAnnounce> gPassiveAnnouncePending;
static void beginPassiveAnnounce(int cardId, std::string text, int durationMs = 1500, int xOffset = 0, int style = 0,
                                 int reactionPlayer = -1, int reactionPrice = 0) {
    gPassiveAnnounce = true;
    gPassiveAnnounceCardId = (cardId >= 1 && cardId <= 30) ? cardId : 0;
    gPassiveAnnounceText = std::move(text);
    gPassiveAnnounceDurationMs = (Uint32)std::max(0, durationMs);
    gPassiveAnnounceXOffset = xOffset;
    gPassiveAnnounceStyle = style;
    gPassiveReactionPlayer = reactionPlayer;
    gPassiveReactionPrice = reactionPrice;
    gPassiveAnnounceStart = SDL_GetTicks();
}
static void finishPassiveAnnounce(Game *game) {
    gPassiveAnnounce = false;
    gPassiveAnnounceCardId = 0;
    gPassiveAnnounceText.clear();
    gPassiveAnnounceDurationMs = 1500;
    gPassiveAnnounceXOffset = 0;
    gPassiveAnnounceStyle = 0;
    const int rp = gPassiveReactionPlayer;
    const int rprice = gPassiveReactionPrice;
    gPassiveReactionPlayer = -1;
    gPassiveReactionPrice = 0;
    if (game && rp >= 0 && rprice > 0) game->queueGainReaction(rp, rprice);
}
// M2.61：原版新闻窗口（fcn_0044b6df / csrc/news.c news_events）——Panel#66 frame0 440x480 底图，
// Data#(441+news) 388x251 raw555 新闻图贴到 (25,44)，分类标签 28px 白字黑影贴到 (24,8)，
// 持续 2400ms，左/右键松开或任意键按下可跳过。
static bool gNewsUi = false;
static int gNewsUiIndex = -1;
static std::string gNewsUiText;
static Uint32 gNewsUiStart = 0;
static Game::NewsDisplay gNewsUiData;
static std::vector<Game::NewsDisplay> gNewsUiPending;
static const int kNewsCategory[36] = {
    0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 2, 2, 3, 3, 4, 4, 4, 4, 5, 5,
    5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5, 5};
static const char *const kNewsCategoryNames[6] = {
    "\u7121\u8CAC\u4EFB\u65B0\u805E", "\u653F\u5E9C\u516C\u544A", "\u793E\u6703\u65B0\u805E",
    "\u8DEF\u6CC1\u5831\u5C0E", "\u6C23\u8C61\u5831\u5C0E", "\u8CA1\u7D93\u65B0\u805E"};
static void newsUiStart(const Game::NewsDisplay &d) {
    if (d.index < 0 || d.index >= 36) return;
    gNewsUi = true;
    gNewsUiIndex = d.index;
    gNewsUiText = d.text;
    gNewsUiStart = SDL_GetTicks();
    gNewsUiData = d;
}
static void newsUiClose() {
    gNewsUi = false;
    gNewsUiIndex = -1;
    gNewsUiText.clear();
    gNewsUiData = Game::NewsDisplay();
}
// M2.90：新闻板停留 2400ms（或点击/按键跳过）后先执行原版 callback(ev,1) 的阶段 1 效果，再关闭。
static void newsUiFinish(Game &game) {
    if (gNewsUi && game.hasPendingNewsStage1()) game.applyPendingNewsStage1();
    newsUiClose();
}
// M2.65：原版命运全屏卡（fcn_0044db81）——Panel#66 frame1 440x480，Data 插图 (25,44)，
// 正文 28px 白字黑影左上 (24,330)；原版 1.6s 卡片 + 效果 + 0.8s，这里总停留 2400ms，可点击/按键跳过。
static bool gFateUi = false;
static int gFateUiIndex = -1;
static int gFateUiIllus = -1;
static std::string gFateUiText;
static Uint32 gFateUiStart = 0;
static bool gFateUiApplied = false; // M2.85：1.6s 后效果是否已执行
static std::vector<Game::FateDisplay> gFateUiPending;
static void fateUiStart(const Game::FateDisplay &d) {
    if (d.index < 0 || d.index > 36) return;
    gFateUi = true;
    gFateUiIndex = d.index;
    gFateUiIllus = d.illustration;
    gFateUiText = d.text;
    gFateUiStart = SDL_GetTicks();
    gFateUiApplied = false;
}
static void fateUiClose() {
    gFateUi = false;
    gFateUiApplied = false;
    gFateUiIndex = -1;
    gFateUiIllus = -1;
    gFateUiText.clear();
}
// M1.06：开局空降（11-map-effects §6.4 / fcn_00418c55）——Data#(559+角色) 在 (0,40)，无声。
// 原版在每位玩家「第一回合」开始时播放：未落地的玩家坐标为 (0,0) 而不绘制，播完后设为节点坐标。
// 这里不改 Game 的落点/RNG，只在主程序层做阻塞演出：pending[k] 为 true 的玩家暂不绘制。
struct StartDropState {
    bool active = false;
    int player = 0;
    double time = 0.0;
    bool pending[4] = {false, false, false, false};
};
static StartDropState gStartDrop;
static bool gDropEnabled = false;
static const FlcAnimation *startDropAnim(Assets &assets, const Game &game, int player) {
    if (player < 0 || player >= game.numPlayers()) return nullptr;
    return assets.flc(Archive::Data, 559 + game.player(player).character);
}
static double startDropSeconds(const FlcAnimation *fa) {
    if (!fa || fa->frames.empty()) return 0.0;
    const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 42;
    return (double)fa->frames.size() * delay / 1000.0;
}
static void beginStartDrop(Game &game, int player) {
    if (player < 0 || player >= game.numPlayers()) return;
    // M1.43：原版存档中尚未首次落地的玩家（control=0 且 aux0≠0）在首回合随机空降到空节点，
    // 空降动画相机对准落点。
    if (game.playerUnplaced(player)) game.placeUnplacedPlayer(player);
    gStartDrop.active = true;
    gStartDrop.player = player;
    gStartDrop.time = 0.0;
}
static void finishStartDropPlayer(Game &game) {
    if (!gStartDrop.active) return;
    if (gStartDrop.player >= 0 && gStartDrop.player < game.numPlayers())
        gStartDrop.pending[gStartDrop.player] = false;
    gStartDrop.active = false;
    gStartDrop.time = 0.0;
}
static void resetStartDrop(Game &game, bool enabled) {
    gStartDrop = StartDropState();
    gDropEnabled = enabled;
    if (enabled) {
        for (int k = 0; k < game.numPlayers() && k < 4; ++k) gStartDrop.pending[k] = true;
    }
}
// M1.43：读档/导出后按玩家是否「尚未首次落地」决定空降待播；自定义存档与已落地玩家不受影响。
static void resetStartDropUnplaced(Game &game, bool enabled) {
    gStartDrop = StartDropState();
    gDropEnabled = enabled;
    if (enabled) {
        for (int k = 0; k < game.numPlayers() && k < 4; ++k) gStartDrop.pending[k] = game.playerUnplaced(k);
    }
}
// M1.13：原版结束流程（01 §8.3 / fcn_00407842 / fcn_00406b14）。
// - 单人失败或单人人类破产：Data#556 播完后弹「PLAY AGAIN?」Panel#112。
//   原版 fcn_00406b14：标题 Panel#112.0，WndProc 每 1000ms 用 MaskBlt 动画显示一张字母
//   （5 字母+问号逐步出现）；任意键/鼠标按下 → 返回 1（再来一局，fcn_00407842 返回 4 读档）；
//   10 秒超时 → 返回 0（fcn_00407842 返回 1 回主画面）。
// - 结束码 1/2/3：回新游戏/主画面（过关图/结局动画暂缓，见已知差异）；结束码 4：打开读档界面。
static bool gPlayAgainUi = false;
static Uint32 gPlayAgainStart = 0;
static const Uint32 kPlayAgainLetterMs = 1000;
static const Uint32 kPlayAgainTimeoutMs = 10000;
static bool gEndFlowHandled = false;
// M1.15：过关画面（01 §8.3 / fcn_004075c1 / fcn_004060e9，jump.mkf）。
// 单人人类获胜（结束码 2）后显示：过关城市图横向滚动 + 角色 Panel#(100+char) 与财神 Panel#93
// 左右来回跑动；四图面板 JUMP#8.15/20 从 y=-80 以速度 30 递减 1 滑到 360；已通关地图盖星章 JUMP#8.10；
// 鼠标悬停未通关行显示高亮标签 JUMP#8.11..14（group0）/16..19（group1）；左键选定该图（标签上盖
// 对勾 JUMP#8.8，500ms 后结束），右键直接结束。随后按传入的 after 回到新游戏设置或主菜单（M1.45：
// 通关标记改存 Game::m_mapCleared，对应原版 0x4990f0，并可随存档保存；四图全通走结局占位）。
struct StageClearUi {
    bool active = false;
    int group = 0;      // 0 / 1（每阶段 4 图）
    int map = 0;        // 本阶段当前地图 0..3（背景滚动用）
    int character = 0;
    double acc = 0.0;   // 50ms 定时器累积
    int tick = 0;
    int scroll = 0;     // 0x48a415：步长 4，满 0x500 归零
    int dir = 0;        // 0x48a436
    int charFrame = 0;  // 0x48a437（0..9）
    int godFrame = 0;   // 0x48a438（0..5）
    int charY = 0;      // 0x48a41d（0 = 换向；否则 100..459）
    int charX = 0;      // 0x48a419（-100..740）
    int speed = 30;     // 0x48a425
    int panelY = -80;   // 0x48a421
    int hover = 0;      // 0x48a439（1..4）
    int state = 0;      // 0x48a43a（0 动画 / 2 选定倒计时 / 1 结束）
    int countdown = 0;  // 0x48a43b
    int picked = -1;    // 选中的阶段内地图
    bool stamp = false;
    int after = 0;      // M1.45：结束后去向 0=新游戏设置（结束码 2）/ 1=主菜单（结束码 3）
    unsigned rng = 0x12345678u;
};
static StageClearUi gStageClear;
static int stageClearRand(StageClearUi &s) {
    s.rng = s.rng * 1103515245u + 12345u;
    return (int)((s.rng >> 16) & 0x7fffu);
}
static void stageClearTick(StageClearUi &s) {
    s.scroll += 4;
    if (s.scroll >= 0x500) s.scroll = 0;
    if (++s.charFrame >= 10) s.charFrame = 0;
    if (++s.godFrame >= 6) s.godFrame = 0;
    if (s.state == 2) {
        if (--s.countdown <= 0) s.state = 1;
    }
    if (s.charY == 0) {
        s.charY = stageClearRand(s) % 360 + 100;
        s.dir ^= 1;
        s.charX = s.dir ? 740 : -100;
    } else if (s.dir == 0) {
        s.charX += 10;
        if (s.charX >= 740) s.charY = 0;
    } else {
        s.charX -= 10;
        if (s.charX <= -100) s.charY = 0;
    }
    if (s.panelY < 360) {
        s.panelY += s.speed;
        s.speed -= 1;
        if (s.panelY >= 360) s.panelY = 360;
    }
    ++s.tick;
}
static void stageClearStart(const Game &game, int gmap, int after) {
    StageClearUi s;
    s.active = true;
    s.group = gmap / 4;
    s.map = gmap & 3;
    s.after = after;
    // 原版 fcn_004075c1：取第一个 control != 0 的玩家的角色 0x13（这里等价于第一位未出局玩家）
    int ci = -1;
    for (int i = 0; i < game.numPlayers(); ++i) {
        const PlayerState &p = game.player(i);
        if (p.active && !p.bankrupt) { ci = i; break; }
    }
    if (ci < 0 || ci >= game.numPlayers()) ci = game.current();
    s.character = (ci >= 0 && ci < game.numPlayers()) ? game.player(ci).character : 0;
    s.rng = 0x9e3779b9u + (unsigned)gmap * 2654435761u;
    gStageClear = s;
}
static void stageClearBlit(Framebuffer &fb, Assets &assets, Archive a, int res, int frame, int ax, int ay) {
    const Image *img = assets.frame(a, res, frame);
    const SpriteFrame *fi = assets.frameInfo(a, res, frame);
    if (!img || !fi) return;
    fb.blit(*img, ax - fi->anchorX, ay - fi->anchorY);
}
static void renderStageClear(Framebuffer &fb, Assets &assets, const Game &game, const StageClearUi &s) {
    const Image *bg = assets.raw555(Archive::Jump, s.group * 4 + s.map, 640, 480);
    if (bg && bg->w == 640 && bg->h == 480) {
        const int shift = s.scroll % 640;
        for (int y = 0; y < 480; ++y) {
            const uint32_t *src = bg->px.data() + (size_t)y * 640;
            uint32_t *dst = fb.px.data() + (size_t)y * fb.w;
            std::memcpy(dst, src + shift, (size_t)(640 - shift) * 4);
            if (shift > 0) std::memcpy(dst + (640 - shift), src, (size_t)shift * 4);
        }
    } else {
        fb.clear(0xFF000000);
    }
    const int charFrame = (1 - s.dir) * 10 + s.charFrame + 5;
    stageClearBlit(fb, assets, Archive::Panel, 100 + s.character, charFrame, s.charX + (s.dir ? 90 : -90), s.charY);
    static const int kGodFrames[12] = {0, 1, 2, 3, 5, 6, 12, 13, 14, 15, 17, 18}; // 0x46ccc4
    stageClearBlit(fb, assets, Archive::Panel, 93, kGodFrames[s.dir * 6 + s.godFrame], s.charX + (s.dir ? -90 : 90), s.charY);
    const int panelFrame = s.group == 0 ? 15 : 20;
    stageClearBlit(fb, assets, Archive::Jump, 8, panelFrame, 320, s.panelY);
    // 已通关地图在面板行右端盖星章（面板帧局部 (206, 14+40*m)，星章锚点 (14,14)）
    for (int m = 0; m < 4; ++m) {
        if (game.mapCleared(m))
            stageClearBlit(fb, assets, Archive::Jump, 8, 10, 320 - 128 + 220, s.panelY - 88 + 28 + 40 * m);
    }
    if (s.hover >= 1 && s.hover <= 4 && !game.mapCleared(s.hover - 1)) {
        const int labelFrame = (s.group == 0 ? 10 : 15) + s.hover;
        stageClearBlit(fb, assets, Archive::Jump, 8, labelFrame, 320, 300 + (s.hover - 1) * 40);
        if (s.stamp && s.picked == s.hover - 1) {
            // 选定对勾（标签帧局部 (214,8)，对勾锚点 (0,0)）
            stageClearBlit(fb, assets, Archive::Jump, 8, 8, 320 - 128 + 214, 300 + (s.hover - 1) * 40 - 22 + 8);
        }
    }
}
// M1.45：原版结束流程分支（01 §8.3 / rich4_new_game.asm fcn_004075c1 / 主循环 loc_00401c??）。
// 1/3 回主菜单；2 过关→新游戏设置；4 读档；5 四图全通结局（AVI 占位跳过→退出）；6 失败流程 PLAY AGAIN。
enum class EndFlowAction { None = 0, Title = 1, StageClearNewGame = 2, StageClearTitle = 3, LoadDialog = 4, Ending = 5, PlayAgain = 6 };
static EndFlowAction endFlowAction(Game &game, int gmap) {
    if (!game.gameOver()) return EndFlowAction::None;
    if (game.failureFlow()) return EndFlowAction::PlayAgain;
    const int code = game.endCode();
    if (code == 4) return EndFlowAction::LoadDialog;
    if (code == 1) return EndFlowAction::Title;
    if (code == 2 || code == 3) {
        // 原版 fcn_004075c1 开头：0x4990f0[本阶段地图号] = 1
        if (gmap >= 0 && gmap < 8) game.setMapCleared(gmap & 3, true);
        if (game.allMapsCleared()) return EndFlowAction::Ending;
        return code == 2 ? EndFlowAction::StageClearNewGame : EndFlowAction::StageClearTitle;
    }
    return EndFlowAction::None;
}
// 原版结局 AVI 选择：stage==0 → END.AVI + OVER.AVI；stage!=0 → END%02d.AVI（角色号+1）+ THANKS.AVI。
static const char *endingAviLog(int stage, int character) {
    static char buf[64];
    if (stage != 0) std::snprintf(buf, sizeof(buf), "END%02d.AVI,THANKS.AVI", std::clamp(character, 0, 11) + 1);
    else std::snprintf(buf, sizeof(buf), "END.AVI,OVER.AVI");
    return buf;
}
// 结局过场在 resources 中预解码为 .r4v + .wav；文件名与 endingAviLog 一一对应。
static void endingCutsceneStems(int stage, int character, std::vector<std::string> &out) {
    out.clear();
    if (stage != 0) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "ending_%02d", std::clamp(character, 0, 11) + 1);
        out.emplace_back(buf);
        out.emplace_back("thanks");
    } else {
        out.emplace_back("end_classic");
        out.emplace_back("over");
    }
}
static const std::vector<std::string> &allEndingCutsceneStems() {
    static const std::vector<std::string> stems = [] {
        std::vector<std::string> v;
        v.emplace_back("end_classic");
        for (int i = 1; i <= 12; ++i) {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "ending_%02d", i);
            v.emplace_back(buf);
        }
        v.emplace_back("thanks");
        v.emplace_back("over");
        return v;
    }();
    return stems;
}
static bool loadCutsceneClip(const std::string &assetsDir, const std::string &stem, Cutscene &clip,
                             std::string *error = nullptr) {
    return clip.load(assetsDir + "\\video\\" + stem, error);
}
// M1.16：神明附身宣告（11-map-effects §3.2 / fcn_0040e2a2）——Data#540..551 FLC 播完后保留末帧，
// 底部 28px 白字深色描边（每行中心 x=220、文字块底边 y=460）停 2400ms（文字阶段任意键/鼠标按下跳过）。
struct GodFxState {
    bool active = false;
    int god = 0;
    int res = 0;
    double time = 0.0;
    double flcDur = 0.0;
    bool hasFlc = false;
};
static GodFxState gGodFx;
static std::deque<std::pair<int, int>> gGodFxPending;
static int godFxRes(int god) {
    switch (god) {
    case 1: return 540;
    case 2: return 541;
    case 3: return 542;
    case 4: return 543;
    case 5: return 544;
    case 6: return 545;
    case 7: return 546;
    case 8: return 547;
    case 9: return 548;
    case 10: return 549;
    case 12: return 550;
    case 15: return 551;
    default: return 0;
    }
}
static int godFxSfx(int god) {
    switch (god) {
    case 1: return 102;
    case 2: return 103;
    case 3: return 104;
    case 4: return 105;
    case 5: return 106;
    case 6: return 107;
    case 7: return 108;
    case 8: return 109;
    case 9: return 110;
    case 10: return 112;
    case 12: return 111;
    case 15: return 113;
    default: return 0;
    }
}
static const char *godFxText(int god) {
    switch (god) {
    // M2.57：原版 rich4_gods.asm 各神附身宣告文本（ref_00463250..00463495）。
    case 1: return "呦喝！～發財發財！\n\n我雖然還小，沒什麼神力\n\n但是我可以讓你損失減半。";
    case 2: return "呵呵～恭喜發財。\n\n我保佑你財源滾滾\n\n誰也不能罰你的錢。";
    case 3: return "Ｙｅａｈ!!不要看我小喔\n\n我可以讓你投資事半功倍！";
    case 4: return "呵呵呵～天官賜福好運到\n\n我保佑你福星高照\n\n投資加倍順利、買地不用錢。";
    case 5: return "噎噎噎～賠錢！賠錢！";
    case 6: return "喔～錢掉了。";
    case 7: return "有我小小衰神，害你一事無成。";
    case 8: return "哈哈哈！真是好衰啊！";
    case 9: return "哈雷路亞～\n\n我將使您落腳的土地更加繁榮。";
    case 10: return "哈～哈～與我同生共死。\n\n我要沿路破壞你所經過的土地。";
    case 12: return "呵～呵，有土斯有財\n\n我就是土地公公。\n\n有我在，你想要多少土地就有多少。";
    case 15: return "嘿嘿嘿嘿﹒﹒你慘了！\n\n被我盯上，你完蛋了。";
    default: return nullptr;
    }
}
static void beginGodFx(Assets &assets, int god) {
    gGodFx = GodFxState();
    gGodFx.god = god;
    gGodFx.res = godFxRes(god);
    if (gGodFx.res > 0) {
        if (const FlcAnimation *fa = assets.flc(Archive::Data, gGodFx.res)) {
            if (!fa->frames.empty()) {
                gGodFx.hasFlc = true;
                const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 100;
                gGodFx.flcDur = (double)fa->frames.size() * delay / 1000.0;
            }
        }
    }
    gGodFx.active = true;
    gGodFx.time = 0.0;
}
static void drawGodFxText(Framebuffer &fb, const char *text) {
    std::vector<std::string> lines;
    {
        const std::string t(text);
        size_t start = 0;
        while (start <= t.size()) {
            size_t nl = t.find('\n', start);
            if (nl == std::string::npos) {
                lines.push_back(t.substr(start));
                break;
            }
            lines.push_back(t.substr(start, nl - start));
            start = nl + 1;
        }
    }
    int lineH = 0;
    for (const auto &ln : lines)
        if (!ln.empty()) lineH = std::max(lineH, textImage(ln, 28, 0xFFFFFF, false, 0).h - 2);
    if (lineH <= 0) lineH = 32;
    const int totalH = lineH * (int)lines.size() - 2;
    int y = 460 - totalH; // 文字块底边 y=460
    for (const auto &ln : lines) {
        if (!ln.empty()) {
            const Image &t = textImage(ln, 28, 0xFFFFFF, false, 0);
            const int cy = y + (t.h - 4) / 2; // 墨盒中心
            drawTextCenteredOutlined(fb, ln, 28, 0xFFFFFF, 0x101010, 220, cy, false);
        }
        y += lineH;
    }
}
static void renderGodFx(Framebuffer &fb, Assets &assets, const GodFxState &g) {
    if (!g.active) return;
    if (g.hasFlc) {
        if (const FlcAnimation *fa = assets.flc(Archive::Data, g.res)) {
            if (!fa->frames.empty()) {
                const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 100;
                int fi = (g.time < g.flcDur) ? (int)(g.time * 1000.0 / delay) : (int)fa->frames.size() - 1;
                fi = std::clamp(fi, 0, (int)fa->frames.size() - 1);
                fb.blit(fa->frames[(size_t)fi], 0, 40);
            }
        }
    }
    if (g.time >= g.flcDur) {
        if (const char *t = godFxText(g.god)) drawGodFxText(fb, t);
    }
}
// M1.07：商店（09-ui-layout.md §7.4）——商品清单 (5,10) 与持有格 (227,293) 的滑入动画。
// 原版：首次进入卡片页/道具页时清单从 x=-222 滑入（每 tick 步长从 40 递减 3）；
// 首次进入商店时持有格从 x=640 滑入（步长从 80 递减 7）。滑入中点击直接跳过。
static const double kShopListX = 5.0, kShopListStartX = -222.0;
static const double kShopHeldX = 227.0, kShopHeldStartX = 640.0;
struct ShopSlideState {
    bool open = false;
    bool listMoving = false, heldMoving = false;
    double listX = kShopListX, heldX = kShopHeldX;
    double listStep = 0.0, heldStep = 0.0;
    bool pageSeen[2] = {false, false};
    int lastPage = -1;
};
static ShopSlideState gShopSlide;
// M1.14：GO 按钮（09 §5）——位置可拖动（紫色外框，clamp 到 0..568 / 0..413），
// 掩码 Panel#8（72x67 字节）分派：1=骰子暗槽（機車/汽車改骰子数），2=外框（拖动），3=GO 面（掷骰）。
static int gGoX = 180, gGoY = 120;
static std::vector<uint8_t> gGoMask;
static bool gGoDrag = false;
static int gGoDragOffX = 0, gGoDragOffY = 0;
static bool goVisible(const Game &game) {
    if (game.players().empty()) return false;
    const PlayerState &p = game.cur();
    return !p.ai && p.active && game.phase() == Game::Phase::Idle && !game.gameOver() &&
           !game.asking() && !game.cardPanelOpen() && !game.toolPanelOpen() && !game.pickActive() &&
           !game.stockOpen() && !game.auctionOpen() && !game.bankruptcyActive();
}
static int goButtonFrame(const Game &game, bool blink) {
    const PlayerState &p = game.cur();
    int s = 0;
    if (p.stopDays != 0) s = 2;       // 停留中：红禁止帧 2/3
    else if (p.turtleDays != 0) s = 4; // 乌龟：帧 4/5
    return s + (blink ? 1 : 0);
}
static int gShopTabPress = 0;  // 页签按下帧（松开换页）
static int gShopExitPress = 0; // EXIT 按下帧（松开离开）
static int gShopPressCell = -1; // 持有格按下态（内容 +1px，上/左 1px 暗边，松开卖出）
static bool gShopSkipClick = false; // 滑入中按下已跳过，本次松开不再触发点击
// M1.17：EXIT 松开后店主挥手（帧 base+3 绘于 (320,240)）并说再见后离开；告别阶段吞掉输入
static bool gShopByePending = false;
static Uint32 gShopByeStart = 0;
static const Uint32 kShopByeMs = 800;
static const char *const kShopByeText[2] = {
    "\u6B61\u8FCE\u4E0B\u6B21\u518D\u4F86\uFF01", // #4 歡迎下次再來！
    "\u8B1D\u8B1D\u60E0\u9867\uFF01",              // #10 謝謝惠顧！
};
// M1.12：商店三阶段（09 §7.4）：第 1 阶段「说话」（气泡台词 + 语音，点击/语音结束/2000ms 结束）
// → 第 2 阶段「滑入」→ 第 3 阶段「交互」。
static bool gShopTalking = false;
static Uint32 gShopTalkStart = 0;
static const Uint32 kShopTalkMaxMs = 2000;
static const char *const kShopGreetText[2] = {
    "\u6709\u4EC0\u9EBC\u6211\u80FD\n\u70BA\u4F60\u670D\u52D9\u7684\u55CE\uFF1F", // #0 有什麼我能為你服務的嗎？
    "\u6B61\u8FCE\u5149\u81E8\n\u9053\u5177\u5E97\uFF01",                     // #5 歡迎光臨道具店！
};
static void shopSlideBegin(bool list, bool held) {
    if (list) {
        gShopSlide.listX = kShopListStartX;
        gShopSlide.listStep = 40.0;
        gShopSlide.listMoving = true;
    }
    if (held) {
        gShopSlide.heldX = kShopHeldStartX;
        gShopSlide.heldStep = 80.0;
        gShopSlide.heldMoving = true;
    }
}
static bool shopSliding() { return gShopSlide.listMoving || gShopSlide.heldMoving; }
// 结束第 1 阶段「说话」，进入第 2 阶段「滑入」（清单与持有格同时从屏外滑入）。
static void shopTalkEnd() {
    if (!gShopTalking) return;
    gShopTalking = false;
    shopSlideBegin(true, true);
}
static void shopSlideFinish() {
    gShopSlide.listMoving = gShopSlide.heldMoving = false;
    gShopSlide.listX = kShopListX;
    gShopSlide.heldX = kShopHeldX;
}
// M1.19：商店店主脸部 50ms 定时动画（rich4_shop.asm:648-1088；09 §7.4）。
// S = 原版 ref_0048c32f：bit0-3 模式（0 空闲 / 1 卡页眨眼 / 2 道具页眨眼 / 3 卡页换眼神 / 4 道具页换眼神），
// bit4-7 眨眼步数，bit8-11 眼神样式；0x200 / 0x100 为已结束空闲态。
static int gShopFaceS = 0;
static int gShopFaceMouthTimer = 0;  // 原版 ref_0048c314
static int gShopFaceEyeFrame = -1;   // 当前眼睛/眼神补丁（绝对帧号；-1 无）
static int gShopFaceMouthFrame = -1; // 当前嘴补丁（绝对帧号；-1 无）
static int gShopFacePage = 0;
static int gShopFaceParity = 0; // 原版 ref_0048c348：50ms 翻转，为 0 时跳过
static Uint32 gShopFaceLast = 0;
static uint32_t gShopFaceRng = 0x12345678u;
static int shopFaceRand() {
    gShopFaceRng = gShopFaceRng * 1103515245u + 12345u;
    return (int)((gShopFaceRng >> 16) & 0x7fff);
}
static void shopFaceReset(int page) {
    gShopFaceS = 0;
    gShopFaceMouthTimer = 0;
    gShopFaceEyeFrame = -1;
    gShopFaceMouthFrame = -1;
    gShopFacePage = page;
    gShopFaceParity = 0;
    gShopFaceLast = SDL_GetTicks();
}
// 一步脸部动画：先眼睛/眼神状态机，再嘴部（嘴部与 S 独立）。
static void shopFaceStep(int page, bool speaking) {
    if (page != gShopFacePage) shopFaceReset(page);
    const int mode = gShopFaceS & 0xf;
    if (mode == 1) { // 卡页眨眼：表 0x4755b8 = [7,8,7,5]，贴 (405,60) 50x33
        const int step = (gShopFaceS >> 4) & 0xf;
        if (step == 4) {
            gShopFaceS = 0x200;
        } else {
            static const int tbl[4] = {7, 8, 7, 5};
            gShopFaceEyeFrame = tbl[step];
            gShopFaceS += 0x10;
        }
    } else if (mode == 2) { // 道具页眨眼：表 0x4755bc = [21,22,21,23]，贴 (417,50) 70x44
        const int step = (gShopFaceS >> 4) & 0xf;
        if (step == 4) {
            gShopFaceS = 0x100;
        } else {
            static const int tbl[4] = {21, 22, 21, 23};
            gShopFaceEyeFrame = tbl[step];
            gShopFaceS += 0x10;
        }
    } else if (mode == 3) { // 卡页换眼神：帧 4/5/6，贴 (405,60) 50x33
        const int r = ((shopFaceRand() * 3) >> 15) + 1;
        const int cur = (gShopFaceS >> 8) & 0xf;
        if (r != cur) {
            gShopFaceEyeFrame = r + 3;
            gShopFaceS = (gShopFaceS & 0xf0f0) | (r << 8);
        }
    } else if (mode == 4) { // 道具页换眼神：帧 23/24，贴 (417,50) 70x44
        const int r = (shopFaceRand() & 1) + 1;
        const int cur = (gShopFaceS >> 8) & 0xf;
        if (r != cur) {
            gShopFaceEyeFrame = r + 0x16;
            gShopFaceS = (gShopFaceS & 0xf0f0) | (r << 8);
        }
    } else if (mode == 0) { // 空闲：随机进入眨眼或换眼神
        const int r = shopFaceRand() >> 10;
        const int style = (gShopFaceS >> 8) & 0xf;
        if (r == 0 && style != 0)
            gShopFaceS |= (page + 1);
        else if (r == 1)
            gShopFaceS = page + 3;
    }
    // 嘴部：说话中（或嘴计时未结束）每步有 1/4 概率张嘴，计时结束闭嘴（帧 9 / 25），张嘴帧 10/11 · 26/27
    if (speaking || gShopFaceMouthTimer != 0) {
        if (gShopFaceMouthTimer != 0) {
            --gShopFaceMouthTimer;
            if (gShopFaceMouthTimer == 0) gShopFaceMouthFrame = page ? 25 : 9;
        } else if ((shopFaceRand() >> 11) < 4) {
            gShopFaceMouthFrame = (page ? 26 : 10) + (shopFaceRand() & 1);
            gShopFaceMouthTimer = shopFaceRand() & 7;
            if (gShopFaceMouthTimer == 0) gShopFaceMouthTimer = 1;
        }
    }
    gShopFacePage = page;
}
static void shopFaceUpdate(bool speaking, int page) {
    if (!gShopSlide.open) return;
    if (page != gShopFacePage) shopFaceReset(page);
    const Uint32 now = SDL_GetTicks();
    if (gShopFaceLast == 0 || now < gShopFaceLast) gShopFaceLast = now;
    while (now - gShopFaceLast >= 50) {
        gShopFaceLast += 50;
        gShopFaceParity ^= 1;
        if (gShopFaceParity != 0) shopFaceStep(gShopFacePage, speaking);
    }
    if (now - gShopFaceLast > 500) gShopFaceLast = now; // 卡顿后丢弃积压
}
// M1.20：银行柜台 / 董事长室脸部动画（rich4_ui_bank.asm fcn_00435062 / fcn_00434492；09 §7.7）
// 柜台 50ms：小姐眼睛 ref_0048c3df（0 空闲 / 1 眨眼 / 2 换眼神，表 {7,6,7,5}，帧 3..5 眼神）
//   嘴 ref_0048c3de（说话时每拍 1/4 概率张嘴帧 9/10，计时 1..8 拍；归零恢复闭嘴帧 8）
// 董事长室 100ms：眼睛 ref_0048c3ce（表 {12,11,12,0}，眨眼结束恢复底图），嘴 ref_0048c3cd（帧 13/14）
static int gBankEyeState = 0;
static int gBankMouthTimer = 0;
static int gBankEyeFrame = -1;
static int gBankMouthFrame = -1;
static int gChairEyeState = 0;
static int gChairMouthTimer = 0;
static int gChairEyeFrame = -1;
static int gChairMouthFrame = -1;
static int gBankFaceScene = -1; // -1 未初始化 / 0 无 / 1 柜台 / 2 董事长室
static Uint32 gBankFaceLast = 0;
static uint32_t gBankFaceRng = 0x2468ACE1u;
static int bankFaceRand() {
    gBankFaceRng = gBankFaceRng * 1103515245u + 12345u;
    return (int)((gBankFaceRng >> 16) & 0x7fff);
}
static void bankFaceReset() {
    gBankEyeState = 0;
    gBankMouthTimer = 0;
    gBankEyeFrame = -1;
    gBankMouthFrame = -1;
    gChairEyeState = 0;
    gChairMouthTimer = 0;
    gChairEyeFrame = -1;
    gChairMouthFrame = -1;
}
static void bankCounterFaceStep(bool speaking) {
    const int mode = gBankEyeState & 0xf;
    if (mode == 0) {
        const int r = bankFaceRand() >> 10;
        if (r == 0) gBankEyeState |= 1;
        else if (r == 1) gBankEyeState |= 2;
    } else if (mode == 1) {
        static const int tbl[4] = {7, 6, 7, 5};
        const int step = (gBankEyeState & 0x30) >> 4;
        gBankEyeFrame = tbl[step & 3];
        gBankEyeState = (gBankEyeState + 0x10) & 0x3f;
        if ((gBankEyeState & 0x30) == 0) gBankEyeState = 0x80; // 眨眼完 → 空闲（保留眼神位）
    } else if (mode == 2) {
        const int r = bankFaceRand() % 3;
        const int cur = (gBankEyeState & 0xc0) >> 6;
        if (r != cur) {
            gBankEyeFrame = r + 3;
            gBankEyeState = r << 6;
        }
    }
    if (speaking || gBankMouthTimer != 0) {
        if (gBankMouthTimer != 0) {
            --gBankMouthTimer;
            if (gBankMouthTimer == 0) gBankMouthFrame = 8; // 闭嘴
        } else if ((bankFaceRand() >> 11) < 4) {
            gBankMouthFrame = 9 + (bankFaceRand() & 1);
            gBankMouthTimer = (bankFaceRand() & 7) + 1;
        }
    }
}
static void bankChairFaceStep(bool speaking) {
    const int mode = gChairEyeState & 0xf;
    if (mode == 0) {
        const int r = bankFaceRand() >> 10;
        if (r == 0) gChairEyeState |= 1;
    } else if (mode == 1) {
        static const int tbl[4] = {12, 11, 12, 0};
        const int step = (gChairEyeState & 0x30) >> 4;
        gChairEyeState = (gChairEyeState + 0x10) & 0x3f;
        if ((gChairEyeState & 0x30) == 0x30) {
            gChairEyeState = 0;
            gChairEyeFrame = -1; // 眨眼结束：恢复底图脸
        } else {
            gChairEyeFrame = tbl[step & 3];
        }
    }
    if (speaking || gChairMouthTimer != 0) {
        if (gChairMouthTimer != 0) {
            --gChairMouthTimer;
            if (gChairMouthTimer == 0) gChairMouthFrame = -1; // 闭嘴恢复底图
        } else if ((bankFaceRand() >> 11) < 4) {
            gChairMouthFrame = 13 + (bankFaceRand() & 1);
            gChairMouthTimer = (bankFaceRand() & 7) + 1;
        }
    }
}
// 只在银行柜台/董事长室界面活动期间驱动；切换/离开时重置并重置时钟。
static void bankFaceUpdate(bool counterOpen, bool chairOpen, bool counterSpeaking, bool chairSpeaking) {
    const int want = counterOpen ? 1 : (chairOpen ? 2 : 0);
    if (want != gBankFaceScene) {
        gBankFaceScene = want;
        bankFaceReset();
        gBankFaceLast = SDL_GetTicks();
        if (want == 0) return;
    }
    if (want == 0) return;
    const Uint32 now = SDL_GetTicks();
    if (gBankFaceLast == 0 || now < gBankFaceLast) gBankFaceLast = now;
    const Uint32 period = (want == 1) ? 50u : 100u; // 柜台 50ms、董事长室 100ms（fcn_00435062/fcn_00434492）
    while (now - gBankFaceLast >= period) {
        gBankFaceLast += period;
        if (want == 1) bankCounterFaceStep(counterSpeaking);
        else bankChairFaceStep(chairSpeaking);
    }
    if (now - gBankFaceLast > 500) gBankFaceLast = now; // 卡顿后丢弃积压
}
static void shopSlideSync(Game &game) {
    const bool openNow = game.asking() && game.askKind() == Game::AskKind::Shop && game.shopOpen();
    if (!openNow) {
        if (gShopSlide.open) gShopSlide = ShopSlideState();
        shopFaceReset(0);
        gShopTalking = false;
        gShopTabPress = 0;
        gShopExitPress = 0;
        gShopPressCell = -1;
        gShopSkipClick = false;
        gShopByePending = false;
        return;
    }
    if (!gShopSlide.open) {
        // M1.12：先进入第 1 阶段「说话」——清单/持有格停在屏外（x=-222 / x=640），
        // 气泡显示店员台词；说话结束后由 `shopTalkEnd()` 启动滑入（第 2 阶段）。
        gShopSlide = ShopSlideState();
        gShopSlide.open = true;
        const int pg = std::clamp(game.shopPage(), 0, 1);
        gShopSlide.lastPage = pg;
        gShopSlide.pageSeen[pg] = true;
        gShopTalking = true;
        gShopTalkStart = SDL_GetTicks();
        gShopSlide.listX = kShopListStartX;
        gShopSlide.heldX = kShopHeldStartX;
        gShopSlide.listMoving = gShopSlide.heldMoving = false;
        shopFaceReset(pg);
    } else if (!gShopTalking && game.shopPage() != gShopSlide.lastPage) {
        const int pg = std::clamp(game.shopPage(), 0, 1);
        gShopSlide.lastPage = pg;
        if (!gShopSlide.pageSeen[pg]) {
            gShopSlide.pageSeen[pg] = true;
            shopSlideBegin(true, false);
        }
        shopFaceReset(pg);
    }
}
static void shopSlideTick() {
    if (gShopSlide.listMoving) {
        gShopSlide.listX += gShopSlide.listStep;
        gShopSlide.listStep -= 3.0;
        if (gShopSlide.listX >= kShopListX) {
            gShopSlide.listX = kShopListX;
            gShopSlide.listMoving = false;
        }
    }
    if (gShopSlide.heldMoving) {
        gShopSlide.heldX -= gShopSlide.heldStep;
        gShopSlide.heldStep -= 7.0;
        if (gShopSlide.heldX <= kShopHeldX) {
            gShopSlide.heldX = kShopHeldX;
            gShopSlide.heldMoving = false;
        }
    }
}
static int stockBtnAt(float lx, float ly) {
    for (int i = 0; i < 5; ++i) {
        const int *r = kStockBtnRect[i];
        if (lx >= r[0] && lx < r[0] + r[2] && ly >= r[1] && ly < r[1] + r[3]) return i;
    }
    return -1;
}
struct BailUiState {
    int pick = -1;     // 已选中的候选玩家（player index）
    int hover = -1;    // 悬停的候选玩家
    int hoverBtn = -1; // 0 = 确定，1 = 取消
    bool finishing = false; // M2.70：点击 YES 后等待原版结束台词
    int finishStage = 0;    // 0 = 医院 #0129，1 = #0130
    double finishTime = 0.0;
};
static BailUiState gBailUi;
static int gBailMsg = 0; // 探视气泡：0 欢迎，1 点数不足，2 已选，3 离开

// M2.70：探视画面点击处理（交互鼠标与无头测试钩子共用同一逻辑）。
static int bailSlotHit(const Game &game, double qx, double qy) {
    const bool hosp = game.bailHospital();
    const int hx[4] = {297, 297, 297, 297};
    const int hy[4] = {1, 121, 241, 361};
    const int pxp[4] = {33, 185, 336, 487};
    const int pyp[4] = {24, 24, 24, 24};
    for (int pi : game.bailCandidates()) {
        if (pi < 0 || pi >= 4) continue;
        const int sx = hosp ? hx[pi] : pxp[pi];
        const int sy = hosp ? hy[pi] : pyp[pi];
        const int sw = hosp ? 147 : 121, sh = hosp ? 102 : 137;
        if (qx >= sx && qx < sx + sw && qy >= sy && qy < sy + sh) return pi;
    }
    return -1;
}

static void bailUiClick(Game &game, double lx, double ly) {
    const bool hosp = game.bailHospital();
    auto confirmBail = [&]() {
        const int pi = gBailUi.pick;
        if (pi < 0) return;
        if (hosp) {
            // M2.70：医院保留探视画面，依次播 #0129 → #0130，再关闭。
            game.chooseBail(pi, true);
            gBailUi.finishing = true;
            gBailUi.finishStage = 0;
            gBailUi.finishTime = 0.0;
            gBailUi.hover = -1;
            gBailUi.hoverBtn = -1;
            gBailMsg = 0;
            game.enqueueVoice(129);
        } else {
            // M2.70：原版监狱普通角色确认后无结束台词，直接返回。
            gBailUi = BailUiState();
            gBailMsg = 0;
            game.chooseBail(pi, false);
        }
    };
    if (gBailUi.finishing) {
        // 等待原版结束台词期间忽略鼠标
    } else if (gBailUi.pick < 0) {
        const int pi = bailSlotHit(game, lx, ly);
        if (pi >= 0) {
            if (game.player(game.current()).points < 30) {
                gBailMsg = 1;
                game.enqueueVoice(2); // #0002 抱歉！你的點數不足！
            } else {
                gBailUi.pick = pi;
                gBailMsg = 2;
            }
        }
    } else if (lx >= 272 && lx < 320 && ly >= 216 && ly < 264) {
        confirmBail();
    } else if (lx >= 320 && lx < 368 && ly >= 216 && ly < 264) {
        gBailUi.pick = -1;
        gBailUi.hoverBtn = -1;
        gBailMsg = 0;
    } else {
        const int pi = bailSlotHit(game, lx, ly);
        if (pi >= 0 && pi != gBailUi.pick) {
            if (game.player(game.current()).points < 30) {
                gBailUi.pick = -1;
                gBailMsg = 1;
                game.enqueueVoice(2);
            } else {
                gBailUi.pick = pi;
                gBailMsg = 2;
            }
        }
    }
}

// M2.70：探视画面计时（#0129 1.8s → #0130 1.8s → 关闭）。
static void bailUiTick(Game &game, bool muted, bool voiceBusy) {
    if (!(gBailUi.finishing && game.asking() && game.askKind() == Game::AskKind::Bail)) return;
    gBailUi.finishTime += 1.0 / 60.0;
    if (gBailUi.finishTime >= 1.8 && (muted || !voiceBusy)) {
        if (gBailUi.finishStage == 0) {
            gBailUi.finishStage = 1;
            gBailUi.finishTime = 0.0;
            game.enqueueVoice(130);
        } else {
            game.finishBailAsk();
            gBailUi = BailUiState();
            gBailMsg = 0;
        }
    }
}

// --- 魔法屋画面（M0.76；M2.12 按 rich4_magic_house.asm fcn_004325c2 改为原版状态机）---
// state 1..3 开场台词(#0037/#0038/#0039)，4 闭眼倒计时 10 tick（跳过时 1 tick），5 对象组台词，
// 6 台词 #0040 或重新显示对象组（中央水晶球区），7 可选法术（Panel#19 掩码做命中），8 施法 FLC。
struct MagicUiState {
    int step = 7;          // 1..7 场景状态，8 = 施法 Panel#20 FLC
    int hover = 0;         // Panel#19 掩码值 0..13（1..12 = 符号，13 = 中央水晶球）
    int lineId = 0;        // 当前台词板语音号：37/38/39/40/41/46..57，0 = 无台词板
    double lineTime = 0.0; // 本句已显示时长
    int countdown = 0;     // state 4 剩余 100ms tick（原版 a1 = skip?1:10）
    double tickTime = 0.0; // 100ms 定时器累计
    int mouthHold = 0;     // 嘴部动画保持 tick（原版 0x48c3a4）
    bool skipFlag = false; // 原版 0x48c3a5：跳过后不再播 #0039/#0040
    int selected = -1;     // 已施放法术 0..11
    double castTime = 0.0; // 点击符号后经过时长（前 0.1s 显示占卜师 frame2 + #0041 台词板）
    bool flcStarted = false;
};
static MagicUiState gMagicUi;
static std::vector<uint8_t> gMagicMask; // M2.12：Panel#19 原始 640x480 命中掩码
static bool gMagicMaskLoaded = false;
static int magicMaskAt(int x, int y) {
    if (x < 0 || x >= 640 || y < 0 || y >= 480 || gMagicMask.size() < 640u * 480u) return 0;
    return gMagicMask[(size_t)y * 640u + (size_t)x];
}
// 符号中心（ref_004756e8）与名称标签 {frame,x,y}（_rich4_magic_house_function_info），魔法 0..11
static const int kMagicSym[12][2] = {{322, 91}, {414, 82}, {453, 157}, {509, 242}, {458, 314}, {415, 387},
                                     {322, 394}, {239, 393}, {188, 316}, {131, 222}, {184, 161}, {225, 83}};
static const int kMagicLabel[12][3] = {{9, 208, 167}, {10, 510, 150}, {7, 545, 88}, {7, 568, 147}, {7, 550, 234},
                                       {7, 510, 320}, {7, 422, 320}, {6, 134, 318}, {6, 92, 250}, {6, 72, 130},
                                       {6, 77, 85}, {9, 122, 154}};
static const char *const kMagicGroups[12] = {"財產最多的人", "土地最多的人", "房屋最多的人", "現金最多的人", "存款最多的人",
                                             "點券最多的人", "走路的人", "騎機車的人", "開汽車的人", "神明附身的人",
                                             "所有男生", "所有女生"};

// M2.12：魔法屋台词（rich4_magic_house.asm #0037..#0041、#0046..#0057 的 Big5 原文）
static std::string magicLineText(int lineId, int group) {
    switch (lineId) {
    case 37: return "進來魔法屋，就得\n完全照我的指示！";
    case 38: return "我選出符合條件的人。";
    case 39: return "你來決定他們的命運～";
    case 40: return "嘿～輪到你了！";
    case 41: return "天靈靈地靈靈～";
    default:
        if (lineId >= 46 && lineId <= 57) return kMagicGroups[(size_t)std::clamp(group, 0, 11)];
        return "";
    }
}

// M2.12：魔法屋状态机每帧推进（对应 rich4_magic_house.asm fcn_004325c2 的 WM_TIMER 100ms 分支）
static void magicUiTick(MagicUiState &mu, Game &game, Audio &audio, Assets &assets, double dt) {
    if (mu.step == 8) {
        mu.castTime += dt;
        if (!mu.flcStarted && mu.castTime >= 0.1) {
            mu.flcStarted = true;
            audio.playSfx(59); // 原版 state8 WM_TIMER：fcn_0045144f(Panel#20, ..., 0x3b)
        }
        double total = 0.1 + 1.75;
        if (const FlcAnimation *fa = assets.flc(Archive::Panel, 20)) {
            if (!fa->frames.empty())
                total = 0.1 + (double)fa->frames.size() * (fa->delayMs > 0 ? (int)fa->delayMs : 70) / 1000.0;
        }
        if (mu.castTime >= total) {
            const int e = mu.selected;
            mu = MagicUiState();
            game.chooseMagic(e);
        }
        return;
    }
    // 100ms 定时器：嘴部动画 + state4 倒计时（每 tick 一次 rand()）
    mu.tickTime += dt;
    while (mu.tickTime >= 0.1) {
        mu.tickTime -= 0.1;
        if (mu.step >= 1 && mu.step <= 6 && (mu.lineId != 0 || mu.mouthHold > 0)) {
            if (mu.mouthHold > 0) {
                --mu.mouthHold;
            } else if ((std::rand() >> 11) < 4) {
                mu.mouthHold = std::rand() & 7;
                if (mu.mouthHold == 0) mu.mouthHold = 1;
            }
        }
        if (mu.step == 4) {
            if (--mu.countdown <= 0) {
                mu.step = 5;
                mu.lineId = 46 + std::clamp(game.magicGroup(), 0, 11);
                mu.lineTime = 0.0;
                mu.mouthHold = 0;
                game.enqueueVoice(mu.lineId);
            }
        }
    }
    // 台词等待：至少显示 2.0 秒且语音播完（fcn_0044ee18(0)）
    if (mu.lineId != 0) {
        mu.lineTime += dt;
        if (mu.lineTime >= 2.0 && !audio.voiceBusy()) {
            if (mu.step == 1) {
                mu.step = 2;
                mu.lineId = 38;
                mu.lineTime = 0.0;
                game.enqueueVoice(38);
            } else if (mu.step == 2) {
                mu.step = 3;
                mu.lineId = 39;
                mu.lineTime = 0.0;
                game.enqueueVoice(39);
            } else if (mu.step == 3) {
                mu.step = 4;
                mu.lineId = 0;
                mu.lineTime = 0.0;
                mu.countdown = mu.skipFlag ? 1 : 10;
                mu.tickTime = 0.0;
                mu.mouthHold = 0;
            } else if (mu.step == 5) {
                if (mu.skipFlag) {
                    mu.step = 7;
                    mu.lineId = 0;
                    mu.lineTime = 0.0;
                } else {
                    mu.step = 6;
                    mu.lineId = 40;
                    mu.lineTime = 0.0;
                    game.enqueueVoice(40);
                }
            } else if (mu.step == 6) {
                mu.step = 7;
                mu.lineId = 0;
                mu.lineTime = 0.0;
            }
        }
    }
}

// --- 投降/死神召唤（M2.36，原版 rich4_magic_house.asm _rich4_call_god_of_death_callback）---
struct SurrenderUiState {
    int hoverTarget = -1; // 目标头像序号（阶段 3）
    double lineTime = 0.0; // 台词板等待计时（#0042/#0043/#0041，至少 2 秒且语音播完）
    double castTime = 0.0;
    bool castStarted = false; // 阶段 5 的 Effect#59 是否已播
    // M2.37：原版 100ms 定时器 idle 嘴型补丁（loc_004332cc..loc_00433429）
    double animAccum = 0.0;
    int mouthHold = 0;  // [0x48c3ab]：补丁剩余拍数（1..8）；0=可触发随机换嘴
    int mouthState = 0; // 0=默认，1=frame1 原嘴(45,77,60x21)，2=frame5 张嘴@(286,217)，3=frame4 闭嘴@(286,220)
};
static SurrenderUiState gSdUi;
static int gSdMouthOverride = -1; // M2.37 测试：--sd-mouth 强制显示嘴型补丁

// M2.37：原版 loc_004332cc..loc_00433429 的 100ms idle 动画。
// 仅当台词计时器活跃（fcn_0044ef3b()!=0）或 mouthHold!=0 时处理；
// state==5（#0041 台词/施法）跳过动画（本引擎 stage 4/5 不再调用此函数）。
static void surrenderIdleAnimTick(SurrenderUiState &ui, bool speechActive) {
    if (!speechActive && ui.mouthHold == 0) return;
    if (ui.mouthHold > 0) {
        --ui.mouthHold;
        if (ui.mouthHold == 0) ui.mouthState = 3; // 补丁到期：恢复 Panel#18 frame4 闭嘴 (286,220)
        return;
    }
    // (rand() >> 11) < 4：MSVC rand 0..32767 下的 1/4 机率。
    if ((std::rand() >> 11) >= 4) return;
    // test al,1：奇数画 frame1 源区 (45,77,60x21) @ (286,217)，偶数画 frame5 张嘴 @ (286,217)。
    ui.mouthState = (std::rand() & 1) ? 1 : 2;
    ui.mouthHold = std::rand() & 7;
    if (ui.mouthHold == 0) ui.mouthHold = 1;
}

// M2.36：原版 fcn_0044ecb6 + fcn_0044ee18(0) 的台词板与计时器推进。
// 阶段：1=#0042，2=#0043，3=鼠标选择目标头像，4=#0041 施法台词，5=Panel#20 施法 FLC。
static void surrenderUiTick(Game &game, SurrenderUiState &ui, double dt, Assets &assets, Audio *audio,
                            bool voiceBusy, bool voiceQueued) {
    if (!game.asking() || game.askKind() != Game::AskKind::SurrenderDeathGod) return;
    const int stage = game.surrenderStage();
    // M2.37：原版 state1/3/4 每 100ms 定时器跑 idle 嘴型动画（state5 跳过）。
    if (stage >= 1 && stage <= 3) {
        ui.animAccum += dt;
        while (ui.animAccum >= 0.1) {
            ui.animAccum -= 0.1;
            surrenderIdleAnimTick(ui, stage == 1 || stage == 2);
        }
    }
    if (stage == 1 || stage == 2 || stage == 4) {
        ui.lineTime += dt;
        // fcn_0044ee18(0)：至少 2000ms，且当前语音播完才进入下一状态。
        if (ui.lineTime >= 2.0 && !voiceBusy && !voiceQueued) {
            ui.lineTime = 0.0;
            game.advanceDeathGodDialog();
        }
        return;
    }
    if (stage == 5) {
        if (!ui.castStarted) {
            ui.castStarted = true;
            ui.castTime = 0.0;
            if (audio) audio->playSfx(59); // fcn_0045144f(Panel#20, 0,0,0, 0x3b=59)
        }
        ui.castTime += dt;
        double total = 1.75;
        if (const FlcAnimation *fa = assets.flc(Archive::Panel, 20)) {
            if (!fa->frames.empty())
                total = (double)fa->frames.size() * (fa->delayMs > 0 ? (int)fa->delayMs : 70) / 1000.0;
        }
        if (ui.castTime >= total) {
            ui = SurrenderUiState();
            game.finishDeathGodCast();
        }
    }
}

// 每月15日乐透开奖画面（09 §7.8，_rich4_ui_letou_kaijiang_entry）：Panel#15 舞台 + Panel#16/17 FLC。
static void renderLotteryDraw(Framebuffer &fb, Assets &assets, const Game &game) {
    const LotteryDraw &d = game.lotteryDraw();
    auto blit = [&](Archive a, int res, int frame, int x, int y) {
        if (const Image *img = assets.frame(a, res, frame)) fb.blit(*img, x, y);
    };
    auto blitA = [&](Archive a, int res, int frame, int x, int y) {
        const Image *img = assets.frame(a, res, frame);
        const SpriteFrame *fi = assets.frameInfo(a, res, frame);
        if (img && fi) fb.blit(*img, x - fi->anchorX, y - fi->anchorY);
    };
    auto flcAt = [&](int res, int frame, int x, int y) {
        const FlcAnimation *fa = assets.flc(Archive::Panel, res);
        if (!fa || fa->frames.empty()) return;
        const int f = std::max(0, std::min(frame, (int)fa->frames.size() - 1));
        fb.blit(fa->frames[(size_t)f], x, y);
    };

    blit(Archive::Panel, 15, 0, 0, 0); // 舞台
    const bool miss = d.winner < 0;
    const bool winScene = !miss && d.stage >= 4;
    // M2.16：原版 state3 先等 counter 0x14=20 拍（50ms×20=1s）才由 fcn_00450f04
    // 逐拍播放搖獎 FLC#16（41 幀×50ms），60Hz 下 = 60 + 123 幀（rich4_ui_letou.asm:1407-1480）
    const int spinDelay = 60;
    const int spinFrames = 123; // 41 帧 × 50ms，60 帧/秒下 = 123 帧
    const int spinTotal = spinDelay + spinFrames;

    // 摇奖机 FLC #16 @ (183,75)：先停 1s（帧 0），再以 2050ms 播帧 1..41
    if (d.stage == 2 && d.stageFrame >= spinDelay && d.stageFrame < spinTotal) {
        const int ms = (d.stageFrame - spinDelay) * 1000 / 60;
        flcAt(16, std::min(1 + ms / 50, 41), 183, 75);
    } else {
        flcAt(16, 0, 183, 75);
    }

    // 女郎和奖池（中奖场景女郎举牌帧 6 @ (0,0)，牌上文字随之上移）
    if (winScene) blitA(Archive::Panel, 15, 6, 0, 0);
    else blitA(Archive::Panel, 15, 3, 7, 66);
    const int poolX = winScene ? 91 : 77;
    const int poolLabelY = winScene ? 19 : 193;
    const int poolValueY = winScene ? 56 : 228;
    drawTextCentered(fb, "累積獎金", 20, 0x4F35B1, poolX, poolLabelY, true);
    drawTextCentered(fb, formatCurrency((long long)d.prize), 20, 0xE0202A, poolX, poolValueY, true);

    // 主持：0/1 说话帧 1 @ (472,66)；spin 指机器帧 2 @ (418,66)；中奖帧 5 @ (505,66)；没中帧 4 @ (489,116)
    const bool spinning = d.stage == 2;
    if (miss && d.stage >= 4) blitA(Archive::Panel, 15, 4, 489, 116);
    else if (winScene) blitA(Archive::Panel, 15, 5, 505, 66);
    else if (spinning) blitA(Archive::Panel, 15, 2, 418, 66);
    else blitA(Archive::Panel, 15, 1, 472, 66);

    // 台词气泡 #15.22 @ (300,47)，文本中心 (383,117)
    const char *bubbleText = nullptr;
    if (d.stage == 0) bubbleText = "嗨！\n又到了每月\n十五號樂透\n開獎時間～";
    else if (d.stage == 1) bubbleText = "現在馬上為您\n開出這一期的\n號碼……";
    else if (d.stage == 3 && !miss) bubbleText = "本月份的得主\n是……";
    if (bubbleText) {
        blit(Archive::Panel, 15, 22, 300, 47);
        drawLinesCentered(fb, bubbleText, 16, 0x101010, 383, 117, 3, false);
    }

    // 四个玩家框 (16,340)/(16,410)/(328,340)/(328,410) 296×60 压暗，头像 (x+20,y+30)，号码 x+54+40k
    static const int boxX[4] = {16, 16, 328, 328};
    static const int boxY[4] = {340, 410, 340, 410};
    for (int pi = 0; pi < d.playerCount && pi < 4; ++pi) {
        const PlayerState &p = game.player(pi);
        const int x = boxX[pi], y = boxY[pi];
        // M1.72：原版 rich4_ui_letou.asm:246 以 fcn_004552e7(-16) 压暗玩家框 296×60
        for (int yy = 0; yy < 60; ++yy)
            for (int xx = 0; xx < 296; ++xx) {
                const int px = x + xx, py = y + yy;
                if (px < 0 || px >= fb.w || py < 0 || py >= fb.h) continue;
                fb.px[(size_t)py * fb.w + (size_t)px] = paletteDim555(fb.px[(size_t)py * fb.w + (size_t)px], -16);
            }
        blitA(Archive::Panel, 15, 25 + p.character, x + 20, y + 30);
        std::vector<int> tickets;
        for (int n = 1; n <= 36; ++n)
            if (d.owners[n - 1] == pi + 1) tickets.push_back(n);
        const bool twoRows = tickets.size() > 6;
        for (int k = 0; k < (int)tickets.size() && k < 12; ++k) {
            const int num = tickets[(size_t)k];
            const int col = k % 6;
            const int tx = x + 54 + 40 * col;
            const int ty = twoRows ? (k < 6 ? y + 15 : y + 45) : y + 30;
            blit(Archive::Panel, 13, num / 10, tx, ty);
            blit(Archive::Panel, 13, num % 10, tx + 16, ty);
        }
    }

    // 开出的两个号码球 (286,405)/(358,405) 与球面数字 Data#517.8+d (300,220)/(340,220)
    // 层级（09 §7.8）：球压在玩家框上，爆炸/中奖帧压在球面大数字上，彩带最后。
    const bool ballsShown = d.stage > 2 || (d.stage == 2 && d.stageFrame >= spinTotal);
    if (ballsShown && d.number >= 1 && d.number <= 36) {
        const int tens = d.number / 10;
        const int ones = d.number % 10;
        blitA(Archive::Panel, 15, 37 + tens, 286, 405);
        blitA(Archive::Panel, 15, 37 + ones, 358, 405);
        blitA(Archive::Data, 517, 8 + tens, 300, 220);
        blitA(Archive::Data, 517, 8 + ones, 340, 220);
    }

    // 没中奖：主持哭帧 + 黄色爆炸 #15.23 圆心 (320,200)
    if (miss && d.stage >= 4) {
        blitA(Archive::Panel, 15, 23, 320, 200);
        const char *t = d.stage == 4 ? "SORRY！\n本月份沒有人\n得獎～" : "獎金將累積\n到下個月……";
        drawLinesCentered(fb, t, 20, 0x101010, 320, 200, 6, true);
    }

    // 中奖：爆炸 #15.24 圆心 (320,200)，中奖者名字 28px 红字 (320,180)
    if (winScene) {
        blitA(Archive::Panel, 15, 24, 320, 200);
        drawTextCentered(fb, kCharacterNames[game.player(d.winner).character], 28, 0xE0202A, 320, 180, true);
    }

    // 彩带 FLC #17 @ (205,0)（M2.18：原版 fcn_00450f04 首次呼叫即绘制帧 0，
    // 共 37 帧 0..36，每 50ms 一帧；stage>=5 按 ms/50 取帧，stage6 起停在帧 36）
    if (!miss && d.stage >= 5) {
        if (d.stage == 5) {
            const int ms = d.stageFrame * 1000 / 60;
            flcAt(17, std::min(ms / 50, 36), 205, 0);
        } else {
            flcAt(17, 36, 205, 0);
        }
    }

    // M2.02：原版 fcn_0044ec30 配置氣泡 (300,47) 後於 state 9/10 依序顯示 #0035、#0036
    // （rich4.asm 63870-63918；文字 y 中心 = 47+140/2-10 = 107）
    const int baseMaxStage = miss ? 5 : 6;
    const int close35Stage = baseMaxStage + 1, close36Stage = baseMaxStage + 2;
    const char *closeText = nullptr;
    int closeTextY = 107;
    if (d.stage == close35Stage) closeText = "希望下次\n得獎者就\n是您！";
    else if (d.stage == close36Stage) closeText = "行動要快喔！";
    // M2.13 #32 中奖台詞（原版 fcn_0044ecb6 在 state6 画在爆炸/彩带之上）
    else if (!miss && d.stage == 6) { closeText = "恭喜您獨得\n所有獎金！"; closeTextY = 117; }
    if (closeText) {
        blit(Archive::Panel, 15, 22, 300, 47);
        drawLinesCentered(fb, closeText, 16, 0x101010, 383, closeTextY, 3, false);
    }
}

// M1.18：读档/存档面板渲染（从 renderFrame 抽出，供标题主菜单 LOAD 在主菜单底图上复用）
static void renderSaveLoadUi(Framebuffer &fb, Assets &assets, int saveUiMode, int saveUiHover, const SavePreview *saveSlots) {
    if (saveUiMode <= 0) return;
    auto putFrame = [&](Archive a, int res, int frame, int x, int y) {
        const Image *img = assets.frame(a, res, frame);
        if (img) fb.blit(*img, x, y);
    };
    auto putAnchored = [&](Archive a, int res, int frame, int ax, int ay) {
        const Image *img = assets.frame(a, res, frame);
        const SpriteFrame *fi = assets.frameInfo(a, res, frame);
        if (img && fi) fb.blit(*img, ax - fi->anchorX, ay - fi->anchorY);
    };
    auto shadowCentered = [&](const std::string &s, int px, uint32_t rgb, int cx, int cy) {
        drawTextCentered(fb, s, px, 0x101010, cx + 1, cy + 1, true);
        drawTextCentered(fb, s, px, rgb, cx, cy, true);
    };
    auto drawSlot = [&](int row, int y) {
        if (!saveSlots || row < 0 || row > 5 || !saveSlots[row].valid) return;
        putFrame(Archive::Data, 520, 10, 129, y);
        if (row == 0) shadowCentered("AUTO", 16, 0xF0F0F0, 165, y + 15);
        shadowCentered(std::to_string(saveSlots[row].year), 16, 0xF0F0F0, 165, y + 36);
        shadowCentered(std::to_string(saveSlots[row].month) + "/" + std::to_string(saveSlots[row].day), 16,
                       0xF0F0F0, 165, y + 57);
        // M2.87 原版 UI 规则 09-ui-layout.md:652：地图缩略图与原版 72×72 小头像均顶左对齐，
        // 头像用 Data#2.(角色) 而不是 Map#27.. 的大贴纸，旧代码下移半行并相互重叠。
        int tg = std::max(0, std::min(7, saveSlots[row].gmap));
        putFrame(Archive::Data, 520, 2 + tg, 209, y);
        for (int i = 0; i < saveSlots[row].numPlayers && i < 4; ++i)
            putFrame(Archive::Data, 2, saveSlots[row].characters[i], 289 + 72 * i, y);
    };
    auto hoverFrame = [&](int y) {
        // 原版：外层 rect (127, y-2, 452, 76) + 内层 (128, y-1, 450, 74) 的 0xFFFF00 双层黄框
        // （rich4_ui_save_load.asm：LOAD top=0x16+72r、SAVE top=0x37+72r，y 即行帧顶端）
        fb.fillRect(127, y - 2, 452, 2, argb(0xFFFFE040));
        fb.fillRect(127, y + 72, 452, 2, argb(0xFFFFE040));
        fb.fillRect(127, y - 2, 2, 76, argb(0xFFFFE040));
        fb.fillRect(577, y - 2, 2, 76, argb(0xFFFFE040));
    };
    if (saveUiMode == 1) {
        putFrame(Archive::Data, 520, 0, 40, 15);
        for (int s = 0; s < 6; ++s) drawSlot(s, 24 + 72 * s);
        if (saveUiHover >= 0 && saveUiHover < 6) hoverFrame(24 + 72 * saveUiHover);
    } else {
        putFrame(Archive::Data, 520, 1, 40, 48);
        for (int s = 1; s < 6; ++s) drawSlot(s, 57 + 72 * (s - 1));
        if (saveUiHover >= 1 && saveUiHover < 6) hoverFrame(57 + 72 * (saveUiHover - 1));
    }
}

// M1.18 标题主菜单（rich4_ui_main.asm / csrc/main.c）：Data#1 SMP 共 11 帧。
// 帧 0 = 640x480 标题底图；5 个按钮以「奇数帧常态 / 偶数帧悬停」叠在 mpos 锚点上；
// 悬停矩形 = mpos − 偶帧锚点 + 偶帧宽高；悬停播 UI[0]，左键按下按钮播 UI[1]。
static const int kTitlePos[5][2] = {{190, 380}, {328, 380}, {468, 378}, {328, 450}, {62, 380}};
static void renderTitleScreen(Framebuffer &fb, Assets &assets, int hover) {
    auto putA = [&](int fr, int ax, int ay) {
        const Image *img = assets.frame(Archive::Data, 1, fr);
        const SpriteFrame *fi = assets.frameInfo(Archive::Data, 1, fr);
        if (img && fi) fb.blit(*img, ax - fi->anchorX, ay - fi->anchorY);
    };
    if (const Image *base = assets.frame(Archive::Data, 1, 0)) fb.blit(*base, 0, 0);
    for (int i = 0; i < 5; ++i) putA(i * 2 + 1, kTitlePos[i][0], kTitlePos[i][1]);
    if (hover >= 0 && hover < 5) putA(hover * 2 + 2, kTitlePos[hover][0], kTitlePos[hover][1]);
    // 版本号 V3.11：16px，原版右下对齐 (638,470)；居中绘制时右缘留到 638
    drawTextCentered(fb, "V3.11", 16, 0xF0F0F0, 612, 463, true);
}

// M3.04：读档/开局时的原版加载画面——Data#601 整张 640x480 16bpp 位图
// （loading_scene.asm：读 Data#0x259，0x96000 字节拷入离屏表面后整屏 Blit）。
static void renderLoadingScreen(Framebuffer &fb, Assets &assets) {
    fb.fillRect(0, 0, fb.w, fb.h, argb(0xFFFFFF));
    if (const Image *img = assets.raw555(Archive::Data, 601, 640, 480)) fb.blit(*img, 0, 0);
}
// M3.14：原版开局动画（fcn_00415872）：飞机开门 → 各位玩家跳出 → 各位玩家伞降。
// 素材全部来自 Jump.mkf：45 为 SMP（0 飞机、1 天空、2 门板、3..14 角色），
// 46 为舱门 FLC，47..58 为跳跃/坠落 FLC，59..70 为伞降 FLC；时长按 FLC 自身
// delay 累加。开局动画只在新局交互流程中启用，测试/hold 截图不会触发。
struct OpeningSegment {
    int kind = 0; // 0 舱门 1 跳出 2 伞降
    int player = -1;
    int startMs = 0;
    int endMs = 0;
};
static int openingFlcDuration(Assets &assets, int res, int fallbackFrames, int fallbackDelay) {
    const FlcAnimation *f = assets.flc(Archive::Jump, res);
    if (!f || f->frameCount <= 0) return fallbackFrames * fallbackDelay;
    return f->frameCount * std::max<int>(1, (int)f->delayMs);
}
static std::vector<OpeningSegment> openingBuildTimeline(Assets &assets, const std::vector<int> &chars) {
    std::vector<OpeningSegment> out;
    int t = 0;
    {
        OpeningSegment s;
        s.kind = 0;
        s.startMs = t;
        t += openingFlcDuration(assets, 46, 15, 71);
        s.endMs = t;
        out.push_back(s);
    }
    for (int i = 0; i < (int)chars.size(); ++i) {
        OpeningSegment s;
        s.kind = 1;
        s.player = i;
        s.startMs = t;
        t += openingFlcDuration(assets, 47 + std::clamp(chars[i], 0, 11), 40, 28);
        s.endMs = t;
        out.push_back(s);
    }
    for (int i = 0; i < (int)chars.size(); ++i) {
        OpeningSegment s;
        s.kind = 2;
        s.player = i;
        s.startMs = t;
        t += openingFlcDuration(assets, 59 + std::clamp(chars[i], 0, 11), 37, 42);
        s.endMs = t;
        out.push_back(s);
    }
    return out;
}
static void openingDrawSegment(Framebuffer &fb, Assets &assets, const std::vector<int> &chars,
                               const OpeningSegment &s, int localMs) {
    // 2026-12-27 用户反馈：跳伞动画出现重影。逐帧测试（--opening-test）使用全新帧缓冲所以干净，
    // 交互模式沿用旧缓冲时，Jump#45 机身的透明舱口会残留上一帧人物/伞面像素。原版每次只重绘
    // 机身局部，透明部分露出此前 Jump#46 的暗舱内景；这里等价地每帧先清屏再重建整幅画面。
    fb.fillRect(0, 0, kScreenW, kScreenH, argb(0x000000));
    const int baseFrame = (s.kind == 2) ? 1 : 0;
    if (const Image *base = assets.frame(Archive::Jump, 45, baseFrame)) fb.blit(*base, 0, 0);
    if (s.kind == 1) {
        // 舱门内景：Jump#46 的最后一帧（原版循环中机身的透明舱口会露出该帧）。
        if (const FlcAnimation *hatch = assets.flc(Archive::Jump, 46);
            hatch && !hatch->frames.empty()) {
            fb.blit(hatch->frames.back(), 180, 60);
        }
        // 原版：先画下一位玩家（站在舱门口），再画前景门板。
        const int next = s.player + 1;
        if (next >= 0 && next < (int)chars.size())
            slotBlitAnchored(fb, assets, Archive::Jump, 45, 3 + std::clamp(chars[next], 0, 11), 270, 220);
        slotBlitAnchored(fb, assets, Archive::Jump, 45, 2, 150, 60);
    }
    int res = 46;
    if (s.kind == 1) res = 47 + std::clamp(chars[s.player], 0, 11);
    else if (s.kind == 2) res = 59 + std::clamp(chars[s.player], 0, 11);
    const FlcAnimation *f = assets.flc(Archive::Jump, res);
    if (!f || f->frames.empty()) return;
    const int delay = std::max(1, (int)f->delayMs);
    int fr = localMs / delay;
    fr = std::clamp(fr, 0, (int)f->frames.size() - 1);
    const int dx = (s.kind == 0) ? 180 : 0;
    const int dy = (s.kind == 0) ? 60 : 0;
    fb.blit(f->frames[(size_t)fr], dx, dy);
}
static bool openingRenderAt(Framebuffer &fb, Assets &assets, const std::vector<int> &chars,
                            const std::vector<OpeningSegment> &segs, int ms, int *outSegment = nullptr,
                            int *outFrame = nullptr, int *outSegmentMs = nullptr) {
    if (segs.empty()) return false;
    const OpeningSegment *cur = nullptr;
    for (const OpeningSegment &s : segs) {
        if (ms >= s.startMs && ms < s.endMs) { cur = &s; break; }
    }
    if (!cur) cur = &segs.back();
    const int local = std::clamp(ms - cur->startMs, 0, std::max(0, cur->endMs - cur->startMs - 1));
    openingDrawSegment(fb, assets, chars, *cur, local);
    int res = 46;
    if (cur->kind == 1) res = 47 + std::clamp(chars[cur->player], 0, 11);
    else if (cur->kind == 2) res = 59 + std::clamp(chars[cur->player], 0, 11);
    const FlcAnimation *f = assets.flc(Archive::Jump, res);
    if (outSegment) *outSegment = cur->kind * 10 + cur->player;
    if (outSegmentMs) *outSegmentMs = local;
    if (outFrame) {
        const int delay = (f && f->delayMs > 0) ? (int)f->delayMs : 1;
        *outFrame = f && !f->frames.empty() ? std::clamp(local / delay, 0, (int)f->frames.size() - 1) : 0;
    }
    return true;
}

// 原版开局动画里任意 FLC 被按键/鼠标跳过时，fcn_0045144f 返回 1，
// 调用方直接跳到 loc_00415cad 结束整个开场（不是只跳过当前一段）。
static void openingSkipAll(int &openingMs, int totalMs) {
    openingMs = totalMs;
}
// M3.37：原版开局先播放机票/飞机影片（fcn_00415872）：经典四图分别是
// FLYTW/FLYCHINA/FLYJP/FLYUS，超时空两张图用 AIRPLANE.AVI。
// 片段已由 tools/extract_cutscenes.py 转为 assets/video/<stem>.r4v/.wav。
static std::string openingFlightStem(int stage, int mapIndex) {
    if ((stage & 1) != 0) return "airplane";
    static const char *const kClassic[4] = {"fly_tw", "fly_china", "fly_jp", "fly_us"};
    return kClassic[std::clamp(mapIndex, 0, 3)];
}
static int titleHoverAt(Assets &assets, int mx, int my) {
    for (int i = 0; i < 5; ++i) {
        const SpriteFrame *fi = assets.frameInfo(Archive::Data, 1, i * 2 + 2);
        if (!fi) continue;
        const int l = kTitlePos[i][0] - fi->anchorX;
        const int t = kTitlePos[i][1] - fi->anchorY;
        if (mx >= l && my >= t && mx < l + fi->width && my < t + fi->height) return i;
    }
    return -1;
}

// M1.52：小地圖旋轉鈕（09 §3.5 / rich4.asm 0x418415..0x4188xx）。原版熱區相對小地圖
// 左上 x∈[443,493]、y∈[top+3,top+28]（含端點），按鈕=⌊(x−443)/25⌋+1（1 左、2 右、
// 3 為原版邊界值）；按下只記住並畫 Data#517.18/19，鬆開才旋轉 ±1 並畫回 20/21。
static int minimapRotButtonAt(float lx, float ly, int viewGroup) {
    if (viewGroup == 0) return 0;
    const int mtop = (viewGroup == 1) ? 280 : 80;
    if (lx < 443.0f || lx > 493.0f || ly < mtop + 3.0f || ly > mtop + 28.0f) return 0;
    return (int)((lx - 443.0f) / 25.0f) + 1;
}
static void minimapRotRelease(int &press, int &rot) {
    const int b = press;
    press = 0;
    if (b == 1) rot = (rot + 7) & 7;
    else if (b == 2) rot = (rot + 1) & 7;
}

static void renderFrame(Framebuffer &fb, const Ground &ground, const MapData &map, Assets &assets, const ViewState &st,
                        int gmap, bool drawUI, const Game *game, bool goBlink = false, int yesNoHover = -1,
                        int bankPrompt = 0, long long bankAmount = 0, int saveUiMode = 0, int saveUiHover = -1,
                        const SavePreview *saveSlots = nullptr, bool mapUiOpen = false,
                        const InfoUiState *infoUi = nullptr, const MonthUiState *monthUi = nullptr,
                        const AiUiState *aiUi = nullptr, int toolHover = -1,
                        const TradeUiState *tradeUi = nullptr, const OptionsUiState *optionsUi = nullptr,
                        int viewGroup = 0, bool mapLook = false, double mapLookX = 0, double mapLookY = 0,
                        int calSub = 0, int mapRotPress = 0) {
    fb.clear(0xFF000000);
    Projection proj;
    proj.setRotation(st.rot);
    proj.zoom = st.zoom;

    // --- ground ---
    // M1.48/M1.51: with the original projection table loaded the ground is
    // drawn like Rich4.exe at every zoom level: 0x473610 cell order, 4
    // table-projected corners per 32x32 cell, 16.16 fixed-point scanline
    // polygon fill (fcn_004557a1/fcn_0045596a). Zoom (remake-only) scales the
    // projected corners around the original view centre.
    if (ground.width > 0 && ground.height > 0) {
        if (projectionTable().loaded) {
            const int camXi = (int)std::lround(st.camX), camYi = (int)std::lround(st.camY);
            int fracX = 0, fracY = 0;
            proj.fracOffset(proj.rotation, camXi, camYi, fracX, fracY);
            renderOriginalGround(fb.px.data(), fb.w, fb.h, ground, proj.rotation, camXi, camYi, fracX, fracY,
                                 kViewX, kViewY, kViewX + kViewW, kViewY + kViewH, st.zoom);
        } else {
            const double c = proj.cosA, sn = proj.sinA;
            const double invS = 1.0 / (st.zoom * Projection::kScale);
            const double invSk = 1.0 / (st.zoom * Projection::kSquash * Projection::kScale);
            const double u0 = (kViewX - Projection::kCenterX) * invS;
            const double stepX = invS * c, stepY = -invS * sn;
            for (int sy = kViewY; sy < kViewY + kViewH; ++sy) {
                double v = (sy - Projection::kCenterY) * invSk;
                double wx = st.camX + u0 * c + v * sn;
                double wy = st.camY - u0 * sn + v * c;
                uint32_t *dst = &fb.px[(size_t)sy * fb.w + kViewX];
                for (int sx = 0; sx < kViewW; ++sx) {
                    int ix = (int)std::floor(wx), iy = (int)std::floor(wy);
                    if ((unsigned)ix < (unsigned)ground.width && (unsigned)iy < (unsigned)ground.height)
                        dst[sx] = ground.px[(size_t)iy * ground.width + ix];
                    wx += stepX;
                    wy += stepY;
                }
            }
        }
    }

    const Rect viewClip = {kViewX, kViewY, kViewW, kViewH};
    const uint32_t kBlack = 0x000000;

    // --- event icons (drawn right after the ground, not sorted) ---
    for (size_t i = 1; i < map.nodes.size(); ++i) {
        const MapNode &n = map.nodes[i];
        if (n.typeAux == 0) continue;
        std::vector<Drawable> tmp;
        addSprite(tmp, assets, proj, st.camX, st.camY, Archive::Map, 24, (int)n.typeAux - 1, n.x, n.y, 0, -1);
        for (auto &d : tmp) fb.blitScaled(*d.img, d.dx, d.dy, d.scale, viewClip);
    }

    // --- board sprites ---
    std::vector<Drawable> list;
    list.reserve(256);

    // M1.53：重建地图点选命中表。保持原版 ID 缓冲的覆盖顺序：
    //   Map#26 地形掩码（土地帧 0/1、设施与企业帧 2/3）→ 排序精灵透明形状 → 节点圆圈（Map#26 帧 4）
    // 查找时从后往前，后加入的优先。
    gMapHits.clear();
    auto addMapMaskHit = [&](int frame, double wx, double wy, int id) {
        const Image *mi = assets.frame(Archive::Map, 26, frame);
        const SpriteFrame *mf = assets.frameInfo(Archive::Map, 26, frame);
        if (!mi || !mf) return;
        int sx, sy;
        proj.worldToScreen(st.camX, st.camY, wx, wy, sx, sy);
        MapHit h;
        h.img = mi;
        h.id = id;
        h.dx = sx - (int)std::lround(mf->anchorX * st.zoom);
        h.dy = sy - (int)std::lround(mf->anchorY * st.zoom);
        h.scale = st.zoom;
        gMapHits.push_back(h);
    };

    // 3.1 players (Data 128 + character*21 + slot; frame = screenDir*fpd + anim)
    if (game) {
        for (int pi = 0; pi < game->numPlayers(); ++pi) {
            const PlayerState &p = game->player(pi);
            if (!p.active && !p.bankrupt) continue;
            if (gStartDrop.pending[pi]) continue; // M1.06：尚未空降落地（原版此时坐标 (0,0) 不绘制）
            if (!p.bankrupt && (p.hospitalDays > 0 || p.prisonDays > 0 || p.transitDays > 0 ||
                                (p.hotelDays > 0 && p.hotelDays != 0x80))) continue; // in hospital / prison / hotel / abroad
            if (p.x == 0 && p.y == 0) continue; // not on the board yet
            // 08 §1.2：1v1/全灭终局后仍留在棋盘上的破产者显示为乞丐（B+18）。
            const int slot = p.bankrupt ? 18 : p.spriteSlot;
            int res = 128 + p.character * 21 + slot;
            const SpriteResource *sr = assets.sprite(Archive::Data, res);
            if (!sr) continue;
            int fpd = (int)sr->set.frames.size() / 8;
            if (fpd < 1) fpd = 1;
            int sdir = (p.dir - st.rot) & 7;
            int fr = sdir * fpd + (p.bankrupt ? 0 : std::min(p.animFrame, fpd - 1));
            uint32_t layer = (pi == game->current()) ? 0xDu : 0xCu;
            addSprite(list, assets, proj, st.camX, st.camY, Archive::Data, res, fr, p.x, p.y, layer, -1, 0,
                      0x8000 | (1 << pi), 0, 0, !p.bankrupt && p.sleepDays > 0);
        }
    }

    // 3.1b 機器娃娃（工具 1）：Data#522 移动（每方向 5 帧）
    if (game && game->dollActive()) {
        const int fpd = 5;
        int sdir = (game->dollDir() - st.rot) & 7;
        int fr = sdir * fpd + std::min(game->dollAnim(), fpd - 1);
        addSprite(list, assets, proj, st.camX, st.camY, Archive::Data, 522, fr, game->dollX(), game->dollY(), 0xCu, -1);
    }

    // 3.1c 地图放置物（16 路障 / 17 地雷 / 18 定時炸彈；Data#395+type，每方向 1 帧）
    if (game) {
        static const double kBombOff[8][2] = {
            {-10, -22}, {-22, -10}, {-22, 10}, {-10, 22}, {10, 22}, {22, 10}, {22, -10}, {10, -22}};
        static const double kBombOffDouble[8][2] = {
            {-18, -44}, {-44, -18}, {-44, 18}, {-18, 44}, {18, 44}, {44, 18}, {44, -18}, {18, -44}};
        const auto &objs = game->objects();
        for (int oi = 0; oi < (int)objs.size(); ++oi) {
            const MapObject &o = objs[(size_t)oi];
            if (o.type < 1 || o.type > 18) continue;
            int inst = 0x8000 | ((oi + 1) << 8);
            if (o.host >= 0) {
                if (o.host >= game->numPlayers()) continue;
                const PlayerState &h = game->player(o.host);
                if (!h.active) continue;
                if (gStartDrop.pending[o.host]) continue;
                if (h.hotelDays > 0 || h.hospitalDays > 0 || h.prisonDays > 0 || h.transitDays > 0) continue;
                int sdir = (h.dir - st.rot) & 7;
                // M3.43：偏移表是屏幕像素；原实现直接加到世界坐标，投影旋转后会让
                // 背上的神明/炸弹随朝向漂移、看起来晃动且贴合不准。
                const double *off = (o.type == 18 && h.godId != 0) ? kBombOffDouble[sdir] : kBombOff[sdir];
                if (o.type == 18) {
                    addSprite(list, assets, proj, st.camX, st.camY, Archive::Data, 395 + o.type, (sdir + 4) & 7, h.x,
                              h.y, 0xDu, -1, inst, inst, off[0], off[1], false, true);
                } else {
                    addSprite(list, assets, proj, st.camX, st.camY, Archive::Data, 395 + o.type, (sdir + 4) & 7,
                              h.x, h.y, 0xBu, -1, inst, inst, off[0], off[1], false, true);
                }
            } else if (o.node >= 1 && o.node < (int)map.nodes.size()) {
                const MapNode &n = map.nodes[(size_t)o.node];
                int fr = (o.dir - st.rot) & 7;
                addSprite(list, assets, proj, st.camX, st.camY, Archive::Data, 395 + o.type, fr, n.x, n.y, 0, -1, inst,
                          inst);
            }
        }
        if (game->pushAnimActive()) {
            double t = game->pushAnimProgress();
            t = 1.0 - (1.0 - t) * (1.0 - t); // 推出缓动
            const double px = game->pushAnimFromX() + (game->pushAnimToX() - game->pushAnimFromX()) * t;
            const double py = game->pushAnimFromY() + (game->pushAnimToY() - game->pushAnimFromY()) * t;
            const int fr = (game->pushAnimDir() - st.rot) & 7;
            addSprite(list, assets, proj, st.camX, st.camY, Archive::Data, 395 + game->pushAnimType(), fr, px, py, 0, -1);
        }
        if (game->godLeaveActive()) {
            const double t = std::clamp(game->godLeaveProgress(), 0.0, 1.0);
            const double ease = 1.0 - (1.0 - t) * (1.0 - t);
            const double py = game->godLeaveY() - 90.0 * ease;
            addSprite(list, assets, proj, st.camX, st.camY, Archive::Data, 395 + game->godLeaveType(), 0,
                      game->godLeaveX(), py, 0xEu, -1);
        }
    }

    // 3.2 lands (use the live game tables when present so ownership / levels update)
    auto ownerCharacter = [&](int owner) -> int {
        if (owner < 1) return 0;
        if (game && owner <= game->numPlayers())
            return std::clamp(game->player(owner - 1).character, 0, 11);
        return std::clamp(owner - 1, 0, 11);
    };
    const std::vector<Land> &lands = game ? game->lands() : map.lands;
    for (size_t i = 1; i < lands.size(); ++i) {
        const Land &l = lands[i];
        int frame = (8 - l.angle - st.rot) & 7;
        if (l.level > 0) {
            int res = l.isChain ? 79 + gmap : 39 + gmap * 5 + (l.level - 1);
            int32_t tint = l.owner ? (int32_t)kCharacterColors[ownerCharacter(l.owner)] : (int32_t)kBlack;
            addSprite(list, assets, proj, st.camX, st.camY, Archive::Map, res, frame, l.x, l.y, 0, tint, 0,
                      2000 + (int)i);
        } else if (l.owner != 0) {
            addSprite(list, assets, proj, st.camX, st.camY, Archive::Map, 25, ownerCharacter(l.owner), l.x, l.y, 0, -1, 0,
                      2000 + (int)i);
        }
    }

    // 3.3 facilities
    const std::vector<Facility> &facs = game ? game->facilities() : map.facilities;
    int group = gmap / 4, mapNo = gmap & 3;
    for (size_t i = 1; i < facs.size(); ++i) {
        const Facility &f = facs[i];
        int frame = (8 - f.angle - st.rot) & 7;
        if (f.level > 0) {
            int idx = -1;
            switch (f.type) {
            case 0: idx = 0; break;
            case 1: idx = f.level; break;
            case 2: idx = 5 + f.level; break;
            case 3: idx = 11; break;
            case 4: idx = 11 + f.level; break;
            default: break;
            }
            if (idx >= 0 && idx < 17) {
                int res = group == 0 ? 87 + idx : 104 + mapNo * 17 + idx;
                int32_t tint = f.owner ? (int32_t)kCharacterColors[ownerCharacter(f.owner)] : (int32_t)kBlack;
                addSprite(list, assets, proj, st.camX, st.camY, Archive::Map, res, frame, f.x, f.y, 0, tint, 0,
                          4000 + (int)i);
            }
        } else if (f.owner != 0) {
            addSprite(list, assets, proj, st.camX, st.camY, Archive::Map, 25, ownerCharacter(f.owner), f.x, f.y, 0, -1, 0,
                      4000 + (int)i);
        }
    }

    // 3.4 commercials
    for (size_t i = 1; i < map.commercials.size(); ++i) {
        const Commercial &cm = map.commercials[i];
        if (cm.key == 0) continue;
        int frame = (8 - cm.angle - st.rot) & 7;
        addSprite(list, assets, proj, st.camX, st.camY, Archive::Map, (int)cm.key + 38, frame, cm.x, cm.y, 0, kBlack,
                  0, 6000 + (int)i);
    }

    // 3.5 landscapes
    for (size_t i = 1; i < map.landscapes.size(); ++i) {
        const Landscape &l = map.landscapes[i];
        if (l.key == 0) continue;
        int frame = (8 - l.angle - st.rot) & 7;
        addSprite(list, assets, proj, st.camX, st.camY, Archive::Map, (int)l.key + 38, frame, l.x, l.y, 0, kBlack, 0,
                  8000 + (int)i);
    }

    // M1.53：地形掩码命中（先于精灵形状，即优先度最低；Map#26 帧 0/1 土地、2/3 设施与企业）
    for (size_t i = 1; i < lands.size(); ++i) {
        const Land &l = lands[i];
        addMapMaskHit((8 - l.angle - st.rot) & 1, l.x, l.y, 2000 + (int)i);
    }
    for (size_t i = 1; i < facs.size(); ++i) {
        const Facility &f = facs[i];
        addMapMaskHit(2 + ((8 - f.angle - st.rot) & 1), f.x, f.y, 4000 + (int)i);
    }
    for (size_t i = 1; i < map.commercials.size(); ++i) {
        const Commercial &cm = map.commercials[i];
        if (cm.key == 0) continue;
        addMapMaskHit(2 + ((8 - cm.angle - st.rot) & 1), cm.x, cm.y, 6000 + (int)i);
    }

    std::stable_sort(list.begin(), list.end(), [](const Drawable &a, const Drawable &b) { return a.key < b.key; });
    for (const auto &d : list) {
        blitDrawable(fb, d, viewClip);
        if (d.infoId != 0 && d.img) {
            MapHit h;
            h.img = d.img;
            h.id = d.infoId;
            h.dx = d.dx;
            h.dy = d.dy;
            h.scale = d.scale;
            gMapHits.push_back(h);
        }
    }
    // 同街区/连锁地块过路费联动：按原版 fcn_00451985，对整块地做明暗亮度闪烁。
    if (game && game->landFlashActive()) {
        for (int li : game->flashLands()) {
            if (li < 0 || li >= (int)game->lands().size()) continue;
            const Land &l = game->lands()[(size_t)li];
            int sx, sy;
            proj.worldToScreen(st.camX, st.camY, l.x, l.y, sx, sy);
            int half = (int)std::lround(26.0 * st.zoom);
            if (sx + half < kViewX || sx - half >= kViewX + kViewW || sy + half < kViewY ||
                sy - half >= kViewY + kViewH) continue;
            int x0 = std::max(kViewX, sx - half), y0 = std::max(kViewY, sy - half);
            int x1 = std::min(kViewX + kViewW, sx + half), y1 = std::min(kViewY + kViewH, sy + half);
            if (x1 > x0 && y1 > y0) {
                // 0.48 秒明暗渐变 + 0.4 秒停顿；用整块透明度叠加模拟原版建筑像素亮度变化。
                const double left = std::max(0.0, game->landFlashTimer() - 0.4);
                if (left > 0.0) {
                    const double t = std::fmod(1.2 - game->landFlashTimer(), 0.24) / 0.24;
                    const double pulse = std::sin(t * 6.283185307179586);
                    const uint32_t c = pulse >= 0.0
                        ? ((uint32_t)(pulse * 150.0) << 24) | 0x00FFFFFFu
                        : ((uint32_t)(-pulse * 170.0) << 24) | 0x00000000u;
                    fb.fillRectBlend(x0, y0, x1 - x0, y1 - y0, c);
                }
            }
        }
    }
    // 08 §3.5：身上的定时炸弹在角色上方 60 像素处显示剩余步数。
    if (game) {
        for (const MapObject &o : game->objects()) {
            if (o.type != 18 || o.host < 0 || o.host >= game->numPlayers()) continue;
            const PlayerState &h = game->player(o.host);
            if (!h.active || h.bankrupt || gStartDrop.pending[o.host]) continue;
            if (h.hotelDays > 0 || h.hospitalDays > 0 || h.prisonDays > 0 || h.transitDays > 0) continue;
            int sx, sy;
            proj.worldToScreen(st.camX, st.camY, h.x, h.y, sx, sy);
            if (sx < kViewX || sx >= kViewX + kViewW || sy < kViewY || sy >= kViewY + kViewH) continue;
            drawTextCenteredOutlined(fb, std::to_string(o.timer), 16, 0xFFF000u, 0x101010u, sx, sy - 60, true);
        }
    }
    // M1.53：节点圆圈命中（Map#26 帧 4，51×51，锚点 25,25；仅未被玩家/NPC/物件占用的节点）
    if (game) {
        const int rr = std::max(1, (int)std::lround(25.0 * st.zoom));
        for (size_t i = 1; i < map.nodes.size(); ++i) {
            const MapNode &n = map.nodes[i];
            if ((n.state & 0x00ffff00u) != 0) continue;
            int sx, sy;
            proj.worldToScreen(st.camX, st.camY, n.x, n.y, sx, sy);
            if (sx < kViewX - rr || sx > kViewX + kViewW + rr || sy < kViewY - rr || sy > kViewY + kViewH + rr)
                continue;
            MapHit h;
            h.circle = true;
            h.id = (int)i;
            h.cx = sx;
            h.cy = sy;
            h.r = rr;
            gMapHits.push_back(h);
        }
    }

    // remaining steps (Data#517 frames 8..17 = digits 0..9)
    if (game && game->phase() == Game::Phase::Move && game->remainingSteps() > 0) {
        char buf[8];
        int n = std::snprintf(buf, sizeof buf, "%d", game->remainingSteps());
        int x = 245 - n * 25;
        for (int i = 0; i < n; ++i) {
            const Image *img = assets.frame(Archive::Data, 517, 8 + (buf[i] - '0'));
            if (img) fb.blit(*img, x + i * 50, 400);
        }
    }

    // M2.95：原版掷骰翻滚动画与点数面（08 §2.4 / rich4.asm fcn_00419572）
    if (game && game->phase() == Game::Phase::Dice && game->diceAnimStage() > 0) {
        static const int kDiceOffset[8][2] = {{4, 12}, {12, 12}, {8, 6}, {-4, -6},
                                             {-12, -12}, {-24, -12}, {-20, -6}, {-12, 6}};
        const PlayerState &dp = game->player(game->current());
        const int dir = (8 - st.rot + dp.dir) & 7;
        const int rollX = 136 + kDiceOffset[dir][0];
        const int rollY = 48 + kDiceOffset[dir][1];
        if (game->diceAnimStage() == 1) {
            const FlcAnimation *fa = assets.flc(Archive::Panel, 3 + game->diceFaces());
            if (fa) {
                int fi = std::clamp(game->diceRollFrame(), 0, (int)fa->frames.size() - 1);
                fb.blit(fa->frames[(size_t)fi], rollX, rollY);
            }
        } else {
            for (int i = 0; i < game->diceFaces() && i < 3; ++i) {
                int v = game->dieValue(i);
                if (v < 1 || v > 6) v = 1;
                int frame = i * 6 + v - 1;
                const Image *img = assets.frame(Archive::Panel, 3, frame);
                const SpriteFrame *fi = assets.frameInfo(Archive::Panel, 3, frame);
                if (img && fi) fb.blit(*img, rollX + 85 - fi->anchorX, rollY + 145 - fi->anchorY);
            }
        }
    }

    // --- HUD ---
    if (drawUI) {
        auto blitUI = [&](Archive a, int res, int frame, int x, int y) {
            const Image *img = assets.frame(a, res, frame);
            if (img) fb.blit(*img, x, y);
        };
        auto blitAnchored = [&](Archive a, int res, int frame, int ax, int ay) {
            const Image *img = assets.frame(a, res, frame);
            const SpriteFrame *fi = assets.frameInfo(a, res, frame);
            if (img && fi) fb.blit(*img, ax - fi->anchorX, ay - fi->anchorY);
        };

        // top toolbar: background + 11 icons; hovered icon uses the highlight frame (12..22, 115%)
        blitUI(Archive::Panel, 1, 0, 0, 0);
        for (int i = 0; i < 11; ++i) {
            const SpriteFrame *fi = assets.frameInfo(Archive::Panel, 1, i + 1);
            const Image *img = assets.frame(Archive::Panel, 1, i + 1);
            if (img && fi) fb.blit(*img, (20 + 40 * i) - fi->anchorX, 20 - fi->anchorY);
        }
        if (toolHover >= 0 && toolHover < 11) {
            const SpriteFrame *fi = assets.frameInfo(Archive::Panel, 1, 12 + toolHover);
            const Image *img = assets.frame(Archive::Panel, 1, 12 + toolHover);
            if (img && fi) {
                const double sc = 1.15;
                fb.blitScaled(*img, (20 + 40 * toolHover) - (int)std::lround(fi->anchorX * sc),
                              20 - (int)std::lround(fi->anchorY * sc), sc);
            }
        }
        if (game && !game->players().empty()) {
            const int cur = game->current();
            const PlayerState &p = game->player(cur);

            // 視窗組（07 §6 / 09 §1.2）：0 = 大面板 + 日曆；1 = 大面板 + 小地圖；2 = 精簡面板 + 小地圖 + 日曆
            if (viewGroup == 2) {
                // 精簡面板 Panel#0.4（200×80）：現金/存款無 $ 符號、右對齊 x=634（09 §4.4）
                blitUI(Archive::Panel, 0, 4, 440, 0);
                fb.fillRect(529, 33, 106, 4, argb(0x000000));
                fb.fillRect(528, 32, 106, 4, argb(kCharacterColors[p.character]));
                blitAnchored(Archive::Map, 27 + p.character, 0, 482, 40);
                drawTextCentered(fb, kCharacterNames[p.character], 20, 0x101010, 582, 16, false, -1);
                std::string cashNoSym = formatCurrency(p.cash);
                if (!cashNoSym.empty() && cashNoSym[0] == '$') cashNoSym.erase(0, 1);
                std::string depNoSym = formatCurrency(p.deposit);
                if (!depNoSym.empty() && depNoSym[0] == '$') depNoSym.erase(0, 1);
                drawTextRight(fb, cashNoSym, 12, 0x101010, 634, 41);
                drawTextRight(fb, depNoSym, 12, 0x101010, 634, 63);
            } else {
                // 大面板（M0.91，09 §4.2-4.4）：Panel#0.0..3 四分页，行标题运行时绘制
                const int page = std::clamp(gPanelPage[std::clamp(cur, 0, 11)], 0, 3);
                blitUI(Archive::Panel, 0, page, 440, 0); // 200x280
                drawTextLeft(fb, "\u7269\u50F9\u6307\u6578  " + std::to_string(game->priceIndex()), 12, 0x101010, 450, 260);
                static const char *const kTabs[4] = {"\u8CC7\u91D1", "\u5730\u7522", "\u80A1\u7968", "\u5176\u4ED6"};
                static const int kTabY[4] = {35, 108, 178, 250};
                // 2026-12-27 用户反馈：侧栏分页标签原版为逐字竖排（09 §4.2），不能横着写出素材框。
                auto drawTabVertical = [&](const char *text, int px, uint32_t rgb, int cx, int cy) {
                    const std::string s(text);
                    std::vector<std::string> chars;
                    for (size_t i = 0; i < s.size();) {
                        const unsigned char c = (unsigned char)s[i];
                        const size_t len = c < 0x80 ? 1 : ((c >> 5) == 0x6 ? 2 : ((c >> 4) == 0xE ? 3 : 4));
                        chars.push_back(s.substr(i, len));
                        i += len;
                    }
                    if (chars.empty()) return;
                    const int step = px - 1;
                    std::vector<Image> glyphs;
                    glyphs.reserve(chars.size());
                    for (const std::string &ch : chars) glyphs.push_back(textImage(ch, px, rgb));
                    const int total = ((int)glyphs.size() - 1) * step + glyphs[0].h;
                    int y = cy - total / 2;
                    for (const Image &g : glyphs) {
                        fb.blitBlend(g, cx - g.w / 2, y);
                        y += step;
                    }
                };
                for (int i = 0; i < 4; ++i)
                    drawTabVertical(kTabs[i], 18, i == page ? 0x101010u : 0x404040u, 627, kTabY[i]);
                static const char *const kRowTitles[4][3] = {
                    {"\u73FE  \u91D1", "\u5B58  \u6B3E", "\u7E3D\u8CC7\u7522"},
                    {"\u571F  \u5730", "\u9023\u9396\u5E97", "\u8A2D  \u65BD"},
                    {"\u7E3D\u5E02\u503C", "\u6210  \u672C", "\u7D93\u71DF\u6B0A"},
                    {"\u9EDE  \u5377", "\u8CB8  \u6B3E", "\u4FDD\u96AA\u671F"},
                };
                for (int r = 0; r < 3; ++r)
                    drawTextLeft(fb, kRowTitles[page][r], 12, 0x101010u, 450, r == 0 ? 80 : (r == 1 ? 145 : 208));
                std::string v[3];
                if (page == 0) {
                    v[0] = formatCurrency(p.cash);
                    v[1] = formatCurrency(p.deposit);
                    v[2] = formatCurrency(game->wealth(cur));
                } else if (page == 1) {
                    int lands = 0, chain = 0, facs = 0, built = 0;
                    for (const Land &l : game->lands())
                        if (l.owner == cur + 1) { ++lands; if (l.isChain) ++chain; }
                    for (const Facility &f : game->facilities())
                        if (f.owner == cur + 1) { ++facs; if (f.level > 0) ++built; }
                    v[0] = std::to_string(lands + facs);
                    v[1] = std::to_string(chain);
                    v[2] = std::to_string(built);
                } else if (page == 2) {
                    int companies = 0;
                    for (const Commercial &c : game->commercials())
                        if (c.controller == cur + 1) ++companies;
                    v[0] = formatCurrency(game->stockValue(cur));
                    v[1] = formatCurrency(game->stockCostValue(cur));
                    v[2] = std::to_string(companies);
                } else {
                    v[0] = std::to_string(p.points);
                    v[1] = formatCurrency(p.loan);
                    v[2] = std::to_string(p.insuranceDays) + "\u5929";
                }
                for (int r = 0; r < 3; ++r)
                    drawTextRight(fb, v[r], 12, 0x101010u, 600, r == 0 ? 102 : (r == 1 ? 166 : 230));
                if (page == 3 && p.loan != 0 && p.loanDue != 0) {
                    const int d = p.loanDue - game->daySerial();
                    if (d != 0) drawTextLeft(fb, std::to_string(d) + "\u5929", 12, 0x101010u, 500, 146);
                }
                // colour bar: black shadow then the player colour
                fb.fillRect(523, 57, 86, 12, argb(0x000000));
                fb.fillRect(522, 56, 86, 12, argb(kCharacterColors[p.character]));
                blitAnchored(Archive::Map, 27 + p.character, 0, 482, 40);
                drawTextCentered(fb, kCharacterNames[p.character], 22, 0x101010, 564, 40, false, -1);
            }
            // 同盟标记（M0.91，09 §4.3）：同盟对象头像第 1 帧 @(524,64)
            if (p.ally > 0 && p.ally - 1 < game->numPlayers())
                blitAnchored(Archive::Map, 27 + game->player(p.ally - 1).character, 1, 524, 64);

            // calendar (M0.83：提成 lambda，dx 用于银行场景 sidebar 滑入)
            auto drawCalendar = [&](int dx) {
                static const int kSeason[12] = {3, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3};
                const int cyear = game->dateYear();
                const int cmonth = std::clamp(game->dateMonth(), 1, 12);
                const int cday = game->dateDay();
                if (calSub == 0) {
                    // 日视图（09 §3.2）：是节日则画 Data#(0x475208[gmap]+k) 200×200 RAW16 节日图并标红字；
                    // 否则画 Panel#2 季节照片。星期日也标红字。红色文字带 0x101010 描边，平时 0x101010 字白描边。
                    static const int kFestPicBase[8] = {4, 28, 47, 67, 87, 108, 95, 118};
                    rich4holiday::FestivalEntry fe{};
                    const int fk = rich4holiday::findFestivalIndex(gmap, cyear, cmonth, cday, fe);
                    bool picOk = false;
                    if (fk >= 0) {
                        static Image sFestPic;
                        static int sFestPicRes = -1;
                        const int picRes = kFestPicBase[std::clamp(gmap, 0, 7)] + fk;
                        if (picRes != sFestPicRes) {
                            sFestPicRes = picRes;
                            sFestPic = Image();
                            std::vector<uint8_t> raw;
                            if (assets.archive(Archive::Data).readResource(picRes, raw) &&
                                raw.size() >= 200u * 200u * 2u) {
                                sFestPic.resize(200, 200, kOpaque);
                                for (int i = 0; i < 200 * 200; ++i) {
                                    uint16_t v = (uint16_t)(raw[(size_t)i * 2] | (raw[(size_t)i * 2 + 1] << 8));
                                    sFestPic.px[(size_t)i] = rgb555ToArgb(v);
                                }
                            }
                        }
                        if (!sFestPic.empty()) {
                            fb.blit(sFestPic, 440 + dx, 280);
                            picOk = true;
                        }
                    }
                    if (!picOk) blitUI(Archive::Panel, 2, kSeason[cmonth - 1], 440 + dx, 280);
                    drawTextLeft(fb, std::to_string(cyear), 24, 0x101010, 580 + dx, 288, true);
                    drawTextCentered(fb, std::to_string(cmonth) + "\u6708", 28, 0x101010, 500 + dx, 328, true);
                    static const char *const kWeek[7] = {
                        "\u661F\u671F\u65E5", "\u661F\u671F\u4E00", "\u661F\u671F\u4E8C", "\u661F\u671F\u4E09",
                        "\u661F\u671F\u56DB", "\u661F\u671F\u4E94", "\u661F\u671F\u516D"};
                    int wd = weekdayOf(cyear, cmonth, cday);
                    const bool redNow = (fk >= 0) || (wd == 0); // 09 §3.2 步骤1/3：节日或星期日都标红字
                    const uint32_t ink = redNow ? 0xFF0000u : 0x101010u;
                    const uint32_t outline = redNow ? 0x101010u : 0xFFFFFFu;
                    std::wstring wtext = utf8ToWide(kWeek[wd & 7]);
                    for (size_t k = 0; k < wtext.size(); ++k) {
                        std::string one = utf8FromWide(std::wstring(1, wtext[k]));
                        drawTextCenteredOutlined(fb, one, 16, ink, outline, 454 + dx, 352 + ((int)k - 1) * 17, true);
                    }
                    drawTextCenteredOutlined(fb, std::to_string(cday), 60, ink, outline, 500 + dx, 376, true);
                } else {
                    // 月视图（09 §3.3）：Panel#2 帧 4+季节[月-1]；日期 12px 按星期列/周序排。
                    blitUI(Archive::Panel, 2, 4 + kSeason[cmonth - 1], 440 + dx, 280);
                    const int w1 = weekdayOf(cyear, cmonth, 1);
                    const int n = rich4holiday::daysInMonth(cyear, cmonth);
                    for (int d = 1; d <= n; ++d) {
                        const int idx = w1 + d - 1;
                        const int x = 470 + dx + 23 * (idx % 7);
                        const int y = 378 + 14 * (idx / 7);
                        if (d == cday) {
                            fb.fillRect(x - 10, y - 6, 20, 1, argb(0xFF0000));
                            fb.fillRect(x - 10, y + 7, 20, 1, argb(0xFF0000));
                            fb.fillRect(x - 10, y - 6, 1, 14, argb(0xFF0000));
                            fb.fillRect(x + 9, y - 6, 1, 14, argb(0xFF0000));
                        }
                        const bool redness = rich4holiday::isRestDay(gmap, cyear, cmonth, d);
                        drawTextCentered(fb, std::to_string(d), 12, redness ? 0xFF0000u : 0x101010u, x, y);
                    }
                    drawTextLeft(fb, std::to_string(cyear), 24, 0x101010, 580 + dx, 288, true);
                    drawTextCentered(fb, std::to_string(cmonth) + "\u6708", 28, 0x101010, 500 + dx, 328, true);
                }
            };
            if (viewGroup == 0 || viewGroup == 2) drawCalendar(0);

            // 小地圖（視窗組 1、2，09 §3.5）：top = 280（组 1）或 80（组 2）
            if (viewGroup == 1 || viewGroup == 2) {
                const int top = (viewGroup == 1) ? 280 : 80;
                blitUI(Archive::Map, 16 + gmap, 0, 440, top);
                // 旋轉鈕 Data#517.20/21 常態、18/19 按下（M1.52）
                blitUI(Archive::Data, 517, mapRotPress == 1 ? 18 : 20, 443, top + 3);
                blitUI(Archive::Data, 517, mapRotPress == 2 ? 19 : 21, 468, top + 3);
                auto mapXY = [&](double wx, double wy, int &cx, int &cy) {
                    cx = 440 + (int)std::lround(wx * 5696.0 / 65536.0);
                    cy = top + (int)std::lround(wy * 5696.0 / 65536.0);
                };
                // 地產標記 Data#517.22/23（土地）24/25（設施、企業），以主人顏色填充形狀
                auto marker = [&](int frame, double wx, double wy, int owner) {
                    if (owner <= 0) return;
                    const Image *img = assets.frame(Archive::Data, 517, frame);
                    const SpriteFrame *fi = assets.frameInfo(Archive::Data, 517, frame);
                    if (!img || !fi) return;
                    int cx, cy;
                    mapXY(wx, wy, cx, cy);
                    const PlayerState &op = game->player(std::clamp(owner - 1, 0, game->numPlayers() - 1));
                    const uint32_t col = argb(kCharacterColors[op.character]);
                    for (int py = 0; py < img->h; ++py) {
                        for (int px = 0; px < img->w; ++px) {
                            if ((img->px[(size_t)py * img->w + px] >> 24) == 0) continue;
                            const int dx = cx - fi->anchorX + px, dy = cy - fi->anchorY + py;
                            if (dx < 440 || dx >= 640 || dy < top || dy >= top + 200) continue;
                            fb.px[(size_t)dy * fb.w + dx] = col;
                        }
                    }
                };
                for (size_t i = 1; i < game->lands().size(); ++i) {
                    const Land &l = game->lands()[i];
                    if (l.owner) marker(((l.angle & 1) ? 23 : 22), l.x, l.y, l.owner);
                }
                for (size_t i = 1; i < game->facilities().size(); ++i) {
                    const Facility &f = game->facilities()[i];
                    if (f.owner) marker(((f.angle & 1) ? 25 : 24), f.x, f.y, f.owner);
                }
                for (size_t i = 1; i < game->commercials().size(); ++i) {
                    const Commercial &cm = game->commercials()[i];
                    if (cm.controller) marker(((cm.angle & 1) ? 25 : 24), cm.x, cm.y, cm.controller);
                }
                // 玩家迷你頭像（第 6 幀，錨點居中）
                for (int pi = 0; pi < game->numPlayers(); ++pi) {
                    const PlayerState &q = game->player(pi);
                    if (!q.active || q.bankrupt) continue;
                    int cx, cy;
                    mapXY(q.x, q.y, cx, cy);
                    const Image *head = assets.frame(Archive::Map, 27 + q.character, 6);
                    const SpriteFrame *fi = assets.frameInfo(Archive::Map, 27 + q.character, 6);
                    if (head && fi) fb.blit(*head, cx - fi->anchorX, cy - fi->anchorY);
                }
                // 當前行動者白框 30×30
                {
                    const PlayerState &cp = game->player(game->current());
                    int cx, cy;
                    mapXY(cp.x, cp.y, cx, cy);
                    const int bx = cx - 15, by = cy - 15;
                    const uint32_t white = argb(0xFFFFFF);
                    fb.fillRect(bx, by, 30, 1, white);
                    fb.fillRect(bx, by + 29, 30, 1, white);
                    fb.fillRect(bx, by, 1, 30, white);
                    fb.fillRect(bx + 29, by, 1, 30, white);
                }
                // 「看別處」觀察點紅框 30×30（09 §3.5）；觀察點不在當前行動者位置時才畫
                if (mapLook) {
                    const PlayerState &cp = game->player(game->current());
                    if (std::fabs(mapLookX - cp.x) > 0.5 || std::fabs(mapLookY - cp.y) > 0.5) {
                        int cx, cy;
                        mapXY(mapLookX, mapLookY, cx, cy);
                        const int bx = cx - 15, by = cy - 15;
                        const uint32_t red = argb(0xFF0000);
                        fb.fillRect(bx, by, 30, 1, red);
                        fb.fillRect(bx, by + 29, 30, 1, red);
                        fb.fillRect(bx, by, 1, 30, red);
                        fb.fillRect(bx + 29, by, 1, 30, red);
                    }
                }
            }

            // GO 按钮（09 §5）：位置可拖动、每 500ms 闪烁（goBlink 交替 0/1 位），
            // 停留中帧 2/3（红禁止），乌龟帧 4/5；骰子数指示在槽内亮/暗帧 7+2i / 6+2i（15x15）。
            if (goVisible(*game)) {
                const PlayerState &gp = game->cur();
                blitUI(Archive::Panel, 7, goButtonFrame(*game, goBlink), gGoX, gGoY);
                const int n = game->diceFaces();
                const bool stop = gp.stopDays != 0;
                const int slots = (gp.vehicle == 1) ? 2 : (gp.vehicle == 2 ? 3 : 1);
                const int y0 = (gp.vehicle == 1) ? 16 : (gp.vehicle == 2 ? 9 : 26);
                const int step = (gp.vehicle == 1) ? 19 : (gp.vehicle == 2 ? 16 : 0);
                for (int i = 0; i < slots; ++i) {
                    const bool bright = (i <= n - 1) && !stop;
                    blitUI(Archive::Panel, 7, bright ? 7 + 2 * i : 6 + 2 * i,
                           gGoX + (bright ? 7 : 8), gGoY + y0 + step * i);
                }
            }

            // message box Data#517.5, anchor (123,101) at (220,140)
            // M2.50：原版先播完 fcn_00441f73 宣告框/等待，再打开被动卡确认或选择窗口；
            // 宣告期间隐藏后面的 PassiveFree/PassiveJiaHuo/PassiveJiaHuoPick 询问界面。
            const bool askHiddenByPassiveAnnounce =
                gPassiveAnnounce && (game->askKind() == Game::AskKind::PassiveFree ||
                                     game->askKind() == Game::AskKind::PassiveJiaHuo ||
                                     game->askKind() == Game::AskKind::PassiveJiaHuoPick);
            const bool asking = game->asking() && !askHiddenByPassiveAnnounce;
            const bool askType = asking && game->askKind() == Game::AskKind::FacilityType;
            const bool askResearch = asking && game->askKind() == Game::AskKind::Research;
            const bool askBail = asking && game->askKind() == Game::AskKind::Bail;
            const bool askBank = asking && (game->askKind() == Game::AskKind::BankAtm ||
                                            game->askKind() == Game::AskKind::BankCounter);
            const bool askShop = asking && game->askKind() == Game::AskKind::Shop;
            const bool askMagic = asking && game->askKind() == Game::AskKind::MagicHouse;
            const bool askSd = asking && game->askKind() == Game::AskKind::SurrenderDeathGod;
            const bool askDice = asking && game->askKind() == Game::AskKind::DiceSelect;
            const bool askStockAmt = asking && game->askKind() == Game::AskKind::StockAmount;
            if (askType) {
                blitAnchored(Archive::Data, 517, 5, 220, 140);
                drawTextCentered(fb, game->askText(), 16, 0xF0F0F0, 220, 122, true);
                // facility type menu Data#517.4 (355x83, 5 icon cells) at (43,279)
                blitUI(Archive::Data, 517, 4, 43, 279);
                const int facHover = (gFacHoverOverride >= 0 && gFacHoverOverride < 5) ? gFacHoverOverride : yesNoHover;
                if (facHover >= 0 && facHover < 5) {
                    // M2.11：原版 fcn_0043fae4 WM_MOUSEMOVE 悬停框为三层 1px 黄线
                    // (50+68i,286,68,68) / (51+68i,287,66,66) / (52+68i,288,64,64)，
                    // 并在 (220,154) 居中显示设施类别名（表 0x475150）。
                    static const char *const kChooserNames[5] = {
                        "公  園", "旅  館", "購物中心", "加油站", "研究所",
                    };
                    drawTextCentered(fb, kChooserNames[facHover], 16, 0xF0F0F0, 220, 154, true);
                    auto outline = [&](int rx, int ry, int rw, int rh) {
                        fb.fillRect(rx, ry, rw, 1, argb(0xFFFF00));
                        fb.fillRect(rx, ry + rh - 1, rw, 1, argb(0xFFFF00));
                        fb.fillRect(rx, ry, 1, rh, argb(0xFFFF00));
                        fb.fillRect(rx + rw - 1, ry, 1, rh, argb(0xFFFF00));
                    };
                    const int hx = 50 + 68 * facHover;
                    outline(hx, 286, 68, 68);
                    outline(hx + 1, 287, 66, 66);
                    outline(hx + 2, 288, 64, 64);
                }
            } else if (askResearch) {
                // M2.09 研究所研发选单（原版 fcn_0044101d，rich4.asm:84579）：
                // Panel#11.0 @(20,280) 412×180，图标 Panel#11.10+i (24×20) @(68+76i,324)；
                // i>=level 的锁定格按 paletteDim555(-16) 压暗 (35+76i,297,66,54)；
                // 悬停画双层 1px 黄框 (32+76i,294,71,59)/(33+76i,295,69,57) 并在 (220,154) 居中显示道具名；
                // 讯息框 Data#517.5 锚点 (220,140)，提示文字居中 16px @(220,122)。
                const int fidx = game->askIndex();
                const int fcount = (int)game->facilities().size();
                const int lvl = (fidx >= 0 && fidx < fcount)
                                    ? std::clamp((int)game->facilities()[(size_t)fidx].level, 0, 5)
                                    : 0;
                // M3.39：原版研究选单背景是 Data#517 第 7 帧（五格横条），道具图标仍取
                // Panel#11 第 10..14 帧（fcn_0044101d 读 Panel#11 只为取这五个道具图）。
                blitUI(Archive::Data, 517, 7, 20, 280);
                // 原版 fcn_004562a5 以格子中心 (68+76i, 324) 居中贴图标；
                // 之前误把中心当左上角，导致五个道具图标整体偏右下、没有落在格子里。
                for (int i = 0; i < 5; ++i) {
                    const Image *icon = assets.frame(Archive::Panel, 11, 10 + i);
                    if (icon) fb.blit(*icon, 68 + 76 * i - icon->w / 2, 324 - icon->h / 2);
                }
                for (int i = lvl; i < 5; ++i) {
                    const int x0 = 35 + 76 * i, y0 = 297;
                    for (int yy = y0; yy < y0 + 54 && yy < fb.h; ++yy) {
                        for (int xx = x0; xx < x0 + 66 && xx < fb.w; ++xx) {
                            const size_t pi2 = (size_t)yy * fb.w + (size_t)xx;
                            fb.px[pi2] = paletteDim555(fb.px[pi2], -16);
                        }
                    }
                }
                blitAnchored(Archive::Data, 517, 5, 220, 140);
                drawTextCentered(fb, game->askText(), 16, 0xF0F0F0, 220, 122, true);
                if (yesNoHover >= 2000 && yesNoHover < 2005) {
                    const int hi = yesNoHover - 2000;
                    const int hy = 294 + 76 * 0; // 基准 y=294（x=32+76i）
                    auto outline = [&](int rx, int ry, int rw, int rh) {
                        fb.fillRect(rx, ry, rw, 1, argb(0xFFFF00));
                        fb.fillRect(rx, ry + rh - 1, rw, 1, argb(0xFFFF00));
                        fb.fillRect(rx, ry, 1, rh, argb(0xFFFF00));
                        fb.fillRect(rx + rw - 1, ry, 1, rh, argb(0xFFFF00));
                    };
            outline(32 + 76 * hi, hy, 71, 59);
            outline(33 + 76 * hi, hy + 1, 69, 57);
            // M2.09：原版表 0x47ff22 的五个道具名（繁體）作為悬停名
            static const char *const kResearchNames[5] = {
                "\u6A5F\u5668\u5DE5\u4EBA", "\u6642\u5149\u6A5F", "\u50B3\u9001\u6A5F",
                "\u5DE5\u7A0B\u8ECA", "\u6838\u5B50\u98DB\u5F48",
            };
            if (hi >= 0 && hi < 5)
                drawTextCentered(fb, kResearchNames[hi], 16, 0xF0F0F0, 220, 154, true);
                }
                // M2.10：松开前按住时对命中的道具格画按下内陷（原版 WM_LBUTTONDOWN → fcn_00451b9e）
                if (gPanelPressKind == 6 && gPanelPressSlot >= 0 && gPanelPressSlot < lvl)
                    tradePressedEffect(fb, 35 + 76 * gPanelPressSlot, 297, 66, 54);
            } else if (askBail) {
                // M0.75 医院/监狱探视画面（06 §9.5；Panel#65 医院 / Panel#63 监狱）
                const bool hosp = game->bailHospital();
                const int A = hosp ? 65 : 63;
                const int hx[4] = {297, 297, 297, 297};
                const int hy[4] = {1, 121, 241, 361};
                const int pxp[4] = {33, 185, 336, 487};
                const int pyp[4] = {24, 24, 24, 24};
                // 监狱 Panel#63.0 的牢房窗口是透明的；先铺暗底，避免透出地图与侧栏（参考 bail.ts bl-dark）
                if (!hosp) fb.fillRect(0, 0, 640, 480, argb(0x101010));
                blitUI(Archive::Panel, A, 0, 0, 0);
                const int nplay = std::min(game->numPlayers(), 4);
                auto insideDays = [&](int pi) {
                    const PlayerState &q = game->player(pi);
                    return hosp ? q.hospitalDays : q.prisonDays;
                };
                if (!hosp) {
                    // 空牢房（Panel#63.4）
                    for (int k = 0; k < 8; ++k) {
                        const int sx = pxp[k & 3];
                        const int sy = k < 4 ? pyp[k] : 183;
                        bool occ = false;
                        for (int i = 0; i < nplay; ++i)
                            if (i == k && i != game->current() && insideDays(i) > 0) occ = true;
                        if (!occ) blitUI(Archive::Panel, 63, 4, sx, sy);
                    }
                }
                // 在院/在押玩家（医院 14+c 在床上；监狱 5+c 在栏后 + 63.3 牢栏）
                for (int i = 0; i < nplay; ++i) {
                    if (i == game->current()) continue;
                    if (insideDays(i) <= 0) continue;
                    const int sx = hosp ? hx[i] : pxp[i];
                    const int sy = hosp ? hy[i] : pyp[i];
                    blitUI(Archive::Panel, A, (hosp ? 14 : 5) + game->player(i).character, sx, sy);
                    if (!hosp) blitUI(Archive::Panel, 63, 3, sx, sy);
                }
                if (hosp) blitUI(Archive::Panel, 65, 4, 104, 110); // 护士
                if (gBailUi.pick >= 0 && gBailUi.pick < nplay) {
                    const int sx = hosp ? hx[gBailUi.pick] : pxp[gBailUi.pick];
                    const int sy = hosp ? hy[gBailUi.pick] : pyp[gBailUi.pick];
                    const int sw = hosp ? 147 : 121, sh = hosp ? 102 : 137;
                    fb.fillRect(sx, sy, sw, 2, argb(0xFFFFE060));
                    fb.fillRect(sx, sy + sh - 2, sw, 2, argb(0xFFFFE060));
                    fb.fillRect(sx, sy, 2, sh, argb(0xFFFFE060));
                    fb.fillRect(sx + sw - 2, sy, 2, sh, argb(0xFFFFE060));
                }
                // 提示框（Panel#65.3 / 63.2）：姓名 / 保釋點數 / 30點
                int tipPi = gBailUi.pick >= 0 ? gBailUi.pick : gBailUi.hover;
                if (tipPi >= 0 && tipPi < nplay) {
                    const int sx = hosp ? hx[tipPi] : pxp[tipPi];
                    const int sy = hosp ? hy[tipPi] : pyp[tipPi];
                    const int tx = hosp ? sx - 80 : sx + 20;
                    const int ty = hosp ? sy : sy + 120;
                    blitUI(Archive::Panel, A, hosp ? 3 : 2, tx, ty);
                    // 原版坐标（rich4_ui_hospital.asm loc_0043e456 / rich4_ui_prison.asm loc_0043cd??）：
                    // 医院中心 x=框+0x29(41)，监狱 x=框+0x39(57)；三行中心 y=框+0x1a/0x30/0x46，
                    // 全部为 16px、0x101010、普通字重、居中。
                    const int cx = tx + (hosp ? 41 : 57);
                    drawTextCentered(fb, kCharacterNames[game->player(tipPi).character], 16, 0x101010, cx, ty + 26, false);
                    drawTextCentered(fb, "保釋點數", 16, 0x101010, cx, ty + 48, false);
                    drawTextCentered(fb, "30點", 16, 0x101010, cx, ty + 70, false);
                }
                // 台词气泡（Panel#65.2 @(8,8) / Panel#63.1 @(196,312)）
                const PlayerState &me = game->player(game->current());
                std::string text;
                if (gBailUi.finishing) {
                    if (hosp) text = gBailUi.finishStage == 0
                        ? "ＯＫ！你的朋友已經\n可以出院了！"
                        : "要保重身體喔！";
                } else if (gBailMsg == 1) {
                    text = "抱歉！\n你的點數不足！";
                } else if (gBailMsg == 3) {
                    if (hosp) text = "要保重身體喔！";
                } else if (hosp) {
                    text = "您好！請問您要替誰\n辦理出院手續？";
                }
                // M2.70：原版医院固定显示 Panel#65.2 气泡；监狱正常流程没有气泡，仅点数不足时显示 #0002。
                if (hosp) blitUI(Archive::Panel, 65, 2, 8, 8);
                else if (!text.empty()) blitUI(Archive::Panel, 63, 1, 196, 312);
                if (!text.empty()) {
                    std::vector<std::string> ls;
                    size_t st0 = 0;
                    while (st0 <= text.size()) {
                        size_t nl = text.find('\n', st0);
                        if (nl == std::string::npos) { ls.push_back(text.substr(st0)); break; }
                        ls.push_back(text.substr(st0, nl - st0));
                        st0 = nl + 1;
                    }
                    const int cx = hosp ? 148 : 288;
                    const int cy = hosp ? 58 : 352;
                    const int lh = 22;
                    const int y0 = cy - (int)(ls.size() - 1) * lh / 2;
                    for (size_t i = 0; i < ls.size(); ++i)
                        drawTextCentered(fb, ls[i], 18, 0x101010, cx, y0 + (int)i * lh, false);
                }
                // 点数牌（Panel#65.30 @(8,432) / Panel#63.21 @(542,432)）
                const int pp = hosp ? 8 : 542;
                blitUI(Archive::Panel, A, hosp ? 30 : 21, pp, 432);
                const std::string pts = std::to_string(me.points);
                drawTextRight(fb, pts, 20, 0x101010, pp + 30 + 56 + 1, 432 + 11, true);
                drawTextRight(fb, pts, 20, 0xF0F0F0, pp + 30 + 56, 432 + 10, true);
                // M2.35：原版探視畫面沒有「左鍵點選 右鍵離開」提示（RICH4.EXE 無此字串），移除自創提示。
                // M2.70：原版 _rich4_ui_yesno(0x140,0xf0) 居中(320,240)，Data#440 左上角 (272,216)。
                if (gBailUi.pick >= 0 && !gBailUi.finishing) {
                    blitUI(Archive::Data, 440, gBailUi.hoverBtn < 0 ? 0 : (gBailUi.hoverBtn == 0 ? 1 : 2), 272, 216);
                }
            } else if (askSd) {
                // M2.36：原版 _rich4_call_god_of_death_callback 渲染
                // 阶段 1/2 台词板（占卜师 frame1）→ 阶段 3 Data#2 角色头像选择
                // → 阶段 4 占卜师 frame2 + #0041 台词 → 阶段 5 Panel#20 施法 FLC。
                const int stage = game->surrenderStage();
                blitUI(Archive::Panel, 18, 0, 0, 0);
                if (stage == 5) {
                    if (const FlcAnimation *fa = assets.flc(Archive::Panel, 20)) {
                        if (!fa->frames.empty()) {
                            const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 70;
                            int fi = (int)(gSdUi.castTime * 1000.0 / delay);
                            if (fi >= (int)fa->frames.size()) fi = (int)fa->frames.size() - 1;
                            fb.blit(fa->frames[(size_t)fi], 0, 0);
                        }
                    }
                } else {
                    const bool castSpeech = stage == 4;
                    blitAnchored(Archive::Panel, 18, castSpeech ? 2 : 1, castSpeech ? 182 : 241, castSpeech ? 142 : 140);
                    // M2.37：idle 嘴型补丁（原版 loc_00433389/loc_004332ef；stage1/2/3 才跑动画）
                    if (stage >= 1 && stage <= 3) {
                        const int mouthState = gSdMouthOverride >= 0 ? gSdMouthOverride : gSdUi.mouthState;
                        if (mouthState == 1) {
                            if (const Image *f = assets.frame(Archive::Panel, 18, 1))
                                fb.blit(*f, 286 - 45, 217 - 77, Rect{286, 217, 60, 21});
                        } else if (mouthState == 2) {
                            if (const Image *f = assets.frame(Archive::Panel, 18, 5))
                                fb.blit(*f, 286, 217);
                        } else if (mouthState == 3) {
                            if (const Image *f = assets.frame(Archive::Panel, 18, 4))
                                fb.blit(*f, 286, 220);
                        }
                    }
                    blitAnchored(Archive::Panel, 18, 8, 320, 384);
                    if (stage == 1 || stage == 2 || stage == 4) {
                        const char *txt = stage == 1 ? "你想召喚死神，\n為你復仇嗎？"
                                          : stage == 2 ? "你要死神附身在誰身上？"
                                                       : "天靈靈地靈靈～";
                        drawTextBlock(fb, txt, 20, 0xE0E0E0, 0x202020, 320, 384, false);
                    } else if (stage == 3) {
                        const auto &tg = game->deathTargets();
                        const int n = std::min(3, (int)tg.size());
                        static const int kX2[2] = {238, 330};
                        static const int kX3[3] = {211, 284, 357};
                        const int *xs = (n == 2) ? kX2 : kX3;
                        for (int k = 0; k < n; ++k) {
                            const PlayerState &q = game->player(tg[(size_t)k]);
                            blitUI(Archive::Data, 2, q.character, xs[k], 348);
                        }
                        if (gSdUi.hoverTarget >= 0 && gSdUi.hoverTarget < n) {
                            auto outline = [&](int rx, int ry, int rw, int rh) {
                                fb.fillRect(rx, ry, rw, 1, argb(0xFFFF00));
                                fb.fillRect(rx, ry + rh - 1, rw, 1, argb(0xFFFF00));
                                fb.fillRect(rx, ry, 1, rh, argb(0xFFFF00));
                                fb.fillRect(rx + rw - 1, ry, 1, rh, argb(0xFFFF00));
                            };
                            const int x0 = xs[gSdUi.hoverTarget];
                            outline(x0 - 2, 346, 76, 76);
                            outline(x0 - 1, 347, 74, 74);
                        }
                    }
                }
            } else if (askMagic) {
                // M2.12：按 rich4_magic_house.asm 原版状态机重做：
                // frame0 魔法阵（12 符号已烘焙在底图）→ 占卜师 frame1 @anchored(241,140) →
                // state4 闭眼补丁 18.3；state5 起画对象组水晶球 18.11+g @(326,296)；
                // state7 仅悬停/选中符号画高亮版 18.23+i 与标签帧/14px 名称；台词板 18.8 + 20px 文本。
                // 删除自创的「施法！」按钮、顶部提示、全符号高亮、黄光填充与占卜师 frame2。
                {
                    const int group = std::clamp(game->magicGroup(), 0, 11);
                    if (gMagicUi.step == 8 && gMagicUi.flcStarted && gMagicUi.castTime >= 0.1) {
                        if (const FlcAnimation *fa = assets.flc(Archive::Panel, 20)) {
                            if (!fa->frames.empty()) {
                                const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 70;
                                int fi = (int)((gMagicUi.castTime - 0.1) * 1000.0 / delay);
                                if (fi >= (int)fa->frames.size()) fi = (int)fa->frames.size() - 1;
                                fb.blit(fa->frames[(size_t)fi], 0, 0);
                            }
                        }
                    } else {
                        blitUI(Archive::Panel, 18, 0, 0, 0);
                        if (gMagicUi.step == 8) {
                            // 原版点选符号后先切占卜师 frame2 @anchored(182,142) 并显示 #0041，下一 100ms tick 才播 FLC
                            blitAnchored(Archive::Panel, 18, 2, 182, 142);
                        } else {
                            blitAnchored(Archive::Panel, 18, 1, 241, 140);
                            if (gMagicUi.step == 4) blitAnchored(Archive::Panel, 18, 3, 286, 188);
                            if (gMagicUi.step >= 1 && gMagicUi.step <= 6 && gMagicUi.mouthHold > 0)
                                blitAnchored(Archive::Panel, 18, 5, 286, 217);
                        }
                        if (gMagicUi.step >= 5 || gMagicUi.step == 8)
                            blitAnchored(Archive::Panel, 18, 11 + group, 326, 296);
                        if (gMagicUi.step == 7 && gMagicUi.hover >= 1 && gMagicUi.hover <= 12) {
                            const int i = gMagicUi.hover - 1;
                            blitAnchored(Archive::Panel, 18, 23 + i, kMagicSym[i][0], kMagicSym[i][1]);
                            const int lf = kMagicLabel[i][0];
                            const int lx = kMagicLabel[i][1], ly = kMagicLabel[i][2];
                            blitAnchored(Archive::Panel, 18, lf, lx, ly);
                            drawTextBlock(fb, kMagicNames[i], 14, 0xE0E0E0, 0x202020, lx, ly, true);
                        }
                        if (gMagicUi.lineId != 0) {
                            blitAnchored(Archive::Panel, 18, 8, 320, 384);
                            drawTextBlock(fb, magicLineText(gMagicUi.lineId, group), 20, 0xE0E0E0, 0x202020, 320, 384,
                                          false);
                        }
                    }
                }
            } else if (!askBank && !askShop) {
                const bool askPick = asking && game->askKind() == Game::AskKind::PassiveJiaHuoPick;
                const bool askPickDemo = !askPick && game && !asking && gJiaHuoDemoPlayers > 0;
                const bool askBday = asking && game->askKind() == Game::AskKind::BirthdayCard;
                const bool askSteal = asking && game->askKind() == Game::AskKind::StealPick;
                static const std::string kEmptyMsg;
                const std::string &msg = askHiddenByPassiveAnnounce
                                              ? kEmptyMsg
                                              : (asking ? game->askText() : game->message());
                if (askPick || askPickDemo) {
                    const int nCells = askPick && game ? (int)game->jiaHuoCandidates().size()
                                                       : std::clamp(gJiaHuoDemoPlayers, 2, 4);
                    if (const Image *box = assets.frame(Archive::Data, 517, 5)) {
                        const SpriteFrame *bi = assets.frameInfo(Archive::Data, 517, 5);
                        if (bi) fb.blit(*box, 220 - bi->anchorX, 140 - bi->anchorY);
                    }
                    const std::string pickMsg = askPick ? msg : std::string("\u9078\u64C7\u5AC1\u798D\u5C0D\u8C61");
                    drawTextBlock(fb, pickMsg, 16, 0xF0F0F0, 0x101010, 220, 140, true);
                    const int f = std::clamp(nCells - 2, 0, 2);
                    const Image *rowImg = assets.frame(Archive::Data, 518, f);
                    const SpriteFrame *rowInfo = assets.frameInfo(Archive::Data, 518, f);
                    if (rowImg && rowInfo) {
                        const int left = 220 - rowInfo->anchorX, top = 320 - rowInfo->anchorY;
                        fb.blit(*rowImg, left, top);
                        if (askPick) {
                            const auto &cand = game->jiaHuoCandidates();
                            for (size_t k = 0; k < cand.size() && k < 4; ++k) {
                                const PlayerState &q = game->player(cand[k]);
                                const Image *face = assets.frame(Archive::Data, 2, q.character);
                                if (face) fb.blit(*face, left + 12 + 80 * (int)k, top + 12);
                            }
                        } else {
                            for (int k = 0; k < nCells && k < 4; ++k) {
                                const Image *face = assets.frame(Archive::Data, 2, k);
                                if (face) fb.blit(*face, left + 12 + 80 * k, top + 12);
                            }
                        }
                        // M1.58：原版 WM_MOUSEMOVE 悬停格黄框——3 重嵌套 1px 矩形轮廓（78/76/74 见方，格左上 −3）
                        if (askPick && yesNoHover >= 700 && yesNoHover < 700 + nCells) {
                            const int hk = yesNoHover - 700;
                            const int cx = left + 12 + 80 * hk, cy = top + 12;
                            const uint32_t ringCol = argb(0xFFFFFF00u);
                            for (int i = 0; i < 3; ++i) {
                                const int rx = cx - 3 + i, ry = cy - 3 + i, rw = 78 - 2 * i, rh = 78 - 2 * i;
                                fb.fillRect(rx, ry, rw, 1, ringCol);
                                fb.fillRect(rx, ry + rh - 1, rw, 1, ringCol);
                                fb.fillRect(rx, ry, 1, rh, ringCol);
                                fb.fillRect(rx + rw - 1, ry, 1, rh, ringCol);
                            }
                        }
                    }
                    if (gJiaHuoTestPrint) {
                        gJiaHuoTestPrint = false;
                        const int left = rowInfo ? 220 - rowInfo->anchorX : 0;
                        const int top = rowInfo ? 320 - rowInfo->anchorY : 0;
                        std::printf("jiahuo-test: cells=%d frame=%d left=%d top=%d w=%d h=%d\n",
                                    nCells, f, left, top, rowInfo ? rowInfo->width : 0,
                                    rowInfo ? rowInfo->height : 0);
                    }
                } else if (askBday) {
                    // M0.88 命运 5 生日：原版 fcn_0044192a（mode=0）共享选卡窗口，仅卡片网格 Panel#11.0 @ (14,70)
                    const int giver = game->birthdayGiver();
                    if (giver >= 0 && giver < game->numPlayers()) {
                        const std::string title =
                            std::string("\u5411") + kCharacterNames[game->player(giver).character] + "\u6536\u4E00\u5F35\u5361\u7247";
                        // 原版 fcn_0044fabc 标题在 (24,10)；本作 HUD 工具列占据顶部，改画在工具列下方 (24,50) 以免遮挡
                        drawTextLeft(fb, title, 20, 0x101010, 25, 51, true, -1);
                        drawTextLeft(fb, title, 20, 0xF0F0F0, 24, 50, true, -1);
                    }
                    blitUI(Archive::Panel, 11, 0, 14, 70);
                    const auto &hand = game->birthdayHand();
                    for (size_t k = 0; k < hand.size() && k < 15; ++k) {
                        int c = (int)k % 5, r = (int)k / 5;
                        // M1.10：按下态（09 §7.2/§7.5 共享选卡窗口）——内容右下移 1px，格上/左边缘压暗 1px
                        const bool pressed = (gPanelPressKind == 3 && gPanelPressSlot == (int)k);
                        const int ox = pressed ? 1 : 0, oy = pressed ? 1 : 0;
                        if (yesNoHover == 800 + (int)k) fb.fillRectBlend(19 + 80 * c, 75 + 56 * r, 80, 56, 0x60FFE060u);
                        const std::string nm = kCardNames[hand[k]];
                        drawTextCentered(fb, nm, 20, 0x101010, 60 + 80 * c + ox, 104 + 56 * r + oy, true, -1);
                        drawTextCentered(fb, nm, 20, 0xF0F0F0, 59 + 80 * c + ox, 103 + 56 * r + oy, true, -1);
                        if (pressed) {
                            fb.fillRect(19 + 80 * c, 75 + 56 * r, 80, 1, argb(0x404040));
                            fb.fillRect(19 + 80 * c, 75 + 56 * r, 1, 56, argb(0x404040));
                        }
                    }
                } else if (askSteal) {
                    // M0.87 搶奪卡：对方卡片格 Panel#11.0 @ (14,70)、道具格 Panel#11.1 @ (14,270)（09 §7.5）
                    const int t = game->stealTarget();
                    if (t >= 0 && t < game->numPlayers()) {
                        const PlayerState &q = game->player(t);
                        blitUI(Archive::Panel, 11, 0, 14, 70);
                        for (int s = 0; s < 15; ++s) {
                            int id = q.cards[s];
                            if (id < 1 || id > 30) continue;
                            int c = s % 5, r = s / 5;
                            // M1.10：按下态（09 §7.5 搶奪卡网格）——内容右下移 1px，上/左边缘压暗
                            const bool pressed = (gPanelPressKind == 4 && gPanelPressSlot == s);
                            const int ox = pressed ? 1 : 0, oy = pressed ? 1 : 0;
                            if (yesNoHover == 1400 + s) fb.fillRectBlend(19 + 80 * c, 75 + 56 * r, 80, 56, 0x60FFE060u);
                            const std::string nm = kCardNames[id];
                            drawTextCentered(fb, nm, 20, 0x101010, 60 + 80 * c + ox, 104 + 56 * r + oy, true, -1);
                            drawTextCentered(fb, nm, 20, 0xF0F0F0, 59 + 80 * c + ox, 103 + 56 * r + oy, true, -1);
                            if (pressed) {
                                fb.fillRect(19 + 80 * c, 75 + 56 * r, 80, 1, argb(0x404040));
                                fb.fillRect(19 + 80 * c, 75 + 56 * r, 1, 56, argb(0x404040));
                            }
                        }
                        blitUI(Archive::Panel, 11, 1, 14, 270);
                        int cell = 0;
                        for (int id = 1; id <= 13 && cell < 14; ++id) {
                            int cnt = q.tools[id];
                            if (cnt <= 0) continue;
                            int c = cell % 5, r = cell / 5;
                            const bool pressed = (gPanelPressKind == 5 && gPanelPressSlot == id);
                            const int ox = pressed ? 1 : 0, oy = pressed ? 1 : 0;
                            if (yesNoHover == 1500 + id) fb.fillRectBlend(19 + 80 * c, 275 + 56 * r, 80, 56, 0x60FFE060u);
                            blitAnchored(Archive::Panel, 11, id + 1, 43 + 80 * c + ox, 303 + 56 * r + oy);
                            std::string num = "\u00D7" + std::to_string(cnt);
                            drawTextRight(fb, num, 20, 0x101010, 94 + 80 * c + ox, 294 + 56 * r + oy, true);
                            drawTextRight(fb, num, 20, 0xF0F0F0, 93 + 80 * c + ox, 293 + 56 * r + oy, true);
                            if (pressed) {
                                fb.fillRect(19 + 80 * c, 275 + 56 * r, 80, 1, argb(0x404040));
                                fb.fillRect(19 + 80 * c, 275 + 56 * r, 1, 56, argb(0x404040));
                            }
                            ++cell;
                        }
                    }
                } else if (askDice) {
                    // M1.09 遙控骰子：Panel#72.0 @(92,300)，悬停画骰面帧 i+1 (30x29) @(104+40i,314)（09 §7.5）
                    blitUI(Archive::Panel, 72, 0, 92, 300);
                    if (gDiceHover >= 0 && gDiceHover < 6)
                        blitUI(Archive::Panel, 72, 1 + gDiceHover, 104 + 40 * gDiceHover, 314);
                } else if (!msg.empty() && !askStockAmt && !askResearch && (asking || game->messageLeft() > 0)) {
                    blitAnchored(Archive::Data, 517, 5, 220, 140);
                    drawTextBlock(fb, msg, 16, 0xF0F0F0, 0x101010, 220, 140, true);
                }
                // YES / NO: Data#440 (3 frames 96x48) at (172,296); hover 0 = YES, 1 = NO
                if (asking && !askPick && !askBday && !askSteal && !askDice && !askStockAmt && !askResearch) blitUI(Archive::Data, 440, yesNoHover < 0 ? 0 : (yesNoHover == 0 ? 1 : 2), 172, 296);
            }

            // M1.13：原版失败流程「PLAY AGAIN?」（Panel#112，09 / fcn_00406b14）
            if (game->gameOver() && gPlayAgainUi) {
                blitAnchored(Archive::Panel, 112, 0, 320, 120); // 582x69 彩色标题「PLAY AGAIN?」锚点 (320,120)
                const Uint32 el = SDL_GetTicks() - gPlayAgainStart;
                const int sec = std::min(9, (int)(el / kPlayAgainLetterMs));
                blitAnchored(Archive::Panel, 112, 10 - sec, 320, 350); // 倒计时数字 9..1（fcn_00406b14 每 1000ms 更换）
            }

            // 乐透选号（全屏覆盖）：Panel#12.0 背景 + 闪灯 FLC#14 + 1 女郎 + 8 对话框 + 9 奖金条
            if (asking && game->askKind() == Game::AskKind::Lottery) {
                const Uint64 lms = SDL_GetTicks();
                blitUI(Archive::Panel, 12, 0, 0, 0);
                for (int n = 1; n <= 36; ++n) {
                    if (!game->lotteryOwner(n)) continue;
                    int c = (n - 1) % 9, r = (n - 1) / 9;
                    // M1.72：原版 rich4_ui_letou.asm:140 以 fcn_004552e7(-10) 压暗已售格（62×46）
                    for (int yy = 0; yy < 46; ++yy)
                        for (int xx = 0; xx < 62; ++xx) {
                            const int px = 31 + 64 * c + xx, py = 272 + 48 * r + yy;
                            fb.px[(size_t)py * fb.w + (size_t)px] = paletteDim555(fb.px[(size_t)py * fb.w + (size_t)px], -10);
                        }
                }
                if (game->lotteryPick() >= 1 && game->lotteryPick() <= 36) {
                    // 09 §7.8：选中空号后在格中心画红圈（Panel#12.7，锚点 28,25）
                    const int n = game->lotteryPick();
                    const int c = (n - 1) % 9, r = (n - 1) / 9;
                    blitAnchored(Archive::Panel, 12, 7, 62 + 64 * c, 295 + 48 * r);
                }
                blitUI(Archive::Panel, 12, 9, 28, 27);
                drawTextRight(fb, formatCurrency(game->lotteryPool()), 20, 0xF0F0F0, 186, 30, true);
                // 闪灯 FLC#14 在 (8,8) 循环播放（09 §7.8）
                if (const FlcAnimation *fa = assets.flc(Archive::Panel, 14)) {
                    if (!fa->frames.empty()) {
                        const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 100;
                        const int f = (int)((lms / (Uint64)delay) % fa->frames.size());
                        fb.blit(fa->frames[(size_t)f], 8, 8);
                    }
                }
                const int lstage = game->lotteryIntroStage();
                const int lclose = game->lotteryClosing();
                if (lclose == 1) {
                    // 成交后女郎换成帧 2（眨眼版），画在 (154,-8)，不再叠加脸部补丁
                    blitUI(Archive::Panel, 12, 2, 154, -8);
                } else {
                    blitUI(Archive::Panel, 12, 1, 210, -5);
                    // M1.22 脸部补丁：眨眼（Panel#12 帧 3/4/3 @ (273,63)）与嘴型（帧 5/6 @ (273,105)），
                    // 由 100ms 定时器状态机 gLotFace 驱动（rich4_ui_letou.asm 0x42fa2f）
                    if (gLotFace.eyeFrame >= 0) blitUI(Archive::Panel, 12, gLotFace.eyeFrame, 273, 63);
                    if (gLotFace.mouthFrame >= 0) blitUI(Archive::Panel, 12, gLotFace.mouthFrame, 273, 105);
                }
                blitUI(Archive::Panel, 12, 8, 360, 20);
                // M2.46：原版选号窗口 fcn_0042f7fc 无 WM_MOUSEMOVE，无悬停高亮/悬停台词。
                std::string line;
                if (lclose == 1) line = "\u62DC\u62DC\uFF01\u795D\u60A8\u4E2D\u734E\uFF01";
                else if (lclose == 2) line = "\u592A\u53EF\u60DC\u4E86\uFF01\n\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF5E";
                else if (lclose == 3) line = "\u4E0B\u6B21\u518D\u4F86\u5427\uFF01";
                else if (lstage <= 0) line = "\u54C8\u56C9\uFF01\n\u4E00\u5238\u5728\u624B\uFF0C\n\u5E0C\u671B\u7121\u7AAE\uFF01";
                else if (lstage == 1) line = "\u53EA\u8981\u4E00\u5343\u5143\uFF0C\n\u5C31\u6709\u7372\u5F97\u5927\u734E\n\u7684\u6A5F\u6703\uFF01";
                else line = "\u8ACB\u5708\u9078\u60A8\u7684\n\u5E78\u904B\u865F\u78BC\u223C";
                drawTextBlock(fb, line, 20, 0x101010, 0, 498, 116, false);
            }

            // 商店（E=15，09-ui-layout.md §7.4）：Panel#10 卡片页 0 / 道具页 16
            if (game->shopOpen()) {
                const int page = game->shopPage();
                const int base = page * 16;
                // M1.07：滑入偏移（未滑动时均为 0）
                const int listShift = (int)std::lround(gShopSlide.listX) - 5;
                const int heldShift = (int)std::lround(gShopSlide.heldX) - 227;
                auto shadowRight = [&](const std::string &s, int px, int x, int y) {
                    drawTextRight(fb, s, px, 0x101010, x + 1, y + 1, true);
                    drawTextRight(fb, s, px, 0xF0F0F0, x, y, true);
                };
                auto shadowCentered = [&](const std::string &s, int px, int cx, int cy) {
                    drawTextCentered(fb, s, px, 0x101010, cx + 1, cy + 1, true, -1);
                    drawTextCentered(fb, s, px, 0xF0F0F0, cx, cy, true, -1);
                };
                blitUI(Archive::Panel, 10, base, 0, 0);
                // 店主 base+2；M1.17：告别阶段再叠加挥手手臂帧 base+3（锚点同为 (320,240)）
                blitAnchored(Archive::Panel, 10, base + 2, 320, 240);
                if (gShopByePending) blitAnchored(Archive::Panel, 10, base + 3, 320, 240);
                // M1.19：店主脸部补丁（眼睛/眼神与嘴，50ms 定时器步进；帧号为 Panel#10 绝对帧）
                if (gShopFaceEyeFrame >= 0)
                    blitUI(Archive::Panel, 10, gShopFaceEyeFrame, page == 0 ? 405 : 417, page == 0 ? 60 : 50);
                if (gShopFaceMouthFrame >= 0)
                    blitUI(Archive::Panel, 10, gShopFaceMouthFrame, page == 0 ? 405 : 417, page == 0 ? 91 : 89);
                blitUI(Archive::Panel, 10, base + 1, 5 + listShift, 10);
                if (page == 0) {
                    for (int r = 0; r < game->shopCardRows(); ++r) {
                        int id = game->shopCardId(r);
                        int cy = 93 + 24 * r;
                        if (yesNoHover == 1000 + r) fb.fillRectBlend(14 + listShift, 81 + 24 * r, 200, 24, 0x60FFE060u);
                        std::string price = "$" + std::to_string(cardPrice(id));
                        if (game->shopCardSold(r)) {
                            drawTextCentered(fb, kCardNames[id], 20, 0xa0a0a0, 95 + listShift, cy, true, -1);
                            drawTextRight(fb, price, 20, 0xa0a0a0, 199 + listShift, 85 + 24 * r, true);
                        } else {
                            shadowCentered(kCardNames[id], 20, 95 + listShift, cy);
                            shadowRight(price, 20, 199 + listShift, 85 + 24 * r);
                        }
                    }
                } else {
                    for (int r = 0; r < game->shopToolRows(); ++r) {
                        int id = game->shopToolId(r);
                        int cy = 102 + 48 * r;
                        if (yesNoHover == 1100 + r) fb.fillRectBlend(12 + listShift, 80 + 48 * r, 202, 46, 0x60FFE060u);
                        std::string price = "$" + std::to_string(toolPrice(id));
                        if (game->shopToolSold(r)) {
                            drawTextCentered(fb, kToolNames[id], 20, 0xa0a0a0, 95 + listShift, cy, true, -1);
                            drawTextRight(fb, price, 20, 0xa0a0a0, 199 + listShift, 94 + 48 * r, true);
                        } else {
                            shadowCentered(kToolNames[id], 20, 95 + listShift, cy);
                            shadowRight(price, 20, 199 + listShift, 94 + 48 * r);
                        }
                    }
                }
                // 玩家持有格 (227,293)：与卡片/道具面板相同的 5x3 布局
                if (page == 0) {
                    blitUI(Archive::Panel, 11, 0, 227 + heldShift, 293);
                    for (int s = 0; s < 15; ++s) {
                        int id = p.cards[s];
                        if (id < 1 || id > 30) continue;
                        int c = s % 5, r = s / 5;
                        if (yesNoHover == 1200 + s) fb.fillRectBlend(232 + 80 * c + heldShift, 298 + 56 * r, 80, 56, 0x60FFE060u);
                        const bool pressed = gShopPressCell == s;
                        if (pressed) {
                            fb.fillRect(232 + 80 * c + heldShift, 298 + 56 * r, 80, 1, argb(0x404040));
                            fb.fillRect(232 + 80 * c + heldShift, 298 + 56 * r, 1, 56, argb(0x404040));
                        }
                        shadowCentered(kCardNames[id], 20, 272 + 80 * c + heldShift + (pressed ? 1 : 0),
                                       326 + 56 * r + (pressed ? 1 : 0));
                    }
                } else {
                    blitUI(Archive::Panel, 11, 1, 227 + heldShift, 293);
                    int cell = 0;
                    for (int id = 1; id <= 13 && cell < 14; ++id) {
                        int cnt = p.tools[id];
                        if (cnt <= 0) continue;
                        int c = cell % 5, r = cell / 5;
                        if (yesNoHover == 1200 + cell) fb.fillRectBlend(232 + 80 * c + heldShift, 298 + 56 * r, 80, 56, 0x60FFE060u);
                        const bool pressed = gShopPressCell == cell;
                        if (pressed) {
                            fb.fillRect(232 + 80 * c + heldShift, 298 + 56 * r, 80, 1, argb(0x404040));
                            fb.fillRect(232 + 80 * c + heldShift, 298 + 56 * r, 1, 56, argb(0x404040));
                        }
                        blitAnchored(Archive::Panel, 11, id + 1, 256 + 80 * c + heldShift + (pressed ? 1 : 0),
                                     326 + 56 * r + (pressed ? 1 : 0));
                        shadowRight("\u00D7" + std::to_string(cnt), 20, 306 + 80 * c + heldShift + (pressed ? 1 : 0),
                                    316 + 56 * r + (pressed ? 1 : 0));
                        ++cell;
                    }
                }
                blitUI(Archive::Panel, 10, base + 13 + (gShopTabPress ? 1 : 0), 542, 13);
                blitUI(Archive::Panel, 10, 35 + (gShopExitPress ? 1 : 0), 556, 246);
                blitUI(Archive::Panel, 10, 37, 230, 246);
                shadowRight(std::to_string(p.points), 20, 310, 255);
                if (gShopByePending) {
                    // M1.17：告别气泡（#4 歡迎下次再來！/ #10 謝謝惠顧！）
                    blitUI(Archive::Panel, 10, 15, 120, 10);
                    drawTextBlock(fb, kShopByeText[page == 0 ? 0 : 1], 20, 0x101010, 0, 235, 119, false);
                } else if (gShopTalking) {
                    // M1.12 第 1 阶段：气泡显示店员招呼台词（卡片页 #0 / 道具页 #5；20px 黑字居中 (235,119)）
                    blitUI(Archive::Panel, 10, 15, 120, 10);
                    drawTextBlock(fb, kShopGreetText[page == 0 ? 0 : 1], 20, 0x101010, 0, 235, 119, false);
                } else if (game->messageLeft() > 0 && !game->message().empty()) {
                    blitUI(Archive::Panel, 10, 15, 120, 10);
                    drawTextBlock(fb, game->message(), 20, 0x101010, 0, 235, 119, false);
                }
            }

            // 银行 ATM (Panel#24) 与柜台 (Panel#23)
            if (asking && game->askKind() == Game::AskKind::BankAtm) {
                const int bx = 60, by = 71;
                blitUI(Archive::Panel, 24, 0, bx, by);
                int mode = game->bankMode();
                if (mode == 0) blitUI(Archive::Panel, 24, 1, bx + 57, by + 49);
                else blitUI(Archive::Panel, 24, 2, bx + 139, by + 49);
                // 金额大数字 18x32，右对齐末位 x=304，y=172
                char ds[24];
                int n = std::snprintf(ds, sizeof ds, "%lld", bankAmount);
                int sx = 304 - 18 * n;
                for (int i = 0; i < n; ++i) {
                    const Image *di = assets.frame(Archive::Panel, 24, 19 + (ds[i] - '0'));
                    if (di) fb.blit(*di, sx + 18 * i, 172);
                }
                // 进度条: 宽 = floor(amount/max*34)*6
                long long maxAmt = mode == 0 ? (long long)p.deposit : (long long)p.cash;
                if (maxAmt > 0 && bankAmount > 0) {
                    int seg = (int)std::floor((double)bankAmount / (double)maxAmt * 34.0);
                    int w = std::clamp(seg * 6, 0, 204);
                    const Image *bar = assets.frame(Archive::Panel, 24, 4);
                    if (bar && w > 0) fb.blitPart(*bar, 118, 210, 0, 0, w, bar->h);
                }
                // M2.20：原版暂停放款时在提款页叠禁止符与锚点帧（fcn_00436ef8 初始化）
                if (p.bankStopDays != 0) blitAnchored(Archive::Panel, 24, 29, 157, 141);
                // M2.20：按下高亮 frame(index+1) 画在命中矩形左上（tab0/1 与滑条不画高亮框）
                if (gAtmPressIdx >= 2 && gAtmPressIdx <= 17 && gAtmPressIdx != 3) {
                    const AtmRect &r = kAtmRects[gAtmPressIdx];
                    blitUI(Archive::Panel, 24, gAtmPressIdx + 1, r.x1, r.y1);
                }
            }
            // M2.89：原版贷款到期前 3 天提醒（fcn_0043695e / fcn_00436034）：
            // 银行大厅 Panel#23.0 + 心形对话框 Panel#23.21 @(240,80)，20px 黑字居中 (357,151)。
            if (game->loanReminderActive()) {
                blitUI(Archive::Panel, 23, 0, 0, 0);
                if (gBankEyeFrame >= 0) blitUI(Archive::Panel, 23, gBankEyeFrame, 140, 114);
                if (gBankMouthFrame >= 0) blitUI(Archive::Panel, 23, gBankMouthFrame, 140, 152);
                drawTextCentered(fb, "\u7533\u8ACB\u8CB8\u6B3E", 26, 0x101010, 345, 345);
                drawTextCentered(fb, "\u507F\u9084\u8CB8\u6B3E", 26, 0x101010, 530, 345);
                blitUI(Archive::Panel, 23, 21, 240, 80);
                int lp = game->loanReminderPlayer();
                if (lp < 0 || lp >= game->numPlayers()) lp = 0;
                const std::string name = kCharacterNames[game->player(lp).character];
                std::string line;
                if (game->loanReminderStage() == 0) line = name + "\u60A8\u597D";
                else if (game->loanReminderStage() == 1)
                    line = "\u60A8\u5411\u9280\u884C\u501F\u8CB8\u7684\n\u8CB8\u6B3E\u5373\u5C07\u5230\u671F\u3002";
                else
                    line = "\u8ACB\u4E0D\u8981\u5FD8\u8A18\u5594\uFF01";
                drawLinesCentered(fb, line, 20, 0x101010, 357, 151, 4, false);
            }
            if (asking && (game->askKind() == Game::AskKind::BankCounter ||
                           game->askKind() == Game::AskKind::BankChairman)) {
                const bool inRoom = game->askKind() == Game::AskKind::BankChairman;
                if (!inRoom) {
                    blitUI(Archive::Panel, 23, 0, 0, 0);
                    if (gBankEyeFrame >= 0) blitUI(Archive::Panel, 23, gBankEyeFrame, 140, 114);
                    if (gBankMouthFrame >= 0) blitUI(Archive::Panel, 23, gBankMouthFrame, 140, 152);
                    if (game->bankChairmanAvailable())
                        drawTextCentered(fb, "\u7279\u5225\u878D\u8CC7", 14, 0x808080, 492, 245);
                    else
                        // 百葉窗：原版以錨點 (62,198) 放在 (320,240)（fcn_00434186），換算左上 (258,42)
                        blitUI(Archive::Panel, 23, 1, 258, 42);
                    drawTextCentered(fb, "\u7533\u8ACB\u8CB8\u6B3E", 26, 0x101010, 345, 345);
                    drawTextCentered(fb, "\u507F\u9084\u8CB8\u6B3E", 26, 0x101010, 530, 345);
                    if (p.bankStopDays != 0) blitAnchored(Archive::Panel, 23, 23, 345, 345); // 禁止符號
                } else {
                    blitUI(Archive::Panel, 23, 2, 0, 0); // 董事長室
                    if (gChairEyeFrame >= 0) blitUI(Archive::Panel, 23, gChairEyeFrame, 496, 162);
                    if (gChairMouthFrame >= 0) blitUI(Archive::Panel, 23, gChairMouthFrame, 496, 197);
                    drawTextCentered(fb, "\u7279\u5225\u878D\u8CC7", 26, 0x101010, 443, 427);
                    blitUI(Archive::Panel, 23, 20, 10, 125); // 統計板
                    int finTotal = 0, finUsed = 0, finLeft = 0;
                    game->bankFinanceInfo(finTotal, finUsed, finLeft);
                    blitUI(Archive::Panel, 23, gChairPress == 1 ? 17 : 16, 11, 305);
                    blitUI(Archive::Panel, 23, gChairPress == 2 ? 17 : 16, 11, 362);
                    drawTextCentered(fb, "\u9031\u8F49\u73FE\u91D1", 20, 0xF0F0F0, 67, gChairPress == 1 ? 325 : 324);
                    drawTextCentered(fb, "\u6B78\u9084\u6B3E\u9805", 20, 0xF0F0F0, 67, gChairPress == 2 ? 383 : 382);
                    if (p.bankStopDays != 0) blitAnchored(Archive::Panel, 23, 23, 67, 324); // 禁止符號
                    blitUI(Archive::Panel, 23, gChairPress == 3 ? 19 : 18, 11, 419); // EXIT
                    const char *finLabels[3] = {"\u5BA2\u6236\u5B58\u6B3E\u7E3D\u984D",
                                                "\u76EE\u524D\u878D\u8CC7\u91D1\u984D",
                                                "\u5C1A\u53EF\u878D\u8CC7\u91D1\u984D"};
                    const int finVals[3] = {finTotal, finUsed, finLeft};
    for (int i = 0; i < 3; ++i) {
        drawTextCentered(fb, finLabels[i], 16, 0x202020, 78, 147 + 48 * i);
        drawTextRight(fb, formatCurrency(finVals[i]), 16, 0xF0F0F0, 128, 163 + 48 * i);
    }
    // 董事长台词框 Panel#23.22 @(214,50)，20px 黑字居中于 (339,95)（fcn_00434492）
    if (gChairSpeech) {
        blitUI(Archive::Panel, 23, 22, 214, 50);
        const char *lines[2] = {nullptr, nullptr};
        int n = 1;
        if (gChairSpeech == 1) {
            lines[0] = "董事長親自蒞臨"; lines[1] = "不知有何指教？"; n = 2;
        } else if (gChairSpeech == 2) {
            lines[0] = "請輸入您要"; lines[1] = "週轉的金額～"; n = 2;
        } else if (gChairSpeech == 3) {
            lines[0] = "請輸入您要"; lines[1] = "還款的金額～"; n = 2;
        } else if (gChairSpeech == 4) {
            lines[0] = "董事長您別開玩笑了～"; n = 1;
        } else if (gChairSpeech == 5) {
            lines[0] = "董事長慢走！"; n = 1;
        }
        const int y0 = 95 - (n - 1) * 10;
        for (int i = 0; i < n; ++i)
            if (lines[i]) drawTextCentered(fb, lines[i], 20, 0x101010, 339, y0 + i * 20);
    }
}
                // 账户卡（M3.29：原版大厅初始隐藏，仅贷款/还款提示时从 x=640 滑到 x=440）；董事长室窗口覆盖整屏，不画大厅侧栏（M1.20）
                const int cardX = 440 + gBankCardDx;
                if (!inRoom && (bankPrompt != 0 || gBankCardDx < 200)) {
                blitUI(Archive::Panel, 23, 15, cardX, 0);
                drawTextLeft(fb, kCharacterNames[p.character], 22, 0x101010, cardX + 82, 28);
                auto outline = [&](const std::string &s, int px, int x, int y) {
                    drawTextLeft(fb, s, px, 0x101010, x + 1, y + 1);
                    drawTextLeft(fb, s, px, 0xF0F0F0, x, y);
                };
                outline("\u73FE  \u91D1", 12, cardX + 10, 80);
                outline("\u5B58  \u6B3E", 12, cardX + 10, 145);
                outline("\u8CB8  \u6B3E", 12, cardX + 10, 208);
                drawTextRight(fb, formatCurrency(p.cash), 12, 0x101010, cardX + 180, 100);
                drawTextRight(fb, formatCurrency(p.deposit), 12, 0x101010, cardX + 180, 164);
                drawTextRight(fb, formatCurrency(p.loan), 12, 0x101010, cardX + 180, 228);
                drawCalendar(cardX - 440); // 原版：日历与账户卡一同滑入（09 §7.7）
                }
                // M2.35：原版櫃檯/董事長室無底部操作提示字；RICH4.EXE 無「左鍵/選擇業務/右鍵/右下」字串，
                // 大廳僅 Panel#23 画框、兩張桌面選項卡與 EXIT，故删除原重构版自创的提示行。
                if (bankPrompt != 0 && gBankCardDx == 0) {
                    drawNumKeypad(fb, assets); // M1.24：通用数量输入键盘（Panel#21/22）
                }
            }

            // 卡片面板（Panel#11.0 412x180，5x3 格，画在 (14,130)）
            if (game->cardPanelOpen()) {
                blitUI(Archive::Panel, 11, 0, 14, 130);
                for (int s = 0; s < 15; ++s) {
                    int id = p.cards[s];
                    if (id < 1 || id > 30) continue;
                    int c = s % 5, r = s / 5;
                    // M1.04：按下态（09 §7.2）——内容右下移 1px，格上/左边缘压暗 1px
                    const bool pressed = (gPanelPressKind == 1 && gPanelPressSlot == s);
                    const int ox = pressed ? 1 : 0, oy = pressed ? 1 : 0;
                    const std::string nm = kCardNames[id];
                    drawTextCentered(fb, nm, 20, 0x101010, 60 + 80 * c + ox, 164 + 56 * r + oy, true, -1);
                    drawTextCentered(fb, nm, 20, 0xF0F0F0, 59 + 80 * c + ox, 163 + 56 * r + oy, true, -1);
                    if (pressed) {
                        fb.fillRect(19 + 80 * c, 135 + 56 * r, 80, 1, argb(0x404040));
                        fb.fillRect(19 + 80 * c, 135 + 56 * r, 1, 56, argb(0x404040));
                    }
                }
            }
            // 道具面板（Panel#11.1 412x180，5x3 格，画在 (14,130)）
            if (game->toolPanelOpen()) {
                blitUI(Archive::Panel, 11, 1, 14, 130);
                int cell = 0;
                for (int id = 1; id <= 13 && cell < 14; ++id) {
                    int cnt = p.tools[id];
                    if (cnt <= 0) continue;
                    int c = cell % 5, r = cell / 5;
                    const bool pressed = (gPanelPressKind == 2 && gPanelPressSlot == cell);
                    const int ox = pressed ? 1 : 0, oy = pressed ? 1 : 0;
                    blitAnchored(Archive::Panel, 11, id + 1, 43 + 80 * c + ox, 163 + 56 * r + oy);
                    std::string num = "\u00D7" + std::to_string(cnt);
                    drawTextRight(fb, num, 20, 0x101010, 94 + 80 * c + ox, 154 + 56 * r + oy, true);
                    drawTextRight(fb, num, 20, 0xF0F0F0, 93 + 80 * c + ox, 153 + 56 * r + oy, true);
                    if (pressed) {
                        fb.fillRect(19 + 80 * c, 135 + 56 * r, 80, 1, argb(0x404040));
                        fb.fillRect(19 + 80 * c, 135 + 56 * r, 1, 56, argb(0x404040));
                    }
                    ++cell;
                }
                if (p.vehicle == 1 || p.vehicle == 2) {
                    // M1.10：第 14 格「下车」（09 §7.1/§7.3）——按下态内容右下移 1px，上/左边缘压暗
                    const bool pressed = (gPanelPressKind == 2 && gPanelPressSlot == 14);
                    blitUI(Archive::Panel, 11, 15, 339 + (pressed ? 1 : 0), 247 + (pressed ? 1 : 0));
                    if (pressed) {
                        fb.fillRect(339, 247, 80, 1, argb(0x404040));
                        fb.fillRect(339, 247, 1, 56, argb(0x404040));
                    }
                }
            }

            // 股市界面（Panel#75 股价表/持股表/公司资讯，本日休市）
            if (game->stockOpen()) {
                // 2026-12-27 用户反馈：原版股市背景是纯黑，Panel#75 本身是透明叠层。
                fb.fillRect(0, 0, kScreenW, kScreenH, argb(0x000000));
                const auto &stocks = game->stocks();
                const auto &comms = game->commercials();
                auto fmtPrice = [](double v, double ref) -> std::string {
                    char b[32];
                    if (ref < 15.0) std::snprintf(b, sizeof(b), "%.2f", v);
                    else if (ref < 150.0) std::snprintf(b, sizeof(b), "%.1f", v);
                    else std::snprintf(b, sizeof(b), "%.0f", v);
                    return b;
                };
                auto drawShadowCentered = [&](const std::string &s, int px, uint32_t rgb, int cx, int cy) {
                    drawTextCentered(fb, s, px, 0x101010, cx + 1, cy + 1, true);
                    drawTextCentered(fb, s, px, rgb, cx, cy, true);
                };
                auto drawShadowRight = [&](const std::string &s, int px, uint32_t rgb, int xr, int yTop) {
                    drawTextRight(fb, s, px, 0x101010, xr + 1, yTop + 1, true);
                    drawTextRight(fb, s, px, rgb, xr, yTop, true);
                };
                // 原版 align 6：x 为右缘、y 为垂直中心。
                auto drawShadowRightMid = [&](const std::string &s, int px, uint32_t rgb, int xr, int cy) {
                    const Image &t = textImage(s, px, rgb, true, 0);
                    drawShadowCentered(s, px, rgb, xr - (t.w - 4) / 2, cy);
                };
                if (game->stockClosedScreen()) {
                    // M2.68：原版 _rich4_ui_stock_entry 休市画面 = Panel#75 frame0 + 16px 表头 + 72px「本日休市」。
                    blitUI(Archive::Panel, 75, 0, 0, 0);
                    drawShadowCentered("\u6301\u6709\u80A1\u6578\u8868", 16, 0xF0F0F0, 70, 24);
                    drawShadowCentered("\u80A1\u7968\u540D\u7A31", 16, 0xF0F0F0, 76, 64);
                    drawShadowCentered("\u6210\u4EA4\u50F9", 16, 0xF0F0F0, 188, 64);
                    drawShadowCentered("\u6F32\u8DCC", 16, 0xF0F0F0, 280, 64);
                    drawShadowCentered("\u4EA4\u6613\u91CF", 16, 0xF0F0F0, 368, 64);
                    drawShadowCentered("\u6301\u6709\u80A1\u6578", 16, 0xF0F0F0, 468, 64);
                    drawShadowCentered("\u5E73\u5747\u6210\u672C", 16, 0xF0F0F0, 572, 64);
                    drawTextCentered(fb, "\u672C\u65E5\u4F11\u5E02", 72, 0x101010, 324, 244, true);
                    drawTextCentered(fb, "\u672C\u65E5\u4F11\u5E02", 72, 0xF0F0F0, 320, 240, true);
                } else if (game->stockView() == 2) {
                    int sel = game->stockSelected();
                    if (sel >= 0 && sel < (int)stocks.size()) {
                        int baseView = game->stockInfoFrom() == 1 ? 1 : 0;
                        blitUI(Archive::Panel, 75, baseView, 0, 0);
                        blitUI(Archive::Panel, 75, 2, 26, 52);
                        const Stock &st = stocks[(size_t)sel];
                        int ci = st.companyId;
                        const Commercial *c = (ci >= 1 && ci < (int)comms.size()) ? &comms[(size_t)ci] : nullptr;
                        drawShadowCentered(c ? big5ToUtf8(c->name) : std::string("\u975E\u4E0A\u5E02\u516C\u53F8"), 20, 0xF0F0F0, 320, 82);
                        // 09 §7.6：上市企业总部图——原版表 0x475530（8 张地图×12 类），15/24 依股票槽修正
                        if (c && c->category >= 1 && c->category <= 12) {
                            static const uint8_t kHqFrame[8][12] = {
                                {11, 0, 7, 5, 6, 9, 3, 0, 0, 4, 10, 0},
                                {11, 0, 7, 5, 6, 9, 3, 0, 0, 4, 10, 0},
                                {11, 0, 8, 5, 6, 9, 3, 0, 0, 4, 10, 0},
                                {11, 0, 7, 5, 6, 9, 3, 0, 0, 4, 10, 0},
                                {11, 0, 7, 12, 6, 9, 3, 0, 0, 4, 10, 0},
                                {11, 23, 7, 14, 6, 9, 3, 0, 0, 4, 10, 15},
                                {11, 0, 7, 13, 6, 9, 3, 0, 0, 4, 10, 0},
                                {11, 24, 7, 5, 6, 9, 3, 0, 0, 4, 10, 0},
                            };
                            int hq = kHqFrame[std::max(0, std::min(7, game->mapIndex()))][c->category - 1];
                            if (hq == 15) hq += (int)c->stockSlot - 3;
                            else if (hq == 24) hq += (int)c->stockSlot - 2;
                            if (hq >= 3 && hq <= 28) blitUI(Archive::Panel, 75, hq, 50, 107);
                        }
                        long long monthP = c ? (long long)c->raw28 : 0LL;
                        long long avgP = (c && game->stockMonthCount() > 0) ? (long long)c->raw2c / game->stockMonthCount() : 0LL;
                        // 09 §7.6：公司资讯框载入时写入的静态标签（原版 fcn_0042ae.. 初始化段）
                        drawShadowRightMid("\u672C\u6708\u76C8\u9918", 16, 0xF0F0F0, 212, 123);
                        drawShadowRightMid("\u5E73\u5747\u76C8\u9918", 16, 0xF0F0F0, 212, 162);
                        drawShadowRightMid("\u7D93 \u71DF \u8005", 16, 0xF0F0F0, 212, 203);
                        drawShadowRightMid("\u6210\u4EA4\u50F9", 16, 0xF0F0F0, 395, 123);
                        drawShadowRightMid("\u6F32  \u8DCC", 16, 0xF0F0F0, 395, 162);
                        drawShadowRightMid("\u9031\u5747\u50F9", 16, 0xF0F0F0, 395, 203);
                        drawShadowRightMid("\u4EA4\u6613\u91CF", 16, 0xF0F0F0, 531, 123);
                        drawShadowRightMid("\u6F32\u8DCC\u5E45", 16, 0xF0F0F0, 531, 162);
                        drawShadowRightMid("\u6708\u5747\u50F9", 16, 0xF0F0F0, 531, 203);
                        drawShadowRightMid("\u6B77\u53F2\u9AD8\u50F9", 16, 0xF0F0F0, 531, 243);
                        drawShadowRightMid("\u6B77\u53F2\u4F4E\u50F9", 16, 0xF0F0F0, 531, 283);
                        drawShadowCentered("\u534A\u5E74\u5167\u80A1\u50F9\u8D70\u52E2\u7DDA\u5716", 12, 0xF0F0F0, 236, 248);
                        drawShadowCentered("\u6301\u80A1\u6BD4\u4F8B", 12, 0xF0F0F0, 502, 318);
                        // 09 §7.6：所有数值与静态标签同为 align 6（右缘 x、垂直中心 y）。
                        drawShadowRightMid(formatNumber(monthP), 16, 0xF0F0F0, 309, 123);
                        drawShadowRightMid(formatNumber(avgP), 16, 0xF0F0F0, 309, 162);
                        std::string ctrl = "\u2014";
                        if (c && c->controller >= 1 && c->controller <= game->numPlayers())
                            ctrl = kCharacterNames[game->players()[c->controller - 1].character];
                        drawShadowCentered(ctrl, 16, 0xF0F0F0, 269, 203);
                        drawShadowRightMid(fmtPrice(st.price, st.price), 16, 0xF0F0F0, 453, 123);
                        double diff = st.price - st.prevClose;
                        std::string ds;
                        if (diff > 0) ds = "+";
                        ds += fmtPrice(diff, st.price);
                        drawShadowRightMid(ds, 16, 0xF0F0F0, 453, 162);
                        drawShadowRightMid(fmtPrice(game->stockAvgHistoryPublic(sel, 6), st.price), 16, 0xF0F0F0, 453, 203);
                        drawShadowRightMid(formatNumber(st.turnQuota), 16, 0xF0F0F0, 589, 123);
                        double pct = st.prevClose > 1e-9 ? diff * 100.0 / st.prevClose : 0.0;
                        char pb[32];
                        std::snprintf(pb, sizeof(pb), "%+.2f%%", pct);
                        drawShadowRightMid(pb, 16, 0xF0F0F0, 589, 162);
                        drawShadowRightMid(fmtPrice(game->stockAvgHistoryPublic(sel, 30), st.price), 16, 0xF0F0F0, 589, 203);
                        double hi = 0, lo = 0;
                        for (int k = 0; k < 144; ++k) {
                            double v = game->stockHistoryAt(sel, k);
                            if (v <= 0) continue;
                            if (hi == 0 || v > hi) hi = v;
                            if (lo == 0 || v < lo) lo = v;
                        }
                        drawShadowRightMid(fmtPrice(hi, st.price), 16, 0xF0F0F0, 589, 243);
                        drawShadowRightMid(fmtPrice(lo, st.price), 16, 0xF0F0F0, 589, 283);
                        if (hi > 0 && lo > 0) {
                            double mid = (hi + lo) / 2.0;
                            double kk = (hi - lo) / mid > 0.3 ? 109.0 / (hi - lo) : 109.0 / (0.6 * mid);
                            // 09 §7.6：最高/最低价 12px 标签，右缘 x=88，y=最高点-8 / 最低点+8
                            int hiY = (int)(324.0 - (hi - mid) * kk);
                            int loY = (int)(324.0 - (lo - mid) * kk);
                            drawShadowRight(fmtPrice(hi, st.price), 12, 0xF0F0F0, 88, hiY - 8);
                            drawShadowRight(fmtPrice(lo, st.price), 12, 0xF0F0F0, 88, loY + 8);
                            int prevX = -1, prevY = -1;
                            // 原版从环写指针处开始取 144 样本；缓冲尚未填满（该槽为 0）时从 0 开始。
                            int hc = game->stockHistoryCursor() & 143;
                            int hstart = game->stockHistoryAt(sel, hc) != 0 ? hc : 0;
                            for (int i = 0; i < 144; ++i) {
                                int v = game->stockHistoryAt(sel, (hstart + i) & 143);
                                // 09 §7.6：走势线遇到 0 样本即停止，不跳过后续样本
                                if (v <= 0) break;
                                int y = (int)(324.0 - (v - mid) * kk);
                                int x = 92 + 2 * i;
                                if (prevY >= 0) {
                                    // 原版 GDI CreatePen(PS_SOLID, 1, 0xFFFFFF)：1 像素白线
                                    int dx = x - prevX, dy = y - prevY;
                                    int steps = std::max(std::abs(dx), std::abs(dy));
                                    for (int k = 0; k <= steps; ++k) {
                                        int px = prevX + (steps > 0 ? (dx * k + (dx >= 0 ? steps / 2 : -steps / 2)) / steps : 0);
                                        int py = prevY + (steps > 0 ? (dy * k + (dy >= 0 ? steps / 2 : -steps / 2)) / steps : 0);
                                        fb.fillRect(px, py, 1, 1, argb(0xFFFFFF));
                                    }
                                }
                                prevX = x;
                                prevY = y;
                            }
                        }
                        // 09 §7.6：持股比例饼图——只区分自己（红 0xD00000）与他人（蓝 0x0000D0），
                        // 按当前玩家持股 / 10000 从 12 点方向顺时针绘制；底柱由下方椭圆向下偏移 7px 形成。
                        {
                            const double pi = 3.14159265358979323846;
                            double ratio = game->playerStock(game->current(), sel).shares / 10000.0;
                            ratio = std::max(0.0, std::min(1.0, ratio));
                            auto inEllipse = [](int xx, int yy, double cx, double cy, double rx, double ry) {
                                double nx = (xx - cx) / rx, ny = (yy - cy) / ry;
                                return nx * nx + ny * ny <= 1.0;
                            };
                            // 下椭圆（柱身）：他人/底色蓝
                            for (int yy = 343; yy <= 401; ++yy)
                                for (int xx = 414; xx <= 591; ++xx)
                                    if (inEllipse(xx, yy, 502.5, 372.0, 88.5, 29.0))
                                        fb.fillRect(xx, yy, 1, 1, argb(0x0000D0));
                            // 上椭圆：从 12 点方向顺时针扫过 ratio*360° 为自己（红），其余蓝
                            for (int yy = 336; yy <= 394; ++yy)
                                for (int xx = 414; xx <= 591; ++xx) {
                                    if (!inEllipse(xx, yy, 502.5, 365.0, 88.5, 29.0)) continue;
                                    double ang = std::atan2((double)yy - 365.0, (double)xx - 502.5);
                                    double rel = ang + pi / 2.0;
                                    if (rel < 0) rel += 2.0 * pi;
                                    bool mine = rel <= 2.0 * pi * ratio;
                                    fb.fillRect(xx, yy, 1, 1, mine ? argb(0xD00000) : argb(0x0000D0));
                                }
                            // 两侧黑边
                            fb.fillRect(414, 365, 1, 8, argb(0x000000));
                            fb.fillRect(590, 365, 1, 8, argb(0x000000));
                        }
                    }
                } else {
                    int view = game->stockView() == 1 ? 1 : 0;
                    blitUI(Archive::Panel, 75, view, 0, 0);
                    // 09 §7.6：按下時文字右移/下移 1 像素，按钮上边与左边压暗（同 §7.2）
                    auto stockBtnLabel = [&](int idx, const std::string &s, uint32_t col, int cx, int cy) {
                        const bool pressed = (gStockBtnPress == idx);
                        drawShadowCentered(s, 16, col, cx + (pressed ? 1 : 0), cy + (pressed ? 1 : 0));
                        if (pressed) {
                            const int *r = kStockBtnRect[idx];
                            fb.fillRect(r[0], r[1], r[2], 1, argb(0x90000000));
                            fb.fillRect(r[0], r[1], 1, r[3], argb(0x90000000));
                        }
                    };
                    stockBtnLabel(0, view == 0 ? "\u6301\u6709\u80A1\u6578\u8868" : "\u80A1  \u50F9  \u8868", 0xFFFFFF, 70, 24);
                    bool hasSel = game->stockSelected() >= 0;
                    uint32_t btnCol = hasSel ? 0xFFFFFF : 0xA0A0A0;
                    stockBtnLabel(1, "\u8CB7\u9032", btnCol, 163, 24);
                    stockBtnLabel(2, "\u8CE3\u51FA", btnCol, 237, 24);
                    stockBtnLabel(3, "\u4E0A\u5E02\u516C\u53F8\u8CC7\u8A0A", btnCol, 343, 24);
                    stockBtnLabel(4, "EXIT", 0xFFFFFF, 588, 24);
                    drawShadowRight(formatCurrency(game->players()[(size_t)game->current()].deposit), 16, 0xFFFFFF, 540, 16);
                    if (view == 0) {
                        drawShadowCentered("\u80A1\u7968\u540D\u7A31", 16, 0xFFFFFF, 76, 64);
                        drawShadowCentered("\u6210\u4EA4\u50F9", 16, 0xFFFFFF, 188, 64);
                        drawShadowCentered("\u6F32\u8DCC", 16, 0xFFFFFF, 280, 64);
                        drawShadowCentered("\u4EA4\u6613\u91CF", 16, 0xFFFFFF, 368, 64);
                        drawShadowCentered("\u6301\u6709\u80A1\u6578", 16, 0xFFFFFF, 468, 64);
                        drawShadowCentered("\u5E73\u5747\u6210\u672C", 16, 0xFFFFFF, 572, 64);
                    } else {
                        drawShadowCentered("\u80A1\u7968\u540D\u7A31", 16, 0xFFFFFF, 71, 64);
                        for (int pl = 0; pl < game->numPlayers(); ++pl)
                            drawShadowCentered(kCharacterNames[game->players()[pl].character], 16, 0xFFFFFF, 168 + 80 * pl, 64);
                        drawShadowCentered("\u4FDD\u7559\u80A1\u4EFD", 16, 0xFFFFFF, 492, 64);
                        drawShadowCentered("\u7D2F\u7A4D\u76C8\u9918", 16, 0xFFFFFF, 580, 64);
                    }
                    int sel = game->stockSelected();
                    for (int i = 0; i < (int)stocks.size() && i < 12; ++i) {
                        const Stock &st = stocks[(size_t)i];
                        int cy0 = 96 + 32 * i;
                        int ci = st.companyId;
                        const Commercial *c = (ci >= 1 && ci < (int)comms.size()) ? &comms[(size_t)ci] : nullptr;
                        uint32_t nameCol = c ? 0x00F0F0 : 0xFFFFFF;
                        drawShadowCentered(st.name, 16, nameCol, view == 0 ? 76 : 71, cy0);
                        if (view == 0) {
                            int status = game->stockStatus(i);
                            bool suspended = st.suspendDays > 0;
                            uint32_t pcol = status == 1 ? 0xFFFFFF : (status == 3 ? 0x101010 : (status == 0 ? 0xFF0000 : (status == 2 ? 0x00FF00 : 0xFFFFFF)));
                            if (status == 1) fb.fillRect(144, cy0 - 10, 89, 20, argb(0xD00000));
                            if (status == 3) fb.fillRect(144, cy0 - 10, 89, 20, argb(0x00D000));
                            if (!(status == 1 || status == 3)) drawShadowRight(fmtPrice(st.price, st.price), 16, pcol, 225, cy0 - 8);
                            else drawTextRight(fb, fmtPrice(st.price, st.price), 16, pcol, 225, cy0 - 10, true);
                            double diff = st.price - st.prevClose;
                            std::string ds;
                            if (diff > 0) ds = "+";
                            ds += fmtPrice(diff, st.price);
                            uint32_t dcol = diff > 1e-9 ? 0xFF0000 : (diff < -1e-9 ? 0x00FF00 : 0xFFFFFF);
                            if (!(status == 1 || status == 3)) drawShadowRight(ds, 16, dcol, 305, cy0 - 8);
                            else drawTextRight(fb, ds, 16, dcol, 305, cy0 - 10, true);
                            if (suspended) drawShadowCentered("\u66AB\u505C\u4EA4\u6613", 16, 0xFFFFFF, 368, cy0);
                            else drawShadowRight(formatNumber(st.turnQuota), 16, 0xFFFFFF, 401, cy0 - 8);
                            const PlayerStock &ps0 = game->playerStock(game->current(), i);
                            if (ps0.shares > 0) {
                                drawShadowRight(formatNumber(ps0.shares), 16, 0xFFFFFF, 504, cy0 - 8);
                                char cb[32];
                                std::snprintf(cb, sizeof(cb), "%.2f", ps0.avgCost);
                                drawShadowRight(cb, 16, 0xFFFFFF, 609, cy0 - 8);
                            }
                        } else {
                            for (int pl = 0; pl < game->numPlayers(); ++pl) {
                                const PlayerStock &ps2 = game->playerStock(pl, i);
                                int xr = 192 + 80 * pl;
                                if (ps2.shares > 0) {
                                    bool ctrl = c && c->controller == pl + 1;
                                    if (ctrl) fb.fillRect(xr - 56, cy0 - 10, 64, 20, argb(0x0000FF));
                                    if (ctrl) drawTextRight(fb, formatNumber(ps2.shares), 16, 0xF0F000, xr, cy0 - 10, true);
                                    else drawShadowRight(formatNumber(ps2.shares), 16, 0xFFFFFF, xr, cy0 - 8);
                                }
                            }
                            if (c) {
                                drawShadowRight(formatNumber(c->raw30), 16, 0xFFFFFF, 520, cy0 - 8);
                                // 原版“累積盈餘”列实际显示本月盈余（+0x28）
                                drawShadowRight(formatNumber(c->raw28), 16, 0xFFFFFF, 609, cy0 - 8);
                            }
                        }
                    }
                    if (sel >= 0 && sel < 12) {
                        int y = 80 + 32 * sel;
                        fb.fillRect(15, y, 610, 1, argb(0xFFFFFF));
                        fb.fillRect(15, y + 31, 610, 1, argb(0xFFFFFF));
                        fb.fillRect(15, y, 1, 32, argb(0xFFFFFF));
                        fb.fillRect(624, y, 1, 32, argb(0xFFFFFF));
                    }
                }
                // M1.25：股市买卖数量改用原版数量键盘（fcn_00453544，Panel#21/22），不再自绘输入框
            }
            // 上市公司分红表（Panel#76.0，每月 15 日）
            if (game->stockDividendScreen()) {
                const auto &stocks = game->stocks();
                const auto &comms = game->commercials();
                fb.fillRect(0, 0, 640, 480, argb(0x000000));
                blitUI(Archive::Panel, 76, 0, 24, 24);
                drawTextCentered(fb, "\u4E0A\u5E02\u516C\u53F8\u5206\u7D05", 28, 0x101010, 321, 50, true);
                drawTextCentered(fb, "\u4E0A\u5E02\u516C\u53F8\u5206\u7D05", 28, 0xF0F0F0, 320, 49, true);
                auto drawRightMid = [&](const std::string &s, int px, int xRight, int cy) {
                    const Image &t = textImage(s, px, 0x101010, true, 0);
                    drawTextCentered(fb, s, px, 0x101010, xRight - (t.w - 4) / 2, cy, true);
                };
                auto drawLeftMid = [&](const std::string &s, int px, int xLeft, int cy) {
                    const Image &t = textImage(s, px, 0x101010, true, 0);
                    drawTextCentered(fb, s, px, 0x101010, xLeft + (t.w - 4) / 2, cy, true);
                };
                // M3.24：原版表头静态标签（Panel#76.0 原点 (24,24)，12px 0x101010 粗体）
                drawRightMid("\u4EBA\u540D", 12, 128, 106); // align 6 @ (104,82)
                drawLeftMid("\u516C\u53F8", 12, 42, 118);   // align 5 @ (18,94)
                for (int pl = 0; pl < game->numPlayers(); ++pl) {
                    if (!game->players()[pl].active) continue;
                    drawTextCentered(fb, kCharacterNames[game->players()[pl].character], 16, 0x101010, 184 + 98 * pl, 112, true);
                }
                drawTextCentered(fb, "\u672C\u6708\u76C8\u9918", 16, 0x101010, 566, 112, true);
                int row = 0;
                int totals[4] = {0, 0, 0, 0};
                long long grand = 0;
                for (int s = 0; s < (int)stocks.size() && s < 12; ++s) {
                    int ci = stocks[(size_t)s].companyId;
                    if (ci <= 0 || ci >= (int)comms.size()) continue;
                    int y = 140 + 24 * row;
                    drawTextCentered(fb, big5ToUtf8(comms[(size_t)ci].name), 16, 0x101010, 86, y, true);
                    int coProfit = 0;
                    for (int pl = 0; pl < game->numPlayers(); ++pl) {
                        if (!game->players()[pl].active) continue;
                        int d = game->stockLastDiv(pl, s);
                        totals[pl] += d;
                        coProfit += d;
                        drawRightMid(formatNumber(d), 16, 222 + 98 * pl, y);
                    }
                    grand += coProfit;
                    drawRightMid(formatNumber(coProfit), 16, 596, y);
                    ++row;
                }
                for (int pl = 0; pl < game->numPlayers(); ++pl) {
                    if (!game->players()[pl].active) continue;
                    drawRightMid(formatNumber(totals[pl]), 16, 222 + 98 * pl, 428);
                }
                drawRightMid(formatNumber(grand), 16, 596, 428);
                // 合计行左侧标识「紅  利」：16px，align 2（中心框内 (62,404)）
                drawTextCentered(fb, "\u7D05  \u5229", 16, 0x101010, 86, 428, true);
            }
            // 拍卖窗口（拍賣卡 8 / 魔法屋 11 / 新闻 7）
            if (game->auctionOpen()) {
                // M1.67：拍卖画面改用原版 Panel#26 素材（rich4_ui_auction.asm
                // _rich4_ui_auction_entry / fcn_0043a2dd）：
                // 帧 0 房间底图 @(0,0)、帧 17 礼仪小姐 @(67,63)、帧 25 拍卖师 @(123,24)
                // （结束时换帧 24 落槌姿）；右侧 7 个按钮帧 3/5/7/9/11/13/15
                // 于 x=363、中心 y=133/181/229/277/325/373/421（0x475b84 表）。
                auto put26 = [&](int fr, int x, int y) {
                    if (const Image *img = assets.frame(Archive::Panel, 26, fr)) fb.blit(*img, x, y);
                };
                put26(0, 0, 0);
                put26(17, 67, 63);
                // M1.97：原版 [0x48c4b0] 只在狀態 9（stage==1 成交訊息）為 1 → 幀 21@(124,27)；
                // 其餘（競拍中／狀態 10 恭喜訊息／流拍）畫幀 25@(123,24)（原版不使用幀 24）
                if (gAuctionSpeakForced || auctionSpeakingNow(*game))
                    slotBlitAnchored(fb, assets, Archive::Panel, 26, 21, 124, 27);
                else
                    slotBlitAnchored(fb, assets, Archive::Panel, 26, 25, 123, 24);
                // M1.84：脸部补丁动画（原版 100ms 定时器绘制在底图之上）
                if (gAuctionFace.patchH >= 0) {
                    static const int hfr[3] = {18, 19, 18};
                    if (gAuctionFace.patchH < 3)
                        slotBlitAnchored(fb, assets, Archive::Panel, 26, hfr[gAuctionFace.patchH], 127, 90);
                    else
                        blitFrameSubAnchored(fb, assets, Archive::Panel, 26, 17, 127, 90, 61, 29, 16, 14);
                }
                if (gAuctionFace.patchA >= 0) {
                    static const int afr[3] = {26, 27, 26};
                    if (gAuctionFace.patchA < 3)
                        slotBlitAnchored(fb, assets, Archive::Panel, 26, afr[gAuctionFace.patchA], 163, 45);
                    else
                        blitFrameSubAnchored(fb, assets, Archive::Panel, 26, 25, 163, 45, 40, 21, 28, 15);
                }
                if (gAuctionFace.facePatch == 1)
                    slotBlitAnchored(fb, assets, Archive::Panel, 26, 28, 166, 60);
                else if (gAuctionFace.facePatch == 2)
                    slotBlitAnchored(fb, assets, Archive::Panel, 26, 29, 166, 60);
                else if (gAuctionFace.facePatch == 3)
                    slotBlitAnchored(fb, assets, Archive::Panel, 26, 22, 183, 65);
                else if (gAuctionFace.facePatch == 4)
                    slotBlitAnchored(fb, assets, Archive::Panel, 26, 23, 183, 65);
                // M1.68：物品展示图（原版 rich4_ui_auction.asm:2448-2675 帧公式）
                {
                    int fr = -1;
                    const int stage = gmap >= 4 ? 1 : 0;
                    const int mapIdx = gmap & 3;
                    if (game->auctionKind() == 0) {
                        const int idx = game->auctionRef() - 2000;
                        const auto &ls = game->lands();
                        if (idx >= 1 && idx < (int)ls.size()) {
                            const Land &L = ls[(size_t)idx];
                            if (L.level == 0)
                                fr = L.owner != 0 ? 0x5B + game->players()[(size_t)(L.owner - 1)].character : 0x5A;
                            else if (stage == 0)
                                fr = L.isChain ? 0x32 : 0x1D + mapIdx * 5 + (int)L.level;
                            else
                                fr = L.isChain ? 0x83 + mapIdx : 0x73 + mapIdx * 5 + (int)L.level;
                        }
                    } else {
                        const int idx = game->auctionRef() - 4000;
                        const auto &fs = game->facilities();
                        if (idx >= 1 && idx < (int)fs.size()) {
                            const Facility &F = fs[(size_t)idx];
                            if (F.level == 0)
                                fr = F.owner != 0 ? 0x68 + game->players()[(size_t)(F.owner - 1)].character : 0x67;
                            else if (stage == 0)
                                fr = F.type == 0 ? 0x33 : 0x33 + ((int)F.type - 1) * 5 + (int)F.level;
                            else if (F.type == 0)
                                fr = mapIdx == 0 ? 0x97 : 0x33;
                            else if (F.type == 3)
                                fr = (const int[4]){150, 183, 167, 62}[mapIdx]; // M1.73: loc_0043c07a → 0x475be2
                            else {
                                int eb = (int)F.type - 1;
                                if (eb == 3) eb = 2; // 研究所按 base 2（loc_0043c08d）
                                fr = (int)F.level + 5 * eb + (const int[4]){134, 167, 151, 51}[mapIdx];
                            }
                        }
                    }
                    if (fr >= 0) put26(fr, 232, 180);
                }
                drawTextLeft(fb, "\u6A19\u50F9\uFF1A", 18, 0xFFFFFF, 182, 242, true);
                drawTextRight(fb, formatNumber(game->auctionRunning() ? game->auctionPrice() : game->auctionStart()) + "\u5143",
                              18, 0xFFFFFF, 272, 262, true);
                // M1.68：右侧玩家行（原版 entry 2927-3060）：y = 80 + 120×行，现金/状态 + Panel#27/28 立绘
                // M1.86：立绘资源按原版 entry 78450：賣方(7)用 Panel#27+3×角色，其餘 Panel#28+3×角色；
                // 現行競拍者（auctionTurn）额外叠原版 fcn_0043a155 的剪影（Panel#26 帧 0x4e+角色）+ Panel#27+3×角色。
                {
                    for (int i = 0; i < game->numPlayers() && i < 4; ++i) {
                        const PlayerState &q = game->players()[(size_t)i];
                        if (!q.active) continue;
                        const int stt = game->auctionPlayerState(i);
                        if (stt < 0) continue; // 原版跳过 state==0 的行，但保留座位坐标
                        const int y = 80 + 120 * i;
                        const int ch = q.character;
                        const bool activeBidder = game->auctionRunning() && game->auctionTurn() == i;
                        // M1.94：原版 WM_TIMER 76238-76242（出價語音首拍）對發言座位呼叫
                        // fcn_0043a155(hwnd, seat, 0, flag=0) → 以 Panel#26 幀 0 還原剪影區域，
                        // 出價（speech=1）氣泡顯示期間該競拍者立繪被擦除；PASS/放棄不擦。
                        const bool bidSpeechErase = game->auctionSpeech() == 1 && game->auctionSpeechSlot() == i;
                        if (activeBidder) {
                            const Image *sim = assets.frame(Archive::Panel, 26, 0x4E + ch);
                            if (sim && !bidSpeechErase) fb.blit(*sim, 590, y);
                        }
                        if (stt == 0 || stt == 8) {
                            const Image &t = textImage(formatNumber(q.cash) + "\u5143", 18, 0xFFFFFF, true);
                            fb.blitBlend(t, 620 - (t.w - 2), y + 14 - t.h / 2);
                        } else {
                            // M1.75：原版状态文字表 0x475b34[1..7]（跳過/放棄 在原版没有对应文字）
                            const char *lab = stt == 1 ? "\u4F4F\u5BBF\u4E2D" : stt == 2 ? "\u6D88\u5931\u4E2D"
                                            : stt == 3 ? "\u5750\u7262\u4E2D" : stt == 4 ? "\u4F4F\u9662\u4E2D"
                                            : stt == 5 ? "\u51AC\u7720\u4E2D" : stt == 6 ? "\u5922\u904A\u4E2D" : "\u8CE3\u65B9";
                            if (stt == 1 && game->auctionPlayerPassed(i)) lab = "PASS";
                            drawTextCentered(fb, lab, 18, 0xFFFFFF, 590, y + 14, true);
                        }
                        // M1.87：得標者慶祝小像——原版 WM_TIMER 76532-76800 在結果顯示期間以
                        // Panel#29+3×角色的多幀立繪循環（每 100ms 一拍，最多 60 拍）；流標不播。
                        int res = ((stt == 7 || activeBidder) ? 27 : 28) + 3 * ch;
                        int fi = 0;
                        if (!game->auctionRunning() && game->auctionResult() == 1 && game->auctionWinner() == i) {
                            // M1.93：原版 WM_TIMER 76538-76665 以 100ms 拍計數（[0x48c4a4]>>16 - 1）：
                            // 第 0 拍顯示 Panel#27+3×角色 幀 0；第 1..59 拍以 (拍-1) mod 幀數 輪詢 Panel#29+3×角色。
                            const int ticks = game->auctionCelebTicks();
                            if (ticks >= 0) {
                                const int wres = (ticks == 0) ? (27 + 3 * ch) : (29 + 3 * ch);
                                int n = 0;
                                while (n < 16 && assets.frame(Archive::Panel, wres, n)) ++n;
                                if (n > 0) {
                                    res = wres;
                                    fi = (ticks == 0) ? 0 : (ticks - 1) % n;
                                }
                            }
                        }
                        const Image *pimg = assets.frame(Archive::Panel, res, fi);
                        const SpriteFrame *pfi = assets.frameInfo(Archive::Panel, res, fi);
                        if (pimg && pfi && !bidSpeechErase) fb.blit(*pimg, 590 - pfi->anchorX, y - pfi->anchorY);
                    }
                }
                if (!game->auctionRunning() && game->auctionResultStage() >= 1 && !game->auctionMessage().empty()) {
                    // M3.30：原版拍賣結果以對話框顯示（fcn_0044ec30(幀1, 410, 60, 0, 0, 0x101010, 0)
                    // + fcn_0044ecb6）：Panel#26 幀 1 錨點 (410,60)，20 px 0x101010 文字
                    // 居中於「幀左上 + 幀寬高/2」= (336+142/2, 1+113/2) = (407,57)。
                    slotBlitAnchored(fb, assets, Archive::Panel, 26, 1, 410, 60);
                    drawTextCentered(fb, game->auctionMessage(), 20, 0x101010, 407, 57, false);
                }
                if (game->auctionRunning()) {
                    int t = game->auctionTurn();
                    if (t >= 0 && t < game->numPlayers() && !game->players()[t].ai) {
                        const int cy[7] = {133, 181, 229, 277, 325, 373, 421};
                        for (int k = 0; k < 7; ++k) {
                            // M1.69：原版轮到人类时画高亮帧 4+2k（94×46，中心 406,cy[k]）；按下时改画常态帧 3+2k
                            const int fr = (gAuctionBtnDown == k) ? 3 + 2 * k : 4 + 2 * k;
                            const Image *img = assets.frame(Archive::Panel, 26, fr);
                            if (img) fb.blit(*img, 406 - img->w / 2, cy[k] - img->h / 2);
                        }
                    } else {
                        gAuctionBtnDown = -1;
                    }
                    // M1.83：竞拍者气泡（fcn_0043a2dd WM_TIMER loc_0043a6d5）：
                    // Panel#26 帧 1 锚点 (480, rowY−15)，文字 %d元 / ＰＡＳＳ / 放棄
                    if (game->auctionSpeech() != 0) {
                        // M1.83：原版 loc_0043a6d5 rowY = 0x50 + 0x78·([0x48c4a4]&3)，按座位号而非列表行
                        const int sl = game->auctionSpeechSlot();
                        const int rowY = (sl >= 0 && sl < 4) ? 80 + 120 * sl : -1;
                        if (rowY >= 0) {
                            const Image *bub = assets.frame(Archive::Panel, 26, 1);
                            const SpriteFrame *bfi = assets.frameInfo(Archive::Panel, 26, 1);
                            if (bub) fb.blit(*bub, bfi ? 480 - bfi->anchorX : 406, bfi ? rowY - 15 - bfi->anchorY : rowY - 74);
                            const int sp = game->auctionSpeech();
                            const std::string stxt = sp == 1 ? std::to_string(game->auctionSpeechPrice()) + "\u5143"
                                                    : sp == 2 ? "PASS"
                                                              : "\u653E\u68C4";
                            // M1.83：原版气泡文字用 fcn_0044f9d8(16, 0x101010, 0, 2, 0) 深色字，居中 (480, rowY−15)
                            drawTextCentered(fb, stxt, 16, 0x101010, 480, rowY - 15, false);
                        }
                    }
                } else {
                    gAuctionBtnDown = -1;
                    // M2.43：原版拍賣結果沒有自創「點擊或按任意鍵繼續」提示
                }
            }
        }
        // --- save/load panel (Data#520.0 LOAD 555x451 @(40,15) / Data#520.1 SAVE 555x381 @(40,48)) ---
        if (saveUiMode > 0) renderSaveLoadUi(fb, assets, saveUiMode, saveUiHover, saveSlots);
        // --- full-screen map (toolbar 地图, 09-ui-layout.md §7.9) ---
        if (mapUiOpen && game) drawFullMap(fb, assets, map, *game, gmap);
        // --- player info screen (toolbar 查询, 09-ui-layout.md §7.10) ---
        if (infoUi && infoUi->open && game) renderInfoUi(fb, assets, *game, *infoUi);
        // --- monthly bank settlement report (09-ui-layout.md §7.12) ---
        if (monthUi && monthUi->active) renderMonthReport(fb, assets, *monthUi);
        // --- autopilot AI settings (07 §3.1 / Panel#77) ---
        if (aiUi && aiUi->open && game) renderAiSetup(fb, assets, *game, *aiUi);
        // --- trade board (02 §11 / Panel#73) ---
        if (tradeUi && tradeUi->open && game) renderTradeUi(fb, assets, *game, *tradeUi);
        if (optionsUi && optionsUi->open) renderOptionsUi(fb, assets, *optionsUi, game);
        if (game && game->reactionActive()) renderReactionUi(fb, assets, *game, game->reaction());
    }
    if (game && game->lotteryDrawActive()) renderLotteryDraw(fb, assets, *game);
    // M1.05：卡片使用宣告画面（09 §7.2 / fcn_00441f73）——Data#517.5 锚点 (220,129)、
    // "使用%s" 16px 白字黑影居中 (220,129)、卡片大图 Data#(570+卡号) 顶左 (138,200)。
    if (gCardAnnounce && game && gCardAnnounceId >= 1 && gCardAnnounceId <= 30) {
        // M1.59：原版 fcn_00441f73 将宣告绘制区裁剪到 (0,40)-(440,480)，框顶 y28..39 不覆盖工具列
        const Rect kAnnClip{0, 40, 440, 480};
        const Image *boxImg = assets.frame(Archive::Data, 517, 5);
        const SpriteFrame *boxInfo = assets.frameInfo(Archive::Data, 517, 5);
        if (boxImg && boxInfo) fb.blit(*boxImg, 220 - boxInfo->anchorX, 129 - boxInfo->anchorY, kAnnClip);
        const std::string label = std::string("\u4F7F\u7528") + kCardNames[gCardAnnounceId];
        drawTextBlock(fb, label, 16, 0xF0F0F0, 0x101010, 220, 129, true);
        const Image *cardImg = assets.raw555(Archive::Data, 570 + gCardAnnounceId, 165, 256);
        if (cardImg) fb.blit(*cardImg, 138, 200, kAnnClip);
    }
    // M1.06：开局空降 FLC（11 §6.4 / fcn_00418c55）——Data#(559+角色) 叠在 (0,40)，无声。
    if (gStartDrop.active && game) {
        const FlcAnimation *fa = startDropAnim(assets, *game, gStartDrop.player);
        if (fa && !fa->frames.empty()) {
            const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 42;
            int fi = (int)(gStartDrop.time * 1000.0 / delay);
            fi = std::clamp(fi, 0, (int)fa->frames.size() - 1);
            fb.blit(fa->frames[(size_t)fi], 0, 40);
        }
    }
    // M1.11：电脑使用卡片/道具宣告（09 §7.2/§7.3）——Data#517.5 锚点 (220,129)、
    // "使用%s" 16px 白字黑影居中 (220,129)；卡片另画 Data#(570+卡号) 大图顶左 (138,200)。
    if (gAiAnnounce && game) {
        const Rect kAnnClip{0, 40, 440, 480};
        const Image *boxImg = assets.frame(Archive::Data, 517, 5);
        const SpriteFrame *boxInfo = assets.frameInfo(Archive::Data, 517, 5);
        if (boxImg && boxInfo) fb.blit(*boxImg, 220 - boxInfo->anchorX, 129 - boxInfo->anchorY, kAnnClip);
        const bool isCard = (gAiAnnounceKind == 1 && gAiAnnounceId >= 1 && gAiAnnounceId <= 30);
        const char *nm = isCard ? kCardNames[gAiAnnounceId]
                                : (gAiAnnounceKind == 2 && gAiAnnounceId >= 1 && gAiAnnounceId <= 13
                                       ? kToolNames[gAiAnnounceId]
                                       : "");
        const std::string label = std::string("\u4F7F\u7528") + nm;
        drawTextBlock(fb, label, 16, 0xF0F0F0, 0x101010, 220, 129, true);
        if (isCard) {
            if (const Image *cardImg = assets.raw555(Archive::Data, 570 + gAiAnnounceId, 165, 256))
                fb.blit(*cardImg, 138, 200, kAnnClip);
        }
    }
    // M2.50：被动卡宣告（fcn_00441f73）与普通消息框（fcn_00440cac）
    if (gPassiveAnnounce) {
        if (gPassiveAnnounceStyle == 1) {
            // M2.56：原版 fcn_00424502(msg,1) 交易消息框：Panel#73 frame5 @(227,196)，
            // 16px 深色文字居中于 (320, 240)，等待 1500ms。
            if (const Image *tradeBox = assets.frame(Archive::Panel, 73, 5))
                fb.blit(*tradeBox, 227, 196, Rect{0, 40, 640, 440});
            drawTextBlock(fb, gPassiveAnnounceText, 16, 0x101010, 0x101010, 320, 240, true);
        } else {
        // fcn_00441f73 卡片宣告占用左侧 440x480 区域；fcn_00440cac 普通消息框
        // 可被原版参数高位右移 100px（涨停/跌停提示），因此不截断右移到 x=540 的框。
        const Rect clip = gPassiveAnnounceCardId ? Rect{0, 40, 440, 480} : Rect{0, 40, 640, 440};
        const int cx = 220 + gPassiveAnnounceXOffset;
        const int cy = gPassiveAnnounceCardId ? 129 : 140;
        const Image *boxImg = assets.frame(Archive::Data, 517, 5);
        const SpriteFrame *boxInfo = assets.frameInfo(Archive::Data, 517, 5);
        if (boxImg && boxInfo) fb.blit(*boxImg, cx - boxInfo->anchorX, cy - boxInfo->anchorY, clip);
        drawTextBlock(fb, gPassiveAnnounceText, 16, 0xF0F0F0, 0x101010, cx, cy, true);
        if (gPassiveAnnounceCardId >= 1 && gPassiveAnnounceCardId <= 30) {
            if (const Image *cardImg = assets.raw555(Archive::Data, 570 + gPassiveAnnounceCardId, 165, 256))
                fb.blit(*cardImg, 138, 200, clip);
        }
        }
    }
    // M1.16：神明附身宣告（11 §3.2 / fcn_0040e2a2）——Data#540..551 FLC 于 (0,40) + 底部白字
    if (gGodFx.active) renderGodFx(fb, assets, gGodFx);
    // M1.25：股市买卖数量 / 一级市场认购张数的通用数量键盘（fcn_00453544，Panel#21/22）
    if (gKeypad.open && gKeypadPurpose != 0) drawNumKeypad(fb, assets);
    // M1.53：--map-info 无头钩子——在本帧命中表（gMapHits）重建后解析并打印
    if (gMapInfoPending && game) {
        gMapInfoPending = false;
        const int id = (gMapInfoPendingId >= 0) ? gMapInfoPendingId
                                                : mapInfoPickAt(gMapInfoPendingX, gMapInfoPendingY);
        gMapInfoPendingId = -1;
        const bool shown = mapInfoShowAt(*game, map, id, gMapInfoPendingX, gMapInfoPendingY);
        std::printf("map-info: x=%d y=%d id=%d show=%d frame=%d lines=%zu\n", gMapInfoPendingX,
                    gMapInfoPendingY, id, shown ? 1 : 0, gMapInfo.frame, gMapInfo.lines.size());
        for (const auto &ln : gMapInfo.lines) std::printf("map-info-line: %d %s\n", ln.dy, ln.text.c_str());
    }
    // M1.53：地图点选资讯框（Data#517 帧 0..3，fcn_00417559）
    renderMapInfo(fb, assets);
    // M2.61：原版新闻窗口 fcn_0044b6df——Panel#66.0 在 (0,0) 绘制 440x480，
    // 新闻图 Data#(441+idx) 388x251 贴在 (25,44)，分类标签 28px 在 (24,8) 左对齐。
    if (gNewsUi && gNewsUiIndex >= 0 && gNewsUiIndex < 36) {
        if (const Image *bg = assets.frame(Archive::Panel, 66, 0)) fb.blit(*bg, 0, 0);
        if (const Image *newsImg = assets.raw555(Archive::Data, 441 + gNewsUiIndex, 388, 251))
            fb.blit(*newsImg, 25, 44);
        const char *cat = kNewsCategoryNames[kNewsCategory[gNewsUiIndex]];
        fb.blitBlend(textImage(cat, 28, 0x101010, false, 0), 25, 9);
        fb.blitBlend(textImage(cat, 28, 0xF0F0F0, false, 0), 24, 8);
        if (!gNewsUiText.empty()) drawTextTopLeft(fb, gNewsUiText, 24, 0xF0F0F0, 0x101010, 24, 310);
    }
    // M2.65：命运全屏卡 Panel#66 第 1 帧 + Data 插图 + 正文（24,330）。
    if (gFateUi && gFateUiIndex >= 0) {
        if (const Image *bg = assets.frame(Archive::Panel, 66, 1)) fb.blit(*bg, 0, 0);
        if (gFateUiIllus >= 0) {
            if (const Image *img = assets.raw555(Archive::Data, gFateUiIllus, 388, 251)) fb.blit(*img, 25, 44);
        }
        drawTextTopLeft(fb, gFateUiText, 28, 0xF0F0F0, 0x101010, 24, 330);
    }
}

static void usage() {
    std::printf(
        "rich4 [options]\n"
        "  --game-dir <dir>    extracted assets root or legacy Rich4 folder (default: project assets)\n"
        "  --shot <out.png>    render one frame to PNG and exit\n"
        "  --rot <0..7>        initial board rotation\n"
        "  --zoom <z>          initial zoom (default 1.0 = original scale)\n"
        "  --proj-test         print projection-table samples and exit\n"
        "  --cam <x> <y>       initial camera world position\n"
        "  --gmap <0..7>       map group index (0-3 = Taiwan stage)\n"
        "  --ui <0|1>          draw placeholder HUD (default 1)\n"
        "  --follow <0|1>      camera follows the current player\n"
        "  --chars a,b,c,d     character ids 0..11 (default 4,9,3,0)\n"
        "  --sim <ticks>       advance the simulation before taking --shot\n"
        "  --auto <0|1>        let the computer play every player (demo mode)\n"
        "  --seed <n>          random seed\n"
        "  --msg <text>        show a message box with the given text (test)\n"
        "  --log               print the last 12 game log lines after --shot\n"
        "  --drive             during --sim, roll automatically for the human player\n"
        "  --answer <seq>     with --drive, auto-answer YES/NO, facility menu, or jiahuo pick index; join steps with ';' e.g. n;2\n"
        "  --test-facility     show the facility type menu immediately (UI test)\n"
        "  --event <n>         fire landing event n (1..16) for player 0 (test)\n"
"  --news <n>          apply news item n (0..35) for the current player (test)\n"
"  --news-ui <n>       show the news window for item n (0..35) in a screenshot (test)\n"
"  --fate-ui <t>       show the fate card for type t (0..36) in a screenshot (test)\n"
"  --news-resolve      run the original news draw selection and print its display event (test)\n"
        "  --voice-say <text>  post a message; leading #NNNN plays voice N (test)\n"
        "  --reaction-test <P:FACE[:TEXT]>  enqueue a character reaction bubble for a screenshot (test)\n"
        "  --company <ci>      run a company landing for player 0 (test)\n"
"  --company-set ci:C:cat:fee  override a company (C = controller 0..4, test)\n"
"  --magic <e>         drive: answer a magic-house choice with spell e (0..11, test)\n"
"  --debug-magic g:m   force a magic-house roll (test; m < 0 = normal AI/human choice)\n"
        "  --bank <script>     with --drive: ATM/counter actions, e.g. \"withdraw:5000;finish;leave\"\n"
        "  --cards <ids>       give cards (1..30, comma separated) to player 0 (test)\n"
        "  --open-cards        open the card panel for player 0 (test / screenshot)\n"
        "  --panel-press <slot>  force card-panel press state on a cell for screenshots (test)\n"
        "  --list-press <kind>:<slot>  force a press state (kind 3 birthday card / 4 steal card / 5 steal tool / 2:14 off-vehicle) (test)\n"
        "  --card-announce <slot>  start the card-use announcement screen (test/screenshot)\n"
        "  --card-announce-end     finish the announcement immediately and execute the card (test)\n"
"  --passive-announce-test <cardId>  force the passive-card announcement/message box (0=plain message, test)\n"
"  --trade-msg-test <1..4>  force the trade message box (fcn_00424502 flag=1, test)\n"
        "  --usecard <id>      use the first card with this id from player 0's hand (test)\n"
        "  --tools <ids>       give tools (1..13, comma separated) to player 0 (test)\n"
        "  --open-tools        open the tool panel for player 0 (test / screenshot)\n"
        "  --usetool <id>      use the first tool with this id from player 0 (test)\n"
        "  --load-usetool <id> use a tool after --load-test/--orig-load (test)\n"
        "  --snapshot-restore <slot> restore a time-machine snapshot after load (test)\n"
        "  --give-card P:CARD  give a card to player P (test)\n"
        "  --give-tool P:TOOL  give a tool to player P (test)\n"
"  --give-ins P:DAYS   add insurance days to player P (test)\n"
    "  --give-hotel P:DAYS put player P into a hotel for DAYS days (test)\n"
    "  --give-status P:KIND:DAYS set status days for player P (KIND 1 hotel 2 transit 3 prison 4 hospital 5 sleep 6 sleepwalk) (test)\n"
"  --give-points P:N   set player P's points (test)\n"
    "  --set-cash P:N      set player P's cash (test)\n"
"  --set-deposit P:N   set player P's deposit (test)\n"
"  --set-bank-reject N set current player's bankRejectDays (test)\n"
"  --set-bank-stop N   set current player's bankStopDays (test)\n"
        "  --set-sfin P:N      set player P's special finance balance (test)\n"
"  --set-vehicle P:N   set player P's vehicle (0 walk / 1 bike / 2 car) (test)\n"
"  --set-dice N        set current turn dice total (test, before --settle-fac)\n"
"  --admit-hospital P:DAYS  send player P to hospital (test)\n"
"  --admit-prison P:DAYS    send player P to prison (test)\n"
        "  --debug-bankrupt P       make player P bankrupt (test)\n"
        "  --stage-clear <ticks>    screenshot: force stage-clear screen at tick N (test)\n"
        "  --stage-hover <1..4>     with --stage-clear: hover row N (test)\n"
    "  --stage-pick <0..3>      with --stage-clear: select stage map N (test)\n"
    "  --map-cleared <csv>      set stage cleared flags 0..3 (test)\n"
    "  --end-test <code>        trigger end-flow classification for end code (test)\n"
    "  --end-ticks <N>          with --end-test: advance stage-clear screen N ticks (test)\n"
    "  --cutscene-test <all|stage:character|opening|opening:gmap>  headless cutscene decode test\n"
    "  --cutscene-frame <ms>    with --cutscene-test: write PNG of this time to --shot (test)\n"
    "  --cutscene-play <stage:character>  interactive: jump straight into ending cutscenes (test)\n"
        "  --god-fx <god>           screenshot: force god-attach announce FLC/text (test)\n"
        "  --god-fx-ms <ms>         with --god-fx: time offset in ms (default FLC end + 300)\n"
        "  --ai-shop P         run player P's AI shopping (test)\n"
        "  --dice <1..6>       with --drive: answer the remote-dice dialog\n"
        "  --shop <script>     with --drive: shop actions, e.g. \"card:0;tool:0;page:1;leave\"\n"
    "  --shop-at <ci>      open the shop on company ci's node for the current player (test)\n"
    "  --shop-slide <n>    screenshot: freeze shop slide-in at tick n (test)\n"
    "  --shop-press <cell> screenshot: force held-cell pressed state 0..14 (test)\n"
    "  --shop-bye          screenshot: force shop goodbye (wave frame + bubble) (test)\n"
    "  --shop-face <eye>:<mouth>  screenshot: force shop clerk face patch frames (-1 = none) (test)\n"
    "  --shop-face-run <n> screenshot: run clerk face state machine n steps (test)\n"
    "  --bank-face <n> screenshot: run bank clerk/chairman face state machine n steps (test)\n"
    "  --chair-press <1..3> screenshot: force chairman room button pressed state 1 週轉/2 歸還/3 EXIT (test)\n"
    "  --chair-say <1..5>  screenshot: force chairman speech box #0086/#0087/#0089/#0090/#0091 (test)\n"
    "  --chair-end 1       screenshot: finish current chairman speech and print bank prompt state (test)\n"
    "  --keypad-codes <c,..> screenshot: apply keypad codes 2..15 (3=Enter) in order and print state (test)\n"
    "  --keypad-press <code> screenshot: force keypad pressed key 2..15 (test)\n"
    "  --keypad-slider <dx> screenshot: move keypad slider to dx (relative to bar left) (test)\n"
    "  --keypad-drag <x,y;x,y> screenshot: simulate keypad slider drag motions and print hit/value (test)\n"
    "  --keypad-h screenshot: simulate keypad H key slider jump and print hit/value (test)\n"
        "  --keypad-keymap screenshot: print fcn_00452c02 WM_KEYDOWN keymap checks (test)\n"
        "  --atm-keymap screenshot: print fcn_00436ef8 WM_KEYDOWN keymap checks (test)\n"
        "  --ask-key-test      headless: print modal ask-kind keyboard ignore table (test)\n"
    "  --keypad-pos <x>:<y> screenshot: move keypad window to (x,y) clamped (test)\n"
        "  --bank-prompt <1..4> screenshot: open bank keypad prompt (1=loan 2=repay 3=advance 4=return) and print max (test)\n"
        "  --subscribe-ci <ci> screenshot/test: open 一级市场股份认购询问 for the current player (test)\n"
        "  --stock-keypad <slot>:<mode> screenshot/test: open stock market with quantity keypad on row slot (1=buy 2=sell)\n"
    "  --bank-at <ci>      walk to bank company ci's node and resolve it (test)\n"
        "  --bank-card-dx <0..200>  screenshot: bank account card slide offset (test)\n"
        "  --bank-input <n>    screenshot: prefill ATM input amount (test)\n"
        "  --atm-press <0..17> screenshot: force ATM button pressed frame (test)\n"
        "  --atm-script \"down:x,y;move:x,y;up\"  headless ATM click/drag script (test)\n"
        "  --bank-stop-days <n>  test: set bankStopDays before ATM screenshot/script\n"
        "  --fate <t>          force the next fate card to type t (0..36, test)\n"
        "  --obj <type:node>   place a map object (16 roadblock / 17 mine / 18 bomb) on a node (test)\n"
        "  --arrive P          run one-step arrival handling for player P on current node (test)\n"
        "  --pick <instance>   pick a target instance for the current pick tool/card (test)\n"
"  --pick-edge-test <x,y>:<ticks>[:rot[:camX[:camY]]]  headless edge-scroll test for map target picker\n"
    "  --cursor-test <x,y>:<shape>  headless std::mouse-cursor draw test (Data#0 frame shape at x,y)\n"
    "  --cursor-pick <x,y|auto>  headless: derive map-pick cursor shape for active pick at x,y or first candidate (test)\n"
    "  --cursor-window-test bank[:0|1]|lottery|keypad  headless: print window cursor shape for ATM/Lottery/keypad (test)\n"
    "  --cursor-stockcard-test <ms>  headless: print red/black-card stock-pick animated cursor shape (test)\n"
"  --jiahuo-test <2..4>  screenshot/test: demo the JiaHuo victim-row dialog with N candidate cells (Data#518 frame N-2)\n"
    "  --jiahuo-ask  screenshot/test: enter a real PassiveJiaHuoPick ask state (test)\n"
    "  --passive-info  print passive-card ask kind/text and player 0 cards (test)\n"
"  --jiahuo-click <x,y>  test: resolve a dialog-cell click through jiaHuoPickCellAt + chooseJiaHuoTarget\n"
"  --jiahuo-hover <x,y>  test: hover-highlight the dialog cell under X,Y in a real ask (shot)\n"
        "  --stand <node>      move player 0 to a board node (test)\n"
    "  --stand-p P:NODE    move player P to board node NODE (test)\n"
    "  --stand-ref P:REF   move player P to the node holding map reference REF (test)\n"
        "  --settle-land <L>   run a land settlement for player 0 on land L (test)\n"
        "  --settle-fac <F>    run a facility settlement for player 0 on facility F (test)\n"
        "  --own-land L:O[:lv] give land L to owner O (0 = bank) with level (test)\n"
        "  --own-fac F:O:lv:T  give facility F to owner O with level/type (test)\n"
        "  --own-shop C:O       set company C controller to owner O (test)\n"
        "  --stock-buy S:N     player 0 market-buys N shares of stock S (test)\n"
        "  --stock-sell S:N:M  player 0 sells N shares of stock S (mode 0 = to lottery pool)\n"
    "  --stock-commit S:MODE:N  open stock market, select S, enter N in buy/sell box, commit (test)\n"
        "  --stock-give P:S:N  give N shares of stock S to player P (test)\n"
        "  --stock-set S:price:prev:forced:suspend  override a stock (test)\n"
        "  --stock-daily       run one stock market daily update (test)\n"
        "  --stock-div         run stock dividends now (test)\n"
    "  --open-stock        open the stock market UI for player 0 (test / screenshot)\n"
    "  --stock-rightclick  simulate stock window right-click (test / screenshot)\n"
    "  --stock-card-close  with --usecard 24/25: right-click close holiday stock screen (test)\n"
        "  --stock-pick <slot> confirm a red/black card stock choice (test)\n"
        "  --stock-sel <slot>  select a stock row when opening the stock market (test)\n"
        "  --stock-view <0|1|2> stock market view: 0 prices / 1 holdings / 2 company info (test)\n"
        "  --auction <ref>     start an auction of land/facility instance ref, e.g. 2002 (test)\n"
"  --auction-click <x,y> click the original auction button column at (x,y) (test)\n"
        "  --auction-press <idx> force auction button press frame for screenshot (test)\n"
        "  --auction-skip-tick <tick> skip auction result speech at sim tick (test, repeatable)\n"
        "  --auction-rightclick  simulate auction window right-click (test)\n"
        "  --auction-rightclick-tick <tick> simulate auction right-click at sim tick (test)\n"
        "  --save-test <file>  save the current game state to file (test)\n"
"  --load-test <file>  load a saved state from file (test)\n"
"  --orig-save-info <file>  print original SAVE*.DAT header preview and exit (test)\n"
"  --orig-load <file>  load an original SAVE*.DAT (M1.40 read-only import)\n"
        "  --orig-export <file>  write the current game as an original SAVE*.DAT layout (M1.41 export, test)\n"
"  --save-ui <1|2>     open load (1) / save (2) panel for a screenshot\n"
        "  --map-ui            open the full-screen map for a screenshot\n"
"  --info-ui <player>  open the player info screen for a screenshot (toolbar 查询)\n"
  "  --loading-test <1>  render the original Data#601 loading screen to --shot (test)\n"
"  --opening-test <ms> render the original new-game opening at ms to --shot (test)\n"
"  --opening-skip-test <ms> simulate skipping the whole opening at ms (test)\n"
"  --fullscreen        start in borderless fullscreen (F11 / Alt+Enter toggles)\n"
        "  --month-report <step>  open the monthly bank report screen for a screenshot (beat index)\n"
        "  --month-face <ticks>   with --month-report: run lady face state machine N ticks (test)\n"
        "  --month-stats P:L:G:D  set a player's monthly loss/gain/bad-days for report tests\n"
        "  --ai-ui <player>    open the autopilot/AI settings panel for a screenshot\n"
        "  --ai-set P:ap:temp:card:tool:cash:stock  set a player's AI config (test, before sim)\n"
        "  --ai-down X,Y       with --ai-ui: press mouse down at screen X,Y (test)\n"
        "  --ai-move X         with --ai-ui: move mouse to X for slider drag (test)\n"
        "  --ai-up             with --ai-ui: release mouse (test)\n"
        "  --ai-click X,Y      with --ai-ui: down+up at screen X,Y (test, repeatable)\n"
        "  --ai-state          with --ai-ui: print AI panel draft and player config (test)\n"
        "  --trade-ui <n>        show the trade board (公布栏, M1.64 Panel#73 main board)\n"
        "  --trade-tab <player>  with --trade-ui: open the sell-list overlay (SALE area)\n"
        "  --trade-price <n>     with --trade-ui: open sell list + price-input dialog prefilled n\n"
"  --trade-hover-icon <p*7+s>  with --trade-ui: hover a posted listing cell\n"
  "  --trade-press x,y  with --trade-ui: mouse-down (SALE submenu/tab/sub-window button/cell) (test)\n"
  "  --trade-move x,y   with --trade-ui: mouse-move/hover (test; keeps a pending press)\n"
  "  --trade-click X,Y     with --trade-ui: release if a press is pending, else full click (test)\n"
        "  --trade-key <act>     with --trade-ui: dispatch hotkey action (25/26 estate paging) (test)\n"
        "  --trade-add P:K:I:PRICE[:SHARES]  list an item on a player's trade board (test)\n"
        "  --trade-buy B:S:SLOT  buy slot SLOT of seller S as buyer B (test)\n"
        "  --options-ui        open the system options panel (系統) for a screenshot\n"
        "  --options-date      with --options-ui: open the date dialog (Data#3.2)\n"
"  --options-hotkeys   with --options-ui: open the hotkey table (Data#3.1)\n"
        "  --hotkey-sel N      with --options-hotkeys: select hotkey entry N (listening)\n"
"  --hotkey-flash 0|1  with --options-hotkeys/--hotkey-sel: show the key cell flash phase\n"
    "  --hotkey-cell N     with --options-hotkeys: press/release key cell of entry N and report listening state\n"
    "  --hotkey-btn C      with --options-hotkeys: press/release button (0x64 reset / 0x65 cancel / 0x66 ok)\n"
    "  --hotkey-hold C     with --options-hotkeys: press state only (cell code 1..29 or button 0x64..0x66)\n"
"  --hotkey-press VK[,VK...]  with --options-hotkeys: feed virtual-key codes into the listening capture\n"
"  --hotkey-right 0|1  with --options-hotkeys: simulate a right click (cancel listening or close dialog)\n"
"  --options-mode N    with --options-ui: 0 title options, 1 in-game system menu\n"
        "  --options-click HZ  with --options-ui: headless press+release on hot zone HZ\n"
        "  --options-down HZ   with --options-ui: headless left-button down on hot zone HZ (test)\n"
        "  --options-up HZ     with --options-ui: headless left-button up on hot zone HZ (test)\n"
        "  --options-confirm 0|1  with --options-ui: answer the yes/no confirm (1=YES 0=NO)\n"
        "  --options-confirm-hover 0|1|2  with --options-ui: set yes/no hover (0 none,1 YES,2 NO) before confirm\n"
        "  --options-rclick    with --options-ui: headless right click (confirm=NO, etc.)\n"
        "  --hotkey-save-test I:VK[:MOD]  set/save/reload a hotkey entry and verify (test)\n"
        "  --hotkey-lookup VK[:MOD]  look up which action a key triggers in the loaded config (test)\n"
        "  --help-ui           open the help window (說明) for a screenshot\n"
        "  --date-down IDX     with --options-date: headless left-button down on date-dialog hot zone IDX (0..7)\n"
        "  --date-up           with --options-date: headless left-button up on the date dialog (test)\n"
        "  --date-day D        with --options-date: click day D in the calendar (test)\n"
        "  --date-right        with --options-date: cancel the date dialog with a right click (test)\n"
        "  --help-chapter N    help chapter index 0..7 (with --help-ui)\n"
        "  --help-sub N        help subtopic index within chapter (with --help-ui)\n"
    "  --help-page N       help text page index (with --help-ui)\n"
    "  --help-click X,Y    click help window at logical pos (down+up, test; repeatable)\n"
    "  --help-press X,Y    press help window at logical pos (down only, test; repeatable)\n"
        "  --cfg-file <path>   options config file (default rich4_saves\\RICH4.CFG, test)\n"
        "  --options-save-test S:A:M:X:F:V  set options and verify config save/load (test)\n"
        "  --view <0|1|2>      right-side view group: 0 calendar / 1 minimap / 2 combined\n"
        "  --calendar <0|1>    calendar sub page: 0 day view / 1 month view (screenshot/test)\n"
    "  --date <yyyy-mm-dd> set the game date (test)\n"
        "  --holiday-test      run today's holiday card effects immediately (test)\n"
        "  --next-day-test <n> advance the turn cycle n times (test)\n"
        "  --ticket P:N        give player P lottery ticket number N (+1000 pool, test)\n"
    "  --lottery-draw <stage>  force the lottery draw screen to stage 0..8 for a screenshot (test)\n"
    "  --lottery-click <x,y>  test: simulate left-button DOWN on the lottery ticket screen and print result\n"
        "  --lot-face <ticks>[:talk]  with the lottery ticket screen open: run the lady face state machine N ticks (100ms each) for the screenshot (test)\n"
"  --dice-hover <n>    shot mode: force remote-dice panel hover cell 0..5 (test)\n"
"  --dice-ui           test: open the remote-dice face chooser immediately (with --shot)\n"
"  --dice-click <x,y>  test: simulate a left click on the remote-dice face chooser\n"
        "  --hud-page <0..3>  shot mode: right big panel page (0 funds/1 estate/2 stocks/3 other; test)\n"
        "  --fest-flc <res>    overlay a festival FLC frame for a screenshot (Data#res)\n"
        "  --fest-flc-frame N  festival FLC frame index (with --fest-flc)\n"
        "  --map-look <x> <y>  look-elsewhere marker on the minimap at world point (x,y) (screenshot/test)\n"
        "  --map-rot-press <1|2>  minimap rotate button pressed frame for screenshot (test)\n"
        "  --map-rot-click <1|2>  simulate minimap rotate button press+release (test)\n"
        "  --map-info <x,y>    show map info box at logical screen point (test / screenshot)\n"
        "  --map-info-hide     dismiss an active map info box (test)\n"
        "  --map-info-id <n>   force map info object id for decode tests (test)\n"
        "  --speed <0|1|2>     game speed: 0 slow (120ms tick) / 1 medium (80ms) / 2 fast (40ms)\n"
        "  --info-page <0|1|2> info screen page: 0 assets / 1 properties / 2 stocks\n"
        "  --info-filter <0..4> info property filter: 0 all / 1..4 filter buttons\n"
        "  --info-scroll <n>   info screen initial property scroll row\n"
        "  --info-key <act>    info screen keyboard hotkey action probe (repeatable)\n"
        "  --save-ui-slot <n>  hover slot n in the save/load panel\n"
        "  --setup-ui <0|1|2>  interactive/screenshot new-game setup screen (2 = demo state)\n"
        "  --setup-pick <ch,..> headless setup demo: click characters in order (with --setup-ui 2)\n"
        "  --setup-auto <ticks> headless setup demo: OK auto-fill after N 100ms ticks (with --setup-ui 2)\n"
        "  --setup-trans <ticks> headless setup demo: run N 50ms transition ticks after auto-fill (with --setup-ui 2)\n"
        "  --skip-setup        interactive mode starts directly in the game (no setup screen)\n"
        "  --setup-test <spec> headless test of setup confirm logic (players=3;chars=4,9;pick=..;auto=22;trans=20;map=1;seed=7)\n"
        "  --title-newgame-test <0|1>  test title START(0)/NEW STAGE(1) -> setup -> new game path\n"
        "  --newgame           start with GameSettings (new-game rules parameters, see below)\n"
        "  --players <2..4>    number of players for --newgame (default 4)\n"
        "  --fund <0..5>       total fund index: 300000/200000/100000/50000/30000/10000 (default 1 = 200000)\n"
        "  --traffic <0|1|2>   starting transport: 0 walk / 1 moto / 2 car\n"
        "  --land-deadline <0..5> land rights: 0 unlimited / 1 2y / 2 1y / 3 6m / 4 3m / 5 1m\n"
        "  --time-limit <0..5> game time: 0 unlimited / 730 / 365 / 182 / 91 / 30 days\n"
        "  --win <0..5>        victory: 0 unlimited / 100x / 50x / 10x / 5x / 3x of total fund\n"
        "  --audio-test        decode all WAVs and play a few sounds/MIDI, then exit (test)\n"
        "  --mute              interactive mode without audio (test)\n"
        "  --minigame <6|7|8>  headless mini-game test/screenshot (with --shot)\n"
        "  --mini-event <6|7|8>  trigger a real mini-game event tile (human + animation on) and run it headless\n"
        "  --minigame-skip     skip the intro of the headless mini-game\n"
    "  --minigame-ticks N  run N logic ticks of the mini-game before the screenshot\n"
    "  --minigame-click \"t,x,y;...\"  headless mini-game clicks at tick t (x,y screen)\n"
        "  --minigame-cursor X,Y[:ms]  draw and report minigame software cursor shape at (X,Y) after screenshot setup\n"
        "  --slot-test G       headless slot-machine test/screenshot for god G (1/2/5/6) with --shot\n"
        "  --slot-frame N      displayed frame index for --slot-test (default 10)\n"
        "  --mouse-x N         simulated mouse x for the mini-game\n"
        "  --anim 0|1          animation process (real mini-games): default off for headless, on interactive\n"
        "  --go-pos x,y        debug/shot: GO button position (default 180,120)\n"
        "  --go-dice <n>       debug: current player's dice count (clamped 1..max)\n"
        "  --stop-days <n>     debug: current player's stop state (e.g. 128 = 停留卡)\n"
        "  --turtle-days <n>   debug: current player's turtle state\n"
        "  Space               roll the dice / start the current player's turn\n");
}

// M2.38：魔法屋与召唤死神共用 MIDI08 主题（12-audio §1.2：magic_house.asm:2269/2512）。
static bool askingUsesMagicMusic(const Game &game) {
    if (!game.asking()) return false;
    const Game::AskKind k = game.askKind();
    return k == Game::AskKind::MagicHouse || k == Game::AskKind::SurrenderDeathGod;
}

// M2.45：这些原版模态子窗口的窗口过程没有 WM_KEYDOWN（rich4_magic_house.asm /
// rich4_shop.asm:304-370 / rich4_ui_letou.asm / rich4_event_ui.asm fcn_0043fae4 /
// fcn_004402d7），主界面热键（Y/N 确认、视野切换等）不得透传。
static bool askKindIgnoresKeyboard(Game::AskKind k) {
    switch (k) {
    case Game::AskKind::Shop:
    case Game::AskKind::FacilityType:
    case Game::AskKind::Lottery:
    case Game::AskKind::Research:
    case Game::AskKind::SurrenderDeathGod:
    case Game::AskKind::MagicHouse:
    case Game::AskKind::Bail:
    case Game::AskKind::StealPick:
    case Game::AskKind::PassiveJiaHuoPick:
    case Game::AskKind::BirthdayCard:
    case Game::AskKind::DiceSelect:
        return true;
    default:
        return false;
    }
}

// 2026-12-27 用户反馈：F11 / Alt+Enter 在任何界面（标题、过场、游戏中）均可切换全屏。
static int fullscreenEventWatch(void *userdata, SDL_Event *event) {
    if (event->type != SDL_KEYDOWN || event->key.repeat) return 0;
    SDL_Window *window = static_cast<SDL_Window *>(userdata);
    if (!window) return 0;
    const SDL_Keycode sym = event->key.keysym.sym;
    const bool toggle = sym == SDLK_F11 ||
                        ((event->key.keysym.mod & KMOD_ALT) && (sym == SDLK_RETURN || sym == SDLK_KP_ENTER));
    if (!toggle) return 0;
    const Uint32 flags = SDL_GetWindowFlags(window);
    SDL_SetWindowFullscreen(window, (flags & SDL_WINDOW_FULLSCREEN_DESKTOP) ? 0 : SDL_WINDOW_FULLSCREEN_DESKTOP);
    return 0;
}

int wmain(int argc, wchar_t **wargv) {
    prepareConsoleWindow();
    // Wide arguments -> UTF-8 strings (Chinese paths survive regardless of code page).
    std::vector<std::string> argStore;
    argStore.reserve((size_t)argc);
    for (int i = 0; i < argc; ++i) argStore.push_back(wideToUtf8(wargv[i]));

    std::string gameDir = defaultAssetRoot();
    std::string shot;
    ViewState st;
    int gmap = 0;
    int setupGroup = 0; // 新游戏 setup 所属阶段（0 = 经典 4 图，4 = 超时空 4 图）；与已加载的 gmap 分离
    bool drawUI = true;
    bool haveCam = false;
    bool follow = false;
    bool followSet = false;
    int simTicks = 0;
    bool autoPlay = false;
    int humansArg = 1;        // M0.89 测试：前 N 名玩家为人类（默认 1）
    bool surrenderArg = false; // M0.89 测试：初始化后立即让当前人类投降
    bool sdInfoArg = false;    // M2.36 测试：打印死神召唤状态
    unsigned seed = 12345;
    int chars[4] = {4, 9, 3, 0};
    std::string msgText;
    bool printLog = false;
    bool drive = false;
    std::string answerArg;
    std::string bankArg;
    int magicArg = -1;
std::string debugMagicArg;
double magicTimelineArg = -1.0;
bool magicTimelineSkipArg = false;
int magicTimelineCastArg = -1;
    bool testFacilityMenu = false;
int eventArg = -1;
int newsArg = -1;
int newsStage1Arg = -1;
    int newsUiArg = -1;
    int fateUiArg = -1;
    bool newsResolveArg = false;
std::string voiceSayArg;
std::string reactionTestArg;
    int companyArg = -1;
    std::vector<std::string> companySetArgs;
    int custodyWho = -1, custodyDays = 5;
    bool custodyHospital = true;
    int pointsArg = -1;
    int bailUiArg = -1; // M2.70 测试：探视画面状态截图（0欢迎/1点数不足/2选中/3结束台词1/4结束台词2/5悬停YES）
    std::vector<std::string> bailClickArgs; // M2.70 测试：--bail-click x,y 无头模拟探视鼠标点击（可多次）
    int bailTickArg = 0; // M2.70 测试：--bail-tick N 无头推进探视完成台词 N 帧
    int dayArg = -1;
    std::string dateArg;
    bool holidayTestArg = false; // M2.72 测试：直接执行一次当日节日效果
    int nextDayArg = 0; // 测试：推进 n 个 turn（多人时回绕才会换日）
    std::vector<std::string> ticketArgs;
    int lotteryDrawArg = -1;
    std::string lotteryClickArg; // M2.46 测试：--lottery-click x,y 无头模拟乐透选号左键按下
    int lotFaceArg = -1, lotFaceTalkArg = 0; // M1.22 测试：--lot-face <ticks>[:talk] 运行乐透选号女郎脸部状态机 N 拍后截图
    int hudPageArg = -1;
int dbgLoan = -1, dbgDue = 0;
int dbgBankReject = -1, dbgBankStop = -1;
    std::string cardsArg;
    bool openCards = false;
    int panelPressArg = -1;
    int listPressKindArg = -1, listPressSlotArg = -1; // M1.10 测试：强制生日/抢夺选卡窗口或下車格按下态
int cardAnnounceArg = -1; // --card-announce <slot>: 直接进入卡片使用宣告画面（截图/测试）
bool cardAnnounceEndArg = false; // --card-announce-end: 宣告立即结束并执行卡片函数（配合 --card-announce）
int passiveAnnounceTestArg = -1; // --passive-announce-test <cardId>: 直接显示被动卡宣告框（0=普通消息框，测试）
int godMsgTestArg = -1;          // M2.57 测试：初始化后对当前玩家执行神明附身消息
int tradeMsgTestArg = -1; // --trade-msg-test <1..4>: 直接显示交易消息框（fcn_00424502, style=1, 测试）
bool dropAnimArg = false; // M1.06：无头/参数启用开局空降演出
bool reactionPeekArg = false; // M2.51 测试：用卡后查看下一条动作台词
int dropFrameArg = -1; // M1.06 测试：强制当前（或 --drop-player）玩家空降第 N 帧截图
int dropPlayerArg = 0; // M1.06 测试：--drop-frame 的玩家编号
int shopSlideArg = -1; // M1.07 测试：--shop-slide <ticks> 冻结商店滑入动画第 N 个 tick
bool shopTalkArg = false; // M1.12 测试：--shop-talk 冻结商店第 1 阶段「说话」
int shopPressArg = -1; // M1.07 测试：--shop-press <cell> 强制持有格按下态截图
bool shopByeArg = false; // M1.17 测试：--shop-bye 强制 EXIT 挥手告别阶段截图
int shopFaceEyeArg = -1; // M1.19 测试：--shop-face <eye>:<mouth> 强制脸部补丁帧截图（-1 无）
int shopFaceMouthArg = -1;
int shopFaceRunArg = -1; // M1.19 测试：--shop-face-run <steps> 运行脸部状态机 N 步后截图
int bankFaceArg = -1;    // M1.20 测试：--bank-face <steps> 运行银行柜台/董事长脸部状态机 N 步后截图
int chairPressArg = -1;  // M1.23 测试：--chair-press <1..3> 强制董事长室按钮按下态截图
int chairSayArg = -1;    // M1.23 测试：--chair-say <1..5> 强制董事长室台词框截图
int chairEndArg = 0;     // M1.23 测试：--chair-end <0|1> 结束台词并打印状态
int bankPromptArg = 0;   // M1.24 测试：--bank-prompt <1..4> 直接打开银行数量键盘（1=貸款 2=還款 3=週轉 4=歸還）
std::vector<std::pair<int, int>> bankLobbyClickArgs; // M3.18 测试：--bank-lobby-click x,y（可多次）模拟大厅松开点击
std::string keypadCodesArg; // M1.24 测试：--keypad-codes <c1,c2,...> 依次执行键盘码（2..15，3=Enter）并打印状态
int keypadPressArg = -1;    // M1.24 测试：--keypad-press <2..15> 强制键盘按下键截图
int keypadSliderArg = -1;   // M1.24 测试：--keypad-slider <dx> 把滑条移到 dx（相对条左）
std::string keypadDragArg;  // M2.23 测试：--keypad-drag <x,y;x,y> 模拟滑条拖动移动点
bool keypadHArg = false;    // M2.23 测试：--keypad-h 模拟 H 键滑条定位
bool keypadKeymapArg = false; // M2.24 测试：--keypad-keymap 打印原版键盘码映射结果
bool atmKeymapArg = false; // M2.27 测试：--atm-keymap 打印 fcn_00436ef8 键盘映射结果
bool askKeyTestArg = false; // M2.45 测试：--ask-key-test 打印模态询问窗键盘忽略表
int keypadPosArgX = -1, keypadPosArgY = -1; // M1.24 测试：--keypad-pos <x>:<y> 移动键盘窗口（夹紧）
int aiAnnounceKindArg = -1, aiAnnounceIdArg = 0; // M1.11 测试：--ai-announce <kind>:<id> 强制电脑宣告画面截图
int diceHoverArg = -1; // M1.09 测试：--dice-hover <cell> 强制遙控骰子面板悬停格 0..5 截图
std::string diceClickArg; // M2.44 测试：--dice-click x,y 无头模拟遙控骰子左键按下
    int facHoverArg = -1;  // M2.11 测试：--fac-hover <0..4> 强制设施类别选单悬停格截图
    bool diceUiArg = false; // M1.09 测试：--dice-ui 直接打开遙控骰子选择界面
    int useCardId = 0;
    std::string toolsArg;
    bool openTools = false;
    int useToolIdArg = 0;
    int loadUseToolIdArg = 0;
    int snapshotRestoreArg = -1;
    int diceArg = 0;
    int giveGodArg = 0;
    int giveGodLateArg = 0;
    std::string shopArg;
    int shopAtArg = 0;
int bankAtArg = 0;
bool bankPassTestArg = false;
    int bankCardDxArg = -1;
    long long bankInputArg = -1;
    int atmPressArg = -1;
    std::string atmScriptArg;
    int bankStopDaysArg = -1;
    int fateArg = -1;
    std::string objArg;
    int pickArg = 0;
    bool cancelPickArg = false;
std::string pickEdgeTestArg; // M1.55: --pick-edge-test
// M1.56: --cursor-test (headless software cursor draw test)
    int standArg = 0;
    std::string standPArg; // M0.97 test hook: --stand-p P:NODE
    std::string standRefArg; // M0.97 test hook: --stand-ref P:REF
    int arriveArg = -1; // M2.69 test hook: --arrive P
    int arrivePassArg = -1; // M2.87 test hook: --arrive-pass P
    int settleLandArg = -1, settleFacArg = -1, standLandArg = 0;
    int researchInfoArg = -1; // M2.09 测试：打印研究所设施研发状态
    int researchTicksArg = 0; // M2.09 测试：手动触发研发倒计时次数
    std::vector<std::string> ownLandArgs, ownFacArgs, ownShopArgs;
    std::vector<std::string> researchSeedArgs; // M2.09 测试：--research-seed F:ITEM:TURNS
    std::string giveCardArg, giveToolArg, giveInsArg, giveHotelArg, givePointsArg;
    std::vector<std::string> giveStatusArgs;
    std::string setCashArg, setDepositArg, setSfinArg;
    std::string setVehicleArg, setDiceArg, admitHospitalArg, admitPrisonArg, debugBankruptArg;
    std::string goPosArg, goDiceArg, stopDaysArg, turtleDaysArg; // M1.14 测试钩子
    int failAnswerArg = -1; // M1.13 测试：失败流程「PLAY AGAIN?」自动回答（1 再来一局 / 0 超时回主画面）
    bool failDialogArg = false; // M1.13 测试：截屏强制显示 PLAY AGAIN? 对话框
    int stageClearArg = -1; // M1.15 测试：强制过关画面停在第 N 个 tick（--stage-clear）
    int stageHoverArg = 0;  // M1.15 测试：过关画面悬停行 1..4
    int stagePickArg = -1;  // M1.15 测试：过关画面选定阶段内地图 0..3（显示对勾）
    std::string mapClearedArg; // M1.45 测试：--map-cleared 0,1 本阶段通关标记
    int endTestArg = -1;       // M1.45 测试：--end-test <code> 结束流程分类
    std::string cutsceneTestArg; // --cutscene-test <all|stage:character>: 结局过场解码测试
    std::string cutscenePlayArg; // --cutscene-play <stage:character>: 交互模式直接播放结局过场（测试）
    int cutsceneFrameArg = -1;   // --cutscene-frame <ms>: 配合 --cutscene-test 输出某一时刻的 PNG
    int endTicksArg = 0;       // M1.45 测试：--end-ticks <N> 过关画面推进 tick
    int godFxArg = -1;      // M1.16 测试：强制神明附身宣告（--god-fx <god>）
    int godFxMsArg = -1;    // M1.16 测试：宣告时间偏移毫秒（--god-fx-ms）
    int aiShopArg = -1;
    int bombArg = -1;
    int pickArg2 = 0;
    bool snapArg = false;
    std::string stockBuyArg, stockSellArg, stockSetArg, stockCommitArg;
    std::string stockKeypadArg; // M1.25 测试：--stock-keypad <slot>:<mode> 打开股市数量键盘
    int subscribeCiArg = -1;    // M1.25 测试：--subscribe-ci <ci> 强制一级市场认购询问
    std::vector<std::string> stockGiveArgs;
    int stockDailyArg = 0;
    bool stockDivArg = false;
    bool openStockArg = false;
    int stockUiBuyArg = -2, stockUiSellArg = -2, stockMsgTestArg = -1;
    int aiStockSellTestArg = -2; // M2.55 股市按钮/消息框/AI 公告测试
    int aiStockBuyTestArg = -2;  // M2.97 人类玩家不应被 AI 自动买入股票
    bool stockRightClickArg = false; // M2.28 测试：模拟股市窗口右键（无头模式）
    bool stockCardCloseArg = false; // M2.68 测试：用股卡打开休市画面后右键关闭
    int stockSelArg = -1, stockViewArg = -1;
    int stockPickArg = -1;
    int stockBtnPressArg = -1; // M0.99 测试：强制股市按钮按下态截屏（0..4）
    int auctionArg = 0;
    std::string auctionClickArg; // M1.67 测试：在拍卖画面左键点击 (x,y)
    int auctionPressArg = -1; // M1.69 测试：拍卖按钮按下态索引（0..6）
    bool auctionRightClickArg = false; // M2.29 测试：模拟拍卖窗口右键（无头模式）
    std::vector<int> auctionSkipTicks; // M1.90 测试：在模拟 tick 跳过拍卖结果语音
    std::vector<int> auctionRightClickTicks; // M2.29 测试：在模拟 tick 注入拍卖右键
    int saveUiArg = 0, saveUiSlotArg = -1;
    std::string origLoadArg, origSaveInfoArg, origExportArg; // M1.40/M1.41 原版 SAVE*.DAT 测试
    bool mapUiArg = false;
    int infoUiArg = 0, infoPageArg = 0, infoFilterArg = 0, infoPressArg = -1, infoScrollArg = 0;
int loadingTestArg = 0; // M3.04 测试：无头直接渲染原版加载画面
int openingTestArg = -1; // M3.14 测试：无头直接渲染原版开局动画指定毫秒
int openingSkipTestArg = -1; // M3.15 测试：在指定毫秒模拟跳过整段开局动画
bool fullscreenArg = false; // 2026-12-27 用户反馈：启动即全屏（F11 / Alt+Enter 随时切换）
    std::vector<int> infoKeyArgs;
    int monthUiArg = -1;
    int monthFaceArg = -1; // M1.21 测试：--month-face <ticks> 运行月结小姐脸部状态机 N 拍（100ms/拍）后截图
    std::vector<std::string> monthStatsArgs;
    int aiUiArg = -1;
    std::vector<std::pair<int, int>> aiDownArgs, aiClickArgs;
    std::vector<int> aiMoveArgs;
    bool aiUpArg = false, aiStateArg = false;
int tradeUiArg = -1, tradeTabArg = -1, tradePriceArg = -1, tradeHoverArg = -1;
std::vector<int> tradeKeyArgs;
bool optionsUiArg = false;
bool optionsDateArg = false;
bool optionsHkArg = false;
int optionsModeArg = -1;
int optionsClickArg = -1;
int optionsDownArg = -1;
int optionsUpArg = -1;
int optionsConfirmArg = -1;
int optionsConfirmHoverArg = -1;
bool optionsRClickArg = false;
int dateDownArg = -1;
bool dateUpArg = false;
int dateDayArg = -1;
bool dateRightArg = false;
int hotkeySelArg = -1;
int hotkeyFlashArg = -1;
int hotkeyCellArg = -1;
    int hotkeyBtnArg = -1;
    int hotkeyHoldArg = -1;
    std::string hotkeyPressArg;
    int hotkeyRightArg = 0;
    std::string hotkeySaveTestArg, hotkeyLookupArg;
    bool helpUiArg = false;
    int helpChapterArg = 0, helpSubArg = 0, helpPageArg = 0;
    std::vector<std::string> helpClickArgs, helpPressArgs;
    int festFlcArg = 0, festFlcFrameArg = 0;
int panelFlcArg = 0, panelFlcFrameArg = 0;
int magicIntroArg = -1, magicPickArg = -1, magicCastMsArg = -1;
    std::string optionsSaveTestArg;
    std::vector<std::string> aiSetArgs;
    std::vector<std::string> tradeAddArgs;
    std::vector<std::string> tradeBuyArgs;
std::vector<std::string> tradeClickArgs;
std::vector<std::string> tradePressArgs;
std::vector<std::pair<char, std::string>> tradeEventArgs; // M1.78：按命令行顺序记录 P=按下 C=点击/松开 M=移动
    std::string saveTestArg, loadTestArg;
    bool newGameArg = false;
    int numPlayersArg = 4;
    int fundArg = 1, trafficArg = 0, landDeadlineArg = 0, timeLimitArg = 0, winArg = 0;
    int setupUiArg = -1; // --setup-ui: -1 auto, 0 off, 1 on
    int setupHoverHitArg = -1;  // M1.26: --setup-hover-hit <0..12> demo hover
    int setupPressArg = -1;     // M1.26: --setup-press <1..8> demo pressed frame
    int setupDropArg = -1;      // M1.26: --setup-drop <0..5> demo open dropdown
    int setupDropHoverArg = -1; // M1.26: --setup-drop-hover <0..5> demo dropdown highlight
    int setupAutoArg = -1;      // M1.27: --setup-auto <ticks> 演示 OK 后自动补位（100ms tick 数）
    int setupTransArg = -1;     // M1.28: --setup-trans <ticks> 演示 OK 后 50ms 过渡（在自动补位完成后）
    std::string setupPickArg;   // M1.27: --setup-pick <ch,ch,...> 演示角色选择/取消
    int titleArg = 0; // M1.18: --title 强制无头标题画面截图
    int titleHoverArg = -1; // --title-hover <0..4> 标题按钮悬停截图
    bool skipSetupArg = false;
    bool audioTestArg = false, muteArg = false;
    std::string setupTestArg;
    int titleNewGameTestArg = -1;
    int newGamePlayArg = -1; // --newgame-play <gmap>: 交互测试钩子，直接进入新局（含加载与开局影片）
    int minigameArg = 0; // --minigame <6|7|8>: headless minigame test/screenshot
    int miniEventArg = 0; // --mini-event <6|7|8>: 走真实事件格挂起流程的小游戏测试
    int slotTestArg = 0; // --slot-test <god>: headless slot-machine test/screenshot
    std::string wheelUiArg; // --wheel-ui <kind>:<cell>[:pressed]: headless wheel screenshot
    int slotFrameArg = -1;
    bool minigameSkipArg = false;
    int minigameTicksArg = 0;
    std::string minigameClickArg; // --minigame-click "tick,x,y;tick,x,y": headless mini-game clicks
    std::string minigameCursorArg; // --minigame-cursor X,Y[:ms]: minigame cursor shape/overlay test
    int mouseXArg = 320;
    int animArg = -1; // --anim 0|1: 动画过程（真小游戏）开关；默认截图/headless 关、交互开
    int viewArg = -1; // --view 0|1|2: 視窗組（0 日曆 / 1 小地圖 / 2 組合），-1 = 用設定檔
    int calendarArg = -1; // --calendar 0|1: 日曆子頁（0 日視圖 / 1 月視圖），-1 = 用設定檔
    double mapLookArgX = -1.0, mapLookArgY = -1.0; // --map-look <x> <y>: 小地圖看別處觀察點（截圖/測試）
    int mapRotPressArg = 0; // --map-rot-press 1|2: 小地圖旋轉鈕按下態（截圖/測試）
    int mapRotClickArg = 0; // --map-rot-click 1|2: 模擬小地圖旋轉鈕按下+鬆開（測試）
    std::string mapInfoArg; // M1.53: --map-info x,y 地圖點選資訊框（測試/截圖）
    bool mapInfoHideArg = false; // M1.53: --map-info-hide 收起資訊框
    int mapInfoIdArg = -1; // M1.53: --map-info-id 強制資訊框對象 id（解碼測試）
    int speedArg = -1; // --speed 0|1|2: 遊戲速度（慢/中/快），-1 = 無頭用慢、交互用設定檔
    bool projTestArg = false; // --proj-test: 打印投影表采样并退出（M1.36 验证钩子）

    for (int i = 1; i < argc; ++i) {
        const std::string &a = argStore[(size_t)i];
        if (a == "--game-dir" && i + 1 < argc) gameDir = argStore[(size_t)++i];
        else if (a == "--shot" && i + 1 < argc) shot = argStore[(size_t)++i];
        else if (a == "--rot" && i + 1 < argc) st.rot = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--zoom" && i + 1 < argc) st.zoom = std::atof(argStore[(size_t)++i].c_str());
        else if (a == "--proj-test") projTestArg = true;
        else if (a == "--cam" && i + 2 < argc) {
            st.camX = std::atof(argStore[(size_t)++i].c_str());
            st.camY = std::atof(argStore[(size_t)++i].c_str());
            haveCam = true;
        } else if (a == "--gmap" && i + 1 < argc) gmap = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--ui" && i + 1 < argc) drawUI = std::atoi(argStore[(size_t)++i].c_str()) != 0;
        else if (a == "--follow" && i + 1 < argc) { follow = std::atoi(argStore[(size_t)++i].c_str()) != 0; followSet = true; }
        else if (a == "--sim" && i + 1 < argc) simTicks = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--auto" && i + 1 < argc) autoPlay = std::atoi(argStore[(size_t)++i].c_str()) != 0;
        else if (a == "--humans" && i + 1 < argc) humansArg = std::clamp(std::atoi(argStore[(size_t)++i].c_str()), 1, 4);
        else if (a == "--surrender") surrenderArg = true;
        else if (a == "--sd-info") sdInfoArg = true;
        else if (a == "--sd-mouth" && i + 1 < argc) gSdMouthOverride = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--seed" && i + 1 < argc) seed = (unsigned)std::strtoul(argStore[(size_t)++i].c_str(), nullptr, 10);
        else if (a == "--msg" && i + 1 < argc) msgText = argStore[(size_t)++i];
        else if (a == "--log") printLog = true;
        else if (a == "--drive") drive = true;
        else if (a == "--answer" && i + 1 < argc) answerArg = argStore[(size_t)++i];
        else if (a == "--bank" && i + 1 < argc) bankArg = argStore[(size_t)++i];
        else if (a == "--test-facility") testFacilityMenu = true;
        else if (a == "--event" && i + 1 < argc) eventArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--news" && i + 1 < argc) newsArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--news-stage1" && i + 1 < argc) newsStage1Arg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--news-ui" && i + 1 < argc) newsUiArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--fate-ui" && i + 1 < argc) fateUiArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--news-resolve") newsResolveArg = true;
    else if (a == "--voice-say" && i + 1 < argc) voiceSayArg = argStore[(size_t)++i];
    else if (a == "--reaction-test" && i + 1 < argc) reactionTestArg = argStore[(size_t)++i];
        else if (a == "--magic" && i + 1 < argc) magicArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--debug-magic" && i + 1 < argc) debugMagicArg = argStore[(size_t)++i];
    else if (a == "--magic-timeline" && i + 1 < argc) magicTimelineArg = std::atof(argStore[(size_t)++i].c_str());
    else if (a == "--magic-timeline-skip") magicTimelineSkipArg = true;
    else if (a == "--magic-timeline-cast" && i + 1 < argc) magicTimelineCastArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--company" && i + 1 < argc) companyArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--company-set" && i + 1 < argc) companySetArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--points" && i + 1 < argc) pointsArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--bail-ui" && i + 1 < argc) bailUiArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--bail-click" && i + 1 < argc) bailClickArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--bail-tick" && i + 1 < argc) bailTickArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--day" && i + 1 < argc) dayArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--date" && i + 1 < argc) dateArg = argStore[(size_t)++i];
    else if (a == "--holiday-test") holidayTestArg = true;
    else if (a == "--next-day-test" && i + 1 < argc) nextDayArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--ticket" && i + 1 < argc) ticketArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--lottery-draw" && i + 1 < argc) lotteryDrawArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--lottery-click" && i + 1 < argc) lotteryClickArg = argStore[(size_t)++i];
        else if (a == "--lot-face" && i + 1 < argc) {
            std::string v = argStore[(size_t)++i];
            size_t col = v.find(':');
            lotFaceArg = std::atoi((col == std::string::npos ? v : v.substr(0, col)).c_str());
            if (col != std::string::npos) lotFaceTalkArg = (v.substr(col + 1) == "talk") ? 1 : 0;
        }
else if (a == "--dice-hover" && i + 1 < argc) diceHoverArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--dice-click" && i + 1 < argc) diceClickArg = argStore[(size_t)++i];
        else if (a == "--fac-hover" && i + 1 < argc) facHoverArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--dice-ui") diceUiArg = true;
        else if (a == "--hud-page" && i + 1 < argc) hudPageArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--cards" && i + 1 < argc) cardsArg = argStore[(size_t)++i];
        else if (a == "--open-cards") openCards = true;
        else if (a == "--panel-press" && i + 1 < argc) panelPressArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--ai-announce" && i + 1 < argc) {
            std::string v = argStore[(size_t)++i];
            size_t cp = v.find(':');
            if (cp != std::string::npos) {
                aiAnnounceKindArg = std::atoi(v.substr(0, cp).c_str());
                aiAnnounceIdArg = std::atoi(v.substr(cp + 1).c_str());
            }
        }
        else if (a == "--list-press" && i + 1 < argc) {
            std::string v = argStore[(size_t)++i];
            size_t cp = v.find(':');
            if (cp != std::string::npos) {
                listPressKindArg = std::atoi(v.substr(0, cp).c_str());
                listPressSlotArg = std::atoi(v.substr(cp + 1).c_str());
            }
        }
        else if (a == "--card-announce" && i + 1 < argc) cardAnnounceArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--card-announce-end") cardAnnounceEndArg = true;
else if (a == "--passive-announce-test" && i + 1 < argc) passiveAnnounceTestArg = std::atoi(argStore[(size_t)++i].c_str());
            else if (a == "--god-msg-test" && i + 1 < argc) godMsgTestArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--trade-msg-test" && i + 1 < argc) tradeMsgTestArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--drop-anim") dropAnimArg = true;
        else if (a == "--reaction-peek") reactionPeekArg = true;
        else if (a == "--drop-frame" && i + 1 < argc) dropFrameArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--drop-player" && i + 1 < argc) dropPlayerArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--shop-slide" && i + 1 < argc) shopSlideArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--shop-talk") shopTalkArg = true;
        else if (a == "--shop-press" && i + 1 < argc) shopPressArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--shop-bye") shopByeArg = true;
        else if (a == "--shop-face" && i + 1 < argc) {
            const std::string v = argStore[(size_t)++i];
            const size_t c = v.find(':');
            if (c != std::string::npos) {
                shopFaceEyeArg = std::atoi(v.substr(0, c).c_str());
                shopFaceMouthArg = std::atoi(v.substr(c + 1).c_str());
            } else {
                shopFaceEyeArg = std::atoi(v.c_str());
            }
        }
        else if (a == "--shop-face-run" && i + 1 < argc) shopFaceRunArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--bank-face" && i + 1 < argc) bankFaceArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--chair-press" && i + 1 < argc) chairPressArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--chair-say" && i + 1 < argc) chairSayArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--chair-end" && i + 1 < argc) chairEndArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--bank-prompt" && i + 1 < argc) bankPromptArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--bank-lobby-click" && i + 1 < argc) {
            int x = 0, y = 0;
            if (std::sscanf(argStore[(size_t)++i].c_str(), "%d,%d", &x, &y) == 2)
                bankLobbyClickArgs.emplace_back(x, y);
        }
else if (a == "--keypad-codes" && i + 1 < argc) keypadCodesArg = argStore[(size_t)++i];
        else if (a == "--keypad-press" && i + 1 < argc) keypadPressArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--keypad-slider" && i + 1 < argc) keypadSliderArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--keypad-drag" && i + 1 < argc) keypadDragArg = argStore[(size_t)++i];
        else if (a == "--keypad-h") keypadHArg = true;
else if (a == "--keypad-keymap") keypadKeymapArg = true;
else if (a == "--atm-keymap") atmKeymapArg = true;
else if (a == "--ask-key-test") askKeyTestArg = true;
        else if (a == "--keypad-pos" && i + 1 < argc) {
            const std::string v = argStore[(size_t)++i];
            const size_t c = v.find(':');
            keypadPosArgX = std::atoi(v.c_str());
            if (c != std::string::npos) keypadPosArgY = std::atoi(v.c_str() + c + 1);
        }
        else if (a == "--usecard" && i + 1 < argc) useCardId = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--tools" && i + 1 < argc) toolsArg = argStore[(size_t)++i];
        else if (a == "--open-tools") openTools = true;
        else if (a == "--usetool" && i + 1 < argc) useToolIdArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--load-usetool" && i + 1 < argc) loadUseToolIdArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--snapshot-restore" && i + 1 < argc)
            snapshotRestoreArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--dice" && i + 1 < argc) diceArg = std::atoi(argStore[(size_t)++i].c_str());
            else if (a == "--give-god" && i + 1 < argc) giveGodArg = std::atoi(argStore[(size_t)++i].c_str());
            else if (a == "--give-god-late" && i + 1 < argc) giveGodLateArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--shop" && i + 1 < argc) shopArg = argStore[(size_t)++i];
        else if (a == "--shop-at" && i + 1 < argc) shopAtArg = std::atoi(argStore[(size_t)++i].c_str());
            else if (a == "--bank-at" && i + 1 < argc) bankAtArg = std::atoi(argStore[(size_t)++i].c_str());
            else if (a == "--bank-pass-test") bankPassTestArg = true;
        else if (a == "--bank-card-dx" && i + 1 < argc) bankCardDxArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--bank-input" && i + 1 < argc) bankInputArg = std::atoll(argStore[(size_t)++i].c_str());
        else if (a == "--atm-press" && i + 1 < argc) atmPressArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--atm-script" && i + 1 < argc) atmScriptArg = argStore[(size_t)++i];
        else if (a == "--bank-stop-days" && i + 1 < argc) bankStopDaysArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--fate" && i + 1 < argc) fateArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--obj" && i + 1 < argc) objArg = argStore[(size_t)++i];
        else if (a == "--arrive" && i + 1 < argc) arriveArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--arrive-pass" && i + 1 < argc) arrivePassArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--pick" && i + 1 < argc) pickArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stand" && i + 1 < argc) standArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--stand-p" && i + 1 < argc) standPArg = argStore[(size_t)++i];
    else if (a == "--stand-ref" && i + 1 < argc) standRefArg = argStore[(size_t)++i];
        else if (a == "--settle-land" && i + 1 < argc) settleLandArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stand-land" && i + 1 < argc) standLandArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--settle-fac" && i + 1 < argc) settleFacArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--research-seed" && i + 1 < argc) researchSeedArgs.push_back(argStore[(size_t)++i]);
    else if (a == "--research-info" && i + 1 < argc) researchInfoArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--research-ticks" && i + 1 < argc) researchTicksArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--own-land" && i + 1 < argc) ownLandArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--own-fac" && i + 1 < argc) ownFacArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--own-shop" && i + 1 < argc) ownShopArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--bomb" && i + 1 < argc) bombArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--give-card" && i + 1 < argc) giveCardArg = argStore[(size_t)++i];
        else if (a == "--give-tool" && i + 1 < argc) giveToolArg = argStore[(size_t)++i];
        else if (a == "--give-ins" && i + 1 < argc) giveInsArg = argStore[(size_t)++i];
    else if (a == "--give-hotel" && i + 1 < argc) giveHotelArg = argStore[(size_t)++i];
    else if (a == "--give-status" && i + 1 < argc) giveStatusArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--give-points" && i + 1 < argc) givePointsArg = argStore[(size_t)++i];
        else if (a == "--set-cash" && i + 1 < argc) setCashArg = argStore[(size_t)++i];
        else if (a == "--set-deposit" && i + 1 < argc) setDepositArg = argStore[(size_t)++i];
        else if (a == "--set-sfin" && i + 1 < argc) setSfinArg = argStore[(size_t)++i];
    else if (a == "--set-vehicle" && i + 1 < argc) setVehicleArg = argStore[(size_t)++i];
    else if (a == "--set-dice" && i + 1 < argc) setDiceArg = argStore[(size_t)++i];
    else if (a == "--go-pos" && i + 1 < argc) goPosArg = argStore[(size_t)++i];
    else if (a == "--go-dice" && i + 1 < argc) goDiceArg = argStore[(size_t)++i];
    else if (a == "--stop-days" && i + 1 < argc) stopDaysArg = argStore[(size_t)++i];
    else if (a == "--turtle-days" && i + 1 < argc) turtleDaysArg = argStore[(size_t)++i];
    else if (a == "--admit-hospital" && i + 1 < argc) admitHospitalArg = argStore[(size_t)++i];
    else if (a == "--admit-prison" && i + 1 < argc) admitPrisonArg = argStore[(size_t)++i];
    else if (a == "--debug-bankrupt" && i + 1 < argc) debugBankruptArg = argStore[(size_t)++i];
    else if (a == "--fail-answer" && i + 1 < argc) failAnswerArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--fail-dialog") failDialogArg = true;
    else if (a == "--stage-clear" && i + 1 < argc) stageClearArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--stage-hover" && i + 1 < argc) stageHoverArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--stage-pick" && i + 1 < argc) stagePickArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--map-cleared" && i + 1 < argc) mapClearedArg = argStore[(size_t)++i];
    else if (a == "--end-test" && i + 1 < argc) endTestArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--cutscene-test" && i + 1 < argc) cutsceneTestArg = argStore[(size_t)++i];
    else if (a == "--cutscene-play" && i + 1 < argc) cutscenePlayArg = argStore[(size_t)++i];
    else if (a == "--cutscene-frame" && i + 1 < argc) cutsceneFrameArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--end-ticks" && i + 1 < argc) endTicksArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--god-fx" && i + 1 < argc) godFxArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--god-fx-ms" && i + 1 < argc) godFxMsArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--ai-shop" && i + 1 < argc) aiShopArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--pick2" && i + 1 < argc) pickArg2 = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--cancel-pick") cancelPickArg = true;
else if (a == "--pick-edge-test" && i + 1 < argc) pickEdgeTestArg = argStore[(size_t)++i];
        else if (a == "--cursor-test" && i + 1 < argc) cursorTestArg = argStore[(size_t)++i];
        else if (a == "--cursor-pick" && i + 1 < argc) cursorPickArg = argStore[(size_t)++i];
        else if (a == "--cursor-window-test" && i + 1 < argc) cursorWindowArg = argStore[(size_t)++i];
        else if (a == "--cursor-stockcard-test" && i + 1 < argc) cursorStockCardArg = argStore[(size_t)++i];
        else if (a == "--snapshot") snapArg = true;
        else if (a == "--stock-buy" && i + 1 < argc) stockBuyArg = argStore[(size_t)++i];
        else if (a == "--stock-sell" && i + 1 < argc) stockSellArg = argStore[(size_t)++i];
        else if (a == "--stock-commit" && i + 1 < argc) stockCommitArg = argStore[(size_t)++i];
        else if (a == "--stock-keypad" && i + 1 < argc) stockKeypadArg = argStore[(size_t)++i];
        else if (a == "--subscribe-ci" && i + 1 < argc) subscribeCiArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stock-give" && i + 1 < argc) stockGiveArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--stock-set" && i + 1 < argc) stockSetArg = argStore[(size_t)++i];
        else if (a == "--stock-ui-buy" && i + 1 < argc) stockUiBuyArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stock-ui-sell" && i + 1 < argc) stockUiSellArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stock-msg-test" && i + 1 < argc) stockMsgTestArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--ai-stock-sell-test" && i + 1 < argc) aiStockSellTestArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--ai-stock-buy-test" && i + 1 < argc) aiStockBuyTestArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stock-daily") ++stockDailyArg;
        else if (a == "--stock-div") stockDivArg = true;
    else if (a == "--open-stock") openStockArg = true;
        else if (a == "--stock-rightclick") stockRightClickArg = true;
        else if (a == "--stock-card-close") stockCardCloseArg = true;
        else if (a == "--stock-sel" && i + 1 < argc) stockSelArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stock-pick" && i + 1 < argc) stockPickArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stock-btn-press" && i + 1 < argc) stockBtnPressArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--auction" && i + 1 < argc) auctionArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--auction-click" && i + 1 < argc) auctionClickArg = argStore[(size_t)++i];
else if (a == "--auction-press" && i + 1 < argc) auctionPressArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--auction-speaking") gAuctionSpeakForced = true;
    else if (a == "--auction-skip-tick" && i + 1 < argc) auctionSkipTicks.push_back(std::atoi(argStore[(size_t)++i].c_str()));
    else if (a == "--auction-rightclick") auctionRightClickArg = true;
    else if (a == "--auction-rightclick-tick" && i + 1 < argc) auctionRightClickTicks.push_back(std::atoi(argStore[(size_t)++i].c_str()));
        else if (a == "--save-ui" && i + 1 < argc) saveUiArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--orig-load" && i + 1 < argc) origLoadArg = argStore[(size_t)++i];
        else if (a == "--orig-save-info" && i + 1 < argc) origSaveInfoArg = argStore[(size_t)++i];
        else if (a == "--orig-export" && i + 1 < argc) origExportArg = argStore[(size_t)++i];
        else if (a == "--map-ui") mapUiArg = true;
        else if (a == "--info-ui" && i + 1 < argc) infoUiArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--month-report" && i + 1 < argc) monthUiArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--month-face" && i + 1 < argc) monthFaceArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--month-stats" && i + 1 < argc) monthStatsArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--ai-ui" && i + 1 < argc) aiUiArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--ai-set" && i + 1 < argc) aiSetArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--ai-down" && i + 1 < argc) {
            int x = 0, y = 0;
            if (std::sscanf(argStore[(size_t)++i].c_str(), "%d,%d", &x, &y) == 2) aiDownArgs.push_back({x, y});
        } else if (a == "--ai-move" && i + 1 < argc) aiMoveArgs.push_back(std::atoi(argStore[(size_t)++i].c_str()));
        else if (a == "--ai-up") aiUpArg = true;
        else if (a == "--ai-click" && i + 1 < argc) {
            int x = 0, y = 0;
            if (std::sscanf(argStore[(size_t)++i].c_str(), "%d,%d", &x, &y) == 2) aiClickArgs.push_back({x, y});
        } else if (a == "--ai-state") aiStateArg = true;
        else if (a == "--trade-ui" && i + 1 < argc) tradeUiArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--trade-tab" && i + 1 < argc) tradeTabArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--trade-price" && i + 1 < argc) tradePriceArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--trade-hover-icon" && i + 1 < argc) tradeHoverArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--trade-add" && i + 1 < argc) tradeAddArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--trade-buy" && i + 1 < argc) tradeBuyArgs.push_back(argStore[(size_t)++i]);
    else if (a == "--trade-click" && i + 1 < argc) {
        std::string v = argStore[(size_t)++i];
        tradeClickArgs.push_back(v);
        tradeEventArgs.push_back({'C', v});
    } else if (a == "--trade-press" && i + 1 < argc) {
        std::string v = argStore[(size_t)++i];
        tradePressArgs.push_back(v);
        tradeEventArgs.push_back({'P', v});
    } else if (a == "--trade-move" && i + 1 < argc) tradeEventArgs.push_back({'M', argStore[(size_t)++i]});
    else if (a == "--trade-key" && i + 1 < argc) tradeKeyArgs.push_back(std::atoi(argStore[(size_t)++i].c_str()));
else if (a == "--options-ui") optionsUiArg = true;
else if (a == "--options-date") optionsDateArg = true;
else if (a == "--options-hotkeys") optionsHkArg = true;
else if (a == "--options-mode" && i + 1 < argc) optionsModeArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--options-click" && i + 1 < argc) optionsClickArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--options-down" && i + 1 < argc) optionsDownArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--options-up" && i + 1 < argc) optionsUpArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--options-confirm" && i + 1 < argc) optionsConfirmArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--options-confirm-hover" && i + 1 < argc) optionsConfirmHoverArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--options-rclick") optionsRClickArg = true;
        else if (a == "--date-down" && i + 1 < argc) dateDownArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--date-up") dateUpArg = true;
        else if (a == "--date-day" && i + 1 < argc) dateDayArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--date-right") dateRightArg = true;
    else if (a == "--hotkey-sel" && i + 1 < argc) hotkeySelArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--hotkey-flash" && i + 1 < argc) hotkeyFlashArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--hotkey-cell" && i + 1 < argc) hotkeyCellArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--hotkey-btn" && i + 1 < argc) hotkeyBtnArg = (int)std::strtol(argStore[(size_t)++i].c_str(), nullptr, 0);
        else if (a == "--hotkey-hold" && i + 1 < argc) hotkeyHoldArg = (int)std::strtol(argStore[(size_t)++i].c_str(), nullptr, 0);
    else if (a == "--hotkey-press" && i + 1 < argc) hotkeyPressArg = argStore[(size_t)++i];
    else if (a == "--hotkey-right" && i + 1 < argc) hotkeyRightArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--hotkey-save-test" && i + 1 < argc) hotkeySaveTestArg = argStore[(size_t)++i];
        else if (a == "--hotkey-lookup" && i + 1 < argc) hotkeyLookupArg = argStore[(size_t)++i];
        else if (a == "--help-ui") helpUiArg = true;
    else if (a == "--fest-flc" && i + 1 < argc) festFlcArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--fest-flc-frame" && i + 1 < argc) festFlcFrameArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--panel-flc" && i + 1 < argc) panelFlcArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--panel-flc-frame" && i + 1 < argc) panelFlcFrameArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--magic-intro" && i + 1 < argc) magicIntroArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--magic-pick" && i + 1 < argc) magicPickArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--magic-cast-ms" && i + 1 < argc) magicCastMsArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--help-chapter" && i + 1 < argc) helpChapterArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--help-sub" && i + 1 < argc) helpSubArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--help-page" && i + 1 < argc) helpPageArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--help-click" && i + 1 < argc) helpClickArgs.push_back(argStore[(size_t)++i]);
    else if (a == "--help-press" && i + 1 < argc) helpPressArgs.push_back(argStore[(size_t)++i]);
        else if (a == "--view" && i + 1 < argc) viewArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--calendar" && i + 1 < argc) calendarArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--map-look" && i + 2 < argc) {
            mapLookArgX = std::atof(argStore[(size_t)++i].c_str());
            mapLookArgY = std::atof(argStore[(size_t)++i].c_str());
        }
        else if (a == "--map-rot-press" && i + 1 < argc) mapRotPressArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--map-rot-click" && i + 1 < argc) mapRotClickArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--map-info" && i + 1 < argc) mapInfoArg = argStore[(size_t)++i];
        else if (a == "--map-info-hide") mapInfoHideArg = true;
        else if (a == "--map-info-id" && i + 1 < argc) mapInfoIdArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--jiahuo-test" && i + 1 < argc) {
            gJiaHuoDemoPlayers = std::atoi(argStore[(size_t)++i].c_str());
            gJiaHuoTestPrint = true;
        }
        else if (a == "--jiahuo-ask") gJiaHuoAskArg = true;
        else if (a == "--passive-info") gPassiveInfoArg = true;
        else if (a == "--jiahuo-click" && i + 1 < argc) gJiaHuoClickArg = argStore[(size_t)++i];
else if (a == "--jiahuo-hover" && i + 1 < argc) gJiaHuoHoverArg = argStore[(size_t)++i];
        else if (a == "--speed" && i + 1 < argc) speedArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--cfg-file" && i + 1 < argc) g_optionsCfgPath = argStore[(size_t)++i];
        else if (a == "--options-save-test" && i + 1 < argc) optionsSaveTestArg = argStore[(size_t)++i];
        else if (a == "--info-page" && i + 1 < argc) infoPageArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--loading-test" && i + 1 < argc) loadingTestArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--opening-test" && i + 1 < argc) openingTestArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--opening-skip-test" && i + 1 < argc) openingSkipTestArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--fullscreen") fullscreenArg = true;
        else if (a == "--info-filter" && i + 1 < argc) infoFilterArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--info-press" && i + 1 < argc) infoPressArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--info-scroll" && i + 1 < argc) infoScrollArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--info-key" && i + 1 < argc) infoKeyArgs.push_back(std::atoi(argStore[(size_t)++i].c_str()));
        else if (a == "--save-ui-slot" && i + 1 < argc) saveUiSlotArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--save-test" && i + 1 < argc) saveTestArg = argStore[(size_t)++i];
        else if (a == "--load-test" && i + 1 < argc) loadTestArg = argStore[(size_t)++i];
        else if (a == "--setup-ui" && i + 1 < argc) setupUiArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--setup-hover-hit" && i + 1 < argc)
            setupHoverHitArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--setup-press" && i + 1 < argc)
            setupPressArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--setup-drop" && i + 1 < argc) setupDropArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--setup-auto" && i + 1 < argc) setupAutoArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--setup-trans" && i + 1 < argc) setupTransArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--setup-pick" && i + 1 < argc) setupPickArg = argStore[(size_t)++i];
        else if (a == "--setup-drop-hover" && i + 1 < argc)
            setupDropHoverArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--title") titleArg = 1;
        else if (a == "--title-hover" && i + 1 < argc) titleHoverArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--skip-setup") skipSetupArg = true;
    else if (a == "--setup-test" && i + 1 < argc) setupTestArg = argStore[(size_t)++i];
    else if (a == "--title-newgame-test" && i + 1 < argc) titleNewGameTestArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--newgame-play" && i + 1 < argc) newGamePlayArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--audio-test") audioTestArg = true;
        else if (a == "--mute") muteArg = true;
        else if (a == "--minigame" && i + 1 < argc) minigameArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--mini-event" && i + 1 < argc) miniEventArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--minigame-skip") minigameSkipArg = true;
    else if (a == "--slot-test" && i + 1 < argc) slotTestArg = std::atoi(argStore[(size_t)++i].c_str());
    else if (a == "--wheel-ui" && i + 1 < argc) wheelUiArg = argStore[(size_t)++i];
        else if (a == "--slot-frame" && i + 1 < argc) slotFrameArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--minigame-ticks" && i + 1 < argc) minigameTicksArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--minigame-click" && i + 1 < argc) minigameClickArg = argStore[(size_t)++i];
        else if (a == "--minigame-cursor" && i + 1 < argc) minigameCursorArg = argStore[(size_t)++i];
        else if (a == "--mouse-x" && i + 1 < argc) mouseXArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--anim" && i + 1 < argc) animArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--stock-view" && i + 1 < argc) stockViewArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--newgame") newGameArg = true;
        else if (a == "--players" && i + 1 < argc) numPlayersArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--fund" && i + 1 < argc) fundArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--traffic" && i + 1 < argc) trafficArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--land-deadline" && i + 1 < argc) landDeadlineArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--time-limit" && i + 1 < argc) timeLimitArg = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--win" && i + 1 < argc) winArg = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--setloan" && i + 2 < argc) {
    dbgLoan = std::atoi(argStore[(size_t)++i].c_str());
    dbgDue = std::atoi(argStore[(size_t)++i].c_str());
}
else if (a == "--set-bank-reject" && i + 1 < argc) dbgBankReject = std::atoi(argStore[(size_t)++i].c_str());
else if (a == "--set-bank-stop" && i + 1 < argc) dbgBankStop = std::atoi(argStore[(size_t)++i].c_str());
        else if (a == "--custody" && i + 3 < argc) {
            custodyWho = std::atoi(argStore[(size_t)++i].c_str());
            std::string hp = argStore[(size_t)++i];
            custodyHospital = (hp[0] == 'h' || hp[0] == 'H');
            custodyDays = std::atoi(argStore[(size_t)++i].c_str());
        }
        else if (a == "--chars" && i + 1 < argc) {
            std::string s = argStore[(size_t)++i];
            for (int k = 0; k < 4; ++k) {
                size_t comma = s.find(',');
                chars[k] = std::atoi(s.substr(0, comma).c_str());
                if (comma == std::string::npos) break;
                s = s.substr(comma + 1);
            }
        }
        else if (a == "--help" || a == "-h") {
            usage();
            return 0;
        }
    }
    if (gmap < 0 || gmap > 7) gmap = 0;
    setupGroup = gmap & ~3;
    // M3.33 测试：标题 START/NEW STAGE 新局路径走交互式启动分支；忽略 --shot，打印结果后直接退出。
    if (titleNewGameTestArg >= 0) shot.clear();
    if (!origSaveInfoArg.empty()) {
        SavePreview pv;
        const bool ok = peekSaveInfo(origSaveInfoArg, pv);
        if (!ok) {
            std::printf("orig-save-info %s -> invalid\n", origSaveInfoArg.c_str());
            return 1;
        }
        std::printf("orig-save-info %s -> ok original=%d gmap=%d stockGroup=%d stage=%d date=%04d-%02d-%02d players=%d chars=%d,%d,%d,%d\n",
                    origSaveInfoArg.c_str(), pv.original ? 1 : 0, pv.gmap, pv.stockGroup, pv.stage, pv.year, pv.month,
                    pv.day, pv.numPlayers, pv.characters[0], pv.characters[1], pv.characters[2], pv.characters[3]);
        return 0;
    }
    if (!origLoadArg.empty()) {
        SavePreview pv;
        if (!peekSaveInfo(origLoadArg, pv) || !pv.valid) {
            std::printf("orig-load: invalid save %s\n", origLoadArg.c_str());
            return 1;
        }
        if (pv.original) gmap = pv.gmap;
    }

    OptionsUiState optUi;
    optionsLoadConfig(optUi);
    if (!optionsSaveTestArg.empty()) {
        int vals[6] = {1, 1, 4, 4, 1, 0};
        std::string s = optionsSaveTestArg;
        for (int k = 0; k < 6 && !s.empty(); ++k) {
            size_t comma = s.find(',');
            vals[k] = std::atoi(s.substr(0, comma).c_str());
            if (comma == std::string::npos) break;
            s = s.substr(comma + 1);
        }
        optUi.speed = std::clamp(vals[0], 0, 2);
        optUi.animation = vals[1] != 0 ? 1 : 0;
        optUi.music = std::clamp(vals[2], 0, 4);
        optUi.sfx = std::clamp(vals[3], 0, 4);
        optUi.autosave = vals[4] != 0 ? 1 : 0;
        optUi.view = std::clamp(vals[5], 0, 2);
        optionsSaveConfig(optUi);
        OptionsUiState check;
        optionsLoadConfig(check);
        std::printf("options save-test speed=%d anim=%d music=%d sfx=%d autosave=%d view=%d\n", check.speed,
                    check.animation, check.music, check.sfx, check.autosave, check.view);
        return 0;
    }
    if (!hotkeySaveTestArg.empty()) {
        int idx = 0, vk = 0, mod = 0;
        std::sscanf(hotkeySaveTestArg.c_str(), "%i:%i:%i", &idx, &vk, &mod);
        idx = std::clamp(idx, 0, kHotkeyCount - 1);
        optUi.hotkeys[idx][0] = (unsigned char)vk;
        optUi.hotkeys[idx][1] = (unsigned char)mod;
        optionsSaveConfig(optUi);
        OptionsUiState check;
        optionsLoadConfig(check);
        std::printf("hotkey save-test idx=%d vk=%u mod=%u saved-vk=%u saved-mod=%u\n", idx,
                    (unsigned)optUi.hotkeys[idx][0], (unsigned)optUi.hotkeys[idx][1],
                    (unsigned)check.hotkeys[idx][0], (unsigned)check.hotkeys[idx][1]);
        return 0;
    }
    if (!hotkeyLookupArg.empty()) {
        int vk = 0, mod = 0;
        std::sscanf(hotkeyLookupArg.c_str(), "%i:%i", &vk, &mod);
        const unsigned char m = (mod == 0x11) ? 0x11 : 0;
        int act = -1;
        for (int i = 0; i < kHotkeyCount; ++i)
            if (optUi.hotkeys[i][0] == (unsigned char)vk && optUi.hotkeys[i][1] == m) { act = i; break; }
        std::printf("hotkey lookup vk=%d mod=%d action=%d name=%s\n", vk, (int)m, act,
                    act >= 0 ? kHotkeyNames[act] : "-");
        return 0;
    }

    if (!setupTestArg.empty()) {
        // Headless test of the setup screen's confirm logic (no assets needed).
        NewGameUIState ui;
        unsigned setupSeed = 1;
        int autoTicks = -1; // M1.27: auto=<ticks> 模拟 OK 后自动补位
        int transTicks = -1; // M1.28: trans=<ticks> 模拟 50ms 过渡
        const std::string &spec = setupTestArg;
        size_t pos = 0;
        while (pos <= spec.size()) {
            size_t semi = spec.find(';', pos);
            std::string tok = spec.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
            if (!tok.empty()) {
                size_t eq = tok.find('=');
                if (eq != std::string::npos) {
                    std::string k = tok.substr(0, eq), v = tok.substr(eq + 1);
                    int iv = std::atoi(v.c_str());
                    if (k == "players") ui.numPlayersIdx = std::clamp(iv, 2, 4) - 2;
                    else if (k == "fund") ui.fundIdx = std::clamp(iv, 0, 5);
                    else if (k == "traffic") ui.traffic = std::clamp(iv, 0, 2);
                    else if (k == "land") ui.landIdx = std::clamp(iv, 0, 5);
                    else if (k == "time") ui.timeIdx = std::clamp(iv, 0, 5);
                    else if (k == "win") ui.winIdx = std::clamp(iv, 0, 5);
                    else if (k == "map") ui.mapIdx = std::clamp(iv, 0, 3);
                    else if (k == "seed") setupSeed = (unsigned)std::strtoul(v.c_str(), nullptr, 10);
                    else if (k == "pick") {
                        // M1.27：按顺序模拟点击角色（逗号分隔；重复点击同一角色=取消）
                        size_t cp = 0;
                        while (cp <= v.size()) {
                            size_t cm = v.find(',', cp);
                            std::string c = v.substr(cp, cm == std::string::npos ? std::string::npos : cm - cp);
                            if (!c.empty()) setupToggleChar(ui, std::atoi(c.c_str()));
                            if (cm == std::string::npos) break;
                            cp = cm + 1;
                        }
                    }
                    else if (k == "auto") autoTicks = std::max(0, iv);
                    else if (k == "trans") transTicks = std::max(0, iv);
                    else if (k == "chars") {
                        ui.numChosen = 0;
                        size_t cp = 0;
                        while (cp <= v.size() && ui.numChosen < 4) {
                            size_t cm = v.find(',', cp);
                            std::string c = v.substr(cp, cm == std::string::npos ? std::string::npos : cm - cp);
                            if (!c.empty()) ui.chosen[ui.numChosen++] = std::atoi(c.c_str());
                            if (cm == std::string::npos) break;
                            cp = cm + 1;
                        }
                    }
                }
            }
            if (semi == std::string::npos) break;
            pos = semi + 1;
        }
        if (autoTicks >= 0) {
            // M1.27：OK 后自动补位（原版 WM_TIMER 状态 1）
            ui.autoFill = true;
            ui.autoTimer = 0;
            int finished = 0, done = 0;
            for (int t = 0; t < autoTicks; ++t) {
                ++done;
                if (setupAutoFillTick(ui, setupSeed)) {
                    finished = 1;
                    break;
                }
            }
            // M1.28：补位满 → 自动转入 50ms 过渡（原版状态 1 → 2）
            if (finished) setupStartTransition(ui);
            else ui.autoFill = false;
            std::printf("setup-auto ticks=%d finished=%d fill=%d trans=%d chosen=%d chars=%d,%d,%d,%d ai=%d,%d,%d,%d\n", done,
                        finished, ui.autoFill ? 1 : 0, ui.transition ? 1 : 0, ui.numChosen, ui.chosen[0], ui.chosen[1],
                        ui.chosen[2], ui.chosen[3], (int)ui.chosenAi[0], (int)ui.chosenAi[1], (int)ui.chosenAi[2],
                        (int)ui.chosenAi[3]);
        }
        if (transTicks >= 0 && ui.transition) {
            int done = 0;
            bool finished = false;
            for (int t = 0; t < transTicks; ++t) {
                setupTransitionTick(ui);
                ++done;
                if (setupTransitionFinished(nullptr, ui)) {
                    finished = true;
                    break;
                }
            }
            std::printf("setup-trans ticks=%d finished=%d trans=%d iconX=%d,%d,%d,%d gridY=%d panelX=%d\n", done,
                        finished ? 1 : 0, ui.transition ? 1 : 0, ui.iconX[0], ui.iconX[1], ui.iconX[2], ui.iconX[3],
                        ui.gridY, ui.panelX);
            if (finished) ui.transition = false;
        }
        GameSettings gs;
        if (!buildSettingsFromUI(ui, setupSeed, gs)) {
            std::printf("setup invalid\n");
        } else {
            std::printf("setup ok players=%d chars=%d,%d,%d,%d ai=%d,%d,%d,%d fund=%d traffic=%d land=%d time=%d win=%d group=%d seed=%u\n",
                        gs.numPlayers, gs.characters[0], gs.characters[1], gs.characters[2], gs.characters[3],
                        (int)gs.isAi[0], (int)gs.isAi[1], (int)gs.isAi[2], (int)gs.isAi[3], gs.fundIndex, gs.traffic,
                        gs.landDeadline, gs.timeIndex, gs.winIndex, gs.stockGroup, gs.seed);
        }
        return 0;
    }

    // M1.36: load the original projection lookup table (VA 0x46ccf0) and the
    // per-rotation fractional matrix (VA 0x474910) from the original Rich4.exe.
    {
        bool ok = loadProjectionTableRaw(gameDir + "\\tables\\projection_tables.bin");
        if (!ok) ok = loadProjectionTable(gameDir + "\\Rich4.exe");
        if (projTestArg) {
            std::printf("proj-test loaded=%d\n", ok ? 1 : 0);
            if (ok) {
                for (int r = 0; r < 8; ++r) {
                    Projection pr;
                    pr.setRotation(r);
                    pr.zoom = 1.0;
                    int sx1 = 0, sy1 = 0, sx2 = 0, sy2 = 0;
                    pr.worldToScreen(1152.0, 1152.0, 1184.0, 1152.0, sx1, sy1);
                    pr.worldToScreen(1152.0, 1152.0, 1152.0, 1184.0, sx2, sy2);
                    std::printf("proj-test rot=%d dx32=(%d,%d) dy32=(%d,%d)\n", r, sx1 - 220, sy1 - 260,
                                sx2 - 220, sy2 - 260);
                }
            }
            return 0;
        }
    }

    Assets assets;
    std::string err;
    std::printf("opening %s ...\n", gameDir.c_str());
    if (!assets.open(gameDir, &err)) {
        std::printf("asset open failed: %s\n", err.c_str());
        return 1;
    }
    std::printf("archives opened\n");

    // Ground = map.mkf resource 2*gmap (GND); map data = resource 2*gmap+1.
    std::vector<uint8_t> gndBuf, mapBuf;
    if (!assets.archive(Archive::Map).readResource(2 * gmap, gndBuf) ||
        !assets.archive(Archive::Map).readResource(2 * gmap + 1, mapBuf)) {
        std::printf("failed to read ground/map data for gmap %d\n", gmap);
        return 1;
    }
    Ground ground;
    if (!ground.decode(gndBuf.data(), gndBuf.size())) {
        std::printf("ground decode failed\n");
        return 1;
    }
    MapData map;
    if (!map.parse(mapBuf.data(), mapBuf.size())) {
        std::printf("map data parse failed\n");
        return 1;
    }
    std::printf("ground %dx%d, nodes=%zu lands=%zu facilities=%zu commercials=%zu landscapes=%zu\n", ground.width,
                ground.height, map.nodes.size(), map.lands.size(), map.facilities.size(), map.commercials.size(),
                map.landscapes.size());
    // M1.40：读原版存档到另一张地图时重新解码 ground/map（同一对象，Game 持指针）。
    auto loadMapForGmap = [&](int gm) -> bool {
        gm = ((gm % 8) + 8) % 8;
        std::vector<uint8_t> gb, mb;
        if (!assets.archive(Archive::Map).readResource(2 * gm, gb) ||
            !assets.archive(Archive::Map).readResource(2 * gm + 1, mb))
            return false;
        if (!ground.decode(gb.data(), gb.size())) return false;
        if (!map.parse(mb.data(), mb.size())) return false;
        gmap = gm;
        return true;
    };

    if (!haveCam) {
        double minx = 1e9, miny = 1e9, maxx = -1e9, maxy = -1e9;
        for (size_t i = 1; i < map.nodes.size(); ++i) {
            const MapNode &n = map.nodes[i];
            if (!n.name[0] && n.typeAndIdx == 0) continue;
            minx = std::min(minx, (double)n.x);
            maxx = std::max(maxx, (double)n.x);
            miny = std::min(miny, (double)n.y);
            maxy = std::max(maxy, (double)n.y);
        }
        if (minx < maxx) {
            st.camX = (minx + maxx) / 2;
            st.camY = (miny + maxy) / 2;
        }
        std::printf("auto camera %.0f,%.0f (nodes bounds x %.0f..%.0f y %.0f..%.0f)\n", st.camX, st.camY, minx, maxx,
                    miny, maxy);
    }

    Framebuffer fb;
    fb.resize(kScreenW, kScreenH, 0xFF000000);

    // 结局过场解码回归：校验 .r4v 头/帧表、首/中/末帧 WIC 解码与音频文件存在。
    if (!cutsceneTestArg.empty()) {
        std::vector<std::string> stems;
        if (cutsceneTestArg == "all") {
            stems = allEndingCutsceneStems();
        } else if (cutsceneTestArg == "opening") {
            stems = {"fly_tw", "fly_china", "fly_jp", "fly_us", "airplane"};
        } else if (cutsceneTestArg.rfind("opening:", 0) == 0) {
            const int gmap = std::atoi(cutsceneTestArg.c_str() + 8);
            stems.push_back(openingFlightStem((gmap >> 2) & 1, gmap & 3));
        } else {
            int cstage = 0, cchar = 0;
            if (std::sscanf(cutsceneTestArg.c_str(), "%d:%d", &cstage, &cchar) != 2) {
                std::printf("cutscene-test: bad spec %s (want all, opening, opening:gmap or stage:character)\n",
                            cutsceneTestArg.c_str());
                return 1;
            }
            endingCutsceneStems(cstage, cchar, stems);
        }
        int totalFrames = 0;
        int allOk = 1;
        bool shotWritten = false;
        for (const std::string &stem : stems) {
            Cutscene clip;
            std::string e;
            const std::string base = gameDir + "\\video\\" + stem;
            if (!clip.load(base, &e)) {
                std::printf("cutscene: %s load failed: %s\n", stem.c_str(), e.c_str());
                allOk = 0;
                continue;
            }
            int decoded = 0;
            for (int idx : {0, clip.frameCount() / 2, clip.frameCount() - 1}) {
                std::vector<uint32_t> argb;
                if (clip.decodeFrameIndex(idx, argb, &e)) ++decoded;
                else std::printf("cutscene: %s frame %d decode failed: %s\n", stem.c_str(), idx, e.c_str());
            }
            std::wstring wav = utf8ToWide(base + ".wav");
            const bool audioExists = GetFileAttributesW(wav.c_str()) != INVALID_FILE_ATTRIBUTES;
            if (decoded != 3 || !audioExists) {
                std::printf("cutscene: %s decode=%d/3 audio=%d\n", stem.c_str(), decoded, audioExists ? 1 : 0);
                allOk = 0;
            } else {
                std::printf("cutscene: %s %dx%d frames=%d fps=%.3f duration=%.2fs audio=1 decode=ok\n",
                            stem.c_str(), clip.width(), clip.height(), clip.frameCount(), clip.fps(),
                            clip.durationSeconds());
            }
            if (cutsceneFrameArg >= 0 && !shot.empty() && !shotWritten) {
                const int idx = clip.frameAt(cutsceneFrameArg / 1000.0);
                std::vector<uint32_t> argb, scaled;
                if (clip.decodeFrameIndex(idx, argb, &e) &&
                    (Cutscene::scaleTo640x480(argb, clip.width(), clip.height(), scaled), true)) {
                    for (uint32_t &px : scaled) px |= 0xFF000000u;
                    writePng(shot, 640, 480, scaled);
                    std::printf("cutscene-frame: %s t=%dms frame=%d -> %s\n", stem.c_str(), cutsceneFrameArg, idx,
                                shot.c_str());
                    shotWritten = true;
                }
            }
            totalFrames += clip.frameCount();
        }
        std::printf("cutscene-test: clips=%zu frames=%d ok=%d\n", stems.size(), totalFrames, allOk);
        return allOk ? 0 : 1;
    }

    // --- game state (prototype: player 0 human, the rest AI) ---
    Game game;
    auto refreshPlayerFrames = [&]() {
        for (int pi = 0; pi < game.numPlayers(); ++pi) {
            PlayerState &p = game.player(pi);
            for (int slot = 0; slot < 21; ++slot) {
                const SpriteResource *sr = assets.sprite(Archive::Data, 128 + p.character * 21 + slot);
                int fpd = sr ? (int)sr->set.frames.size() / 8 : 1;
                p.framesPerDir[slot] = std::max(1, fpd);
            }
        }
    };
    // M1.80：`--date` 在开新局之前写入初始日期，保证首日股价更新/休市判断可复现（否则 init 会先读系统日期）。
    if (!dateArg.empty()) {
        int yy = 0, mm = 0, dd = 0;
        if (std::sscanf(dateArg.c_str(), "%d-%d-%d", &yy, &mm, &dd) == 3) game.debugSetStartDate(yy, mm, dd);
    }
    {
        if (newGameArg) {
            GameSettings gs;
            gs.numPlayers = numPlayersArg;
            for (int k = 0; k < 4; ++k) {
                gs.characters[k] = chars[k];
                gs.isAi[k] = autoPlay ? true : (k >= humansArg);
            }
            gs.fundIndex = fundArg;
            gs.traffic = trafficArg;
            gs.landDeadline = landDeadlineArg;
            gs.timeIndex = timeLimitArg;
            gs.winIndex = winArg;
            gs.stockGroup = gmap & 7; // 测试地图组同时决定股市/节日表
            gs.seed = seed;
            game.init(&map, gs);
            game.setMapIndex(gmap);
        } else {
            bool ai[4] = {false, true, true, true};
            for (int k = 0; k < 4; ++k) ai[k] = autoPlay ? true : (k >= humansArg);
            game.init(&map, 4, chars, ai, seed);
            game.setMapIndex(gmap);
        }
        refreshPlayerFrames();
        for (int pi = 0; pi < game.numPlayers(); ++pi) {
            PlayerState &p = game.player(pi);
            std::printf("player %d: char=%d spawn node=%d (%d,%d)\n", pi, p.character, p.node, (int)p.x, (int)p.y);
        }
    }
    if (follow || (!haveCam && shot.empty())) follow = true;
    if (!followSet && !shot.empty()) follow = false;
    // 动画开关：--anim 显式指定；否则截图/无头运行默认关闭（交互窗口保持开启）。
    if (animArg >= 0) game.setAnimationEnabled(animArg != 0);
    else if (!shot.empty()) game.setAnimationEnabled(false);
    else game.setAnimationEnabled(optUi.animation != 0);
    // M1.06：开局空降只在交互新游戏（动画开启）或 --drop-anim 时生效；无头 --shot 默认关闭以保持既有基准。
    // 交互默认启动的初始原型局在 setup 画面后会被 applyNewGameFromUI 重新初始化，不在这里启用。
    resetStartDrop(game, dropAnimArg || (shot.empty() && simTicks <= 0 && newGameArg && game.animationEnabled()));
    // 游戏速度：--speed 显式指定；否则截图/无头用慢档(0.12s，保持既有测试基准)，交互用 RICH4.CFG。
    if (speedArg >= 0) game.setSpeedIndex(speedArg);
    else if (shot.empty()) game.setSpeedIndex(optUi.speed);
    else game.setSpeedIndex(0);
    if (testFacilityMenu) game.openFacilityMenuForTest(1);
    if (custodyWho >= 0 && custodyWho < game.numPlayers()) game.debugCustody(custodyWho, custodyHospital, custodyDays);
    if (pointsArg >= 0) game.player(0).points = pointsArg;
    if (dayArg > 0) game.debugSetDay(dayArg);
    if (!dateArg.empty()) {
        int yy = 0, mm = 0, dd = 0;
        if (std::sscanf(dateArg.c_str(), "%d-%d-%d", &yy, &mm, &dd) == 3) game.debugSetDate(yy, mm, dd);
    }
    // M3.20：原版选项目期与游戏日期共享同一份全局日期；开局未打开选项时 optUi 也应以当前
    // 游戏日期为基准，这样“改昨日日期 -> 新游戏”才会被新一局继承（见 applyNewGameFromUI）。
    optUi.dateYear = game.dateYear();
    optUi.dateMonth = game.dateMonth();
    optUi.dateDay = game.dateDay();
    if (nextDayArg > 0) game.debugAdvanceTurns(nextDayArg);
    // M3.20：原版节日效果只在换日（回合绕回玩家 0）时检查，新游戏直接开在节日当天不会触发；
    // 这里只保留显式的 --holiday-test 无头验证钩子。
    if (holidayTestArg) game.debugHolidayEffects();
    for (const std::string &s : ticketArgs) {
        int pi = 0, num = 0;
        if (std::sscanf(s.c_str(), "%d:%d", &pi, &num) == 2) game.debugGiveTicket(pi, num);
    }
    if (lotteryDrawArg >= 0) game.debugLottery(lotteryDrawArg);
    if (hudPageArg >= 0 && game.numPlayers() > 0)
        gPanelPage[std::clamp(game.current(), 0, 11)] = std::clamp(hudPageArg, 0, 3);
    if (dbgLoan >= 0) game.debugSetLoan(dbgLoan, dbgDue);
    if (dbgBankReject >= 0) game.player(game.current()).bankRejectDays = dbgBankReject;
    if (dbgBankStop >= 0) game.player(game.current()).bankStopDays = dbgBankStop;
    for (const std::string &s : ownLandArgs) {
        int L = 0, O = 0, lv = 0;
        if (std::sscanf(s.c_str(), "%d:%d:%d", &L, &O, &lv) >= 2) game.debugSetLandOwner(L, O, lv);
    }
    for (const std::string &s : ownFacArgs) {
        int F = 0, O = 0, lv = 0, T = 0;
        if (std::sscanf(s.c_str(), "%d:%d:%d:%d", &F, &O, &lv, &T) == 4)
            game.debugSetFacilityOwner(F, O, lv, T);
    }
    for (const std::string &s : ownShopArgs) {
        int C = 0, O = 0;
        if (std::sscanf(s.c_str(), "%d:%d", &C, &O) == 2) game.debugSetShopOwner(C, O);
    }
    if (!setCashArg.empty()) {
        int pi = 0, n = 0;
        if (std::sscanf(setCashArg.c_str(), "%d:%d", &pi, &n) == 2 && pi >= 0 && pi < game.numPlayers())
            game.player(pi).cash = std::max(0, n);
    }
    if (eventArg >= 0) game.debugEvent(eventArg);
    // M2.46 测试：--lottery-click x,y 无头模拟乐透选号左键按下
    if (!lotteryClickArg.empty()) {
        int cx = 0, cy = 0;
        if (std::sscanf(lotteryClickArg.c_str(), "%d,%d", &cx, &cy) == 2) {
            int number = 0;
            int error = 1;
            if (game.asking() && game.askKind() == Game::AskKind::Lottery) {
                number = lotteryTicketNumberAt((double)cx, (double)cy);
                if (number >= 1 && number <= 36) {
                    const int beforeOwner = game.lotteryOwner(number);
                    game.skipLotteryIntro();
                    game.chooseLotto(number); // 原版点击已售号码也走同一入口，内部静默忽略
                    if (beforeOwner == 0 && game.lotteryOwner(number) != 0) error = 0;
                }
            }
            std::printf("lottery-click: x=%d y=%d number=%d owner=%d pool=%d asking=%d error=%d\n",
                        cx, cy, number, number >= 1 ? game.lotteryOwner(number) : 0,
                        game.lotteryPool(), game.asking() ? 1 : 0, error);
            std::printf("lottery-pick: %d\n", game.lotteryPick());
        }
    }
    if (newsArg >= 0) {
        game.debugNews(newsArg);
        if (game.newsFocusActive())
            std::printf("news-focus %.0f,%.0f\n", game.newsFocusX(), game.newsFocusY());
    }
    if (newsResolveArg) game.debugResolveNews();
    if (newsStage1Arg >= 0) {
        std::string body = game.debugPrepareNews(newsStage1Arg);
        std::printf("news-stage1-prepare: index=%d pending=%d cash0=%d text=%s\n",
                    newsStage1Arg, game.hasPendingNewsStage1() ? 1 : 0,
                    game.numPlayers() > 0 ? game.player(0).cash : 0, body.c_str());
    }
    if (newsUiArg >= 0) {
        Game::NewsDisplay nd;
        nd.index = newsUiArg;
        nd.text = game.debugNewsBody(newsUiArg);
        newsUiStart(nd);
        std::printf("news-ui: index=%d category=%d\n", newsUiArg,
                    (newsUiArg >= 0 && newsUiArg < 36) ? kNewsCategory[newsUiArg] : -1);
    }
    if (fateUiArg >= 0 && fateUiArg <= 36) {
        Game::FateDisplay fd;
        fd.index = fateUiArg;
        fd.illustration = game.fateIllustration(fateUiArg);
        fd.text = game.fateCardText(fateUiArg);
        fateUiStart(fd);
        std::string one = fd.text;
        for (char &c : one) if (c == '\n') c = '|';
        std::printf("fate-ui: index=%d illus=%d text=%s\n", fd.index, fd.illustration, one.c_str());
    }
    if (!voiceSayArg.empty()) game.postMessage(voiceSayArg, 1e9);
    if (!cardsArg.empty()) {
        size_t pos = 0;
        while (pos < cardsArg.size()) {
            size_t comma = cardsArg.find(',', pos);
            std::string tok = cardsArg.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            int id = std::atoi(tok.c_str());
            if (id >= 1 && id <= 30) game.debugGiveCard(id);
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
    if (openCards) game.openCardPanel();
    if (!toolsArg.empty()) {
        size_t pos = 0;
        while (pos < toolsArg.size()) {
            size_t comma = toolsArg.find(',', pos);
            std::string tok = toolsArg.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            int id = std::atoi(tok.c_str());
            if (id >= 1 && id <= 13) game.debugGiveTool(id);
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
    if (openTools) game.openToolPanel();
    if (snapArg) game.debugSaveSnapshot();
    if (useToolIdArg > 0) game.useToolId(useToolIdArg);
    if (diceUiArg) game.debugDiceSelect();
    if (!diceClickArg.empty()) {
        int dx = 0, dy = 0;
        if (std::sscanf(diceClickArg.c_str(), "%d,%d", &dx, &dy) == 2) {
            const int cell = diceSelectCellAt((double)dx, (double)dy);
            if (cell >= 0) {
                game.chooseDiceNumber(cell + 1);
                std::printf("dice-click: x=%d y=%d cell=%d chosen=%d error=0\n", dx, dy, cell, cell + 1);
            } else {
                std::printf("dice-click: x=%d y=%d cell=-1 chosen=0 error=1\n", dx, dy);
            }
        }
    }
    if (!objArg.empty()) {
        size_t pos = 0;
        while (pos < objArg.size()) {
            size_t comma = objArg.find(',', pos);
            std::string tok = objArg.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            size_t colon = tok.find(':');
            int type = std::atoi(tok.substr(0, colon).c_str());
            int node = colon == std::string::npos ? 0 : std::atoi(tok.substr(colon + 1).c_str());
            if (type >= 1 && type <= 18 && node >= 1 && node < (int)map.nodes.size())
                game.debugPlaceObject(type, node);
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
    // 破产相关放置在站位/到达测试钩子之前，便于构造“破产者原地变乞丐”的场景。
    if (!debugBankruptArg.empty()) game.debugBankrupt(std::atoi(debugBankruptArg.c_str()));
    if (standArg > 0) game.debugStand(standArg);
    if (!standPArg.empty()) {
        int pi = 0, nd = 0;
        if (std::sscanf(standPArg.c_str(), "%d:%d", &pi, &nd) == 2) game.debugStandPlayer(pi, nd);
    }
    if (!standRefArg.empty()) {
        int pi = 0;
        unsigned int rf = 0;
        if (std::sscanf(standRefArg.c_str(), "%d:%u", &pi, &rf) == 2) game.debugStandPlayerOnRef(pi, rf);
    }
    if (arriveArg >= 0) game.debugArrive(arriveArg);
    if (arrivePassArg >= 0) game.debugArrivePass(arrivePassArg);
    if (giveGodArg > 0 && giveGodArg <= 15) game.debugGiveGod(giveGodArg);
    if (bombArg >= 0) game.debugAttachBomb(bombArg);
    if (!giveCardArg.empty()) {
        // Accept one "P:ID" or a comma-separated list "P:ID,P:ID,...".
        size_t pos = 0;
        while (pos <= giveCardArg.size()) {
            size_t comma = giveCardArg.find(',', pos);
            std::string item = giveCardArg.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
            int pi = 0, id = 0;
            if (std::sscanf(item.c_str(), "%d:%d", &pi, &id) == 2 && id >= 1 && id <= 30) game.debugGiveCardTo(pi, id);
            if (comma == std::string::npos) break;
            pos = comma + 1;
        }
    }
        if (!giveToolArg.empty()) {
            int pi = 0, id = 0;
            if (std::sscanf(giveToolArg.c_str(), "%d:%d", &pi, &id) == 2 && id >= 1 && id <= 13) game.debugGiveToolTo(pi, id);
        }
    if (!giveInsArg.empty()) {
        int pi = 0, days = 0;
        if (std::sscanf(giveInsArg.c_str(), "%d:%d", &pi, &days) == 2) game.debugGiveInsurance(pi, days);
    }
    if (!giveHotelArg.empty()) {
        int pi = 0, days = 0;
        if (std::sscanf(giveHotelArg.c_str(), "%d:%d", &pi, &days) == 2) game.debugHotelStay(pi, days);
    }
    // M1.75：测试用状态设置（1 住宿 2 消失 3 坐牢 4 住院 5 冬眠 6 梦游）
    for (const std::string &spec : giveStatusArgs) {
        int pi = 0, kind = 0, days = 0;
        if (std::sscanf(spec.c_str(), "%d:%d:%d", &pi, &kind, &days) == 3 && pi >= 0 && pi < game.numPlayers()) {
            PlayerState &q = game.player(pi);
            if (kind == 1) q.hotelDays = days;
            else if (kind == 2) q.transitDays = days;
            else if (kind == 3) q.prisonDays = days;
            else if (kind == 4) q.hospitalDays = days;
            else if (kind == 5) q.sleepDays = days;
            else if (kind == 6) q.sleepwalkDays = days;
        }
    }
    if (giveGodLateArg > 0 && giveGodLateArg <= 15) game.debugGiveGod(giveGodLateArg);
    if (!givePointsArg.empty()) {
        int pi = 0, n = 0;
        if (std::sscanf(givePointsArg.c_str(), "%d:%d", &pi, &n) == 2) game.debugSetPointsTo(pi, n);
    }
    if (!setDepositArg.empty()) {
        int pi = 0, n = 0;
        if (std::sscanf(setDepositArg.c_str(), "%d:%d", &pi, &n) == 2) game.debugSetDeposit(pi, n);
    }
    if (!setSfinArg.empty()) {
        int pi = 0, n = 0;
        if (std::sscanf(setSfinArg.c_str(), "%d:%d", &pi, &n) == 2) game.debugSetSpecialFinance(pi, n);
    }
    if (!setVehicleArg.empty()) {
        int pi = 0, n = 0;
        if (std::sscanf(setVehicleArg.c_str(), "%d:%d", &pi, &n) == 2) game.debugSetVehicle(pi, n);
    }
    if (!setDiceArg.empty()) game.debugSetDiceTotal(std::atoi(setDiceArg.c_str()));
    if (!goPosArg.empty()) {
        int x = 180, y = 120;
        if (std::sscanf(goPosArg.c_str(), "%d,%d", &x, &y) == 2) {
            gGoX = std::clamp(x, 0, 568);
            gGoY = std::clamp(y, 0, 413);
        }
    }
    if (!goDiceArg.empty()) game.setDiceCount(std::atoi(goDiceArg.c_str()));
    if (!stopDaysArg.empty()) game.debugSetStopDays(std::atoi(stopDaysArg.c_str()));
    if (!turtleDaysArg.empty()) game.debugSetTurtleDays(std::atoi(turtleDaysArg.c_str()));
    if (!admitHospitalArg.empty()) {
        int pi = 0, n = 0;
        if (std::sscanf(admitHospitalArg.c_str(), "%d:%d", &pi, &n) == 2) game.debugAdmitHospital(pi, n);
    }
    if (!admitPrisonArg.empty()) {
        int pi = 0, n = 0;
        if (std::sscanf(admitPrisonArg.c_str(), "%d:%d", &pi, &n) == 2) game.debugAdmitPrison(pi, n);
    }
    if (aiShopArg >= 0) game.debugAiShop(aiShopArg);
    if (shopAtArg > 0) game.debugShopAt(shopAtArg);
    for (const std::string &spec : stockGiveArgs) {
        int pi = 0, slot = 0, n = 0;
        double cost = 0;
        int got = std::sscanf(spec.c_str(), "%d:%d:%d:%lf", &pi, &slot, &n, &cost);
        if (got >= 3) game.debugGiveStock(pi, slot, n, got >= 4 ? cost : 0);
    }
    if (!stockSetArg.empty()) {
        int slot = 0, forced = 0, suspend = 0;
        double price = 0, prev = 0;
        if (std::sscanf(stockSetArg.c_str(), "%d:%lf:%lf:%d:%d", &slot, &price, &prev, &forced, &suspend) >= 3)
            game.debugSetStock(slot, price, prev, forced, suspend);
    }
    if (stockMsgTestArg >= 0) {
        // M2.55 呈现测试：涨停/跌停消息框（1s、右移100）或 AI 买卖公告（1.5s）。
        std::string txt;
        int dur = 1500;
        int xo = 0;
        if (stockMsgTestArg == 0) { txt = "漲停無法買進！"; dur = 1000; xo = 100; }
        else if (stockMsgTestArg == 1) { txt = "跌停無法賣出！"; dur = 1000; xo = 100; }
        else if (stockMsgTestArg == 2 || stockMsgTestArg == 3) {
            const int pi = std::min(1, game.numPlayers() - 1);
            const std::string who = kCharacterNames[game.player(pi).character];
            const std::string sn = game.stocks().empty() ? std::string("台塑") : game.stocks()[0].name;
            txt = who + "\n\n" + (stockMsgTestArg == 2 ? "買進" : "賣出") + sn + "10張";
        }
        if (!txt.empty()) {
            beginPassiveAnnounce(0, txt, dur, xo);
            std::printf("stock-msg-test: dur=%d xo=%d text=%s\n", dur, xo, txt.c_str());
        }
    }
    auto stockDrainEvents = [&]() {
        for (const auto &pa : game.takePassiveAnnounceEvents()) {
            std::string one = pa.text;
            for (char &c : one)
                if (c == '\n') c = '|';
            std::printf("stock-ui-announce: card=%d dur=%d xo=%d text=%s\n", pa.cardId, pa.durationMs, pa.xOffset,
                        one.c_str());
        }
    };
    if (aiStockSellTestArg > -2) {
        game.openStockMarket();
        bool ok = false;
        for (int k = 0; k < 200 && !ok; ++k) ok = game.debugAiStockSell(aiStockSellTestArg);
        std::printf("ai-stock-sell-test: pi=%d ok=%d\n", aiStockSellTestArg, ok ? 1 : 0);
        stockDrainEvents();
    }
    if (aiStockBuyTestArg > -2) {
        game.openStockMarket();
        bool ok = false;
        for (int k = 0; k < 200 && !ok; ++k) ok = game.debugAiStockBuy(aiStockBuyTestArg);
        std::printf("ai-stock-buy-test: pi=%d ok=%d\n", aiStockBuyTestArg, ok ? 1 : 0);
        stockDrainEvents();
    }
    if (stockUiBuyArg > -2) {
        if (stockUiBuyArg >= 0) {
            game.openStockMarket();
            game.stockSelectRow(stockUiBuyArg);
            stockHumanBuyClick(game, stockUiBuyArg);
        }
        std::printf("stock-ui-buy: slot=%d status=%d suspended=%d input=%d keypad=%d purpose=%d\n", stockUiBuyArg,
                    game.stockStatus(stockUiBuyArg), game.stockSuspended(stockUiBuyArg) ? 1 : 0,
                    game.stockInputMode(), gKeypad.open ? 1 : 0, gKeypadPurpose);
        stockDrainEvents();
    }
    if (stockUiSellArg > -2) {
        if (stockUiSellArg >= 0) {
            game.openStockMarket();
            game.stockSelectRow(stockUiSellArg);
            stockHumanSellClick(game, stockUiSellArg);
        }
        std::printf("stock-ui-sell: slot=%d status=%d suspended=%d shares=%d input=%d keypad=%d purpose=%d\n",
                    stockUiSellArg, game.stockStatus(stockUiSellArg), game.stockSuspended(stockUiSellArg) ? 1 : 0,
                    game.playerStock(game.current(), stockUiSellArg).shares, game.stockInputMode(),
                    gKeypad.open ? 1 : 0, gKeypadPurpose);
        stockDrainEvents();
    }
    if (!stockBuyArg.empty()) {
        int slot = 0, n = 0;
        if (std::sscanf(stockBuyArg.c_str(), "%d:%d", &slot, &n) == 2) game.buyStock(0, slot, n, true);
    }
    if (!stockSellArg.empty()) {
        int slot = 0, n = 0, mode = 1;
        if (std::sscanf(stockSellArg.c_str(), "%d:%d:%d", &slot, &n, &mode) >= 2) game.sellStock(0, slot, n, mode);
    }
    if (!stockCommitArg.empty()) {
        int slot = 0, mode = 0, n = 0;
        if (std::sscanf(stockCommitArg.c_str(), "%d:%d:%d", &slot, &mode, &n) == 3) {
            game.openStockMarket();
            game.stockSelectRow(slot);
            game.stockOpenInput(mode);
            std::string digits = std::to_string(n);
            for (char ch : digits) game.stockInputKey(ch);
            game.stockInputCommit();
            game.closeStockMarket();
        }
    }
    if (!stockKeypadArg.empty()) {
        // M1.25 测试：打开股市并弹出数量键盘（不提交；配合 --keypad-codes 测试 Enter/取消）
        int slot = 0, mode = 1;
        if (std::sscanf(stockKeypadArg.c_str(), "%d:%d", &slot, &mode) >= 1) {
            game.openStockMarket();
            game.stockSelectRow(slot);
            game.stockOpenInput(mode == 2 ? 2 : 1);
            keypadOpen(game.stockInputMax());
            gKeypadPurpose = 1;
            std::printf("stock-keypad: mode=%d shares=%d deposit=%d max=%lld\n", game.stockInputMode(),
                        game.playerStock(game.current(), game.stockSelected()).shares,
                        (int)game.player(game.current()).deposit, gKeypad.maxVal);
        }
    }
    for (int k = 0; k < stockDailyArg; ++k) game.debugStockDaily();
    if (stockDivArg) game.debugStockDividends();
    // 企业覆盖放在股市/公司初始化之后，避免 initStocks 用默认股东覆盖控制器（测试钩子）
    for (const std::string &spec : companySetArgs) {
        int ci = 0, ctrl = 0, cat = 0, fee = 0;
        if (std::sscanf(spec.c_str(), "%d:%d:%d:%d", &ci, &ctrl, &cat, &fee) == 4)
            game.debugSetCompany(ci, ctrl, cat, fee);
    }
    if (bankAtArg > 0) game.debugBankAt(bankAtArg);
    if (bankPassTestArg) {
        const bool opened = game.debugBankPass();
        const bool askAtm = game.asking() && game.askKind() == Game::AskKind::BankAtm;
        const int steps0 = game.remainingSteps();
        if (opened) game.bankFinishAtm();
        std::printf("bank-pass-test: opened=%d askAtm=%d steps=%d phaseAfter=%d stepsAfter=%d\n",
                    opened ? 1 : 0, askAtm ? 1 : 0, steps0, (int)game.phase(), game.remainingSteps());
    }
    if (companyArg >= 0) game.debugCompany(companyArg);
    if (subscribeCiArg >= 0) game.debugSubscribe(subscribeCiArg);
    if (surrenderArg) game.surrenderCurrent();
    if (fateArg >= 0) game.debugFate(fateArg);
    if (standLandArg > 0) game.debugStandOnRef((uint32_t)(2000 + standLandArg));
    if (settleLandArg >= 0) game.debugSettleLand(settleLandArg);
    if (!debugMagicArg.empty()) {
        int g = 0, m = 0;
        if (std::sscanf(debugMagicArg.c_str(), "%d:%d", &g, &m) == 2) game.debugMagicHouse(g, m);
    }
    if (settleFacArg >= 0) game.debugSettleFacility(settleFacArg);
    for (const std::string &rs : researchSeedArgs) {
        int rf = -1, rit = 0, rtu = 0;
        if (std::sscanf(rs.c_str(), "%d:%d:%d", &rf, &rit, &rtu) == 3) game.debugSetResearch(rf, rit, rtu);
    }
    if (researchInfoArg >= 0 && researchInfoArg < (int)game.facilities().size()) {
        const Facility &rf = game.facilities()[(size_t)researchInfoArg];
        std::printf("research idx=%d type=%d owner=%d level=%d item=%d turns=%d asking=%d ask=%d\n",
                    researchInfoArg, (int)rf.type, (int)rf.owner, (int)rf.level, (int)rf.researchItem,
                    (int)rf.researchTurns, (int)game.asking(), (int)game.askKind());
    }
    for (int k = 0; k < researchTicksArg; ++k) game.debugTickResearch(0);
    for (const std::string &spec : monthStatsArgs) {
        int p = 0, loss = 0, gain = 0, days = 0;
        if (std::sscanf(spec.c_str(), "%d:%d:%d:%d", &p, &loss, &gain, &days) == 4 && p >= 0 &&
            p < game.numPlayers()) {
            PlayerState &pl = game.player(p);
            pl.monthLoss = loss;
            pl.monthGain = gain;
            pl.monthBadDays = days;
        }
    }
    for (const std::string &spec : aiSetArgs) {
        int p = 0, ap = 0, temp = 0, card = 1, tool = 1, cash = 50, stock = 30;
        if (std::sscanf(spec.c_str(), "%d:%d:%d:%d:%d:%d:%d", &p, &ap, &temp, &card, &tool, &cash, &stock) >= 2 &&
            p >= 0 && p < game.numPlayers()) {
            game.setAutopilot(p, ap != 0);
            game.setAiConfig(p, temp, card != 0, tool != 0, cash, stock);
        }
    }
    for (const std::string &spec : tradeAddArgs) {
        int p = 0, kind = 0, item = 0, price = 0, shares = 0;
        int got = std::sscanf(spec.c_str(), "%d:%d:%d:%d:%d", &p, &kind, &item, &price, &shares);
        if (got >= 4) {
            int rc = game.tradeAdd(p, kind, item, price, shares);
            std::printf("trade-add %s -> slot %d\n", spec.c_str(), rc);
        }
    }
    for (const std::string &spec : tradeBuyArgs) {
        int b = 0, s = 0, slot = 0;
        if (std::sscanf(spec.c_str(), "%d:%d:%d", &b, &s, &slot) == 3) {
            int rc = game.tradeBuy(b, s, slot);
            std::printf("trade-buy %s -> %d\n", spec.c_str(), rc);
            for (const auto &pa : game.takePassiveAnnounceEvents()) {
                std::string one = pa.text;
                for (char &c : one)
                    if (c == '\n') c = '|';
                std::printf("trade-announce style=%d dur=%d text=%s\n", pa.style, pa.durationMs, one.c_str());
            }
        }
    }
    game.setView(st.rot, st.zoom);
    if (openStockArg) {
        game.openStockMarket();
        if (stockSelArg >= 0) game.stockSelectRow(stockSelArg);
        if (stockViewArg == 1) game.stockSetView(1);
        else if (stockViewArg == 2) game.stockOpenInfo();
    }
    if (stockRightClickArg && game.stockOpen()) {
        const int sfx = stockRightClick(game);
        std::printf("stock-rightclick: open=%d view=%d sfx=%d\n", game.stockOpen() ? 1 : 0, game.stockView(), sfx);
    }
    if (useCardId > 0) {
        const PlayerState &h = game.player(game.current());
        for (int s = 0; s < 15; ++s) {
            if (h.cards[s] == useCardId) {
                game.useCardSlot(s);
                break;
            }
        }
    }
    if (stockCardCloseArg && game.stockOpen()) {
        const int sfx = stockRightClick(game);
        int cnt = 0;
        const PlayerState &h = game.player(game.current());
        for (int s = 0; s < 15; ++s) if (h.cards[s] != 0) ++cnt;
        std::printf("stock-card-close: open=%d view=%d sfx=%d cardPanel=%d cards=%d\n",
                    game.stockOpen() ? 1 : 0, game.stockView(), sfx,
                    game.cardPanelOpen() ? 1 : 0, cnt);
    }
    if (stockPickArg >= 0) game.stockCardPick(stockPickArg);
    if (auctionArg > 0) game.debugAuction(auctionArg);
    if (auctionPressArg >= 0) gAuctionBtnDown = std::clamp(auctionPressArg, 0, 6);
    if (auctionRightClickArg && game.auctionOpen()) {
        const int turn0 = game.auctionTurn();
        const bool handled = auctionRightClick(game);
        std::printf("auction-rightclick: running=%d handled=%d turn0=%d turn1=%d\n",
                    game.auctionRunning() ? 1 : 0, handled ? 1 : 0, turn0, game.auctionTurn());
    }
    if (!auctionClickArg.empty() && game.auctionOpen()) {
        double cx = 0, cy = 0;
        if (std::sscanf(auctionClickArg.c_str(), "%lf,%lf", &cx, &cy) == 2) {
            const int btn = auctionButtonAt(cx, cy);
            if (!game.auctionRunning()) {
                if (!game.auctionSkipResultSpeech() && !game.auctionCelebrating()) game.auctionDismiss();
            } else {
                const int t = game.auctionTurn();
                if (t >= 0 && t < game.numPlayers() && !game.players()[t].ai) {
                    const int adds[5] = {100, 500, 1000, 5000, 10000};
                    if (btn == 0) game.auctionPass(t);
                    else if (btn == 6) game.auctionFold(t);
                    else if (btn >= 1 && btn <= 5) game.auctionBid(t, adds[btn - 1]);
                }
            }
            std::printf("auction-click %s -> btn=%d running=%d price=%d high=%d turn=%d result=%d\n",
                        auctionClickArg.c_str(), btn, (int)game.auctionRunning(), game.auctionPrice(),
                        game.auctionHighBidder(), game.auctionTurn(), game.auctionResult());
        }
    }
    if (!pickEdgeTestArg.empty()) { // M1.55：点选器边缘卷动确定性测试钩子
        int px = 200, py = 200, ticks = 1, rot = 0;
        double camX0 = 1152.0, camY0 = 1152.0;
        const size_t colon = pickEdgeTestArg.find(':');
        const std::string pt = pickEdgeTestArg.substr(0, colon);
        const size_t comma = pt.find(',');
        if (comma != std::string::npos) {
            px = std::atoi(pt.substr(0, comma).c_str());
            py = std::atoi(pt.substr(comma + 1).c_str());
        }
        if (colon != std::string::npos) {
            std::string rest = pickEdgeTestArg.substr(colon + 1);
            std::vector<std::string> parts;
            size_t s0 = 0;
            while (s0 <= rest.size()) {
                const size_t c = rest.find(':', s0);
                parts.push_back(rest.substr(s0, c == std::string::npos ? std::string::npos : c - s0));
                if (c == std::string::npos) break;
                s0 = c + 1;
            }
            if (parts.size() > 0) ticks = std::max(0, std::atoi(parts[0].c_str()));
            if (parts.size() > 1) rot = std::atoi(parts[1].c_str());
            if (parts.size() > 2) camX0 = std::atof(parts[2].c_str());
            if (parts.size() > 3) camY0 = std::atof(parts[3].c_str());
        }
        ViewState tst;
        tst.rot = ((rot % 8) + 8) % 8;
        tst.camX = camX0;
        tst.camY = camY0;
        const int dir = pickEdgeDirAt((float)px, (float)py);
        pickScrollReset();
        pickEdgeUpdate(dir);
        std::printf("pick-edge: at=(%d,%d) dir=%d rot=%d cam0=(%d,%d)\n", px, py, dir, tst.rot, (int)tst.camX, (int)tst.camY);
        for (int t = 0; t < ticks; ++t) {
            pickScrollAdvance(tst, 0.05);
            std::printf("pick-edge: tick=%d speed=%d cam=(%d,%d)\n", t + 1, gPickScrollSpeed, (int)tst.camX, (int)tst.camY);
        }
        pickScrollReset();
    }
    if (pickArg != 0) {
        const MapData &md = map;
        auto doPick = [&](int inst) {
            double tx = 0, ty = 0;
            if (instancePos(game, md, inst, tx, ty)) game.pickAt(inst, tx, ty);
        };
        doPick(pickArg);
        if (pickArg2 != 0) doPick(pickArg2);
    }
    if (cancelPickArg) game.cancelPick();
    if (reactionPeekArg) {
        if (!game.reactionActive()) game.pollReaction(0.0);
        if (game.reactionActive()) {
            std::string rt = game.reaction().text;
            for (char &c : rt) if (c == '\n') c = '|';
            std::printf("reaction-peek: active=1 player=%d face=%d text=%s\n",
                        game.reaction().player, game.reaction().face, rt.c_str());
        } else {
            std::printf("reaction-peek: active=0\n");
        }
    }
    long long bankInput = 0;
    int bankPrompt = 0;
    // M1.24：银行目录最大可输入金额（1=贷款、2=还款、3=週轉、4=歸還）
    auto bankMaxFor = [&](int which) -> long long {
        if (which == 3) {
            int t = 0, u = 0, l = 0;
            game.bankFinanceInfo(t, u, l);
            return (long long)l;
        }
        const PlayerState &p = game.player(game.current());
        if (which == 4) return (long long)p.specialFinance;
        if (which == 1) return std::max<long long>(0, game.wealth(game.current()) - p.loan);
        if (which == 2) return std::min<long long>((long long)p.cash + p.deposit, p.loan);
        return 0;
    };
    auto openBankPrompt = [&](int which) {
        bankPrompt = which;
        keypadOpen(bankMaxFor(which));
    };
    auto closeBankPrompt = [&]() {
        bankPrompt = 0;
        keypadClose();
    };
    // M1.23：董事长室台词框（#0086/#0087/#0089/#0090/#0091；fcn_0044ee18：2000ms、可点击跳过）
    const Uint32 kChairSpeechMs = 2000u;
    auto chairSay = [&](int kind) {
        gChairSpeech = kind;
        gChairSpeechStart = SDL_GetTicks();
    };
    auto chairSpeechEnd = [&]() {
        const int kind = gChairSpeech;
        if (kind == 0) return;
        gChairSpeech = 0;
        if (!(game.asking() && game.askKind() == Game::AskKind::BankChairman)) return;
        if (kind == 2) {
            gChairPress = 0;
            openBankPrompt(3);
        } else if (kind == 3) {
            gChairPress = 0;
            openBankPrompt(4);
        } else if (kind == 5) {
            gChairPress = 0;
            gBankHover = 0;
            game.bankChairmanLeave();
        }
    };
    // M3.18：银行大厅松开点击处理（09 §7.7：董事长室窗、申请贷款、偿还贷款、EXIT）。
    // 返回应播放的界面音效（0=无；交互层用 uiSfx 播放，无头测试忽略）。
    auto bankLobbyClick = [&](double lx, double ly) -> int {
        if (bankPrompt != 0 || !(game.asking() && game.askKind() == Game::AskKind::BankCounter)) return 0;
        const PlayerState &bp = game.player(game.current());
        if (game.bankChairmanAvailable() && lx >= 268 && lx < 592 && ly >= 51 && ly < 274) {
            bankPrompt = 0;
            bankInput = 0;
            gChairPress = 0;
            game.bankEnterChairman();
            if (game.askKind() == Game::AskKind::BankChairman) chairSay(1);
            return 1;
        }
        if (lx >= 282 && lx < 408 && ly >= 324 && ly < 366) {
            if (bankLobbyLoanAllowed(bp)) {
                openBankPrompt(1);
                game.enqueueVoice(78); // #78：請輸入您要貸款的金額！
                return 1;
            }
            return 0;
        }
        if (lx >= 470 && lx < 590 && ly >= 326 && ly < 366) {
            if (bankLobbyRepayAllowed(bp)) {
                openBankPrompt(2);
                game.enqueueVoice(82); // #82：請輸入您預備還款的金額！
                return 1;
            }
            return 0;
        }
        if (lx >= 548 && lx < 628 && ly >= 431 && ly < 471) {
            gBankHover = 0;
            game.bankCounterLeave();
            return 4;
        }
        return 0;
    };
    // M1.24：数量键盘 Enter 提交（1=贷款、2=还款、3=週轉、4=歸還；歸還不足时 chairman 说玩笑话并重开键盘）
    auto bankPromptEnter = [&]() {
        int val = (int)std::min<long long>(keypadValue(), 2000000000LL);
        bool keepPrompt = false;
        if (bankPrompt == 1) game.bankLoan(val);
        else if (bankPrompt == 2) game.bankRepay(val);
        else if (bankPrompt == 3) {
            int t = 0, u = 0, l = 0;
            game.bankFinanceInfo(t, u, l);
            int v = std::min(val, l);
            if (v > 0) {
                game.bankFinanceBorrow(v);
                gChairSpeech = 0;
            }
        } else if (bankPrompt == 4) {
            const PlayerState &bp = game.player(game.current());
            int v = std::min(val, bp.specialFinance);
            if (v > 0 && !game.bankFinanceRepay(v)) {
                keepPrompt = true;
                chairSay(4);
            } else if (v > 0) {
                gChairSpeech = 0;
            }
        }
        if (keepPrompt) openBankPrompt(4);
        else closeBankPrompt();
    };
    // M1.77：交易公布栏状态提前声明，供键盘提交/取消 lambda 引用（purpose 3/4）
    TradeUiState tradeUi;
    // M1.25：原版数量键盘（fcn_00453544）用于股市买卖数量与一级市场认购张数（purpose 1/2）
    auto keypadCommit = [&]() {
        if (!gKeypad.open) return;
        if (gKeypadPurpose == 1) {
            const int v = (int)std::min<long long>(keypadValue(), 2000000000LL);
            game.stockCommitQuantity(v);
            keypadClose();
            gKeypadPurpose = 0;
        } else if (gKeypadPurpose == 2) {
            const int v = (int)std::min<long long>(keypadValue(), 2000000000LL);
            game.stockSubscribeCommit(v);
            keypadClose();
            gKeypadPurpose = 0;
        } else if (gKeypadPurpose == 3 || gKeypadPurpose == 4) {
            tradeKeypadCommit(tradeUi, game);
        } else {
            bankPromptEnter();
        }
    };
    auto keypadCancel = [&]() {
        if (!gKeypad.open) return;
        if (gKeypadPurpose == 1) {
            game.stockInputCancel();
            keypadClose();
            gKeypadPurpose = 0;
        } else if (gKeypadPurpose == 2) {
            game.stockSubscribeCancel();
            keypadClose();
            gKeypadPurpose = 0;
        } else if (gKeypadPurpose == 3 || gKeypadPurpose == 4) {
            tradeKeypadCancel(tradeUi, game);
        } else {
            closeBankPrompt();
        }
    };
    // M1.43：读档测试钩子提前到 --sim 之前，使 --load-test/--orig-load 载入的状态可以被模拟。
    if (!loadTestArg.empty()) {
        bool ok = false;
        SavePreview pv;
        if (peekSaveInfo(loadTestArg, pv) && pv.valid) {
            if (loadMapForGmap(pv.gmap)) {
                game.setMapIndex(pv.gmap);
                ok = pv.original ? game.loadOriginalSave(loadTestArg) : game.loadFromFile(loadTestArg);
                if (ok) game.setMapIndex(pv.gmap);
            }
        } else {
            ok = game.loadFromFile(loadTestArg);
        }
        std::printf("load %s -> %d\n", loadTestArg.c_str(), ok ? 1 : 0);
        if (ok) { // M1.06/M1.13/M1.16
            refreshPlayerFrames();
            resetStartDropUnplaced(game, dropAnimArg || (shot.empty() && simTicks <= 0 && game.animationEnabled()));
            gPlayAgainUi = false;
            gEndFlowHandled = false;
            gStageClear.active = false;
            gGodFx = GodFxState();
            gGodFxPending.clear();
        }
    }
    if (!origLoadArg.empty()) {
        bool ok = game.loadOriginalSave(origLoadArg);
        std::printf("orig-load %s -> %d\n", origLoadArg.c_str(), ok ? 1 : 0);
        if (ok) {
            refreshPlayerFrames();
            resetStartDropUnplaced(game, dropAnimArg || (shot.empty() && simTicks <= 0 && game.animationEnabled()));
            gPlayAgainUi = false;
            gEndFlowHandled = false;
            gStageClear.active = false;
            gGodFx = GodFxState();
            gGodFxPending.clear();
            const PlayerState &p0 = game.player(game.current());
            std::printf("orig-load state: date=%04d-%02d-%02d players=%d current=%d char=%d node=%d cash=%d deposit=%d loan=%d points=%d days=%d fund=%d priceIndex=%d traffic=%d deadline=%d\n",
                        game.dateYear(), game.dateMonth(), game.dateDay(), game.numPlayers(), game.current(),
                        p0.character, p0.node, p0.cash, p0.deposit, p0.loan, p0.points, game.daysElapsed(), game.fund(),
                        game.priceIndex(), game.trafficMode(), game.landDeadlineIndex());
            int owned = 0, facOwned = 0;
            for (size_t i = 1; i < game.lands().size(); ++i)
                if (game.lands()[i].owner > 0) ++owned;
            for (int pi = 0; pi < game.numPlayers(); ++pi) {
                const PlayerState &pp = game.player(pi);
                std::printf("orig-player %d: char=%d ai=%d active=%d cash=%d deposit=%d loan=%d points=%d node=%d veh=%d\n",
                            pi, pp.character, pp.ai ? 1 : 0, pp.active ? 1 : 0, pp.cash, pp.deposit, pp.loan, pp.points,
                            pp.node, pp.vehicle);
            }
            (void)facOwned;
            std::printf("orig-load lands=%d/%zu objects=%zu stocks=%zu\n", owned, game.lands().size(),
                        game.objects().size(), game.stocks().size());
            const PlayerState &pc = game.player(game.current());
            st.camX = pc.x;
            st.camY = pc.y;
            follow = true;
        }
    }
    if (loadUseToolIdArg > 0) game.useToolId(loadUseToolIdArg);
    if (snapshotRestoreArg >= 0) {
        game.debugRestoreSnapshot(snapshotRestoreArg);
        int vc = 0;
        for (int k = 0; k < 4; ++k)
            if (game.snapshotValid(k)) ++vc;
        const PlayerState &sp = game.player(0);
        std::printf("snapshot-restore %d valid=%d count=%d date=%04d-%02d-%02d node0=%d cash0=%d days=%d priceIndex=%d current=%d\n",
                    snapshotRestoreArg, game.snapshotValid(snapshotRestoreArg) ? 1 : 0, vc,
                    game.dateYear(), game.dateMonth(), game.dateDay(), sp.node, sp.cash,
                    game.daysElapsed(), game.priceIndex(), game.current());
    }
    // M1.45 测试：通关标记与结束流程分类
    if (!mapClearedArg.empty()) {
        const char *s = mapClearedArg.c_str();
        while (*s) {
            char *e = nullptr;
            long v = std::strtol(s, &e, 10);
            if (e == s) break;
            if (v >= 0 && v < 4) game.setMapCleared((int)v, true);
            s = e;
            while (*s == ',' || *s == ' ') ++s;
        }
    }
    if (endTestArg >= 0) {
        game.debugForceEnd(endTestArg);
        const EndFlowAction act = endFlowAction(game, gmap);
        std::printf("end-test: code=%d action=%d cleared=%d%d%d%d\n", endTestArg, (int)act, game.mapCleared(0) ? 1 : 0,
                    game.mapCleared(1) ? 1 : 0, game.mapCleared(2) ? 1 : 0, game.mapCleared(3) ? 1 : 0);
        if (act == EndFlowAction::StageClearNewGame || act == EndFlowAction::StageClearTitle) {
            stageClearStart(game, gmap, act == EndFlowAction::StageClearTitle ? 1 : 0);
            for (int t = 0; t < endTicksArg; ++t) stageClearTick(gStageClear);
        } else if (act == EndFlowAction::Ending) {
            const int stage = gmap >> 2;
            std::printf("ending: stage=%d avi=%s exit=1\n", stage, endingAviLog(stage, 0));
        }
    }
    // M2.12 测试：无头推进魔法屋状态机并打印 step/line 变化（--debug-magic g:-1 --magic-timeline <sec>）
    if (magicTimelineArg > 0.0 && game.asking() && game.askKind() == Game::AskKind::MagicHouse) {
        Audio tAudio;
        tAudio.init(&assets.archive(Archive::Effect), &assets.archive(Archive::Speaking), gameDir);
        gMagicUi = MagicUiState();
        gMagicUi.step = 1;
        gMagicUi.lineId = 37;
        gMagicUi.lineTime = 0.0;
        tAudio.stopVoice();
        game.clearVoiceQueue();
        game.enqueueVoice(37);
        int lastStep = -1, lastLine = -1;
        const int totalFrames = (int)(magicTimelineArg * 60.0 + 0.5);
        for (int f = 0; f < totalFrames; ++f) {
            if (magicTimelineSkipArg && gMagicUi.step == 1 && f == 60) {
                // 模拟 state<3 时左键/右键跳过开场（原版 1978-1990）
                tAudio.stopVoice();
                game.clearVoiceQueue();
                gMagicUi.skipFlag = true;
                gMagicUi.lineId = 0;
                gMagicUi.lineTime = 0.0;
                gMagicUi.step = 4;
                gMagicUi.countdown = 1;
                gMagicUi.tickTime = 0.0;
                gMagicUi.mouthHold = 0;
            }
            if (magicTimelineCastArg >= 0 && magicTimelineCastArg <= 11 && gMagicUi.step == 7) {
                // 模拟 state==7 点击符号（原版 2040-2093）
                gMagicUi.selected = magicTimelineCastArg;
                gMagicUi.step = 8;
                gMagicUi.castTime = 0.0;
                gMagicUi.flcStarted = false;
                gMagicUi.lineId = 41;
                gMagicUi.lineTime = 0.0;
                gMagicUi.mouthHold = 0;
                tAudio.stopVoice();
                game.clearVoiceQueue();
                game.enqueueVoice(41);
                magicTimelineCastArg = -2; // 只点一次
            }
            int vid;
            while ((vid = game.takeVoiceId()) >= 0) {
                if (!muteArg) tAudio.playVoice(vid);
            }
            int qv = -1;
            if (muteArg) {
                while (game.takeQueuedVoice(qv)) {}
            } else if (!tAudio.voiceBusy()) {
                if (game.takeQueuedVoice(qv)) tAudio.playVoice(qv);
            }
            if (gMagicUi.step != lastStep || gMagicUi.lineId != lastLine) {
                std::printf("magic-timeline t=%.2f step=%d line=%d\n", f / 60.0, gMagicUi.step, gMagicUi.lineId);
                lastStep = gMagicUi.step;
                lastLine = gMagicUi.lineId;
            }
            magicUiTick(gMagicUi, game, tAudio, assets, 1.0 / 60.0);
            if (magicTimelineCastArg == -2 && !game.asking()) {
                std::printf("magic-timeline cast-done t=%.2f ask=%d\n", (f + 1) / 60.0, (int)game.askKind());
                break;
            }
        }
        std::printf("magic-timeline end=%.2f step=%d line=%d\n", magicTimelineArg, gMagicUi.step, gMagicUi.lineId);
    }
    for (int i = 0; i < simTicks; ++i) {
        // M1.90：按模拟 tick 注入“点击/按键跳过结果语音”测试（与交互端 auctionSkipResultSpeech 同一路径）
        for (int st : auctionSkipTicks) {
            if (st == i && game.auctionOpen()) {
                const bool ok = game.auctionSkipResultSpeech();
                std::printf("auction-skip tick=%d ok=%d open=%d stage=%d\n", i, ok ? 1 : 0,
                            game.auctionOpen() ? 1 : 0, game.auctionResultStage());
            }
        }
        for (int st : auctionRightClickTicks) {
            if (st == i && game.auctionOpen()) {
                const int turn0 = game.auctionTurn();
                const bool handled = auctionRightClick(game);
                std::printf("auction-rightclick tick=%d running=%d handled=%d turn0=%d turn1=%d stage=%d open=%d\n",
                            i, game.auctionRunning() ? 1 : 0, handled ? 1 : 0, turn0, game.auctionTurn(),
                            game.auctionResultStage(), game.auctionOpen() ? 1 : 0);
            }
        }
        // M1.06：开局空降（11 §6.4）——每个人在自己第一回合开始时播一次，期间不推进游戏。
        if (gStartDrop.active) {
            const FlcAnimation *fa = startDropAnim(assets, game, gStartDrop.player);
            gStartDrop.time += 1.0 / 60.0;
            if (!fa || gStartDrop.time >= startDropSeconds(fa)) {
                std::printf("startdrop: player %d done\n", gStartDrop.player);
                finishStartDropPlayer(game);
            }
            continue;
        }
        if (gDropEnabled && game.phase() == Game::Phase::Idle && !game.asking()) {
            const int cur = game.current();
            if (cur >= 0 && cur < game.numPlayers() && gStartDrop.pending[cur]) {
                beginStartDrop(game, cur);
                continue;
            }
        }
        // M3.35: advance the magic-house "three fate cards" queue target by target.
        if (game.magicFateActive() && !game.hasPendingFate() && !game.asking()) {
            const bool wasActive = game.magicFateActive();
            const int targetCount = game.magicFateTargetCount();
            game.beginNextMagicFateTarget();
            if (wasActive && !game.magicFateActive())
                std::printf("magic-fate-sequence targets=%d complete=1\n", targetCount);
        }
        if (drive) {
            if (game.asking()) {
                if (game.askKind() == Game::AskKind::BankAtm || game.askKind() == Game::AskKind::BankCounter ||
                    game.askKind() == Game::AskKind::BankChairman) {
                    if (bankArg.empty()) break;
                    size_t semi = bankArg.find(';');
                    std::string tok = semi == std::string::npos ? bankArg : bankArg.substr(0, semi);
                    bankArg = semi == std::string::npos ? std::string() : bankArg.substr(semi + 1);
                    size_t colon = tok.find(':');
                    std::string nm = tok.substr(0, colon);
                    int val = colon == std::string::npos ? 0 : std::atoi(tok.substr(colon + 1).c_str());
                    if (nm.empty() || nm == "stop") break;
                    if (nm == "withdraw") { game.setBankMode(0); game.bankWithdraw(val); }
                    else if (nm == "deposit") { game.setBankMode(1); game.bankDeposit(val); }
                    else if (nm == "finish" || nm == "exitatm") game.bankFinishAtm();
                    else if (nm == "loan") game.bankLoan(val);
                    else if (nm == "repay") game.bankRepay(val);
                    else if (nm == "room") {
                        game.bankEnterChairman();
                        if (game.askKind() == Game::AskKind::BankChairman) chairSay(1);
                    }
                    else if (nm == "finance") {
                        const PlayerState &cp = game.player(game.current());
                        int t = 0, u = 0, l = 0;
                        game.bankFinanceInfo(t, u, l);
                        if (cp.bankStopDays == 0 && l > 0) {
                            game.enqueueVoice(87);
                            chairSay(2);
                        }
                        game.bankFinanceBorrow(val);
                        if (game.askKind() != Game::AskKind::BankChairman) gChairSpeech = 0;
                    }
                    else if (nm == "finrepay") {
                        const PlayerState &cp = game.player(game.current());
                        if (cp.specialFinance > 0) {
                            game.enqueueVoice(89);
                            chairSay(3);
                        }
                        if (!game.bankFinanceRepay(val) && game.askKind() == Game::AskKind::BankChairman)
                            chairSay(4);
                        else if (game.askKind() != Game::AskKind::BankChairman)
                            gChairSpeech = 0;
                    }
                    else if (nm == "chairleave") {
                        game.bankChairmanLeave();
                        gChairSpeech = 0;
                    }
                    else if (nm == "leave") {
                        if (game.askKind() == Game::AskKind::BankChairman) {
                            game.bankChairmanLeave();
                            gChairSpeech = 0;
                        }
                        else game.bankLeave();
                    }
                    else break;
                } else if (game.askKind() == Game::AskKind::FacilityType) {
                    if (answerArg.empty()) break;
                    size_t semi = answerArg.find(';');
                    std::string tok = semi == std::string::npos ? answerArg : answerArg.substr(0, semi);
                    answerArg = semi == std::string::npos ? std::string() : answerArg.substr(semi + 1);
                    if (tok.size() == 1 && tok[0] >= '0' && tok[0] <= '4')
                        game.chooseFacility(tok[0] - '0');
                    else if (tok == "y" || tok == "Y") game.chooseFacility(1);
                    else if (tok == "n" || tok == "N") game.chooseFacility(0);
                    else break; // stop at the question so it can be screenshotted
                } else if (game.askKind() == Game::AskKind::Research) {
                    if (answerArg.empty()) break; // 停在研发选单以便截图
                    size_t semi = answerArg.find(';');
                    std::string tok = semi == std::string::npos ? answerArg : answerArg.substr(0, semi);
                    answerArg = semi == std::string::npos ? std::string() : answerArg.substr(semi + 1);
                    if (!tok.empty() && tok[0] >= '1' && tok[0] <= '5') game.chooseResearch(std::atoi(tok.c_str()));
                    else if (tok == "n" || tok == "N") game.chooseResearch(-1);
                    else break;
                } else if (game.askKind() == Game::AskKind::Lottery) {
                    if (!answerArg.empty() && answerArg[0] >= '0' && answerArg[0] <= '9')
                        game.chooseLotto(std::atoi(answerArg.c_str()));
                    else if (answerArg == "n" || answerArg == "N") game.chooseLotto(-1);
                    else break; // stop at the lottery dialog so it can be screenshotted
                } else if (game.askKind() == Game::AskKind::DiceSelect) {
                    if (diceArg >= 1 && diceArg <= 6) game.chooseDiceNumber(diceArg);
                    else game.chooseDiceNumber(0);
                } else if (game.askKind() == Game::AskKind::Shop) {
                    if (shopArg.empty()) break; // stop at the shop so it can be screenshotted
                    size_t semi = shopArg.find(';');
                    std::string tok = semi == std::string::npos ? shopArg : shopArg.substr(0, semi);
                    shopArg = semi == std::string::npos ? std::string() : shopArg.substr(semi + 1);
                    size_t colon = tok.find(':');
                    std::string nm = tok.substr(0, colon);
                    int val = colon == std::string::npos ? 0 : std::atoi(tok.substr(colon + 1).c_str());
                    if (nm.empty() || nm == "stop") break;
                    if (nm == "card") game.shopBuyCard(val);
                    else if (nm == "tool") game.shopBuyTool(val);
                    else if (nm == "sellcard") game.shopSellCard(val);
                    else if (nm == "selltool") game.shopSellTool(val);
                    else if (nm == "page") game.shopSetPage(val);
                    else if (nm == "leave") game.shopLeave();
                    else break;
                } else if (game.askKind() == Game::AskKind::MagicHouse) {
                    if (magicArg >= 0) {
                        game.enqueueMagicCastVoice();
                        game.chooseMagic(magicArg);
                    }
                    else break; // stop at the magic menu so it can be screenshotted
                } else if (game.askKind() == Game::AskKind::PassiveJiaHuoPick) {
                    if (answerArg.empty()) break;
                    size_t semi = answerArg.find(';');
                    std::string tok = semi == std::string::npos ? answerArg : answerArg.substr(0, semi);
                    answerArg = semi == std::string::npos ? std::string() : answerArg.substr(semi + 1);
                    if (!tok.empty() && tok[0] >= '1' && tok[0] <= '9')
                        game.chooseJiaHuoTarget(std::atoi(tok.c_str()) - 1);
                    else if (tok == "y" || tok == "Y") game.chooseJiaHuoTarget(0);
                    else if (tok == "n" || tok == "N") game.chooseJiaHuoTarget(-1);
                    else break; // stop at the target list so it can be screenshotted
                } else if (game.askKind() == Game::AskKind::BirthdayCard) {
                    if (answerArg.empty()) break; // stop at the card list so it can be screenshotted
                    size_t semi = answerArg.find(';');
                    std::string tok = semi == std::string::npos ? answerArg : answerArg.substr(0, semi);
                    answerArg = semi == std::string::npos ? std::string() : answerArg.substr(semi + 1);
                    if (tok == "n" || tok == "N" || tok == "x" || tok == "X") { game.cancelBirthdayCard(); continue; }
                    if (tok == "y" || tok == "Y") game.chooseBirthdayCard(0);
                    else if (!tok.empty() && tok[0] >= '0' && tok[0] <= '9') game.chooseBirthdayCard(std::atoi(tok.c_str()) - 1);
                    else break;
                } else if (game.askKind() == Game::AskKind::StealPick) {
                    if (answerArg.empty()) break; // stop at the steal window so it can be screenshotted
                    size_t semi = answerArg.find(';');
                    std::string tok = semi == std::string::npos ? answerArg : answerArg.substr(0, semi);
                    answerArg = semi == std::string::npos ? std::string() : answerArg.substr(semi + 1);
                    if (tok == "n" || tok == "N" || tok == "x" || tok == "X") game.cancelStealPick();
                    else if (tok.size() >= 2 && (tok[0] == 'c' || tok[0] == 'C')) game.chooseStealCard(std::atoi(tok.c_str() + 1));
                    else if (tok.size() >= 2 && (tok[0] == 't' || tok[0] == 'T')) game.chooseStealTool(std::atoi(tok.c_str() + 1));
                    else break;
                } else if (game.askKind() == Game::AskKind::SurrenderDeathGod) {
                    // M2.36：台词阶段（1/2/4）与施法 FLC（5）由下方 surrenderUiTick 自动推进；
                    // 仅在阶段 3 目标头像选择时消费测试 token（数字 / y / n|x）。
                    if (game.surrenderStage() == 3) {
                        if (answerArg.empty()) break; // stop at the surrender dialog so it can be screenshotted
                        size_t semi = answerArg.find(';');
                        std::string tok = semi == std::string::npos ? answerArg : answerArg.substr(0, semi);
                        answerArg = semi == std::string::npos ? std::string() : answerArg.substr(semi + 1);
                        if (tok == "n" || tok == "N" || tok == "x" || tok == "X") game.surrenderDeathDecline();
                        else if (tok == "y" || tok == "Y") {
                            const auto &tg = game.deathTargets();
                            if (!tg.empty()) game.chooseDeathTarget(tg[0]);
                        } else if (!tok.empty() && tok[0] >= '1' && tok[0] <= '9') {
                            int k = std::atoi(tok.c_str()) - 1;
                            const auto &tg = game.deathTargets();
                            if (k >= 0 && k < (int)tg.size()) game.chooseDeathTarget(tg[(size_t)k]);
                        } else break;
                    }
                } else if (game.askKind() == Game::AskKind::PassiveFree ||
                           game.askKind() == Game::AskKind::PassiveJiaHuo) {
                    if (answerArg.empty()) break;
                    size_t semi = answerArg.find(';');
                    std::string tok = semi == std::string::npos ? answerArg : answerArg.substr(0, semi);
                    answerArg = semi == std::string::npos ? std::string() : answerArg.substr(semi + 1);
                    if (tok == "y" || tok == "Y") game.answer(true);
                    else if (tok == "n" || tok == "N") game.answer(false);
                    else break;
                } else if (game.askKind() == Game::AskKind::StockAmount) {
                    break; // M1.25：一级市场认购张数由数量键盘处理（无头测试用 --keypad-codes）
                } else {
                    if (answerArg.empty()) break;
                    size_t semi = answerArg.find(';');
                    std::string tok = semi == std::string::npos ? answerArg : answerArg.substr(0, semi);
                    answerArg = semi == std::string::npos ? std::string() : answerArg.substr(semi + 1);
                    if (tok == "y" || tok == "Y") game.answer(true);
                    else if (tok == "n" || tok == "N") game.answer(false);
                    else break; // stop at the first YES/NO question so it can be screenshotted
                }
            } else if (game.phase() == Game::Phase::Idle && !game.player(game.current()).ai &&
                       !game.loanReminderActive()) {
                game.requestRoll();
            }
        }
        if (!game.magicFateActive()) game.update(1.0 / 60.0);
        // 2026-12-27 送医/入狱时序（无头测试没有镜头与动画等待）：按原版顺序一次结算。
        game.settleCustodyImmediate();
        // 无头模式不等对象宣告/台词 UI，直接结算延迟的落地事件。
        game.flushPendingLanding();
        {
            static bool loanWasActive = false;
            static int loanStageSeen = -1;
            if (game.loanReminderActive()) {
                if (!loanWasActive) {
                    std::printf("loan-reminder open player=%d\n", game.loanReminderPlayer());
                    loanWasActive = true;
                    loanStageSeen = -1;
                }
                if (game.loanReminderStage() != loanStageSeen) {
                    loanStageSeen = game.loanReminderStage();
                    std::printf("loan-reminder stage=%d\n", loanStageSeen);
                }
            } else if (loanWasActive) {
                loanWasActive = false;
                loanStageSeen = -1;
                std::printf("loan-reminder close\n");
            }
        }
        while (game.hasPendingFate()) game.applyPendingFate(); // M2.85：无头回归保持即时结算
        while (game.hasPendingNewsStage1()) game.applyPendingNewsStage1(); // M2.90：无头回归保持即时结算
        if (game.auctionOpen())
            gAuctionFace.advance(1.0 / 60.0,
                                 gAuctionSpeakForced || auctionSpeechActiveNow(game),
                                 gAuctionSpeakForced || auctionSpeakingNow(game));
        else gAuctionFace.reset();
        if (game.wheelPending()) { // 转盘：无头模拟按电脑停止帧 39 结算（M1.00）
            WheelRun wr = runWheel(game.wheelKind(), game.wheelStartCell(), 39);
            std::printf("wheel kind=%d start=%d stop=%d cell=%d value=%d\n", wr.kind, wr.start, wr.stop, wr.cell,
                        wr.value);
            game.finishWheel(wr.cell);
        }
        for (int id : game.takeSfxEvents()) std::printf("sfx %d\n", id);
        for (const auto &a : game.takeAiAnnounceEvents())
            std::printf("ai-announce kind=%d id=%d\n", a.first, a.second); // M1.11 电脑用卡/道具宣告事件
        for (const auto &pa : game.takePassiveAnnounceEvents()) {
            std::string one = pa.text;
            for (char &c : one)
                if (c == '\n') c = '|';
            std::printf("passive-announce card=%d text=%s\n", pa.cardId, one.c_str()); // M2.50 被动卡宣告事件
            std::printf("passive-announce-ms: %d\n", pa.durationMs); // M2.73 原版小游戏奖励消息时长
        }
        for (const auto &nd : game.takeNewsDisplayEvents()) {
            std::printf("news-display index=%d category=%d\n", nd.index,
                        (nd.index >= 0 && nd.index < 36) ? kNewsCategory[nd.index] : -1); // M2.61 原版新闻窗口事件
            std::string one = nd.text;
            for (char &c : one) if (c == '\n') c = '|';
            std::printf("news-display-text: %s\n", one.c_str());
        }
        for (const auto &fd : game.takeFateDisplayEvents()) {
            std::string one = fd.text;
            for (char &c : one) if (c == '\n') c = '|';
            std::printf("fate-display index=%d illus=%d text=%s\n", fd.index, fd.illustration, one.c_str());
        }
        for (const auto &ge : game.takeGodFxEvents())
            std::printf("god-fx: player=%d god=%d\n", ge.first, ge.second); // M1.16 神明附身宣告事件
        {
            int fxRes = 0, fxSfx = 0, fxX = 0, fxY = 40;
            bool hasFx = game.takeFestivalAnim(fxRes, fxSfx);
            if (!hasFx) hasFx = game.takeFxAnim(fxRes, fxSfx, fxX, fxY);
            if (hasFx) std::printf("fx res=%d sfx=%d at (%d,%d)\n", fxRes, fxSfx, fxX, fxY);
        }
        // M1.13：失败流程「PLAY AGAIN?」——无头模拟按 --fail-answer 自动回答（1 再来一局 / 0 超时）
        if (game.failureFlow() && failAnswerArg >= 0) {
            const bool again = failAnswerArg != 0;
            game.resolveFailureFlow(again);
            std::printf("fail-flow: answer=%d endCode=%d\n", again ? 1 : 0, game.endCode());
        }
        if (game.asking() && game.askKind() == Game::AskKind::SurrenderDeathGod)
            surrenderUiTick(game, gSdUi, 1.0 / 60.0, assets, nullptr, false, game.hasQueuedVoice());
        for (int vid; (vid = game.takeVoiceId()) >= 0;)
            std::printf("voice %d\n", vid);
        for (int qv; game.takeQueuedVoice(qv);) std::printf("voice %d\n", qv);
    }
    if (sdInfoArg) {
        std::printf("sd-info: ask=%d stage=%d target=%d active=%d%d%d%d god=%d,%d,%d,%d\n",
                    (int)game.askKind(), game.surrenderStage(), game.deathTarget(),
                    (int)game.player(0).active, (int)game.player(1).active,
                    (int)game.player(2).active, (int)game.player(3).active,
                    game.player(0).godId, game.player(1).godId,
                    game.player(2).godId, game.player(3).godId);
        std::printf("sd-music: theme=%d\n", askingUsesMagicMusic(game) ? 8 : 0);
    }
    if (researchInfoArg >= 0 && researchInfoArg < (int)game.facilities().size()) {
        const Facility &rf = game.facilities()[(size_t)researchInfoArg];
        const PlayerState &rp0 = game.player(0);
        std::printf("research-after idx=%d item=%d turns=%d asking=%d ask=%d p0t9=%d p0t10=%d p0t11=%d\n",
                    researchInfoArg, (int)rf.researchItem, (int)rf.researchTurns, (int)game.asking(),
                    (int)game.askKind(), rp0.tools[9], rp0.tools[10], rp0.tools[11]);
    }
    if (!reactionTestArg.empty()) {
        int pi = 0, face = 0;
        const size_t c1 = reactionTestArg.find(':');
        const size_t c2 = c1 == std::string::npos ? std::string::npos : reactionTestArg.find(':', c1 + 1);
        pi = std::atoi(reactionTestArg.substr(0, c1).c_str());
        face = c1 == std::string::npos ? 0 : std::atoi(reactionTestArg.substr(c1 + 1, c2 == std::string::npos ? std::string::npos : c2 - c1 - 1).c_str());
        std::string txt = c2 == std::string::npos ? std::string() : reactionTestArg.substr(c2 + 1);
        if (txt.empty()) txt = "@01";
        game.sayReaction(pi, face, -1, txt, 1e9);
        game.pollReaction(1.0 / 60.0);
        std::printf("reaction-test: active=%d player=%d face=%d text=%s\n", game.reactionActive() ? 1 : 0,
                    game.reaction().player, game.reaction().face, game.reaction().text.c_str());
    }
    if (follow) {
        if (gStartDrop.active) {
            const PlayerState &dp = game.player(gStartDrop.player);
            st.camX = dp.x;
            st.camY = dp.y;
        } else {
            const PlayerState &p = game.player(game.current());
            if (game.dollActive()) {
                st.camX = game.dollX();
                st.camY = game.dollY();
            } else {
                st.camX = p.x;
                st.camY = p.y;
            }
        }
    }

    // --- save / load test hooks ---
    SavePreview saveSlots[6];
    auto slotPathFor = [&](int slot) -> std::string {
        std::string p = saveSlotPath(slot);
        std::error_code ec;
        if (!std::filesystem::exists(p, ec)) {
            std::string q = gameDir + "\\SAVE" + std::to_string(slot) + ".DAT";
            if (std::filesystem::exists(q, ec)) return q;
        }
        return p;
    };
    auto refreshSaveSlots = [&]() {
        for (int s = 0; s < 6; ++s) {
            saveSlots[s] = SavePreview();
            peekSaveInfo(slotPathFor(s), saveSlots[s]);
        }
    };
    refreshSaveSlots();
    int saveUiMode = 0, saveUiHover = saveUiSlotArg;
    if (!origExportArg.empty()) {
        const bool ok = game.saveOriginalFile(origExportArg);
        std::printf("orig-export %s -> %d\n", origExportArg.c_str(), ok ? 1 : 0);
        if (ok) {
            SavePreview pv;
            if (peekSaveInfo(origExportArg, pv))
                std::printf("orig-export info: original=%d gmap=%d date=%04d-%02d-%02d players=%d chars=%d,%d,%d,%d\n",
                            pv.original ? 1 : 0, pv.gmap, pv.year, pv.month, pv.day, pv.numPlayers,
                            pv.characters[0], pv.characters[1], pv.characters[2], pv.characters[3]);
        }
    }
    if (!saveTestArg.empty()) {
        bool ok = game.saveToFile(saveTestArg);
        std::printf("save %s -> %d\n", saveTestArg.c_str(), ok ? 1 : 0);
        refreshSaveSlots();
    }
    if (saveUiArg > 0) {
        saveUiMode = saveUiArg;
        refreshSaveSlots();
    }
    InfoUiState shotInfo;
    if (infoUiArg > 0) {
        shotInfo.open = true;
        shotInfo.player = std::clamp(infoUiArg - 1, 0, std::max(0, game.numPlayers() - 1));
        shotInfo.page = std::clamp(infoPageArg, 0, 2);
        shotInfo.filter = std::clamp(infoFilterArg, 0, 4);
        shotInfo.press = (infoPressArg >= 0 && infoPressArg <= 5) ? infoPressArg : -1;
        shotInfo.scroll = std::max(0, infoScrollArg);
        for (int hk : infoKeyArgs) {
            const bool handled = infoUiKeyAction(game, shotInfo, hk);
            std::printf("info-key act=%d -> page=%d scroll=%d handled=%d\n",
                        hk, shotInfo.page, shotInfo.scroll, handled ? 1 : 0);
        }
    }
    const InfoUiState *shotInfoPtr = shotInfo.open ? &shotInfo : nullptr;
    MonthUiState shotMonth;
    if (monthUiArg >= 0) {
        if (!game.monthReportOpen()) game.debugMonthReport();
        if (monthUiStart(shotMonth, game, assets)) {
            int want = std::clamp(monthUiArg, 0, (int)shotMonth.steps.size() - 1);
            shotMonth.step = want;
            shotMonth.wait = shotMonth.steps[(size_t)want].wait;
        }
        std::printf("month report: n=%d unlucky=%d champion=%d after=%d,%d,%d,%d steps=%d step=%d wait=%.2f\n", shotMonth.n,
                    shotMonth.report.unlucky, shotMonth.report.champion, shotMonth.report.depositAfter[0],
                    shotMonth.report.depositAfter[1], shotMonth.report.depositAfter[2],
                    shotMonth.report.depositAfter[3], (int)shotMonth.steps.size(), shotMonth.step, shotMonth.wait);
        if (monthFaceArg > 0) {
            for (int t = 0; t < monthFaceArg; ++t) monthFaceTick(shotMonth);
            std::printf("month face: ticks=%d pose=%d eyeState=%d eye=%d mouthTimer=%d mouth=%d\n", monthFaceArg,
                        shotMonth.facePose, (int)shotMonth.eyeState, shotMonth.eyeOverlay,
                        (int)shotMonth.mouthTimer, shotMonth.mouthOverlay);
        }
    }
    const MonthUiState *shotMonthPtr = shotMonth.active ? &shotMonth : nullptr;
    // M1.52：小地圖旋轉鈕測試鉤子（按下不改 rot，鬆開才旋轉）
    if (mapRotClickArg != 0) {
        const int vg = (viewArg >= 0) ? std::clamp(viewArg, 0, 2) : optUi.view;
        const int b = std::clamp(mapRotClickArg, 1, 2);
        const int mtop = (vg == 1) ? 280 : 80;
        const float cx = 443.0f + 25.0f * (float)(b - 1) + 12.0f;
        const float cy = (float)(mtop + 3 + 12);
        const int hit = minimapRotButtonAt(cx, cy, vg);
        const int rot0 = st.rot;
        int press = (hit == b) ? hit : 0;
        const int pressDown = press;
        minimapRotRelease(press, st.rot);
        std::printf("minimap-rot: b=%d view=%d hit=%d press=%d rot0=%d rotDown=%d rotUp=%d\n", b, vg, hit, pressDown,
                    rot0, rot0, st.rot);
    }
    // M1.53：地图点选资讯框测试钩子（在下一帧 renderFrame 内按重建后的命中表解析）
    if (!mapInfoArg.empty()) {
        int ix = 0, iy = 0;
        if (std::sscanf(mapInfoArg.c_str(), "%d,%d", &ix, &iy) == 2) {
            gMapInfoPending = true;
            gMapInfoPendingX = ix;
            gMapInfoPendingY = iy;
        }
    }
    if (mapInfoIdArg >= 0) {
        if (!gMapInfoPending) {
            gMapInfoPending = true;
            gMapInfoPendingX = 220;
            gMapInfoPendingY = 200;
        }
        gMapInfoPendingId = mapInfoIdArg;
    }
    if (mapInfoHideArg) {
        gMapInfoPending = false;
        mapInfoHide();
    }
    // M1.58：真实「選擇嫁禍對象」询问测试钩子
    if (gJiaHuoAskArg && game.askKind() != Game::AskKind::PassiveJiaHuoPick) {
        game.debugJiaHuoAsk();
        std::printf("jiahuo-ask: kind=%d cells=%zu\n", (int)game.askKind(), game.jiaHuoCandidates().size());
    }
    if (gPassiveInfoArg) {
        std::string txt = game.askText();
        std::string esc;
        for (char c : txt) {
            if (c == '\n') esc += "\\n";
            else esc += c;
        }
        std::printf("passive-info: ask=%d text=%s cards=%d\n", (int)game.askKind(), esc.c_str(),
                    game.cardCount(0));
    }
    if (!gJiaHuoClickArg.empty()) {
        int hx = 0, hy = 0;
        if (std::sscanf(gJiaHuoClickArg.c_str(), "%d,%d", &hx, &hy) == 2) {
            const int nc = (int)game.jiaHuoCandidates().size();
            const int k = jiaHuoPickCellAt(assets, nc, (double)hx, (double)hy);
            const bool ok = (k >= 0) ? game.chooseJiaHuoTarget(k) : false;
            std::printf("jiahuo-click: x=%d y=%d cells=%d k=%d ok=%d kind_after=%d\n", hx, hy, nc, k,
                        ok ? 1 : 0, (int)game.askKind());
        }
    }
    int jiaHuoShotHover = -1;
    if (!gJiaHuoHoverArg.empty() && game.askKind() == Game::AskKind::PassiveJiaHuoPick) {
        int hx = 0, hy = 0;
        if (std::sscanf(gJiaHuoHoverArg.c_str(), "%d,%d", &hx, &hy) == 2) {
            const int nc = (int)game.jiaHuoCandidates().size();
            const int k = jiaHuoPickCellAt(assets, nc, (double)hx, (double)hy);
            if (k >= 0) jiaHuoShotHover = 700 + k;
            std::printf("jiahuo-hover: x=%d y=%d cells=%d k=%d\n", hx, hy, nc, k);
        }
    }
    AiUiState shotAi;
    if (aiUiArg > 0) {
        shotAi.open = true;
        aiUiLoad(shotAi, game, std::clamp(aiUiArg - 1, 0, std::max(0, game.numPlayers() - 1)));
    }
    for (const auto &d : aiDownArgs) {
        if (!shotAi.open) {
            shotAi.open = true;
            aiUiLoad(shotAi, game, game.current());
        }
        aiUiMouseDown(shotAi, d.first, d.second);
    }
    for (int x : aiMoveArgs) aiUiMouseMove(shotAi, x);
    for (const auto &c : aiClickArgs) {
        if (!shotAi.open) {
            shotAi.open = true;
            aiUiLoad(shotAi, game, game.current());
        }
        aiUiMouseDown(shotAi, c.first, c.second);
        aiUiMouseUp(shotAi, game);
    }
    if (aiUpArg && shotAi.open) aiUiMouseUp(shotAi, game);
    if (aiStateArg) {
        std::printf("ai-panel state: open=%d sel=%d zone=%d press=%d\n", shotAi.open ? 1 : 0, shotAi.sel,
                    shotAi.zone, shotAi.press);
        for (int i = 0; i < 4; ++i) {
            const AiUiSlot &s = shotAi.slot[i];
            std::printf("ai-slot %d: player=%d control=%d flags=%d temper=%d cash=%d stock=%d\n", i, s.player,
                        s.control, s.flags, s.temper, s.cashPct, s.stockPct);
        }
        for (int pi = 0; pi < game.numPlayers(); ++pi) {
            const PlayerState &p = game.player(pi);
            std::printf("ai-game p%d: human=%d autopilot=%d ai=%d temper=%d card=%d tool=%d cash=%d stock=%d\n", pi,
                        game.isHumanPlayer(pi) ? 1 : 0, p.autopilot ? 1 : 0, p.ai ? 1 : 0, p.aiTemper,
                        p.aiUseCard ? 1 : 0, p.aiUseTool ? 1 : 0, p.aiCashPct, p.aiStockPct);
        }
    }
    const AiUiState *shotAiPtr = shotAi.open ? &shotAi : nullptr;
    TradeUiState shotTrade;
    if (tradeUiArg > 0) {
        shotTrade.open = true;
        shotTrade.viewer = game.current();
        shotTrade.tab = game.current();
        if (tradeHoverArg >= 0) shotTrade.hoverIcon = tradeHoverArg;
        if (tradeTabArg > 0 || tradePriceArg >= 0) {
            shotTrade.sellList = true;
            if (tradePriceArg >= 0) {
                std::vector<TradeUiEntry> es;
                tradeUiEntries(game, shotTrade.viewer, shotTrade.viewer, es);
                for (const TradeUiEntry &e : es) {
                    if (e.listed) continue;
                    shotTrade.priceOpen = true;
                    shotTrade.priceKind = e.kind;
                    shotTrade.priceItem = e.item;
                    shotTrade.priceShares = e.shares;
                    shotTrade.priceMarket = e.price;
                    shotTrade.priceBuf = tradePriceArg;
                    break;
                }
            }
        }
    }
    // M1.78：按命令行顺序处理交易界面事件（P=WM_201 按下 / C=WM_202 松开或完整点击 / M=WM_200 移动）
    for (const auto &tev : tradeEventArgs) {
        double x = 0, y = 0;
        if (std::sscanf(tev.second.c_str(), "%lf,%lf", &x, &y) != 2 || !shotTrade.open) continue;
        if (tev.first == 'P') {
            tradeHoverUpdate(shotTrade, game, x, y, nullptr);
            tradeUiMouseDown(game, shotTrade, x, y);
            tradeHoverUpdate(shotTrade, game, x, y, nullptr);
            std::printf("trade-press %s -> press=%d sub=%d\n", tev.second.c_str(), shotTrade.pressBtn, shotTrade.hoverSub);
            std::printf("trade-sub-press %s -> subwin=%d subtab=%d subscroll=%d subbtn=%d subpress=%d subhoverbtn=%d\n",
                        tev.second.c_str(), shotTrade.subWin, shotTrade.subTab, shotTrade.subScroll, shotTrade.subBtn,
                        shotTrade.subPress, shotTrade.subHoverBtn);
            if (shotTrade.detailPlayer >= 0)
                std::printf("trade-detail-press %s -> detail=%d:%d press=%d\n", tev.second.c_str(),
                            shotTrade.detailPlayer, shotTrade.detailSlot, shotTrade.detailPress);
        } else if (tev.first == 'M') {
            tradeHoverUpdate(shotTrade, game, x, y, nullptr);
            std::printf("trade-move %s -> press=%d sub=%d\n", tev.second.c_str(), shotTrade.pressBtn, shotTrade.hoverSub);
        } else {
            const bool pending = shotTrade.pressBtn != 0 || shotTrade.saleMenu || shotTrade.subBtn != 0 ||
                                 shotTrade.subPress != 0 || shotTrade.detailPress != 0;
            if (!pending && gTradeNotice.empty()) tradeUiMouseDown(game, shotTrade, x, y);
            tradeUiClick(game, shotTrade, x, y, nullptr);
            tradeHoverUpdate(shotTrade, game, x, y, nullptr);
            std::printf("trade-click %s -> open=%d sell=%d price=%d hover=%d icon=%d detail=%d:%d dhover=%d confirm=%d chover=%d subwin=%d sale=%d subhover=%d subtab=%d subscroll=%d subbtn=%d subrow=%d sellkind=%d slot20=%d cash0=%d p0tool1=%d status=%s\n",
                        tev.second.c_str(), shotTrade.open ? 1 : 0, shotTrade.sellList ? 1 : 0, shotTrade.priceOpen ? 1 : 0,
                        shotTrade.hoverIcon, shotTrade.hoverBtn, shotTrade.detailPlayer, shotTrade.detailSlot,
                        shotTrade.detailHover, shotTrade.detailConfirm ? 1 : 0, shotTrade.detailConfirmHover,
                        shotTrade.subWin, shotTrade.saleMenu ? 1 : 0, shotTrade.subHover,
                        shotTrade.subTab, shotTrade.subScroll, shotTrade.subBtn, shotTrade.subHoverRow,
                        shotTrade.sellKind,
                        game.tradeSlot(2, 0).kind, game.player(0).cash, game.player(0).tools[1],
                        shotTrade.status.c_str());
            std::printf("trade-sub-click %s -> subwin=%d subtab=%d subscroll=%d subbtn=%d subpress=%d subhoverbtn=%d\n",
                        tev.second.c_str(), shotTrade.subWin, shotTrade.subTab, shotTrade.subScroll, shotTrade.subBtn,
                        shotTrade.subPress, shotTrade.subHoverBtn);
        }
    }
    for (int hk : tradeKeyArgs) {
        const bool handled = tradeSubWinHotkey(game, shotTrade, hk);
        std::printf("trade-hotkey act=%d -> subwin=%d subtab=%d subscroll=%d handled=%d\n",
                    hk, shotTrade.subWin, shotTrade.subTab, shotTrade.subScroll, handled ? 1 : 0);
    }
    const TradeUiState *shotTradePtr = shotTrade.open ? &shotTrade : nullptr;
    OptionsUiState shotOpt;
    if (optionsUiArg) {
        shotOpt = optUi;
        shotOpt.open = true;
        if (optionsModeArg >= 0) shotOpt.mode = optionsModeArg == 1 ? 1 : 0;
        shotOpt.resultAction = 0;
        shotOpt.dateYear = game.dateYear();
        shotOpt.dateMonth = game.dateMonth();
        shotOpt.dateDay = game.dateDay();
        shotOpt.dateOpen = optionsDateArg;
        shotOpt.hkOpen = optionsHkArg;
        if (optionsHkArg && hotkeySelArg >= 0) {
            hotkeyStartListen(shotOpt, std::clamp(hotkeySelArg, 0, kHotkeyCount - 1));
            if (hotkeyFlashArg >= 0) shotOpt.hkFlash = hotkeyFlashArg != 0;
        }
        if (optionsHkArg && hotkeyCellArg >= 0) {
            const int idx = std::clamp(hotkeyCellArg, 0, kHotkeyCount - 1);
            const int row = idx >= 14 ? idx - 14 : idx;
            // M1.34：按原版按下/鬆開兩段：鍵格中心 (X+132/284, Y+33+16r)
            const double cx = 156.0 + (idx >= 14 ? 284 : 132);
            const double cy = 72.0 + 33.0 + 16.0 * row;
            hotkeyUiMouseDown(shotOpt, cx, cy, nullptr, false);
            std::printf("hotkey-down: press=%d\n", shotOpt.hkPress);
            hotkeyUiMouseUp(shotOpt);
            std::printf("hotkey-click: cell=%d sel=%d listening=%d\n", idx, shotOpt.hkSel, shotOpt.hkListen ? 1 : 0);
        }
        if (optionsHkArg && !hotkeyPressArg.empty()) {
            int key = -1;
            if (shotOpt.hkSel >= 0 && shotOpt.hkSel < kHotkeyCount && !shotOpt.hkListen)
                hotkeyStartListen(shotOpt, shotOpt.hkSel);
            size_t p = 0;
            while (p <= hotkeyPressArg.size()) {
                const size_t q = hotkeyPressArg.find(',', p);
                const std::string tok = hotkeyPressArg.substr(p, q == std::string::npos ? std::string::npos : q - p);
                if (!tok.empty() && shotOpt.hkListen) hotkeyCaptureVk(shotOpt, std::atoi(tok.c_str()));
                if (q == std::string::npos) break;
                p = q + 1;
            }
            if (shotOpt.hkSel >= 0 && shotOpt.hkSel < kHotkeyCount)
                key = (shotOpt.hotkeys[shotOpt.hkSel][1] << 8) | shotOpt.hotkeys[shotOpt.hkSel][0];
            std::printf("hotkey-press: sel=%d listening=%d key=%04X\n", shotOpt.hkSel, shotOpt.hkListen ? 1 : 0,
                        (unsigned)(key & 0xFFFF));
        }
        if (optionsHkArg && hotkeyRightArg) {
            int key = -1;
            if (shotOpt.hkSel >= 0 && shotOpt.hkSel < kHotkeyCount)
                key = (shotOpt.hotkeys[shotOpt.hkSel][1] << 8) | shotOpt.hotkeys[shotOpt.hkSel][0];
            hotkeyRightClick(shotOpt);
            if (shotOpt.hkSel >= 0 && shotOpt.hkSel < kHotkeyCount)
                key = (shotOpt.hotkeys[shotOpt.hkSel][1] << 8) | shotOpt.hotkeys[shotOpt.hkSel][0];
            std::printf("hotkey-right: open=%d sel=%d listening=%d key=%04X\n", shotOpt.hkOpen ? 1 : 0, shotOpt.hkSel,
                        shotOpt.hkListen ? 1 : 0, (unsigned)(key & 0xFFFF));
        }
        if (optionsHkArg && hotkeyBtnArg >= 0) {
            const int code = hotkeyBtnArg;
            const double bx = 156.0 + (code == 0x64 ? 52.0 : code == 0x65 ? 165.0 : 278.0);
            const double by = 72.0 + 296.0;
            hotkeyUiMouseDown(shotOpt, bx, by, nullptr, false);
            std::printf("hotkey-btn-down: code=%d press=%d\n", code, shotOpt.hkPress);
            hotkeyUiMouseUp(shotOpt);
            const int key0 = (shotOpt.hotkeys[0][1] << 8) | shotOpt.hotkeys[0][0];
            std::printf("hotkey-btn: code=%d open=%d sel=%d listening=%d key0=%04X\n", code,
                        shotOpt.hkOpen ? 1 : 0, shotOpt.hkSel, shotOpt.hkListen ? 1 : 0, (unsigned)key0);
        }
        if (optionsHkArg && hotkeyHoldArg > 0) {
            // 只按下不鬆開（供截圖驗證按下態）
            const int code = hotkeyHoldArg;
            double hx = 0, hy = 0;
            if (code == 0x64) { hx = 156.0 + 52.0; hy = 72.0 + 296.0; }
            else if (code == 0x65) { hx = 156.0 + 165.0; hy = 72.0 + 296.0; }
            else if (code == 0x66) { hx = 156.0 + 278.0; hy = 72.0 + 296.0; }
            else if (code >= 1 && code <= 14) { hx = 156.0 + 132.0; hy = 72.0 + 25.0 + 16.0 * (code - 1) + 7.5; }
            else if (code >= 16 && code <= 29) { hx = 156.0 + 284.0; hy = 72.0 + 25.0 + 16.0 * (code - 16) + 7.5; }
            hotkeyUiMouseDown(shotOpt, hx, hy, nullptr, false);
            std::printf("hotkey-hold: code=%d press=%d\n", code, shotOpt.hkPress);
        }
        std::printf("options: mode=%d speed=%d anim=%d music=%d sfx=%d autosave=%d view=%d\n", shotOpt.mode, shotOpt.speed,
                    shotOpt.animation, shotOpt.music, shotOpt.sfx, shotOpt.autosave, shotOpt.view);
        if (optionsClickArg >= 0 && optionsClickArg < 16) {
            const int hz = optionsClickArg;
            const double cx = 147.0 + (kOptHZ[hz][0] + kOptHZ[hz][2]) / 2.0;
            const double cy = 59.0 + (kOptHZ[hz][1] + kOptHZ[hz][3]) / 2.0;
            optionsUiClick(shotOpt, cx, cy, &game, nullptr, false);
            std::printf("options-click: hz=%d action=%d open=%d mode=%d\n", hz, shotOpt.resultAction,
                        shotOpt.open ? 1 : 0, shotOpt.mode);
        }
        if (optionsDownArg >= 0 && optionsDownArg < 16) {
            const int hz = optionsDownArg;
            const double cx = 147.0 + (kOptHZ[hz][0] + kOptHZ[hz][2]) / 2.0;
            const double cy = 59.0 + (kOptHZ[hz][1] + kOptHZ[hz][3]) / 2.0;
            optionsUiMouseDown(shotOpt, cx, cy, &game, nullptr, false);
            std::printf("options-down: hz=%d press=%d action=%d open=%d mode=%d anim=%d speed=%d music=%d sfx=%d view=%d "
                        "date=%d hk=%d confirm=%d\n",
                        hz, shotOpt.pressHZ, shotOpt.resultAction, shotOpt.open ? 1 : 0, shotOpt.mode,
                        shotOpt.animation, shotOpt.speed, shotOpt.music, shotOpt.sfx, shotOpt.view,
                        shotOpt.dateOpen ? 1 : 0, shotOpt.hkOpen ? 1 : 0, shotOpt.confirm);
        }
        if (optionsUpArg >= 0 && optionsUpArg < 16) {
            const int hz = optionsUpArg;
            const double cx = 147.0 + (kOptHZ[hz][0] + kOptHZ[hz][2]) / 2.0;
            const double cy = 59.0 + (kOptHZ[hz][1] + kOptHZ[hz][3]) / 2.0;
            optionsUiMouseUp(shotOpt, cx, cy, &game, nullptr, false);
            std::printf("options-up: hz=%d press=%d action=%d open=%d mode=%d anim=%d speed=%d view=%d date=%d hk=%d "
                        "confirm=%d help=%d\n",
                        hz, shotOpt.pressHZ, shotOpt.resultAction, shotOpt.open ? 1 : 0, shotOpt.mode,
                        shotOpt.animation, shotOpt.speed, shotOpt.view, shotOpt.dateOpen ? 1 : 0, shotOpt.hkOpen ? 1 : 0,
                        shotOpt.confirm,
                        shotOpt.helpRequest ? 1 : 0);
        }
        if (optionsConfirmHoverArg >= 0) shotOpt.confirmHover = std::clamp(optionsConfirmHoverArg, 0, 2);
        if (optionsConfirmArg >= 0) {
            if (optionsConfirmHoverArg < 0) shotOpt.confirmHover = optionsConfirmArg ? 1 : 2;
            optionsUiMouseUp(shotOpt, 0.0, 0.0, &game, nullptr, false);
            std::printf("options-confirm: yes=%d hover=%d action=%d open=%d confirm=%d\n", optionsConfirmArg ? 1 : 0,
                        shotOpt.confirmHover, shotOpt.resultAction, shotOpt.open ? 1 : 0, shotOpt.confirm);
        }
        if (optionsRClickArg) {
            optionsUiRightClick(shotOpt, &game, nullptr, false);
            std::printf("options-rclick: confirm=%d open=%d date=%d hk=%d\n", shotOpt.confirm, shotOpt.open ? 1 : 0,
                        shotOpt.dateOpen ? 1 : 0, shotOpt.hkOpen ? 1 : 0);
        }
        if (optionsDateArg && dateDownArg >= 0) {
            const int hi = std::clamp(dateDownArg, 0, 7);
            const double cx = 221.0 + (kDateHZ[hi][0] + kDateHZ[hi][2]) / 2.0;
            const double cy = 130.0 + (kDateHZ[hi][1] + kDateHZ[hi][3]) / 2.0;
            optionsUiMouseDown(shotOpt, cx, cy, &game, nullptr, false);
            std::printf("date-down: idx=%d press=%d open=%d date=%04d-%02d-%02d\n", hi, shotOpt.datePress,
                        shotOpt.dateOpen ? 1 : 0, shotOpt.dateYear, shotOpt.dateMonth, shotOpt.dateDay);
        }
        if (optionsDateArg && dateUpArg) {
            optionsUiMouseUp(shotOpt, 0.0, 0.0, &game, nullptr, false);
            std::printf("date-up: press=%d open=%d date=%04d-%02d-%02d game=%04d-%02d-%02d\n", shotOpt.datePress,
                        shotOpt.dateOpen ? 1 : 0, shotOpt.dateYear, shotOpt.dateMonth, shotOpt.dateDay,
                        game.dateYear(), game.dateMonth(), game.dateDay());
        }
        if (optionsDateArg && dateDayArg >= 1) {
            const int dim = dateDaysInMonth(shotOpt.dateYear, shotOpt.dateMonth);
            const int d = std::clamp(dateDayArg, 1, dim);
            const int wd = dateWeekday(shotOpt.dateYear, shotOpt.dateMonth, 1);
            int cx = 28 + 23 * wd, cy = 80;
            for (int k = 1; k < d; ++k) {
                if (cx == 166) { cx = 28; cy += 18; } else cx += 23;
            }
            optionsUiMouseDown(shotOpt, 221.0 + cx, 130.0 + cy, &game, nullptr, false);
            optionsUiMouseUp(shotOpt, 0.0, 0.0, &game, nullptr, false);
            std::printf("date-day: click=%d day=%d press=%d open=%d date=%04d-%02d-%02d\n", d, shotOpt.dateDay,
                        shotOpt.datePress, shotOpt.dateOpen ? 1 : 0, shotOpt.dateYear, shotOpt.dateMonth,
                        shotOpt.dateDay);
        }
        if (optionsDateArg && dateRightArg && shotOpt.dateOpen) {
            optionsUiDateCancel(shotOpt);
            std::printf("date-right: open=%d date=%04d-%02d-%02d\n", shotOpt.dateOpen ? 1 : 0, shotOpt.dateYear,
                        shotOpt.dateMonth, shotOpt.dateDay);
        }
    }
    const OptionsUiState *shotOptPtr = shotOpt.open ? &shotOpt : nullptr;
    HelpUiState shotHelp;
    if (optionsUiArg && shotOpt.helpRequest) {
        shotOpt.helpRequest = false;
        helpUiOpen(shotHelp, assets);
    }
    if (helpUiArg || !helpClickArgs.empty() || !helpPressArgs.empty()) {
        helpUiOpen(shotHelp, assets);
        helpUiSelectChapter(shotHelp, assets, helpChapterArg);
        helpUiSelectSub(shotHelp, assets, helpSubArg);
        helpUiEnsureVisible(shotHelp);
        shotHelp.page = std::max(0, helpPageArg);
    }
    for (const std::string &s : helpPressArgs) {
        double hx = 0, hy = 0;
        if (std::sscanf(s.c_str(), "%lf,%lf", &hx, &hy) != 2) continue;
        helpUiClick(hx, hy, shotHelp, assets);
    }
    for (const std::string &s : helpClickArgs) {
        double hx = 0, hy = 0;
        if (std::sscanf(s.c_str(), "%lf,%lf", &hx, &hy) != 2) continue;
        const int hit = helpHitAt(hx, hy);
        helpUiClick(hx, hy, shotHelp, assets);
        const bool acted = helpUiMouseUp(shotHelp, assets);
        std::printf("help-click %s -> hit=%d acted=%d chapter=%d sub=%d subScroll=%d page=%d\n",
                    s.c_str(), hit, acted ? 1 : 0, shotHelp.chapter, shotHelp.sub, shotHelp.subScroll,
                    shotHelp.page);
    }
    if (helpUiArg || !helpClickArgs.empty() || !helpPressArgs.empty())
        std::printf("help-ui chapter=%d sub=%d subScroll=%d page=%d pages=%d\n", shotHelp.chapter, shotHelp.sub,
                    shotHelp.subScroll, shotHelp.page, helpTextPageCount(shotHelp));
    if (audioTestArg) {
        Audio audio;
        audio.init(&assets.archive(Archive::Effect), &assets.archive(Archive::Speaking), gameDir);
        int okEff = 0;
        int totalEff = assets.archive(Archive::Effect).resourceCount();
        for (int k = 0; k < totalEff; ++k) okEff += audio.probeEffect(k);
        int okVoice = 0;
        int totalVoice = assets.archive(Archive::Speaking).resourceCount();
        for (int k = 0; k < totalVoice; ++k) okVoice += audio.probeVoice(k);
        std::printf("audio: device=%d effect=%d/%d voice=%d/%d\n", audio.sfxReady() ? 1 : 0, okEff, totalEff, okVoice,
                    totalVoice);
        audio.playSfx(1);
        audio.playVoice(0);
        // M2.88 回归：月结界面空闲时不得停掉其他语音（角色/新闻/命运也共用语音通道）。
        MonthUiState monthIdle;
        monthUiAudio(monthIdle, audio);
        std::printf("audio: idle-month-keeps-voice=%d\n", audio.voiceBusy() ? 1 : 0);
        audio.playBackground(1);
        audio.setTheme(2);
        for (int k = 0; k < 20; ++k) {
            audio.pump();
            SDL_Delay(20);
        }
        std::printf("music: bg=%d theme=%d\n", audio.backgroundIndex(), audio.theme());
        audio.setTheme(0);
        SDL_Delay(100);
        audio.pump();
        std::printf("music after theme off: bg=%d theme=%d\n", audio.backgroundIndex(), audio.theme());
        audio.shutdown();
        return 0;
    }
    if (!shot.empty()) {
        if (openingTestArg >= 0) {
            std::vector<int> chars;
            for (int pi = 0; pi < game.numPlayers(); ++pi) chars.push_back(game.player(pi).character);
            const std::vector<OpeningSegment> segs = openingBuildTimeline(assets, chars);
            int seg = 0, frame = 0, localMs = 0;
            openingRenderAt(fb, assets, chars, segs, openingTestArg, &seg, &frame, &localMs);
            std::printf("opening scene at %dms: segment=%d frame=%d localMs=%d players=%d chars=", openingTestArg, seg,
                        frame, localMs, (int)chars.size());
            for (int c : chars) std::printf("%d,", c);
            std::printf("\n");
            if (!writePng(shot, fb.w, fb.h, fb.px)) {
                std::printf("failed to write %s\n", shot.c_str());
                return 1;
            }
            std::printf("wrote %s\n", shot.c_str());
            return 0;
        }
        if (openingSkipTestArg >= 0) {
            std::vector<int> chars;
            for (int pi = 0; pi < game.numPlayers(); ++pi) chars.push_back(game.player(pi).character);
            const std::vector<OpeningSegment> segs = openingBuildTimeline(assets, chars);
            const int total = segs.empty() ? 0 : segs.back().endMs;
            int at = std::clamp(openingSkipTestArg, 0, total);
            int segKind = -1;
            for (const OpeningSegment &s : segs)
                if (at >= s.startMs && at < s.endMs) segKind = s.kind;
            int after = at;
            openingSkipAll(after, total);
            std::printf("opening skip: total=%d at=%d segment=%d after=%d remaining=%d\n", total, at, segKind, after,
                        total - after);
            return after == total ? 0 : 1;
        }
        if (loadingTestArg) {
            renderLoadingScreen(fb, assets);
            std::printf("loading scene: Data#601 %dx%d\n", fb.w, fb.h);
            if (!writePng(shot, fb.w, fb.h, fb.px)) {
                std::printf("failed to write %s\n", shot.c_str());
                return 1;
            }
            std::printf("wrote %s\n", shot.c_str());
            return 0;
        }
        if (printLog) {
            const std::vector<std::string> &lg = game.log();
            size_t from = lg.size() > 12 ? lg.size() - 12 : 0;
            for (size_t k = from; k < lg.size(); ++k) std::printf("log: %s\n", lg[k].c_str());
            for (int pi = 0; pi < game.numPlayers(); ++pi) {
                const PlayerState &pp = game.player(pi);
                int nodeRef = (pp.node >= 1 && pp.node < (int)map.nodes.size()) ? (int)map.nodes[(size_t)pp.node].typeAndIdx : 0;
                std::printf("p%d char=%d node=%d ref=%d cash=%d deposit=%d loan=%d due=%d rej=%d stop=%d points=%d hosp=%d prison=%d hotel=%d ins=%d active=%d cards=%d sleep=%d turtle=%d ally=%d allyDays=%d walk=%d dir=%d god=%d godDays=%d temper=%d cb=%d ct=%d host=%d,%d,%d,%d sf=%d tr=%d\n",
                            pi, pp.character, pp.node, nodeRef, pp.cash, pp.deposit, pp.loan, pp.loanDue, pp.bankRejectDays,
                            pp.bankStopDays, pp.points, pp.hospitalDays, pp.prisonDays, pp.hotelDays, pp.insuranceDays, (int)pp.active,
                            game.cardCount(pi), pp.sleepDays, pp.turtleDays, pp.ally, pp.allyDays, pp.sleepwalkDays, pp.dir,
                            pp.godId, pp.godDays, pp.aiTemper, (int)pp.aiUseCard, (int)pp.aiUseTool,
                            pp.hostility[0], pp.hostility[1], pp.hostility[2], pp.hostility[3], pp.specialFinance, pp.transitDays);
                std::printf("  tools:");
                for (int id = 1; id <= 13; ++id)
                    if (pp.tools[id] > 0) std::printf(" %d=%s x%d", id, kToolNames[id], pp.tools[id]);
                std::printf(" vehicle=%d engTurns=%d\n", pp.vehicle, pp.engTurns);
            }
            std::printf("toolpool:");
            for (int id = 1; id <= 8; ++id) std::printf(" %d=%d", id, game.toolPool(id));
            std::printf("\ncardpool:");
            for (int id = 1; id <= 30; ++id) std::printf(" %d=%d", id, game.cardPool(id));
            std::printf("\n");
            std::printf("lands:");
            for (size_t k = 1; k < game.lands().size(); ++k) {
                const Land &L = game.lands()[k];
                if (L.owner)
                    std::printf(" %d:o%d:l%d[%s]%s%s", (int)k, L.owner, L.level, big5ToUtf8(L.name).c_str(), L.isChain ? "*" : "",
                                L.expire ? (":e" + std::to_string(L.expire)).c_str() : "");
            }
            std::printf("\nfacs:");
            for (size_t k = 1; k < game.facilities().size(); ++k) {
                const Facility &F = game.facilities()[k];
                if (F.owner) std::printf(" %d:o%d:l%d:t%d", (int)k, F.owner, F.level, F.type);
            }
            std::printf("\n");
            std::printf("festival: music=%d theme=%d restday=%d", game.festivalMusic(),
                        game.festivalMusic() != 0 ? game.festivalMusic() + 1 : 0,
                        game.stockMarketClosed() ? 1 : 0);
            std::puts("");
            int soldN = 0;
            for (int n = 1; n <= 36; ++n) if (game.lotteryOwner(n)) ++soldN;
            std::printf("date %d-%02d-%02d pool=%d sold=%d\n", game.dateYear(), game.dateMonth(), game.dateDay(),
                        game.lotteryPool(), soldN);
            std::printf("settings maxDays=%d target=%lld landDeadline=%d traffic=%d winner=%d dayCount=%d gameOver=%d\n",
                        game.maxDays(), game.targetAsset(), game.landDeadlineIndex(), game.trafficMode(),
                        game.winner(), game.daysElapsed(), (int)game.gameOver());
            std::printf("snap %d %d %d %d\n", (int)game.snapshotValid(0), (int)game.snapshotValid(1), (int)game.snapshotValid(2), (int)game.snapshotValid(3));
            std::printf("dice count=%d total=%d phase=%d cur=%d\n", game.diceFaces(), game.diceTotal(),
                        (int)game.phase(), game.current());
            std::printf("dice anim stage=%d frame=%d\n", game.diceAnimStage(), game.diceRollFrame());
            if (game.auctionOpen()) {
                std::printf("auction kind=%d name=%s base=%d price=%d high=%d turn=%d result=%d winner=%d states=%d,%d,%d,%d\n",
                            game.auctionKind(), game.auctionPropertyName().c_str(), game.auctionStart(),
                            game.auctionPrice(), game.auctionHighBidder(), game.auctionTurn(), game.auctionResult(),
                            game.auctionWinner(), game.auctionPlayerState(0), game.auctionPlayerState(1),
                            game.auctionPlayerState(2), game.auctionPlayerState(3));
                std::printf("auction-passed: %d,%d,%d,%d\n", (int)game.auctionPlayerPassed(0),
                            (int)game.auctionPlayerPassed(1), (int)game.auctionPlayerPassed(2),
                            (int)game.auctionPlayerPassed(3));
                // M1.83：竞拍者气泡状态（无头断言用）
            std::printf("auction-speech sp=%d slot=%d price=%d\n", game.auctionSpeech(), game.auctionSpeechSlot(),
                            game.auctionSpeechPrice());
                std::printf("auction-speaking speaking=%d face=%d patchA=%d patchH=%d\n",
        (int)(gAuctionSpeakForced || auctionSpeakingNow(game)), gAuctionFace.facePatch,
                            gAuctionFace.patchA, gAuctionFace.patchH);
                // M1.88：成交 6 秒庆祝阶段（无头断言用）
                std::printf("auction-celeb celebrating=%d\n", (int)game.auctionCelebrating());
                std::printf("auction-celeb-tick ticks=%d\n", game.auctionCelebTicks());
                // M1.89：成交结果语音分段（0 无 / 1 成交语音 135 / 2 恭喜语音 136+角色）
                std::printf("auction-result stage=%d\n", game.auctionResultStage());
                // M1.92：成交移交是否仍待执行（原版状态 11 fcn_00401966 才移交）
                const int aucW = game.auctionWinner();
                std::printf("auction-transfer pending=%d winnerCash=%lld\n", (int)game.auctionTransferPending(),
                            aucW >= 0 && aucW < game.numPlayers() ? (long long)game.player(aucW).cash : -1LL);
            }
            {
                const auto &stks = game.stocks();
                for (size_t s = 0; s < stks.size(); ++s) {
                    const Stock &q = stks[s];
                    std::printf("stock %zu %s price=%.2f prev=%.2f forced=%d susp=%d pool=%d quota=%d hold=", s,
                                q.name.c_str(), q.price, q.prevClose, q.forced, q.suspendDays, q.floatPool,
                                q.turnQuota);
                    for (int pi = 0; pi < game.numPlayers(); ++pi)
                        std::printf("%s%d", pi ? "," : "", game.playerStock(pi, (int)s).shares);
                    std::printf("\n");
                }
            }
            std::printf("doll active=%d x=%.0f y=%.0f\n", game.dollActive() ? 1 : 0, game.dollX(), game.dollY());
            std::printf("objects:");
            for (const auto &o : game.objects())
                std::printf(" %d@%d(host%d,t%d)", o.type, o.node, o.host, o.timer);
            std::printf(" pick=%d\n", game.pickTool());
            std::printf("commercials:");
            for (int ci = 1; ci < (int)game.commercials().size(); ++ci) {
                const Commercial &c = game.commercials()[(size_t)ci];
                if (c.raw28 || c.raw2c || c.controller)
                    std::printf(" C%d[ctrl%d cat%d fee%d v%u r28=%d r2c=%d r30=%u]", ci, (int)c.controller,
                                (int)c.category, (int)c.baseFee, (unsigned)c.raw24, c.raw28, c.raw2c,
                                (unsigned)c.raw30);
            }
            std::printf("\n");
            std::printf("landstate:");
            for (int i = 1; i < (int)game.lands().size(); ++i) {
                const Land &l = game.lands()[(size_t)i];
                if (l.owner || l.level || l.tmpState)
                    std::printf(" L%d[o%d lv%d c%d tmp%02x]", i, (int)l.owner, (int)l.level, (int)l.isChain, (int)l.tmpState);
            }
            std::printf("\nfacstate:");
            for (int i = 1; i < (int)game.facilities().size(); ++i) {
                const Facility &f = game.facilities()[(size_t)i];
                if (f.owner || f.level || f.type || f.tmpState)
                    std::printf(" F%d[o%d lv%d t%d tmp%02x]", i, (int)f.owner, (int)f.level, (int)f.type, (int)f.tmpState);
            }
            std::printf("\nlandnodes:");
            for (int ni = 1; ni < (int)map.nodes.size(); ++ni) {
                int ref = map.nodes[(size_t)ni].typeAndIdx;
                if (ref >= 2001 && ref <= 3999) std::printf(" L%d=%d", ref - 2000, ni);
            }
            std::printf("\nfacnodes:");
            for (int ni = 1; ni < (int)map.nodes.size(); ++ni) {
                int ref = map.nodes[(size_t)ni].typeAndIdx;
                if (ref >= 4001 && ref <= 5999) std::printf(" F%d=%d", ref - 4000, ni);
            }
            std::printf("\n");
        }
        if (!msgText.empty()) game.postMessage(msgText, 1e9);
        auto mgDoClicks = [&](MiniGame &g, int tickNo) {
            if (minigameClickArg.empty()) return;
            size_t pos = 0;
            while (pos <= minigameClickArg.size()) {
                size_t semi = minigameClickArg.find(';', pos);
                std::string item = minigameClickArg.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
                int t = 0, x = 0, y = 0;
                if (std::sscanf(item.c_str(), "%d,%d,%d", &t, &x, &y) == 3 && t == tickNo) g.onClick(x, y);
                if (semi == std::string::npos) break;
                pos = semi + 1;
            }
        };
        if (minigameArg == 6 || minigameArg == 7 || minigameArg == 8) {
            MiniGame mg;
            mg.start(minigameArg, game.player(game.current()).character, 12345u, mouseXArg);
            if (minigameSkipArg) mg.debugSkipIntro();
            for (int k = 0; k < minigameTicksArg; ++k) {
                mg.render(fb, assets, mouseXArg, 300);
                mgDoClicks(mg, k);
                mg.debugTick(1);
                if (mg.finished()) break;
            }
            mg.render(fb, assets, mouseXArg, 300);
            if (!minigameCursorArg.empty()) {
                int cx = 0, cy = 0, ms = 0;
                if (std::sscanf(minigameCursorArg.c_str(), "%d,%d:%d", &cx, &cy, &ms) >= 2) {
                    const int mshape = minigameCursorShape(mg, (unsigned long)ms);
                    std::printf("minigame-cursor: kind=%d stage=%d ms=%d shape=%d\n", mg.kind(), mg.debugStage(), ms, mshape);
                    drawSoftwareCursor(fb, assets, cx, cy, mshape);
                }
            }
            if (!writePng(shot, fb.w, fb.h, fb.px)) {
                std::printf("failed to write %s\n", shot.c_str());
                return 1;
            }
            std::printf("wrote %s\n", shot.c_str());
            std::printf("minigame: %s\n", mg.debugState().c_str());
            return 0;
        }
        if (miniEventArg == 6 || miniEventArg == 7 || miniEventArg == 8) {
            // 真实事件格流程：人类+动画开启 → 小游戏挂起；本测试模拟主循环接管、运行并结算点券。
            game.setAnimationEnabled(true);
            game.debugEvent(miniEventArg);
            if (!game.miniGamePending()) {
                std::printf("mini-event: not pending (kind=%d)\n", game.miniGameKind());
                return 1;
            }
            const int kind = game.miniGameKind();
            MiniGame mg;
            mg.start(kind, game.player(game.current()).character, 12345u, mouseXArg);
            if (minigameSkipArg) mg.debugSkipIntro();
            for (int k = 0; k < minigameTicksArg; ++k) {
                mg.render(fb, assets, mouseXArg, 300);
                mgDoClicks(mg, k);
                mg.debugTick(1);
                if (mg.finished()) break;
            }
            mg.render(fb, assets, mouseXArg, 300);
            if (!minigameCursorArg.empty()) {
                int cx = 0, cy = 0, ms = 0;
                if (std::sscanf(minigameCursorArg.c_str(), "%d,%d:%d", &cx, &cy, &ms) >= 2) {
                    const int mshape = minigameCursorShape(mg, (unsigned long)ms);
                    std::printf("minigame-cursor: kind=%d stage=%d ms=%d shape=%d\n", mg.kind(), mg.debugStage(), ms, mshape);
                    drawSoftwareCursor(fb, assets, cx, cy, mshape);
                }
            }
            if (!writePng(shot, fb.w, fb.h, fb.px)) {
                std::printf("failed to write %s\n", shot.c_str());
                return 1;
            }
            std::printf("wrote %s\n", shot.c_str());
            std::printf("minigame: %s\n", mg.debugState().c_str());
            const int sc = mg.score();
            const int before = game.player(game.current()).points;
            mg.stop();
            game.finishMiniGame(sc);
            std::printf("mini-event kind=%d score=%d points %d -> %d pending=%d\n", kind, sc, before,
                        game.player(game.current()).points, game.miniGamePending() ? 1 : 0);
            return 0;
        }
        if (slotTestArg >= 1 && slotTestArg <= 6) {
            SlotUiState su;
            su.active = true;
            su.god = slotTestArg;
            su.big = (slotTestArg == 2 || slotTestArg == 6);
            su.human = false;
            su.infoText = slotTextForGod(slotTestArg);
            su.run = runSlotMachine([&]() { return game.gameRandom(); }, su.big, 39);
            su.pulled = true;
            su.pull = 39;
            su.frame = (slotFrameArg >= 0 && slotFrameArg <= su.run.end) ? slotFrameArg : 10;
            renderFrame(fb, ground, map, assets, st, gmap, drawUI, &game, false, -1, bankPrompt, bankInput, saveUiMode,
                        saveUiHover, saveSlots, mapUiArg, shotInfoPtr, shotMonthPtr, shotAiPtr, -1, shotTradePtr, shotOptPtr,
                        viewArg >= 0 ? std::clamp(viewArg, 0, 2) : optUi.view,
                        mapLookArgX >= 0.0 && mapLookArgY >= 0.0, mapLookArgX, mapLookArgY,
                        calendarArg >= 0 ? std::clamp(calendarArg, 0, 1) : optUi.calendar, mapRotPressArg);
            renderSlotUi(fb, assets, su);
            if (!writePng(shot, fb.w, fb.h, fb.px)) {
                std::printf("failed to write %s\n", shot.c_str());
                return 1;
            }
            std::printf("wrote %s\n", shot.c_str());
            std::printf("slot: god=%d amount=%d pull=%d frame=%d result=%d leverUp=%d end=%d\n", su.god, su.run.amount,
                        su.pull, su.frame, su.run.result, su.run.leverUp, su.run.end);
            std::printf("slot-text: god=%d ok=%d\n", su.god, !su.infoText.empty() ? 1 : 0);
            return 0;
        }
        if (!wheelUiArg.empty()) {
            int wk = 1, wcell = 2, wpress = 0;
            std::sscanf(wheelUiArg.c_str(), "%d:%d:%d", &wk, &wcell, &wpress);
            wk = std::clamp(wk, 0, 3);
            WheelUiState ws;
            ws.active = true;
            ws.kind = wk;
            ws.name = (wk == 0) ? "航空公司" : ((wk == 3) ? "人壽保險" : "阿土伯");
            ws.shotCell = ((wcell % 12) + 12) % 12;
            ws.shotPressed = wpress != 0;
            renderFrame(fb, ground, map, assets, st, gmap, drawUI, &game, false, -1, bankPrompt, bankInput, saveUiMode,
                        saveUiHover, saveSlots, mapUiArg, shotInfoPtr, shotMonthPtr, shotAiPtr, -1, shotTradePtr, shotOptPtr,
                        viewArg >= 0 ? std::clamp(viewArg, 0, 2) : optUi.view,
                        mapLookArgX >= 0.0 && mapLookArgY >= 0.0, mapLookArgX, mapLookArgY,
                        calendarArg >= 0 ? std::clamp(calendarArg, 0, 1) : optUi.calendar, mapRotPressArg);
            renderWheelUi(fb, assets, ws);
            if (!writePng(shot, fb.w, fb.h, fb.px)) {
                std::printf("failed to write %s\n", shot.c_str());
                return 1;
            }
            std::printf("wrote %s\n", shot.c_str());
            return 0;
        }
        if (!game.reactionActive()) game.pollReaction(0.0); // show the next queued character reaction in the screenshot
        if (titleArg) {
            // M1.18 测试：标题主菜单截图（可叠加 --save-ui 1/2 的读档面板）
            renderTitleScreen(fb, assets, titleHoverArg);
            if (saveUiMode > 0) renderSaveLoadUi(fb, assets, saveUiMode, saveUiSlotArg, saveSlots);
            if (!writePng(shot, fb.w, fb.h, fb.px)) {
                std::printf("failed to write %s\n", shot.c_str());
                return 1;
            }
            std::printf("wrote %s\n", shot.c_str());
            return 0;
        }
        if (setupUiArg >= 1) {
            NewGameUIState ui;
            if (setupUiArg >= 2) { // demo state for visual verification
                ui.numPlayersIdx = 1;
                ui.fundIdx = 2;
                ui.traffic = 2;
                ui.landIdx = 2;
                ui.timeIdx = 1;
                ui.winIdx = 3;
                ui.mapIdx = 1;
                ui.chosen[0] = 4;
                ui.chosen[1] = 9;
                ui.numChosen = 2;
                if (setupHoverHitArg >= 0) {
                    ui.hoverHit = setupHoverHitArg;
                    if (setupHoverHitArg == 0) ui.hoverChar = 7;
                }
                if (setupPressArg >= 0) ui.pressed = setupPressArg;
                if (setupDropArg >= 0) {
                    ui.dropRow = setupDropArg;
                    ui.dropHover = setupDropHoverArg;
                }
            }
            if (!setupPickArg.empty()) {
                // M1.27 测试：按顺序点选/取消角色（逗号分隔，如 "2,11,13" 其中 13 表示再点角色 1）
                const char *p = setupPickArg.c_str();
                while (*p) {
                    char *end = nullptr;
                    long ch = std::strtol(p, &end, 10);
                    if (end != p) setupToggleChar(ui, (int)ch);
                    p = (end != p) ? end : p + 1;
                while (*p == ',' || *p == ' ') ++p;
                }
            }
            setupLayoutIcons(ui); // M1.28：底栏图标位置
            if (setupAutoArg >= 0) {
                // M1.27 测试：模拟按 OK 后的自动补位（每 tick = 100ms 定时器一次）
                ui.autoFill = true;
                ui.autoTimer = 0;
                unsigned rng = 12345u;
                int finished = 0;
                int ticksDone = 0;
                for (int t = 0; t < setupAutoArg; ++t) {
                    ++ticksDone;
                    if (setupAutoFillTick(ui, rng)) {
                        finished = 1;
                        break;
                    }
                }
                if (finished) setupStartTransition(ui); // M1.28：补位满 → 50ms 过渡
                else ui.autoFill = false;
                GameSettings gs{};
                bool ok = finished && buildSettingsFromUI(ui, rng ? rng : 1u, gs);
                std::printf("setup-auto: ticks=%d finished=%d fill=%d trans=%d chosen=%d chars=%d,%d,%d,%d ai=%d,%d,%d,%d ok=%d\n",
                            ticksDone, finished, ui.autoFill ? 1 : 0, ui.transition ? 1 : 0, ui.numChosen,
                            ui.chosen[0], ui.chosen[1], ui.chosen[2], ui.chosen[3], (int)ui.chosenAi[0],
                            (int)ui.chosenAi[1], (int)ui.chosenAi[2], (int)ui.chosenAi[3], ok ? 1 : 0);
            }
            if (setupTransArg >= 0 && !ui.transition && setupAutoArg < 0) {
                // 允许直接用 --setup-trans 观察过渡（在 demo 状态下强行走过渡）
                setupStartTransition(ui);
                setupLayoutIcons(ui);
            }
            if (setupTransArg >= 0 && ui.transition) {
                // M1.28 测试：模拟 50ms 过渡 N 拍（角色格上移、面板/图标右移）
                int done = 0;
                bool finished = false;
                for (int t = 0; t < setupTransArg; ++t) {
                    setupTransitionTick(ui);
                    setupAdvanceIconFrames(assets, ui);
                    ++done;
                    if (setupTransitionFinished(&assets, ui)) {
                        finished = true;
                        break;
                    }
                }
                std::printf("setup-trans: ticks=%d finished=%d trans=%d iconX=%d,%d,%d,%d gridY=%d panelX=%d\n",
                            done, finished ? 1 : 0, ui.transition ? 1 : 0, ui.iconX[0], ui.iconX[1], ui.iconX[2],
                            ui.iconX[3], ui.gridY, ui.panelX);
                if (finished) ui.transition = false;
            }
            renderSetupScreen(fb, assets, ui, (gmap >> 2) & 1);
        } else {
            if (magicIntroArg >= 0) {
                const int v = std::clamp(magicIntroArg, 0, 5);
                if (v <= 2) {
                    gMagicUi.step = v + 1;
                    gMagicUi.lineId = 37 + v;
                    gMagicUi.lineTime = 0.0;
                } else if (v == 3) {
                    gMagicUi.step = 5;
                    gMagicUi.lineId = 46 + std::clamp(game.magicGroup(), 0, 11);
                    gMagicUi.lineTime = 0.0;
                } else if (v == 4) {
                    gMagicUi.step = 7;
                    gMagicUi.lineId = 0;
                } else {
                    gMagicUi.step = 4;
                    gMagicUi.lineId = 0;
                    gMagicUi.countdown = 10;
                }
            }
            if (magicPickArg >= 0) {
                gMagicUi.step = 7;
                gMagicUi.lineId = 0;
                gMagicUi.hover = std::clamp(magicPickArg, 0, 11) + 1;
            }
            if (magicCastMsArg >= 0) {
                gMagicUi.step = 8;
                gMagicUi.castTime = 0.1 + magicCastMsArg / 1000.0;
                gMagicUi.flcStarted = true;
                gMagicUi.lineId = 41;
                gMagicUi.hover = 0;
            }
            if (bankCardDxArg >= 0) gBankCardDx = std::clamp(bankCardDxArg, 0, 200);
            if (bankStopDaysArg >= 0) {
                game.player(game.current()).bankStopDays = bankStopDaysArg;
                game.setBankMode(bankStopDaysArg != 0 ? 1 : 0);
            }
            if (!bankLobbyClickArgs.empty()) {
                if (game.asking() && game.askKind() == Game::AskKind::BankAtm) game.bankFinishAtm();
                if (game.asking() && game.askKind() == Game::AskKind::BankCounter) {
                    for (const auto &cl : bankLobbyClickArgs) (void)bankLobbyClick(cl.first, cl.second);
                }
                const PlayerState &blp = game.player(game.current());
                std::printf("bank-lobby-click: ask=%d prompt=%d loan=%d cash=%d deposit=%d\n",
                            (int)game.askKind(), bankPrompt, blp.loan, blp.cash, blp.deposit);
            }
            if (bankInputArg >= 0) bankInput = std::min<long long>(1000000000LL, bankInputArg);
            if (!atmScriptArg.empty() && game.asking() && game.askKind() == Game::AskKind::BankAtm) {
                size_t start = 0;
                while (start <= atmScriptArg.size()) {
                    const size_t sc = atmScriptArg.find(';', start);
                    const std::string tok = atmScriptArg.substr(start, sc == std::string::npos ? std::string::npos : sc - start);
                    if (tok == "up") {
                        atmMouseUp(game, bankInput);
                    } else if (tok.rfind("down:", 0) == 0 || tok.rfind("move:", 0) == 0) {
                        const bool isDown = tok.rfind("down:", 0) == 0;
                        const size_t comma = tok.find(',', tok.find(':') + 1);
                        if (comma != std::string::npos) {
                            const int x = std::atoi(tok.c_str() + tok.find(':') + 1);
                            const int y = std::atoi(tok.c_str() + comma + 1);
                            if (isDown) atmMouseDown(game, bankInput, x, y);
                            else atmMouseDrag(game, bankInput, x, y);
                        }
                    }
                    if (sc == std::string::npos) break;
                    start = sc + 1;
                }
            }
            if (atmPressArg >= 0) {
                gAtmPressIdx = std::clamp(atmPressArg, 0, 17);
                gAtmSliderDrag = false;
            }
            if (bankStopDaysArg >= 0 || bankInputArg >= 0 || atmPressArg >= 0 || !atmScriptArg.empty()) {
                const PlayerState &bp = game.player(game.current());
                std::printf("atm-state: ask=%d mode=%d input=%lld cash=%d deposit=%d press=%d\n",
                            (int)game.askKind(), game.bankMode(), bankInput, bp.cash, bp.deposit, gAtmPressIdx);
            }
            if (stockBtnPressArg >= 0) gStockBtnPress = std::clamp(stockBtnPressArg, 0, 4);
    if (panelPressArg >= 0 && game.cardPanelOpen()) {
        gPanelPressKind = 1;
        gPanelPressSlot = std::clamp(panelPressArg, 0, 14);
    }
            if (listPressKindArg >= 0) {
                gPanelPressKind = listPressKindArg;
                gPanelPressSlot = listPressSlotArg;
            }
            // M1.12 测试：冻结商店第 1 阶段「说话」（清单/持有格在屏外，气泡显示招呼台词）
            if (shopTalkArg && game.shopOpen()) {
                gShopSlide = ShopSlideState();
                gShopSlide.open = true;
                const int pg = std::clamp(game.shopPage(), 0, 1);
                gShopSlide.lastPage = pg;
                gShopSlide.pageSeen[pg] = true;
                gShopTalking = true;
                gShopTalkStart = SDL_GetTicks();
                gShopSlide.listX = kShopListStartX;
                gShopSlide.heldX = kShopHeldStartX;
                gShopSlide.listMoving = gShopSlide.heldMoving = false;
            }
            // M1.07 测试：冻结商店滑入动画第 N 个 tick、强制持有格按下态（截图）
            else if (shopSlideArg >= 0 && game.shopOpen()) {
                gShopSlide = ShopSlideState();
                gShopSlide.open = true;
                const int pg = std::clamp(game.shopPage(), 0, 1);
                gShopSlide.lastPage = pg;
                gShopSlide.pageSeen[pg] = true;
                shopSlideBegin(true, true);
                for (int k = 0; k < shopSlideArg; ++k) shopSlideTick();
            }
            if (shopPressArg >= 0 && game.shopOpen())
                gShopPressCell = std::clamp(shopPressArg, 0, 14);
            if (shopByeArg && game.shopOpen()) {
                // M1.17 测试：冻结 EXIT 挥手告别阶段（挥手帧 + 再见气泡）
                gShopTalking = false;
                gShopByePending = true;
                gShopByeStart = SDL_GetTicks() - 300;
                if (gShopSlide.listMoving || gShopSlide.heldMoving) shopSlideFinish();
            }
            if ((shopFaceRunArg >= 0 || shopFaceEyeArg != -1 || shopFaceMouthArg != -1) && game.shopOpen()) {
                // M1.19 测试：冻结脸部补丁状态（--shop-face <eye>:<mouth> 或 --shop-face-run <steps>）
                const int pg = std::clamp(game.shopPage(), 0, 1);
                gShopFacePage = pg;
                gShopFaceS = 0;
                gShopFaceMouthTimer = 0;
                gShopFaceEyeFrame = -1;
                gShopFaceMouthFrame = -1;
                gShopFaceRng = 0x12345678u;
                if (shopFaceRunArg >= 0)
                    for (int k = 0; k < shopFaceRunArg; ++k) shopFaceStep(pg, true);
                if (shopFaceEyeArg != -1) gShopFaceEyeFrame = shopFaceEyeArg;
                if (shopFaceMouthArg != -1) gShopFaceMouthFrame = shopFaceMouthArg;
                if (shopFaceRunArg >= 0)
                    std::printf("shop-face: s=0x%x eye=%d mouth=%d timer=%d\n", gShopFaceS,
                                gShopFaceEyeFrame, gShopFaceMouthFrame, gShopFaceMouthTimer);
            }
            if (bankFaceArg >= 0 && game.asking() &&
                (game.askKind() == Game::AskKind::BankCounter ||
                 game.askKind() == Game::AskKind::BankChairman)) {
                // M1.20 测试：银行柜台/董事长室场景运行脸部状态机 N 步（speaking=true）后截图
                const bool inRoom = game.askKind() == Game::AskKind::BankChairman;
                bankFaceReset();
                gBankFaceRng = 0x2468ACE1u;
                for (int k = 0; k < bankFaceArg; ++k) {
                    if (inRoom) bankChairFaceStep(true);
                    else bankCounterFaceStep(true);
                }
                std::printf("bank-face: room=%d eyeState=0x%x eye=%d mouth=%d timer=%d\n",
                            inRoom ? 1 : 0, inRoom ? gChairEyeState : gBankEyeState,
                            inRoom ? gChairEyeFrame : gBankEyeFrame,
                            inRoom ? gChairMouthFrame : gBankMouthFrame,
                            inRoom ? gChairMouthTimer : gBankMouthTimer);
            }
            if (game.asking() && game.askKind() == Game::AskKind::BankChairman) {
                // M1.23 测试：强制台词/按下态，或结束台词后打印状态
                if (chairSayArg >= 1 && chairSayArg <= 5) chairSay(chairSayArg);
                if (chairPressArg >= 1 && chairPressArg <= 3 && bankPrompt == 0) gChairPress = chairPressArg;
                if (chairEndArg) {
                    const int before = gChairSpeech;
                    chairSpeechEnd();
                    std::printf("chair-end: speech=%d->%d prompt=%d ask=%d\n", before, gChairSpeech,
                                bankPrompt, (int)game.askKind());
                }
            }
            if (bankPromptArg >= 1 && bankPromptArg <= 4 && game.asking() && bankPrompt == 0 &&
                (game.askKind() == Game::AskKind::BankAtm || game.askKind() == Game::AskKind::BankCounter ||
                 game.askKind() == Game::AskKind::BankChairman)) {
                openBankPrompt(bankPromptArg);
                std::printf("bank-prompt: which=%d max=%lld\n", bankPromptArg, gKeypad.maxVal);
            }
            if (bankPrompt != 0 && bankCardDxArg < 0 && game.asking() &&
                game.askKind() == Game::AskKind::BankCounter)
                gBankCardDx = 0; // 无头截图：已打开银行数量键盘时直接显示滑入完成态
            if (game.asking() && game.askKind() == Game::AskKind::StockAmount && !gKeypad.open) {
                // M1.25：一级市场认股确认转入数量键盘（0..上限）
                keypadOpen((long long)game.stockSubscribeMax());
                gKeypadPurpose = 2;
                std::printf("subscribe-prompt: max=%d\n", game.stockSubscribeMax());
            }
            if (!keypadCodesArg.empty() && gKeypad.open) {
                // M1.24 测试：依次执行键盘码（3=Enter 提交）
                std::string seq = keypadCodesArg;
                size_t pos = 0;
                while (pos <= seq.size()) {
                    const size_t comma = seq.find(',', pos);
                    const std::string tok = seq.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
                    const int code = std::atoi(tok.c_str());
                    if (code == 16) {
                        keypadCancel();
                        break;
                    } else if (code >= 2 && code <= 15) {
                        if (code == 3) {
                            keypadCommit();
                            if (!gKeypad.open) break;
                        } else {
                            keypadApply(code);
                        }
                    }
                    if (comma == std::string::npos) break;
                    pos = comma + 1;
                }
                const TradeSlot &ts0 = game.tradeSlot(0, 0);
                std::printf("keypad: open=%d x=%d y=%d buf=%s value=%lld max=%lld pressed=%d prompt=%d ask=%d purpose=%d t0=%d/%d/%d/%d\n",
                            gKeypad.open ? 1 : 0, gKeypad.x, gKeypad.y, gKeypad.buf.c_str(), keypadValue(),
                            gKeypad.maxVal, gKeypad.pressed, bankPrompt, (int)game.askKind(), gKeypadPurpose,
                            ts0.kind, ts0.item, ts0.price, ts0.shares);
            }
            if (gKeypad.open) {
                if (keypadPosArgX >= 0) {
                    gKeypad.x = std::clamp(keypadPosArgX, 0, 512);
                    gKeypad.y = std::clamp(keypadPosArgY >= 0 ? keypadPosArgY : gKeypad.y, 0, 288);
                }
                if (keypadSliderArg >= 0) {
                    keypadSliderSet(gKeypad.x + 10 + keypadSliderArg);
                    std::printf("keypad-slider: dx=%d value=%lld buf=%s\n", keypadSliderArg, keypadValue(),
                                gKeypad.buf.c_str());
                }
                if (keypadHArg) {
                    gKeypad.pressed = 16;
                    const bool hit = keypadSliderDrag(assets, gKeypad.x + 0x40, gKeypad.y + 0x2f);
                    std::printf("keypad-h: hit=%d value=%lld buf=%s\n", hit ? 1 : 0, keypadValue(),
                                gKeypad.buf.c_str());
                }
                if (!keypadDragArg.empty()) {
                    gKeypad.pressed = 16;
                    size_t pos = 0;
                    while (pos <= keypadDragArg.size()) {
                        const size_t semi = keypadDragArg.find(';', pos);
                        const std::string tok = keypadDragArg.substr(
                            pos, semi == std::string::npos ? std::string::npos : semi - pos);
                        int px = 0, py = 0;
                        if (std::sscanf(tok.c_str(), "%d,%d", &px, &py) == 2) {
                            const bool hit = keypadSliderDrag(assets, px, py);
                            std::printf("keypad-drag: point=%d,%d hit=%d value=%lld buf=%s\n", px, py,
                                        hit ? 1 : 0, keypadValue(), gKeypad.buf.c_str());
                        }
                        if (semi == std::string::npos) break;
                        pos = semi + 1;
                    }
                }
                if (keypadPressArg >= 2 && keypadPressArg <= 15) {
                    gKeypad.pressed = keypadPressArg;
                    std::printf("keypad-press: code=%d\n", keypadPressArg);
                }
            }
            if (atmKeymapArg) {
                std::printf("atm-keymap: 0=%d 9=%d kp0=%d kp9=%d delete=%d esc=%d c=%d m=%d "
                            "backspace=%d enter=%d kp_enter=%d h=%d\n",
                            atmKeyCodeFromSym(SDLK_0), atmKeyCodeFromSym(SDLK_9),
                            atmKeyCodeFromSym(SDLK_KP_0), atmKeyCodeFromSym(SDLK_KP_9),
                            atmKeyCodeFromSym(SDLK_DELETE), atmKeyCodeFromSym(SDLK_ESCAPE),
                            atmKeyCodeFromSym(SDLK_c), atmKeyCodeFromSym(SDLK_m),
                            atmKeyCodeFromSym(SDLK_BACKSPACE), atmKeyCodeFromSym(SDLK_RETURN),
                            atmKeyCodeFromSym(SDLK_KP_ENTER), atmKeyCodeFromSym(SDLK_h));
            }
            if (keypadKeymapArg) {
                std::printf("keypad-keymap: 0=%d 9=%d kp0=%d kp9=%d delete=%d esc=%d c=%d m=%d "
                            "backspace=%d enter=%d kp_enter=%d h=%d\n",
                            keypadKeyCodeFromSym(SDLK_0), keypadKeyCodeFromSym(SDLK_9),
                            keypadKeyCodeFromSym(SDLK_KP_0), keypadKeyCodeFromSym(SDLK_KP_9),
                            keypadKeyCodeFromSym(SDLK_DELETE), keypadKeyCodeFromSym(SDLK_ESCAPE),
                            keypadKeyCodeFromSym(SDLK_c), keypadKeyCodeFromSym(SDLK_m),
                            keypadKeyCodeFromSym(SDLK_BACKSPACE), keypadKeyCodeFromSym(SDLK_RETURN),
                            keypadKeyCodeFromSym(SDLK_KP_ENTER), keypadKeyCodeFromSym(SDLK_h));
            }
            if (askKeyTestArg) {
                std::printf("ask-key-test: Shop=%d FacilityType=%d Lottery=%d Research=%d "
                            "MagicHouse=%d SurrenderDeathGod=%d Bail=%d StealPick=%d "
                            "PassiveJiaHuoPick=%d BirthdayCard=%d DiceSelect=%d "
                            "LandBuy=%d BankAtm=%d BankCounter=%d StockAmount=%d\n",
                            askKindIgnoresKeyboard(Game::AskKind::Shop),
                            askKindIgnoresKeyboard(Game::AskKind::FacilityType),
                            askKindIgnoresKeyboard(Game::AskKind::Lottery),
                            askKindIgnoresKeyboard(Game::AskKind::Research),
                            askKindIgnoresKeyboard(Game::AskKind::MagicHouse),
                            askKindIgnoresKeyboard(Game::AskKind::SurrenderDeathGod),
                            askKindIgnoresKeyboard(Game::AskKind::Bail),
                            askKindIgnoresKeyboard(Game::AskKind::StealPick),
                            askKindIgnoresKeyboard(Game::AskKind::PassiveJiaHuoPick),
                            askKindIgnoresKeyboard(Game::AskKind::BirthdayCard),
                            askKindIgnoresKeyboard(Game::AskKind::DiceSelect),
                            askKindIgnoresKeyboard(Game::AskKind::LandBuy),
                            askKindIgnoresKeyboard(Game::AskKind::BankAtm),
                            askKindIgnoresKeyboard(Game::AskKind::BankCounter),
                            askKindIgnoresKeyboard(Game::AskKind::StockAmount));
            }
            if (cardAnnounceArg >= 0) {
                if (!game.cardPanelOpen() && !game.asking() && game.phase() == Game::Phase::Idle) game.openCardPanel();
                beginCardAnnounce(game, std::clamp(cardAnnounceArg, 0, 14));
                if (cardAnnounceEndArg) {
                    const bool ok = finishCardAnnounce(game);
                    std::printf("card-announce: slot=%d ok=%d panel=%d\n", cardAnnounceArg, ok ? 1 : 0,
                                game.cardPanelOpen() ? 1 : 0);
                }
            }
            if (passiveAnnounceTestArg >= 0) {
                int id = passiveAnnounceTestArg;
                std::string txt;
                const std::string who = kCharacterNames[game.player(0).character];
                if (id == 20) txt = "使用免費卡";
                else if (id == 19) txt = who + "\n\n嫁禍卡生效！";
                else if (id == 18) txt = who + "\n\n復仇卡生效！";
                else if (id == 21) txt = who + "\n\n免罪卡生效！";
                else if (id == 0 || (id >= 1 && id <= 14)) {
                    const std::string target = kCharacterNames[game.player(std::min(1, game.numPlayers() - 1)).character];
                    txt = "嫁禍給" + target + "！";
                    id = 0;
                } else id = -1;
                if (id >= 0) beginPassiveAnnounce(id, txt);
            }
            if (godMsgTestArg >= 1 && godMsgTestArg <= 15) {
                game.debugGiveGod(godMsgTestArg);
                for (const auto &pa : game.takePassiveAnnounceEvents()) {
                    std::string one = pa.text;
                    for (char &c : one)
                        if (c == '\n') c = '|';
                    std::printf("god-msg: god=%d card=%d text=%s\n", godMsgTestArg, pa.cardId, one.c_str());
                }
                for (const auto &ge : game.takeGodFxEvents())
                    std::printf("god-msg-fx: player=%d god=%d\n", ge.first, ge.second);
            }
            if (tradeMsgTestArg >= 1 && tradeMsgTestArg <= 4) {
                static const char *tradeMsgs[] = {
                    "\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF01",
                    "\u606D\u559C\u60A8\u7372\u5F97\u7D93\u71DF\u6B0A\uFF01",
                    "\u9053\u5177\u6B04\u5DF2\u6EFF\n\n\u7121\u6CD5\u8CFC\u8CB7\uFF01",
                    "\u5361\u7247\u6B04\u5DF2\u6EFF\n\n\u7121\u6CD5\u8CFC\u8CB7\uFF01"
                };
                beginPassiveAnnounce(0, tradeMsgs[tradeMsgTestArg - 1], 1500, 0, 1);
                std::printf("trade-msg-test: kind=%d\n", tradeMsgTestArg);
            }
            if (dropFrameArg >= 0) {
                // M1.06 测试：强制当前/指定玩家处于空降第 N 帧（人物全部隐藏），配合 --follow 1 截图。
                resetStartDrop(game, true);
                gStartDrop.active = true;
                gStartDrop.player = std::clamp(dropPlayerArg, 0, std::max(0, game.numPlayers() - 1));
                const FlcAnimation *fa = startDropAnim(assets, game, gStartDrop.player);
                if (fa && !fa->frames.empty()) {
                    const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 42;
                    const int fr = std::clamp(dropFrameArg, 0, (int)fa->frames.size() - 1);
                    gStartDrop.time = fr * delay / 1000.0;
                } else {
                    gStartDrop.time = 0.0;
                }
                if (follow) {
                    const PlayerState &dp = game.player(gStartDrop.player);
                    st.camX = dp.x;
                    st.camY = dp.y;
                }
            }
            if (aiAnnounceKindArg >= 0) {
                // M1.11 测试：强制电脑使用卡片/道具宣告画面静态截图
                gAiAnnounce = true;
                gAiAnnounceKind = aiAnnounceKindArg;
                gAiAnnounceId = aiAnnounceIdArg;
            }
            if (diceHoverArg >= 0) gDiceHover = std::clamp(diceHoverArg, 0, 5);
            if (facHoverArg >= 0) gFacHoverOverride = std::clamp(facHoverArg, 0, 4);
            if (failDialogArg) { // M1.13：强制显示 PLAY AGAIN? 对话框截图
                gPlayAgainUi = true;
                gPlayAgainStart = SDL_GetTicks();
            }
            if (stageClearArg >= 0) {
                // M1.15 测试：强制显示过关画面并推进 N 个 50ms tick（模拟单人过关：当前图与同阶段下一图已通关）
                game.setMapCleared(gmap & 3, true);
                game.setMapCleared((gmap + 1) & 3, true);
                stageClearStart(game, gmap, 0);
                for (int t = 0; t < stageClearArg; ++t) stageClearTick(gStageClear);
                if (stageHoverArg >= 1 && stageHoverArg <= 4) gStageClear.hover = stageHoverArg;
                if (stagePickArg >= 0 && stagePickArg <= 3) {
                    gStageClear.hover = stagePickArg + 1;
                    gStageClear.picked = stagePickArg;
                    gStageClear.stamp = true;
                    gStageClear.state = 2;
                    gStageClear.countdown = 10;
                }
            }
            if (godFxArg >= 0) {
                // M1.16 测试：强制神明附身宣告画面（FLC 已播完默认进入白字阶段）
                beginGodFx(assets, std::clamp(godFxArg, 1, 15));
                if (godFxMsArg >= 0) gGodFx.time = godFxMsArg / 1000.0;
                else gGodFx.time = gGodFx.flcDur + 0.3;
            }
            if (lotFaceArg >= 0) {
                // M1.22 测试：乐透选号女郎脸部状态机运行 N 拍（100ms/拍）后截图；:talk 模拟语音播放中
                lotFaceReset(gLotFace);
                gLotFace.active = true;
                for (int t = 0; t < lotFaceArg; ++t) lotFaceTick(gLotFace, lotFaceTalkArg != 0);
                std::printf("lot face: ticks=%d eyeState=0x%x eye=%d mouthTimer=%d mouth=%d\n", lotFaceArg,
                            (int)gLotFace.eyeState, gLotFace.eyeFrame, (int)gLotFace.mouthTimer, gLotFace.mouthFrame);
            }
            if (bailUiArg >= 0 && game.askKind() == Game::AskKind::Bail) {
                gBailUi = BailUiState();
                gBailMsg = 0;
                const auto &bc = game.bailCandidates();
                const int first = bc.empty() ? -1 : bc[0];
                if (bailUiArg == 1) gBailMsg = 1;
                else if (bailUiArg == 2 || bailUiArg == 5) {
                    gBailUi.pick = first;
                    gBailMsg = 2;
                    if (bailUiArg == 5) gBailUi.hoverBtn = 0;
                } else if (bailUiArg == 3 || bailUiArg == 4) {
                    gBailUi.pick = first;
                    gBailUi.finishing = true;
                    gBailUi.finishStage = (bailUiArg == 4) ? 1 : 0;
                }
                std::printf("bail-ui: arg=%d hosp=%d cands=%zu pick=%d msg=%d finishing=%d stage=%d\n",
                            bailUiArg, game.bailHospital() ? 1 : 0, bc.size(), gBailUi.pick, gBailMsg,
                            gBailUi.finishing ? 1 : 0, gBailUi.finishStage);
            }
            if (!bailClickArgs.empty() && game.askKind() == Game::AskKind::Bail) {
                for (size_t bi = 0; bi < bailClickArgs.size(); ++bi) {
                    int bx = 0, by = 0;
                    if (std::sscanf(bailClickArgs[bi].c_str(), "%d,%d", &bx, &by) == 2 &&
                        game.asking() && game.askKind() == Game::AskKind::Bail) {
                        bailUiClick(game, bx, by);
                        std::printf("bail-click %zu: x=%d y=%d hosp=%d kind=%d pick=%d msg=%d finishing=%d stage=%d points=%d\n",
                                    bi, bx, by, game.bailHospital() ? 1 : 0, (int)game.askKind(), gBailUi.pick,
                                    gBailMsg, gBailUi.finishing ? 1 : 0, gBailUi.finishStage,
                                    game.player(game.current()).points);
                    }
                }
                for (int vid; (vid = game.takeVoiceId()) >= 0;)
                    std::printf("bail-voice %d\n", vid);
            }
            if (bailTickArg > 0 && game.askKind() == Game::AskKind::Bail) {
                for (int bt = 0; bt < bailTickArg; ++bt) bailUiTick(game, true, false);
                std::printf("bail-tick %d: kind=%d pick=%d msg=%d finishing=%d stage=%d points=%d\n", bailTickArg,
                            (int)game.askKind(), gBailUi.pick, gBailMsg, gBailUi.finishing ? 1 : 0,
                            gBailUi.finishStage, game.player(game.current()).points);
                for (int vid; (vid = game.takeVoiceId()) >= 0;)
                    std::printf("bail-voice %d\n", vid);
            }
            renderFrame(fb, ground, map, assets, st, gmap, drawUI, &game, false, jiaHuoShotHover, bankPrompt, bankInput,
                        saveUiMode, saveUiHover, saveSlots, mapUiArg, shotInfoPtr, shotMonthPtr, shotAiPtr, -1,
                        shotTradePtr, shotOptPtr, viewArg >= 0 ? std::clamp(viewArg, 0, 2) : optUi.view,
                        mapLookArgX >= 0.0 && mapLookArgY >= 0.0, mapLookArgX, mapLookArgY,
                        calendarArg >= 0 ? std::clamp(calendarArg, 0, 1) : optUi.calendar, mapRotPressArg);
            if (gStageClear.active) renderStageClear(fb, assets, game, gStageClear);
            if (shotHelp.open) renderHelpUi(fb, assets, shotHelp);
            if (festFlcArg > 0) {
                if (const FlcAnimation *fa = assets.flc(Archive::Data, festFlcArg)) {
                    if (!fa->frames.empty()) {
                        const int fi = std::clamp(festFlcFrameArg, 0, (int)fa->frames.size() - 1);
                        fb.blit(fa->frames[(size_t)fi], 0, 40);
                    }
                }
            }
            if (panelFlcArg > 0) {
                if (const FlcAnimation *fa = assets.flc(Archive::Panel, panelFlcArg)) {
                    if (!fa->frames.empty()) {
                        const int fi = std::clamp(panelFlcFrameArg, 0, (int)fa->frames.size() - 1);
                        fb.blit(fa->frames[(size_t)fi], 0, 0);
                    }
                }
            }
            if (!cursorTestArg.empty()) { // M1.56：软件鼠标指针截图/锚点测试
                int cx = 0, cy = 0, cs = 41;
                if (std::sscanf(cursorTestArg.c_str(), "%d,%d:%d", &cx, &cy, &cs) >= 2) {
                    const SpriteFrame *fi = assets.frameInfo(Archive::Data, 0, cs);
                    if (fi)
                        std::printf("cursor-test: shape=%d pos=(%d,%d) anchor=(%d,%d) size=(%d,%d) blit=(%d,%d)\n",
                                    cs, cx, cy, (int)fi->anchorX, (int)fi->anchorY, (int)fi->width, (int)fi->height,
                                    cx - (int)fi->anchorX, cy - (int)fi->anchorY);
                    drawSoftwareCursor(fb, assets, cx, cy, cs);
                }
            }
            if (!cursorPickArg.empty()) { // M1.57：点选上下文光标形状测试
                int px = 0, py = 0;
                bool havePt = (std::sscanf(cursorPickArg.c_str(), "%d,%d", &px, &py) == 2);
                if (!havePt && cursorPickArg == "auto" && game.pickActive()) {
                    // auto：取第一个候选实例的屏幕位置作为合法命中点
                    Projection pkp;
                    pkp.setRotation(st.rot);
                    pkp.zoom = st.zoom;
                    for (int inst : game.pickCandidates()) {
                        double wx = 0, wy = 0;
                        if (!instancePos(game, map, inst, wx, wy)) continue;
                        int sx = 0, sy = 0;
                        pkp.worldToScreen(st.camX, st.camY, wx, wy, sx, sy);
                        if (sx < kViewX || sx >= kViewX + kViewW || sy < kViewY || sy >= kViewY + kViewH) continue;
                        double cwx = 0, cwy = 0;
                        if (pickInstanceAt(game, map, st, pkp, (double)sx, (double)sy, cwx, cwy)) {
                            px = sx;
                            py = sy;
                            havePt = true;
                            break;
                        }
                    }
                    if (!havePt) { px = -1; py = -1; }
                }
                if (havePt) {
                    int shape = 41;
                    if (game.pickActive()) {
                        Projection pkp;
                        pkp.setRotation(st.rot);
                        pkp.zoom = st.zoom;
                        double wx = 0, wy = 0;
                        const int inst = pickInstanceAt(game, map, st, pkp, (double)px, (double)py, wx, wy);
                        shape = inst ? cursorShapeForPick(game) : 5;
                    }
                    std::printf("cursor-pick: tool=%d card=%d stage=%d shape=%d\n", game.pickTool(),
                                game.pickCard(), game.pickStage(), shape);
                    drawSoftwareCursor(fb, assets, px, py, shape);
                }
            }
            if (!cursorWindowArg.empty()) { // M1.62：ATM/乐透窗口光标形状测试
                int kind = 0;
                bool bankStop = false;
                if (cursorWindowArg.rfind("bank", 0) == 0) kind = (int)Game::AskKind::BankAtm;
                else if (cursorWindowArg.rfind("lottery", 0) == 0) kind = (int)Game::AskKind::Lottery;
                const size_t colon = cursorWindowArg.find(':');
                if (colon != std::string::npos) bankStop = std::atoi(cursorWindowArg.c_str() + colon + 1) != 0;
                const int shape = (cursorWindowArg.rfind("keypad", 0) == 0) ? 27 : windowCursorShapeFor(kind, bankStop);
                std::printf("cursor-window: kind=%d bankStop=%d shape=%d\n", kind, bankStop ? 1 : 0,
                            shape ? shape : 41);
            }
            if (!cursorStockCardArg.empty()) { // M1.63：红/黑卡选股动画光标形状测试
                const unsigned long ms = (unsigned long)std::atoi(cursorStockCardArg.c_str());
                std::printf("cursor-stockcard: ms=%lu shape=%d\n", ms, stockCardCursorShape(ms));
            }
        }
        if (!writePng(shot, fb.w, fb.h, fb.px)) {
            std::printf("failed to write %s\n", shot.c_str());
            return 1;
        }
        std::printf("wrote %s\n", shot.c_str());
        return 0;
    }

    // 互动模式给电脑拍卖出价更宽裕的停顿，便于玩家看清当前价格；无头回归仍用默认拍长。
    game.setAuctionAiDelay(0.9);
    SDL_SetMainReady();
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        std::printf("SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }
    // 2026-12-27 用户反馈：支持自由缩放/最大化铺满窗口以及全屏模式。
    Uint32 windowFlags = SDL_WINDOW_RESIZABLE;
    if (fullscreenArg) windowFlags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    SDL_Window *win = SDL_CreateWindow("大富翁4", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       kScreenW, kScreenH, windowFlags);
    if (!win) {
        std::printf("SDL_CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
#ifdef _WIN32
    {
    const bool iconOk = setWindowIconFromIco(win, gameDir + "\\icons\\rich4.ico") ||
                        setWindowIconFromIco(win, gameDir + "\\Rich4.ico");
        if (std::getenv("R4_DEBUG_ICON")) {
            std::printf("window-icon: %s\n", iconOk ? "Rich4.ico" : "failed");
            std::fflush(stdout);
        }
    }
#endif
    SDL_SetWindowMinimumSize(win, kScreenW, kScreenH); // M2.86：窗口不小于原版 640×480，避免缩小后误触/难操作
    SDL_AddEventWatch(fullscreenEventWatch, win);
    // 主循环自己按 60Hz 补帧，不再开启垂直同步（否则 60Hz 显示器上 Present 阻塞与手动补帧叠加，会掉到约 30fps）
    SDL_Renderer *ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    if (!ren) ren = SDL_CreateRenderer(win, -1, 0);
    SDL_Texture *tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, kScreenW, kScreenH);
    SDL_RenderSetLogicalSize(ren, kScreenW, kScreenH);
    // 不再强制整数倍缩放：最大化/全屏时按比例尽量铺满窗口，避免四周留下大片黑边。
    SDL_RenderSetIntegerScale(ren, SDL_FALSE);
    // SDL2 在设置逻辑尺寸后会把窗口鼠标/触摸事件换算为逻辑坐标：ev.motion/ev.button 的 x/y
    // 已经是 640x480 逻辑坐标，不能再调用 SDL_RenderWindowToLogical（窗口缩放后会二次换算）。
    // SDL_GetMouseState 返回原始窗口坐标，只有这类调用仍需 SDL_RenderWindowToLogical。
    SDL_ShowCursor(SDL_DISABLE); // M1.56：改用原版软件鼠标指针（Data#0）
    Audio audio;
    if (!muteArg) {
        audio.init(&assets.archive(Archive::Effect), &assets.archive(Archive::Speaking), gameDir);
        audio.setMusicVolume(optUi.music);
        audio.setSfxVolume(optUi.sfx);
    }
    int curLoopSfx = -1;

    bool running = true;
    bool mouseDown = false;
    // 四图全通结局过场：按原版顺序播放 ENDxx + THANKS / END + OVER，不可跳过。
    struct EndingPlayback {
        bool active = false;
        bool clockStarted = false;
        std::vector<std::string> stems;
        size_t index = 0;
        Cutscene clip;
        Uint32 startTicks = 0;
        int lastFrame = -1;
        std::vector<uint32_t> argb;
        std::vector<uint32_t> scaled;
        std::string error;
    } endingPlayback;
    auto beginEndingPlayback = [&](int stage, int character) {
        endingCutsceneStems(stage, character, endingPlayback.stems);
        endingPlayback.index = 0;
        endingPlayback.clockStarted = false;
        endingPlayback.lastFrame = -1;
        endingPlayback.argb.clear();
        endingPlayback.scaled.clear();
        endingPlayback.error.clear();
        if (endingPlayback.stems.empty() ||
            !loadCutsceneClip(gameDir, endingPlayback.stems[0], endingPlayback.clip, &endingPlayback.error)) {
            std::printf("cutscene: cannot load %s: %s\n",
                        endingPlayback.stems.empty() ? "(none)" : endingPlayback.stems[0].c_str(),
                        endingPlayback.error.c_str());
            std::fflush(stdout);
            endingPlayback.active = false;
            running = false;
            return false;
        }
        endingPlayback.active = true;
        return true;
    };
    bool wasAsking = false;
    bool wasOptConfirm = false;
    bool wasTradeDetailConfirm = false; // M1.80：交易详情确认条出现时校正指针 (294,238)
    Uint32 noDismissUntil = 0;
    int lastMx = 0, lastMy = 0;
bool saveUiOpen = (saveUiMode != 0);
bool saveUiPressConsumed = false; // M1.99：存/讀檔左鍵按下已處理，對應鬆開事件要吞掉
    bool mapUiOpen = false;
    int viewGroup = (viewArg >= 0) ? std::clamp(viewArg, 0, 2) : optUi.view;
    optUi.view = viewGroup;
    int calendarSub = (calendarArg >= 0) ? std::clamp(calendarArg, 0, 1) : optUi.calendar; // 日曆子頁（09 §3.4）
    optUi.calendar = calendarSub;
    bool mapLookActive = false;          // 小地圖「看別處」模式（09 §3.5）
    double mapLookX = 0.0, mapLookY = 0.0; // 觀察點世界坐標（220..2084）
    bool mapLookClickPending = false;    // 在當前觀察點按下，鬆開且未拖動才退出「看別處」
    int mapRotPress = 0; // M1.52：小地圖旋轉鈕按下中的按鈕（1 左 / 2 右）
    bool festAnimActive = false;           // 節日畫面 FLC（Data#523/554 等，效果位 1）
    int festAnimRes = 0, festAnimSfx = 0;
    int festAnimX = 0, festAnimY = 40;     // FLC 左上方（地图 FLC 在 (0,40)，点券/卡片翻转在指定位置）
    double festAnimTime = 0.0;
    InfoUiState infoUi;
    HelpUiState helpUi;
    MonthUiState monthUi;
    AiUiState aiUi;
    int toolHover = -1;
    bool askBtnHover = false;
    // 界面音效（12-audio §2.2）：0 悬停、1 点击、2 确定/YES、3 错误、4 取消/NO。
    // M1.14：读取 GO 按钮掩码（Panel#8，72x67 字节，0=无/1=骰槽/2=外框/3=GO 面/4=外部）
    gGoMask.clear();
    assets.archive(Archive::Panel).readResource(8, gGoMask);
    auto uiSfx = [&](int id) { if (!muteArg) audio.playSfx(id); };
    // M1.05：卡片使用宣告结束（到时或松开鼠标/按键）——执行卡片函数；失败播错误音 UI[4]（09 §7.2）
    auto finishCardAnnounceUi = [&]() {
        if (!gCardAnnounce) return;
        if (!finishCardAnnounce(game)) uiSfx(3);
        noDismissUntil = SDL_GetTicks() + 150;
    };
    // --- new-game setup screen state (M0.24) ---
    bool setupActive = false;
    Uint32 loadingUntil = 0; // M3.04：交互模式下开局/读档后显示 Data#601 Loading 画面 1000ms
    // M3.14：交互新局的原版开局动画状态（加载画面结束后开始）。
    bool openingPending = false, openingActive = false;
    // M3.39：飞行影片结束后先回加载页再进入跳伞（原版进程切回游戏加载画面，避免直接跳帧闪屏）。
    bool openingAfterLoading = false;
    Uint32 openingStartTick = 0, openingLastTick = 0;
    int openingMs = 0, openingTotalMs = 0, openingLastSegment = -2;
    bool openingEffect25Played = false, openingEffect26Played = false;
    std::vector<int> openingChars;
    std::vector<OpeningSegment> openingSegs;
    // M3.37：开局先播放的机票/飞机影片，结束后才进入 Jump#46 开门/跳出/伞降时间线。
    struct OpeningFlight {
        bool pending = false, clockStarted = false;
        std::string stem, error;
        Cutscene clip;
        Uint32 startTicks = 0;
        int lastFrame = -1;
        std::vector<uint32_t> argb, scaled;
    } openingFlight;
    auto beginOpeningTimeline = [&]() {
        openingMs = 0;
        openingStartTick = openingLastTick = SDL_GetTicks();
        openingLastSegment = -2;
        openingEffect25Played = openingEffect26Played = false;
        openingActive = openingTotalMs > 0;
        openingPending = false;
        if (openingTotalMs <= 0) {
            openingFlight.pending = false;
            openingFlight.clockStarted = false;
        }
        std::printf("opening started: totalMs=%d players=%d\n", openingTotalMs, (int)openingChars.size());
        std::fflush(stdout);
    };
    auto startOpening = [&]() {
        openingChars.clear();
        for (int pi = 0; pi < game.numPlayers(); ++pi) openingChars.push_back(game.player(pi).character);
        openingSegs = openingBuildTimeline(assets, openingChars);
        openingTotalMs = openingSegs.empty() ? 0 : openingSegs.back().endMs;
        openingPending = false;
        openingActive = false;
        openingAfterLoading = false;
        openingFlight.clip.unload();
        openingFlight.pending = false;
        openingFlight.clockStarted = false;
        openingFlight.stem.clear();
        openingFlight.error.clear();
        openingFlight.startTicks = 0;
        openingFlight.lastFrame = -1;
        openingFlight.argb.clear();
        openingFlight.scaled.clear();
        const std::string stem = openingFlightStem(game.stage(), game.mapIndex());
        if (loadCutsceneClip(gameDir, stem, openingFlight.clip, &openingFlight.error)) {
            openingFlight.stem = stem;
            openingFlight.pending = true;
            std::printf("opening flight: queued %s frames=%d duration=%.2fs\n", stem.c_str(),
                        openingFlight.clip.frameCount(), openingFlight.clip.durationSeconds());
            std::fflush(stdout);
            return;
        }
        std::printf("opening flight: cannot load %s: %s\n", stem.c_str(), openingFlight.error.c_str());
        std::fflush(stdout);
        beginOpeningTimeline();
    };
    if (setupUiArg >= 1) setupActive = true;
    else if (setupUiArg <= 0)
        setupActive = (shot.empty() && !newGameArg && !autoPlay && simTicks == 0 && !saveUiOpen &&
                       saveTestArg.empty() && loadTestArg.empty() && !skipSetupArg && minigameArg == 0);
    // M1.18：默认交互启动先显示原版标题主菜单（ui_main）；START/NEW STAGE 后才进入新游戏设置。
    bool titleActive = false;
    int titleHover = -1;
    if (setupUiArg < 0 && setupActive) {
        titleActive = true;
        setupActive = false;
    }
    MiniGame mini; // 小游戏（M0.27）：事件 6/7/8 的真实小游戏界面
    int giftPrevMouseX = -1; // M3.06：喜从天降原版鼠标跳边记录值
    int giftSeenTicks = -1;
    SlotUiState slot; // 财神/穷神拉霸（M0.28）
    auto slotPull = [&](Uint64 now) {
        if (!slot.active || slot.pulled || !slot.human) return;
        const int S = std::max(1, slot.waitFrames);
        slot.run = runSlotMachine([&]() { return game.gameRandom(); }, slot.big, S);
        slot.pulled = true;
        slot.pull = S;
        slot.frame = S;
        slot.lastMs = now;
        audio.playSfx(1);
    };
    WheelUiState wheel; // 转盘（M1.00）
    auto wheelClose = [&]() {
        if (!wheel.active) return;
        const int kind = wheel.kind, cell = wheel.run.cell, value = wheel.run.value;
        wheel.active = false;
        game.finishWheel(cell);
        std::printf("wheel kind=%d cell=%d value=%d\n", kind, cell, value);
    };
    auto wheelStopInput = [&](Uint64 now) {
        // M3.40：电脑转盘自动停止，玩家不能替电脑按停/关闭转盘。
        if (!wheel.active || !wheel.human) return;
        if (!wheel.pressed) {
            wheel.stop = std::max(1, wheel.frame + 1);
            wheel.pressed = true;
            wheel.run = runWheel(wheel.kind, wheel.start, wheel.stop);
            wheel.lastMs = now;
            audio.playSfx(1);
        } else if (!wheel.run.cells.empty() && wheel.frame >= wheel.run.result) {
            wheelClose();
        }
    };
    bool setupAtStartup = setupActive;
    NewGameUIState ngUi;
    double setupScrollT = 0.0; // M1.26: 背景滚动计时（每 100ms +4px）
    double setupTransT = 0.0;  // M1.28: 50ms 过渡计时
    unsigned setupRng = 12345u; // M1.27: 自动补位随机序列（原版 rand()）
    setupLayoutIcons(ngUi); // M1.28：底栏图标初始位置（默认 4 人）
    auto setupApplyOption = [&](int row, int idx) {
        if (row < 0 || row > 5) return;
        idx = std::clamp(idx, 0, kSetupDropCount[row] - 1);
        switch (row) {
        case 0: {
            ngUi.numPlayersIdx = std::min(idx, 2);
            int maxCh = ngUi.numPlayersIdx + 2;
            while (ngUi.numChosen > maxCh) ngUi.chosen[--ngUi.numChosen] = -1;
            setupLayoutIcons(ngUi); // M1.28：人数变化 → 底栏图标按人员表重新排布（原版 ref_0046cb58）
            break;
        }
        case 1: ngUi.fundIdx = std::min(idx, 5); break;
        case 2: ngUi.traffic = std::min(idx, 2); break;
        case 3: ngUi.landIdx = std::min(idx, 5); break;
        case 4: ngUi.timeIdx = std::min(idx, 5); break;
        case 5: ngUi.winIdx = std::min(idx, 5); break;
        default: break;
        }
    };
    auto applyNewGameFromUI = [&](const NewGameUIState &ui) -> bool {
        GameSettings gs;
        unsigned s = (unsigned)SDL_GetTicks() * 2654435761u + 17u;
        if (!buildSettingsFromUI(ui, s, gs)) return false;
        gs.animation = (animArg >= 0) ? (animArg != 0) : (optUi.animation != 0);
        const int newMap = (setupGroup & ~3) + (ui.mapIdx & 3);
        gs.stockGroup = newMap & 7; // M1.26：stage 1 地图也使用对应地图的股市/节假日数据
        // 总是按 newMap 重新加载地图数据：标题页只切换 setupGroup，不能拿上一次已加载的 gmap 比较，
        // 否则 NEW STAGE 默认地图（4 == gmap）会沿用 map0 的地形（宇宙地图变台湾）。
        if (!loadMapForGmap(newMap)) return false;
        // 原版选项目期修改的是全局 RICH4.CFG 日期，新游戏沿用该日期（01-turn-and-movement §4.1）。
        if (dateArg.empty()) game.debugSetStartDate(optUi.dateYear, optUi.dateMonth, optUi.dateDay);
        game.init(&map, gs);
        for (int &pg : gPanelPage) pg = 0;
        game.setMapIndex(gmap);
        game.setSpeedIndex(speedArg >= 0 ? speedArg : optUi.speed);
        for (int pi = 0; pi < game.numPlayers(); ++pi) {
            PlayerState &p = game.player(pi);
            for (int slot = 0; slot < 21; ++slot) {
                const SpriteResource *sr = assets.sprite(Archive::Data, 128 + p.character * 21 + slot);
                int fpd = sr ? (int)sr->set.frames.size() / 8 : 1;
                p.framesPerDir[slot] = std::max(1, fpd);
            }
        }
        // M1.06：新游戏开启开局空降（原版每位玩家第一回合落下，11 §6.4）
        resetStartDrop(game, gs.animation != 0);
        gPlayAgainUi = false;
        gEndFlowHandled = false;
        gStageClear.active = false;
        gGodFx = GodFxState();
        gGodFxPending.clear();
        titleActive = false;
        titleHover = -1;
        const PlayerState &p0 = game.player(game.current());
        st.camX = p0.x;
        st.camY = p0.y;
        follow = true;
        haveCam = true;
        mapLookActive = false;
        mapRotPress = 0;
        bankInput = 0;
        bankPrompt = 0;
        keypadClose();
        saveUiOpen = false;
        mapUiOpen = false;
        infoUi = InfoUiState();
        monthUi = MonthUiState();
        aiUi = AiUiState();
        tradeUi = TradeUiState();
        optUi.open = false;
        optUi.hover = -1;
        optUi.preview = -1;
        toolHover = -1;
        refreshSaveSlots();
        // M3.14：原版新局在加载画面之后播放飞机开门/跳出/伞降开局动画；仅交互新局。
        openingActive = false;
        openingPending = (shot.empty() && simTicks == 0 && gs.animation != 0);
        std::printf("new game started: players=%d chars=%d,%d,%d,%d map=%d\n", gs.numPlayers, gs.characters[0],
                    gs.characters[1], gs.characters[2], gs.characters[3], gmap);
        if (shot.empty() && simTicks == 0) loadingUntil = SDL_GetTicks() + 1000;
        return true;
    };
    if (titleNewGameTestArg >= 0) {
        // 测试：模拟标题页点 START(0) / NEW STAGE(1) 后以默认 setup 状态确认新游戏。
        setupGroup = titleNewGameTestArg ? 4 : 0;
        ngUi = NewGameUIState();
        setupLayoutIcons(ngUi);
        ngUi.numChosen = 1;
        ngUi.chosen[0] = 0;
        ngUi.chosenAi[0] = false;
        const bool ok = applyNewGameFromUI(ngUi);
        std::printf("title-newgame-test group=%d map=%d stage=%d stockGroup=%d ok=%d\n", setupGroup, game.mapIndex(),
                    game.stage(), game.stockGroup(), ok ? 1 : 0);
        std::fflush(stdout);
        return ok ? 0 : 1;
    }
    if (newGamePlayArg >= 0) {
        // 交互测试钩子：直接以指定地图组进入新局，保留加载画面与开局飞行/开门动画。
        setupGroup = newGamePlayArg & ~3;
        ngUi = NewGameUIState();
        setupLayoutIcons(ngUi);
        ngUi.mapIdx = newGamePlayArg & 3;
        ngUi.numChosen = 1;
        ngUi.chosen[0] = 0;
        ngUi.chosenAi[0] = false;
        const bool ok = applyNewGameFromUI(ngUi);
        std::printf("newgame-play group=%d map=%d stage=%d ok=%d\n", setupGroup, game.mapIndex(), game.stage(),
                    ok ? 1 : 0);
        std::fflush(stdout);
        if (!ok) return 1;
        setupActive = false;
        setupAtStartup = false;
    }
    // M1.28：结束新游戏过渡并开局（原版 loc_00405f6a：WM_KEYDOWN/WM_LBUTTONUP/WM_RBUTTONUP → KillTimer + 返回值 1）
    auto finishSetupTransition = [&]() {
        ngUi.transition = false;
        setupTransT = 0.0;
        if (applyNewGameFromUI(ngUi)) {
            setupActive = false;
            setupAtStartup = false;
        }
    };
    bool wasBankCardShown = false;
    int bankSlideStart = 0;
    int bankSlideFromDx = 200;
    // M3.29：银行大厅初始不显示侧栏；打开数量键盘时 5 步×50ms 滑入，关闭时滑回，过程中屏蔽点击
    auto bankSlideLocked = [&]() {
        const bool bankScene = game.asking() && (game.askKind() == Game::AskKind::BankCounter ||
                                                game.askKind() == Game::AskKind::BankChairman);
        if (!bankScene) return false;
        if (bankPrompt != 0) return gBankCardDx > 0;
        return gBankCardDx < 200;
    };
    bool prevTitleActive = false;
    // M2.87：交互主循环按 60Hz 固定步长节拍。逻辑帧固定 1/60 秒，原实现只依赖 VSync，
    // 高刷新率显示器会让整局游戏按刷新率倍数加速；这里在 Present 之后补齐到 60Hz。
    const Uint64 perfFreq = SDL_GetPerformanceFrequency();
    const Uint64 frameInterval = perfFreq / 60;
    // M2.98：Windows 默认 15.6ms 时钟粒度会把 SDL_Delay(0)/短延迟放大成低帧率，
    // 让整局游戏按固定 1/60 步长变慢；主循环期间请求 1ms 定时器精度。
#ifdef _WIN32
    timeBeginPeriod(1);
#endif
    if (!cutscenePlayArg.empty()) {
        int cstage = 0, cchar = 0;
        if (std::sscanf(cutscenePlayArg.c_str(), "%d:%d", &cstage, &cchar) == 2) {
            beginEndingPlayback(cstage, cchar);
        } else {
            std::printf("cutscene-play: bad spec %s (want stage:character)\n", cutscenePlayArg.c_str());
            running = false;
        }
    }
    bool gMissileMapView = false;
    double gMissileRestoreZoom = st.zoom;
    while (running) {
        // 飛彈／核子飛彈：選目標時鏡頭拉遠到全圖，選完回復原本縮放。
        const bool wantMissileMap =
            game.pickActive() && game.pickStage() == 0 && (game.pickTool() == 7 || game.pickTool() == 13);
        if (wantMissileMap && !gMissileMapView) {
            gMissileRestoreZoom = st.zoom;
            gMissileMapView = true;
        } else if (!wantMissileMap && gMissileMapView) {
            st.zoom = gMissileRestoreZoom;
            gMissileMapView = false;
        }
        if (gMissileMapView) st.zoom = 0.18;
        const Uint64 frameBegin = SDL_GetPerformanceCounter();
        if (endingPlayback.active) {
            // 结局过场：仅响应窗口关闭；鼠标/键盘不跳过（原版播放参数 ref_0046cadc=0）。
            SDL_Event cev;
            while (SDL_PollEvent(&cev)) {
                if (cev.type == SDL_QUIT) running = false;
            }
            if (!running) break;
            if (!endingPlayback.clockStarted) {
                endingPlayback.clockStarted = true;
                endingPlayback.startTicks = SDL_GetTicks();
                endingPlayback.lastFrame = -1;
                if (!muteArg) {
                    audio.stopAllSfx();
                    audio.stopVoice();
                    audio.stopMusic();
                    const std::string wav = gameDir + "\\video\\" + endingPlayback.stems[endingPlayback.index] + ".wav";
                    const std::wstring wwav = utf8ToWide(wav);
                    PlaySoundW(wwav.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
                }
                std::printf("cutscene: play %s frames=%d duration=%.2fs\n",
                            endingPlayback.stems[endingPlayback.index].c_str(), endingPlayback.clip.frameCount(),
                            endingPlayback.clip.durationSeconds());
                std::fflush(stdout);
            }
            const double elapsed = (double)(SDL_GetTicks() - endingPlayback.startTicks) / 1000.0;
            if (elapsed >= endingPlayback.clip.durationSeconds()) {
                if (!muteArg) PlaySoundW(nullptr, nullptr, 0);
                ++endingPlayback.index;
                if (endingPlayback.index >= endingPlayback.stems.size()) {
                    endingPlayback.active = false;
                    running = false;
                    break;
                }
                endingPlayback.clockStarted = false;
                endingPlayback.lastFrame = -1;
                if (!loadCutsceneClip(gameDir, endingPlayback.stems[endingPlayback.index], endingPlayback.clip,
                                      &endingPlayback.error)) {
                    std::printf("cutscene: cannot load next %s: %s\n",
                                endingPlayback.stems[endingPlayback.index].c_str(), endingPlayback.error.c_str());
                    std::fflush(stdout);
                    endingPlayback.active = false;
                    running = false;
                    break;
                }
                continue;
            }
            const int frame = endingPlayback.clip.frameAt(elapsed);
            if (frame != endingPlayback.lastFrame) {
                if (!endingPlayback.clip.decodeFrameIndex(frame, endingPlayback.argb, &endingPlayback.error)) {
                    std::printf("cutscene: decode failed at %s frame %d: %s\n",
                                endingPlayback.stems[endingPlayback.index].c_str(), frame,
                                endingPlayback.error.c_str());
                    std::fflush(stdout);
                    endingPlayback.active = false;
                    running = false;
                    break;
                }
                Cutscene::scaleTo640x480(endingPlayback.argb, endingPlayback.clip.width(),
                                         endingPlayback.clip.height(), endingPlayback.scaled);
                for (size_t i = 0; i < fb.px.size() && i < endingPlayback.scaled.size(); ++i)
                    fb.px[i] = endingPlayback.scaled[i] | 0xFF000000u;
                endingPlayback.lastFrame = frame;
            }
            SDL_UpdateTexture(tex, nullptr, fb.px.data(), kScreenW * 4);
            SDL_RenderClear(ren);
            SDL_RenderCopy(ren, tex, nullptr, nullptr);
            SDL_RenderPresent(ren);
            const Uint64 target = frameBegin + frameInterval;
            Uint64 now = SDL_GetPerformanceCounter();
            if (now < target) {
                const Uint64 remainMs = (target - now) * 1000 / perfFreq;
                if (remainMs > 1) SDL_Delay((Uint32)(remainMs - 1));
                while (SDL_GetPerformanceCounter() < target) {
#ifdef _WIN32
                    YieldProcessor();
#endif
                }
            }
            continue;
        }
        // M1.45：进入主菜单时清空本阶段通关标记（原版主循环 loc_00401c8c）
        if (titleActive && !prevTitleActive) game.clearMapCleared();
        prevTitleActive = titleActive;
        if (loadingUntil != 0) {
            const Uint32 loadNow = SDL_GetTicks();
            if ((Sint32)(loadingUntil - loadNow) > 0) {
                // M3.04：加载画面期间只处理退出，丢弃输入，避免关闭瞬间误触界面。
                SDL_Event lev;
                while (SDL_PollEvent(&lev)) {
                    if (lev.type == SDL_QUIT) running = false;
                }
                renderLoadingScreen(fb, assets);
                int wmx = 0, wmy = 0;
                SDL_GetMouseState(&wmx, &wmy);
                float clx = 0, cly = 0;
                SDL_RenderWindowToLogical(ren, wmx, wmy, &clx, &cly);
                drawSoftwareCursor(fb, assets, (int)std::lround(clx), (int)std::lround(cly), 41);
                SDL_UpdateTexture(tex, nullptr, fb.px.data(), kScreenW * 4);
                SDL_RenderClear(ren);
                SDL_RenderCopy(ren, tex, nullptr, nullptr);
                SDL_RenderPresent(ren);
                const Uint64 target = frameBegin + frameInterval;
                Uint64 now = SDL_GetPerformanceCounter();
                if (now < target) {
                    const Uint64 remainMs = (target - now) * 1000 / perfFreq;
                    if (remainMs > 1) SDL_Delay((Uint32)(remainMs - 1));
                    while (SDL_GetPerformanceCounter() < target) {
#ifdef _WIN32
                        YieldProcessor();
#endif
                    }
                }
                continue;
            }
            loadingUntil = 0;
        }
        if (openingAfterLoading) {
            openingAfterLoading = false;
            beginOpeningTimeline();
        }
        if (openingPending) startOpening();
        if (openingFlight.pending) {
            // M3.37：开局飞行影片（fcn_00415872）。原版第三个播放参数为 1，允许任意键/鼠标跳过；
            // 跳过时直接跳到 loc_00415cad，整个开门/跳出/伞降时间线也不再播放。
            SDL_Event oev;
            bool skipFlight = false;
            while (SDL_PollEvent(&oev)) {
                if (oev.type == SDL_QUIT) running = false;
                else if (oev.type == SDL_MOUSEBUTTONUP || oev.type == SDL_KEYDOWN) skipFlight = true;
            }
            if (!running) break;
                if (skipFlight) {
                    if (!muteArg) PlaySoundW(nullptr, nullptr, 0);
                    openingFlight.pending = false;
                    openingFlight.clockStarted = false;
                    openingActive = false;
                    openingAfterLoading = false;
                    std::printf("opening flight skipped\n");
                std::fflush(stdout);
            } else {
                if (!openingFlight.clockStarted) {
                    openingFlight.clockStarted = true;
                    openingFlight.startTicks = SDL_GetTicks();
                    openingFlight.lastFrame = -1;
                    if (!muteArg) {
                        audio.stopAllSfx();
                        audio.stopVoice();
                        audio.stopMusic();
                        const std::wstring wwav = utf8ToWide(gameDir + "\\video\\" + openingFlight.stem + ".wav");
                        PlaySoundW(wwav.c_str(), nullptr, SND_FILENAME | SND_ASYNC | SND_NODEFAULT);
                    }
                    std::printf("opening flight: play %s frames=%d duration=%.2fs\n", openingFlight.stem.c_str(),
                                openingFlight.clip.frameCount(), openingFlight.clip.durationSeconds());
                    std::fflush(stdout);
                }
                const double elapsed = (double)(SDL_GetTicks() - openingFlight.startTicks) / 1000.0;
                if (elapsed >= openingFlight.clip.durationSeconds()) {
                    if (!muteArg) PlaySoundW(nullptr, nullptr, 0);
                    openingFlight.pending = false;
                    openingFlight.clockStarted = false;
                    openingFlight.lastFrame = -1;
                    // M3.39：先显示 1 秒加载画面，再开始开门/跳出/伞降时间线。
                    openingAfterLoading = true;
                    loadingUntil = SDL_GetTicks() + 1000;
                    continue;
                }
                const int frame = openingFlight.clip.frameAt(elapsed);
                if (frame != openingFlight.lastFrame) {
                    if (!openingFlight.clip.decodeFrameIndex(frame, openingFlight.argb, &openingFlight.error)) {
                        std::printf("opening flight: decode failed at %s frame %d: %s\n",
                                    openingFlight.stem.c_str(), frame, openingFlight.error.c_str());
                        std::fflush(stdout);
                        if (!muteArg) PlaySoundW(nullptr, nullptr, 0);
                        openingFlight.pending = false;
                        openingFlight.clockStarted = false;
                        openingAfterLoading = true;
                        loadingUntil = SDL_GetTicks() + 1000;
                        continue;
                    }
                    Cutscene::scaleTo640x480(openingFlight.argb, openingFlight.clip.width(),
                                             openingFlight.clip.height(), openingFlight.scaled);
                    for (size_t i = 0; i < fb.px.size() && i < openingFlight.scaled.size(); ++i)
                        fb.px[i] = openingFlight.scaled[i] | 0xFF000000u;
                    openingFlight.lastFrame = frame;
                }
                SDL_UpdateTexture(tex, nullptr, fb.px.data(), kScreenW * 4);
                SDL_RenderClear(ren);
                SDL_RenderCopy(ren, tex, nullptr, nullptr);
                SDL_RenderPresent(ren);
                const Uint64 target = frameBegin + frameInterval;
                const Uint64 now = SDL_GetPerformanceCounter();
                if (now < target) {
                    const Uint64 remainMs = (target - now) * 1000 / perfFreq;
                    if (remainMs > 1) SDL_Delay((Uint32)(remainMs - 1));
                    while (SDL_GetPerformanceCounter() < target) {
#ifdef _WIN32
                        YieldProcessor();
#endif
                    }
                }
                continue;
            }
        }
        if (openingActive) {
            const Uint32 now = SDL_GetTicks();
            openingMs += (int)(now - openingLastTick);
            openingLastTick = now;
            SDL_Event oev;
            while (SDL_PollEvent(&oev)) {
                if (oev.type == SDL_QUIT) running = false;
                else if (oev.type == SDL_MOUSEBUTTONUP || oev.type == SDL_KEYDOWN) {
                    // M3.15：按原版 fcn_0045144f 返回值语义，任一 FLC 被跳过即结束整个开局动画。
                    openingSkipAll(openingMs, openingTotalMs);
                }
            }
            if (!running) break;
            if (openingMs >= openingTotalMs) {
                openingActive = false;
                std::printf("opening finished\n");
            } else {
                int seg = 0, frame = 0, localMs = 0;
                openingRenderAt(fb, assets, openingChars, openingSegs, openingMs, &seg, &frame, &localMs);
                if (seg != openingLastSegment) {
                    openingLastSegment = seg;
                    openingEffect26Played = false;
                    std::printf("opening segment=%d at %dms\n", seg, openingMs);
                }
                if (!openingEffect25Played) {
                    openingEffect25Played = true;
                    if (!muteArg) audio.playSfx(25);
                }
                if (seg / 10 == 1 && frame >= 20 && !openingEffect26Played) {
                    openingEffect26Played = true;
                    if (!muteArg) audio.playSfx(26);
                }
                int wmx = 0, wmy = 0;
                SDL_GetMouseState(&wmx, &wmy);
                float clx = 0, cly = 0;
                SDL_RenderWindowToLogical(ren, wmx, wmy, &clx, &cly);
                drawSoftwareCursor(fb, assets, (int)std::lround(clx), (int)std::lround(cly), 41);
                SDL_UpdateTexture(tex, nullptr, fb.px.data(), kScreenW * 4);
                SDL_RenderClear(ren);
                SDL_RenderCopy(ren, tex, nullptr, nullptr);
                SDL_RenderPresent(ren);
                const Uint64 target = frameBegin + frameInterval;
                Uint64 nowPerf = SDL_GetPerformanceCounter();
                if (nowPerf < target) {
                    const Uint64 remainMs = (target - nowPerf) * 1000 / perfFreq;
                    if (remainMs > 1) SDL_Delay((Uint32)(remainMs - 1));
                    while (SDL_GetPerformanceCounter() < target) {
#ifdef _WIN32
                        YieldProcessor();
#endif
                    }
                }
                continue;
            }
        }
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) running = false;
            else if (gFateUi) {
                // M2.85：1.6s 卡片阶段跳过→立即执行效果并保留 0.8s；效果阶段跳过→立即关闭。
                // M3.23：原版 fcn_004544f6 计时等待只在鼠标左/右键松开或按键松开时跳过。
                if ((ev.type == SDL_MOUSEBUTTONUP &&
                     (ev.button.button == SDL_BUTTON_LEFT || ev.button.button == SDL_BUTTON_RIGHT)) ||
                    ev.type == SDL_KEYUP) {
                    if (!muteArg) audio.stopVoice();
                    game.clearVoiceQueue();
                    game.clearVoiceId();
                    if (!gFateUiApplied) {
                        if (game.hasPendingFate()) game.applyPendingFate();
                        gFateUiApplied = true;
                        gFateUiStart = SDL_GetTicks() - 1600;
                    } else {
                        fateUiClose();
                    }
                }
            }
            else if (gNewsUi) {
                // M2.61：原版 news_events 的 2400ms 等待可被左/右键松开或按键跳过；
                // 等待期间不向游戏/其他窗口派发任何输入。
                // M3.23：fcn_004544f6 只认左/右键松开与按键松开（不认按下）。
                if ((ev.type == SDL_MOUSEBUTTONUP &&
                     (ev.button.button == SDL_BUTTON_LEFT || ev.button.button == SDL_BUTTON_RIGHT)) ||
                    ev.type == SDL_KEYUP) {
                    if (!muteArg) audio.stopVoice();
                    game.clearVoiceQueue();
                    game.clearVoiceId();
                    newsUiFinish(game);
                }
            }
            else if (game.loanReminderActive()) {
                // M3.23：原版贷款到期提醒窗口（fcn_00436034）不处理键盘，只认左键按下/松开
                // 和右键松开（WM_LBUTTONDOWN/WM_LBUTTONUP/WM_RBUTTONUP）。
                const bool leftPress = (ev.type == SDL_MOUSEBUTTONDOWN || ev.type == SDL_MOUSEBUTTONUP) &&
                    ev.button.button == SDL_BUTTON_LEFT;
                const bool rightRelease = ev.type == SDL_MOUSEBUTTONUP &&
                    ev.button.button == SDL_BUTTON_RIGHT;
                if (leftPress || rightRelease) {
                    game.advanceLoanReminder();
                }
            }
            else if (titleActive && !optUi.open && !saveUiOpen) {
                // M1.18：标题主菜单（ui_main / csrc/main.c）——悬停播 UI[0]，左键按下播 UI[1] 并分派
                if (ev.type == SDL_MOUSEMOTION) {
                    float lx = 0, ly = 0;
                    lx = (float)ev.motion.x; ly = (float)ev.motion.y;
                    const int h = titleHoverAt(assets, (int)lx, (int)ly);
                    if (h != titleHover) {
                        if (h >= 0) uiSfx(0);
                        titleHover = h;
                    }
                } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    const int h = titleHoverAt(assets, (int)lx, (int)ly);
                    titleHover = h;
                    if (h < 0) {
                        mouseDown = false;
                        continue;
                    }
                    uiSfx(1);
                    if (h == 0) { // START：stage 0 新游戏（game_map=0）
                        titleActive = false;
                        setupGroup = 0;
                        ngUi = NewGameUIState();
                        setupLayoutIcons(ngUi);
                        setupActive = true;
                    } else if (h == 4) { // NEW STAGE：stage 1（地图 4..7）
                        titleActive = false;
                        setupGroup = 4;
                        ngUi = NewGameUIState();
                        setupLayoutIcons(ngUi);
                        setupActive = true;
                    } else if (h == 1) { // LOAD：打开读档界面
                        saveUiMode = 1;
                        saveUiHover = -1;
                        refreshSaveSlots();
                        saveUiOpen = true;
                    } else if (h == 2) { // OPTION：打开选项（关闭后仍在标题）
                        optUi.open = true;
                        optUi.mode = 0;
                        optUi.resultAction = 0;
                        optUi.dateOpen = false;
                        optUi.dateYear = game.dateYear();
                        optUi.dateMonth = game.dateMonth();
                        optUi.dateDay = game.dateDay();
                        optUi.pressHZ = -1;
                        optUi.hover = -1;
                        optUi.notice.clear();
                        toolHover = -1;
                    } else if (h == 3) { // EXIT
                        running = false;
                    }
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                }
                continue;
            }
            else if (gPlayAgainUi) {
                // M1.13：PLAY AGAIN? 期间任意键/鼠标按下即「再来一局」（fcn_00406b14 → fcn_00407842 返回 4）；其余输入忽略
                if (ev.type == SDL_KEYDOWN || ev.type == SDL_MOUSEBUTTONDOWN) {
                    gPlayAgainUi = false;
                    if (game.failureFlow()) game.resolveFailureFlow(true);
                    noDismissUntil = SDL_GetTicks() + 150;
                }
                continue;
            }
            else if (gStartDrop.active && ev.type != SDL_KEYDOWN) {
                // M1.06：空降演出阻塞输入；松开任意键或鼠标即跳过当前玩家的空降（11 §6.4）
                if (ev.type == SDL_KEYUP ||
                    (ev.type == SDL_MOUSEBUTTONUP &&
                     (ev.button.button == SDL_BUTTON_LEFT || ev.button.button == SDL_BUTTON_RIGHT)))
                    finishStartDropPlayer(game);
                continue;
            } else if (gStageClear.active) {
                // M1.15：过关画面（fcn_004060e9 / fcn_004075c1）——鼠标移入未通关行高亮，左键选定该图
                // （500ms 后结束回新游戏设置），右键松开直接结束；其余输入忽略。
                if (ev.type == SDL_MOUSEMOTION) {
                    float lx = 0, ly = 0;
                    lx = (float)ev.motion.x; ly = (float)ev.motion.y;
                    gStageClear.hover = 0;
                    if (gStageClear.state == 0 && gStageClear.panelY == 360 &&
                        lx >= 200 && lx < 440 && ly >= 280 && ly < 440) {
                        const int row = ((int)ly - 280) / 40 + 1;
                        if (row >= 1 && row <= 4 && !game.mapCleared(row - 1)) gStageClear.hover = row;
                    }
                } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                    if (gStageClear.state == 0 && gStageClear.panelY == 360 && gStageClear.hover >= 1 &&
                        gStageClear.hover <= 4 && !game.mapCleared(gStageClear.hover - 1)) {
                        gStageClear.picked = gStageClear.hover - 1;
                        gStageClear.stamp = true;
                        gStageClear.state = 2;
                        gStageClear.countdown = 10;
                        uiSfx(2);
                    }
                } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_RIGHT) {
                    gStageClear.state = 1;
                }
                continue;
            } else if (gGodFx.active) {
                // M3.22：神明宣告（rich4_event_ui.asm fcn_00440706 → fcn_0043f23e）：
                // FLC 阶段不跳过；文字等待阶段只认鼠标左/右键松开或按键松开，且当前玩家必须是
                // 人类且未梦游（+21==1 且 +55==0），按下与滚轮无效。
                if (gGodFx.time >= gGodFx.flcDur &&
                    !game.cur().ai && game.cur().sleepwalkDays == 0 &&
                    (ev.type == SDL_KEYUP ||
                     (ev.type == SDL_MOUSEBUTTONUP && (ev.button.button == SDL_BUTTON_LEFT ||
                                                       ev.button.button == SDL_BUTTON_RIGHT)))) {
                    gGodFx.active = false;
                    game.finishGodFxEffect();
                }
                continue;
            } else if (ev.type == SDL_KEYDOWN) {
                const SDL_Keycode sym = ev.key.keysym.sym;
                const bool bankAsk = game.asking() && (game.askKind() == Game::AskKind::BankAtm ||
                                                       game.askKind() == Game::AskKind::BankCounter ||
                                                       game.askKind() == Game::AskKind::BankChairman);
                int digit = -1;
                if (sym >= SDLK_0 && sym <= SDLK_9) digit = sym - SDLK_0;
                else if (sym >= SDLK_KP_0 && sym <= SDLK_KP_9) digit = sym - SDLK_KP_0;
                const int hkAct = hotkeyAction(optUi, sym, ev.key.keysym.mod);
                if (gKeypad.open && gKeypadPurpose != 0) {
                    // M1.25：股市买卖数量 / 一级市场认购张数（fcn_00453544 键盘输入）
                    // M2.23：原版 WM_KEYDOWN 不映射 ESC；Enter 走通用按键路径播 Effect#7 后提交；
                    // H 键把滑条定位到窗口相对 (0x40,0x2f)（约 50% 上限），命中滑条时播 Effect#9。
                    // M2.24：原版 WM_KEYDOWN 仅映射主键盘 0x30..0x39、C、M、Enter、Backspace、H；
                    // 不映射小键盘数字 KP_0..9 与 Delete（SDLK_KP_ENTER 在 Windows 上即 VK_RETURN，保留）。
                    if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) { uiSfx(7); keypadCommit(); }
                    else if (sym == SDLK_h) {
                        gKeypad.pressed = 16;
                        if (keypadSliderDrag(assets, gKeypad.x + 0x40, gKeypad.y + 0x2f)) uiSfx(9);
                    } else if (const int kc = keypadKeyCodeFromSym(sym); kc >= 0) {
                        keypadApply(kc);
                        uiSfx(7);
                    }
                    continue;
                }
                if (game.lotteryDrawActive()) {
                    // 每月15日乐透开奖画面（09 §7.8）：计时自动播放，无键盘输入。
                } else if (gCardAnnounce) {
                    // M1.05：卡片使用宣告期间按键不处理；松开任意键即结束（09 §7.2）
                } else if (gAiAnnounce) {
                    // M1.11：电脑使用卡片/道具宣告期间按键不处理；松开任意键结束（09 §7.2/§7.3）
                } else if (gPassiveAnnounce) {
                    // M3.21：原版 fcn_004528b9 只认鼠标左/右键松开或按键松开，按下不结束。
                } else if (gStartDrop.active) {
                    // M1.06：空降动画期间按键不处理，松开任意键跳过（11 §6.4）
                } else if (game.reactionActive()) {
                    // M3.23：原版 _rich4_player_say 的 1000ms 等待（fcn_004544f6）只在松开时跳过，
                    // 按下不停止语音/不关闭气泡。
                } else if (festAnimActive) {
                    // M3.21：原版 fcn_0045144f 只认鼠标左/右键松开或按键松开，按下不结束。
                } else if (mini.active()) {
                    // 小游戏内无退出键（13-mini-games.md §1.1），等待游戏自行结束。
                } else if (slot.active) {
                    // 拉霸期间按键无作用（松开任意键才拉杆，见 KEYUP）。
                } else if (wheel.active) {
                    // 转盘期间按键无作用（松开任意键才停止，见 KEYUP）。
                } else if (monthUi.active) {
                    // M3.05：09 §7.12 原版月结报告窗口过程没有 WM_KEYDOWN 分支，
                    // 不能用键盘跳过当前台词/步骤。
                } else if (setupActive) {
                    if (ngUi.transition) {
                        // M1.28：过渡中任意键 → 结束过渡立即开局（原版 loc_00405f6a）
                        finishSetupTransition();
                    } else if (ngUi.autoFill) {
                        // M1.27：自动补位阶段按键不处理（原版状态非 0 时鼠标/键盘均不进入设置分支）
                    }
                    // M2.32：原版 rich4_new_game.asm 设置状态不处理 WM_KEYDOWN（只有过渡状态
                    // ecx==2 对任意键结束过渡）；移除原版不存在的 ESC 退出/取消与 F2 关闭。
                } else if (helpUi.open) {
                    // M2.14：原版 rich4_ui_help.asm WM_KEYDOWN 只在 [0x48c5ec]!=0 時認
                    // 「向上/向下換頁」兩個熱鍵並播 UI[1]；沒有 ESC、方向鍵換章節/子題。
                    if (helpUi.pagerVisible && (hkAct == 25 || hkAct == 26)) {
                        uiSfx(1);
                        if (hkAct == 26)
                            helpUi.page = std::min(helpUi.page + 1, helpTextPageCount(helpUi) - 1);
                        else
                            helpUi.page = std::max(0, helpUi.page - 1);
                    }
                } else if (optUi.open) {
                    if (optUi.hkOpen) {
                        if (optUi.hkListen) {
                            // M1.33：原版 loc_0041183b——只捕获键表内的键；Ctrl 置 0x1100 继续监听；
                            // 重复键忽略继续监听；Esc 作为可捕获键（默认已被「取消指令」占用→重复忽略）。
                            const int vk = hotkeyScancodeToVk(ev.key.keysym.scancode);
                            if (vk > 0) hotkeyCaptureVk(optUi, vk);
                        }
                    } else if (optUi.confirm != 0) {
                        // M1.35：是/否確認鍵盤（原版 _rich4_ui_yesno fcn_0045367e）：
                        // 是<YES>=idx8、否<NO>=idx9；其它鍵不處理。
                        if (hkAct == 8 || hkAct == 9) {
                            const bool yes = hkAct == 8;
                            uiSfx(yes ? 2 : 4);
                            optionsConfirmResolve(optUi, yes, &game, muteArg ? nullptr : &audio, !muteArg);
                            if (optUi.resultAction != 0) {
                                const int ra = optUi.resultAction;
                                optUi.resultAction = 0;
                                viewGroup = optUi.view;
                                calendarSub = optUi.calendar;
                                if (ra == 1) { // 重新遊戲 → 回標題主選單
                                    setupActive = false;
                                    titleActive = true;
                                    titleHover = -1;
                                } else if (ra == 2) { // 結束遊戲 → 退出程式
                                    running = false;
                                }
                            }
                        }
                    }
                    // M2.32：原版 rich4_ui_options.asm WM_KEYDOWN 只服务快捷键监听（[0x48bba6]!=0），
                    // 选项面板与日期对话框没有 ESC 关闭。
                } else if (aiUi.open) {
                    // M2.14：原版 fcn_0041da61 窗口過程不處理 WM_KEYDOWN，按鍵不關閉面板
                } else if (tradeUi.open) {
                    if (tradeUi.detailConfirm) {
                        // M1.80：原版 _rich4_ui_yesno（fcn_0045367e）WM_KEYDOWN 只认 YES/NO 热键；
                        // Esc 无效，YES→UI[2]+返回1，NO→UI[4]+返回0（当前详情确认条）
                        if (hkAct == 8 || hkAct == 9) {
                            const bool yes = hkAct == 8;
                            uiSfx(yes ? 2 : 4);
                            tradeUi.detailConfirm = false;
                            tradeUi.detailConfirmHover = 0;
                            tradeDetailConfirmResolve(game, tradeUi, yes);
                        }
                    } else if (tradeUi.priceOpen) {
                        if (digit >= 0) {
                            tradeUi.priceBuf = std::min<long long>(999999999LL, tradeUi.priceBuf * 10 + digit);
                        } else if (sym == SDLK_BACKSPACE) {
                            tradeUi.priceBuf /= 10;
                        } else if (sym == SDLK_c || sym == SDLK_DELETE) {
                            tradeUi.priceBuf = 0;
                        } else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
                            if (tradeUi.priceBuf > 0) {
                                int rc = game.tradeAdd(tradeUi.viewer, tradeUi.priceKind, tradeUi.priceItem,
                                                       (int)tradeUi.priceBuf, tradeUi.priceShares);
                                tradeUi.priceOpen = false;
                                tradeUi.status = rc >= 0 ? "\u5DF2\u4E0A\u67B6"
                                                         : "\u639B\u724C\u4F4D\u5DF2\u6EFF\uFF08\u6700\u591A 7 \u4EF6\uFF09";
                                tradeUi.statusUntil = SDL_GetTicks() + 2000;
                                uiSfx(rc >= 0 ? 2 : 3);
                            } else {
                                uiSfx(3);
                            }
                        }
                    } else if (!gTradeNotice.empty()) {
                        gTradeNotice.clear(); // fcn_004528b9：等待提示被首个按键打断，不关窗
                    } else {
                        // M2.30：原版交易公布栏主窗（rich4_ui_sale.asm）無 WM_KEYDOWN，ESC/上下鍵/1..4
                        // 均不屬於原版；只有地產子窗口（fcn_0042608f）處理熱鍵 25/26 換頁。
                        tradeSubWinHotkey(game, tradeUi, hkAct);
                    }
                    // M2.32：原版無 F2 重新開啟設定畫面；標題與各面板沒有全域 F2 鍵。
                } else if (saveUiOpen) {
                    // M2.31：原版存/读档窗（rich4_ui_save_load.asm fcn_0040363a/fcn_004039c2）
                    // 无 WM_KEYDOWN；仅鼠标左键/双击选择与右键取消（Effect#4）。按键全部忽略。
                } else if (mapUiOpen) {
                    // M2.31：原版小地图窗（rich4_ui_small_map.asm fcn_0040a801）只处理
                    // WM_RBUTTONUP/WM_401/WM_PAINT，没有 WM_KEYDOWN；按键全部忽略。
                } else if (infoUi.open) {
                    // M2.31：原版 rich4_ui_player_info_view.asm WM_KEYDOWN 只在地產頁（page==1）
                    // 處理熱鍵 25/26 換頁（每次 ±10，帶原版邊界），沒有 ESC、數字切頁等。
                    infoUiKeyAction(game, infoUi, hkAct);
                } else if (game.auctionOpen()) {
                    if (!game.auctionRunning()) {
                        if (!game.auctionSkipResultSpeech() && !game.auctionCelebrating()) game.auctionDismiss();
                    }
                    // M2.29：原版拍賣窗口無 WM_KEYDOWN；進行中 1..5/P/F 鍵盤出價不屬於原版
                    // （出价/放弃只能点击原版按钮）。結果語音等待階段仍可按鍵跳過語音。
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (game.stockOpen()) {
                    if (game.stockInputMode() != 0) {
                        // M2.27：原版股票数量输入走 fcn_00453544 WM_KEYDOWN，仅主键盘 0x30..0x39、
                        // C、M、Enter、Backspace；不映射小键盘数字/Delete/ESC（右键取消仍走鼠标分支）。
                        if (sym >= SDLK_0 && sym <= SDLK_9) game.stockInputKey((char)('0' + (sym - SDLK_0)));
                        else if (sym == SDLK_BACKSPACE) game.stockInputKey('b');
                        else if (sym == SDLK_c) game.stockInputKey('c');
                        else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) game.stockInputCommit();
                    }
                    // M2.28：原版股市主窗口 fcn_0042aaff（rich4_ui_stock.asm:1729-1765）没有
                    // WM_KEYDOWN 分派；数量输入之外的主窗口按键（含 ESC、TAB）一律忽略。
                } else if (bankAsk) {
                    if (bankPrompt != 0) {
                        // M2.24：与 fcn_00453544 的 WM_KEYDOWN 相同，仅主键盘数字、C、M、Enter/Backspace；
                        // 不映射小键盘数字、Delete 与 ESC（右键仍由下方鼠标分支取消）。
                        if (gBankCardDx != 0) {
                            // M3.29：原版侧栏滑入期间尚未进入数量键盘状态，不接受键盘输入
                        } else if (sym == SDLK_RETURN || sym == SDLK_KP_ENTER) {
                            uiSfx(7);
                            keypadCommit();
                        } else if (sym == SDLK_h) {
                            gKeypad.pressed = 16;
                            if (keypadSliderDrag(assets, gKeypad.x + 0x40, gKeypad.y + 0x2f)) audio.playSfx(9);
                        } else if (const int kc = keypadKeyCodeFromSym(sym); kc >= 0) {
                            keypadApply(kc);
                            audio.playSfx(7);
                        }
                    } else if (game.askKind() == Game::AskKind::BankAtm) {
                        // M2.27：原版 fcn_00436ef8 WM_KEYDOWN 键位；拒绝小键盘数字、Delete，
                        // ESC 在该分支内保持未处理（不再落入柜台 ESC 关闭）。
                        const int kc = atmKeyCodeFromSym(sym);
                        if (kc == 1) { atmInputDigit(bankInput, (int)(sym - SDLK_0), atmLimit(game)); audio.playSfx(7); }
                        else if (kc == 2) { bankInput /= 10; audio.playSfx(7); }
                        else if (kc == 3) { bankInput = 0; audio.playSfx(7); }
                        else if (kc == 4) { bankInput = std::max<long long>(0, atmLimit(game)); audio.playSfx(7); }
                        else if (kc == 5) { bankInput = atmSliderAmount(220, atmLimit(game)); audio.playSfx(9); }
                        else if (kc == 6) {
                            audio.playSfx(7);
                            atmEnterConfirm(game, bankInput);
                        }
                    }
                    // M2.32：原版银行柜台/董事长室无 WM_KEYDOWN（rich4_ui_bank.asm 仅 ATM 分支处理键），
                    // 离开只用右键/EXIT，移除 ESC 关闭与 UI[3] 音效。
                } else {
                if (game.asking() && askKindIgnoresKeyboard(game.askKind())) {
                    // M2.33/M2.45：原版魔法屋（fcn_004325c2，含死神問答/目標選擇）、探視保釋、
                    // 共用選卡窗（fcn_0044192a）與遙控骰子選點窗口都沒有 WM_KEYDOWN；
                    // 原版只接受滑鼠點擊/右鍵，移除 Enter、Y/N、ESC 與數字快捷鍵。
                    // M2.45：Shop（rich4_shop.asm:304-370）、FacilityType/Research
                    // （rich4_event_ui.asm fcn_0043fae4 / fcn_004402d7）与 Lottery
                    // （rich4_ui_letou.asm）同样无 WM_KEYDOWN；此前会落入下方一般热键，
                    // 让 Y/N 触发 Game::answer（Lottery 会被立刻取消）并播 UI 音。
                } else {
                const auto canOpenPanel = [&]() {
                    return drawUI && game.phase() == Game::Phase::Idle && !game.player(game.current()).ai &&
                           !game.gameOver() && !game.asking() && !game.cardPanelOpen() && !game.toolPanelOpen() &&
                           !game.stockOpen() && !game.auctionOpen();
                };
                if (hkAct == 8 && game.asking()) {
                    uiSfx(2); game.answer(true); noDismissUntil = SDL_GetTicks() + 150;
                } else if (hkAct == 9 && game.asking()) {
                    uiSfx(4); game.answer(false); noDismissUntil = SDL_GetTicks() + 150;
                } else if (hkAct == 4 || hkAct == 10) {
                    uiSfx(1); game.requestRoll();
                } else if (hkAct == 6 || hkAct == 7) {
                    // 切換視窗組（原版熱鍵，07 §6）：0→1→2→0
                    viewGroup = (viewGroup + 1) % 3;
                    optUi.view = viewGroup;
                    optionsSaveConfig(optUi);
                    if (!muteArg) audio.playSfx(1);
                } else if ((hkAct == 25 || hkAct == 26) && drawUI && viewGroup != 2) {
                    // M0.91：右側大面板分頁熱鍵（上頁 −1 / 下頁 +1，循環 0..3，09 §4.5）
                    const int cur = game.current();
                    if (cur >= 0 && cur < 12) {
                        gPanelPage[cur] = (gPanelPage[cur] + (hkAct == 25 ? 3 : 1)) & 3;
                        uiSfx(1);
                    }
                } else if (hkAct == 11) {
                    if (canOpenPanel()) { game.cycleDiceCount(); uiSfx(1); }
                } else if (hkAct == 12) {
                    if (canOpenPanel()) { game.openStockMarket(); noDismissUntil = SDL_GetTicks() + 150; }
                } else if (hkAct == 13) {
                    if (canOpenPanel()) {
                        tradeUi = TradeUiState();
                        tradeUi.open = true;
                        tradeUi.viewer = game.current();
                        tradeUi.tab = game.current();
                        toolHover = -1;
                        game.tradeRefreshBoard();
                        noDismissUntil = SDL_GetTicks() + 150;
                    }
                } else if (hkAct == 14) {
                    if (canOpenPanel()) { game.openCardPanel(); noDismissUntil = SDL_GetTicks() + 150; }
                } else if (hkAct == 15) {
                    if (canOpenPanel()) { game.openToolPanel(); noDismissUntil = SDL_GetTicks() + 150; }
                } else if (hkAct == 16) {
                    if (canOpenPanel()) {
                        infoUi = InfoUiState();
                        infoUi.open = true;
                        infoUi.player = game.current();
                        infoUi.page = 0;
                        noDismissUntil = SDL_GetTicks() + 150;
                    }
                } else if (hkAct == 17) {
                    if (canOpenPanel()) { mapUiOpen = true; noDismissUntil = SDL_GetTicks() + 150; }
                } else if (hkAct == 18) {
                    st.rot = (st.rot + 7) & 7;
                } else if (hkAct == 19) {
                    st.rot = (st.rot + 1) & 7;
                } else if (hkAct == 20) {
                    if (canOpenPanel()) {
                        aiUiLoad(aiUi, game, game.current());
                        aiUi.open = true;
                        toolHover = -1;
                        noDismissUntil = SDL_GetTicks() + 150;
                    }
                } else if (hkAct == 21) {
                    if (canOpenPanel()) {
                        optUi.open = true;
                        optUi.mode = 1;
                        optUi.resultAction = 0;
                        optUi.dateOpen = false;
                        optUi.dateYear = game.dateYear();
                        optUi.dateMonth = game.dateMonth();
                        optUi.dateDay = game.dateDay();
                        optUi.pressHZ = -1;
                        optUi.hover = -1;
                        optUi.notice.clear();
                        toolHover = -1;
                        noDismissUntil = SDL_GetTicks() + 150;
                    }
                } else if (hkAct == 22) {
                    if (canOpenPanel()) {
                        saveUiMode = 2;
                        saveUiHover = -1;
                        refreshSaveSlots();
                        saveUiOpen = true;
                        noDismissUntil = SDL_GetTicks() + 150;
                    }
                } else if (hkAct == 23) {
                    if (canOpenPanel()) {
                        saveUiMode = 1;
                        saveUiHover = -1;
                        refreshSaveSlots();
                        saveUiOpen = true;
                        noDismissUntil = SDL_GetTicks() + 150;
                    }
                } else if (hkAct == 24) {
                    if (canOpenPanel()) { helpUiOpen(helpUi, assets); toolHover = -1; noDismissUntil = SDL_GetTicks() + 150; }
                } else if (hkAct == 27) {
                    running = false;
                } else switch (sym) {
                case SDLK_q: st.rot = (st.rot + 7) & 7; break;
                case SDLK_e: st.rot = (st.rot + 1) & 7; break;
                case SDLK_EQUALS:
                case SDLK_PLUS:
                case SDLK_KP_PLUS: st.zoom = std::min(3.0, st.zoom * 1.1); break;
                case SDLK_MINUS:
                case SDLK_KP_MINUS: st.zoom = std::max(0.15, st.zoom / 1.1); break;
                case SDLK_p:
                    std::printf("cam %.1f %.1f rot %d zoom %.3f\n", st.camX, st.camY, st.rot, st.zoom);
                    break;
                default: break;
                }
                }
                }
            } else if (ev.type == SDL_KEYUP) {
                if (gCardAnnounce) {
                    finishCardAnnounceUi();
                } else if (gAiAnnounce) {
                    finishAiAnnounce(); // M1.11：电脑宣告任意键松开结束
                } else if (festAnimActive) {
                    // M3.21：节日 FLC 与普通消息一样在松开时跳过，避免同一次点击又结束紧随的卡牌告示。
                    festAnimActive = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (gPassiveAnnounce) {
                    finishPassiveAnnounce(&game); // M3.21：原版 fcn_004528b9 在按键松开时结束
                } else if (slot.active) {
                    slotPull(SDL_GetTicks());
                } else if (wheel.active) {
                    wheelStopInput(SDL_GetTicks());
                } else if (!mini.active() && !game.asking() && !game.reactionActive() && SDL_GetTicks() >= noDismissUntil) {
                    if (game.messageLeft() > 0) {
                        audio.stopVoice();
                        game.clearVoiceId();
                    }
                    game.dismissMessage(); // a notice ends on any key release
                }
                if (game.reactionActive()) {
                    audio.stopVoice();
                    game.endReaction();
                    noDismissUntil = SDL_GetTicks() + 150;
                }
        } else if (ev.type == SDL_MOUSEBUTTONDOWN && game.lotteryDrawActive()) {
            // 开奖画面不响应鼠标（09 §7.8）
        } else if (ev.type == SDL_MOUSEBUTTONDOWN && game.reactionActive()) {
                // M3.23：原版等待只认松开（fcn_004544f6），按下不关闭气泡。
        } else if (ev.type == SDL_MOUSEBUTTONDOWN && ev.button.button == SDL_BUTTON_LEFT) {
                // M2.00：存/讀檔已用其他方式關閉時，清除上一輪殘留的鬆開吞掉旗標
                if (!saveUiOpen) saveUiPressConsumed = false;
                if (gMapInfo.active) mapInfoHide(); // M1.53：任意左键按下先收起资讯框
                if (gCardAnnounce || gAiAnnounce || gPassiveAnnounce) {
                    mouseDown = false; // M1.05/M1.11：宣告期间按下无效，松开时才结束
                    continue;
                }
                if (festAnimActive) {
                    // M3.21：原版 fcn_0045144f 只认松开；按下不跳过，也不能点穿底层 UI。
                    mouseDown = false;
                    continue;
                }
                if (slot.active) {
                    slotPull(SDL_GetTicks());
                    mouseDown = false;
                    continue;
                }
                if (wheel.active) {
                    mouseDown = false;
                    continue;
                }
                if (helpUi.open) {
                    float hx = 0, hy = 0;
                    hx = (float)ev.button.x; hy = (float)ev.button.y;
                    if (helpHitAt(hx, hy) >= 0) uiSfx(1); // M2.01：原版僅命中六矩形時播 UI[1]
                    helpUiClick(hx, hy, helpUi, assets);
                    mouseDown = false;
                    continue;
                }
                if (optUi.open) {
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    // M1.34：快捷鍵窗口按下只記按下態+音效，鬆開才執行（原版 loc_004113d9 / loc_0041170f）
                    // M1.35：主選項窗口按下即動作（0..15 熱區），鬆開只處理 3..8（原版 fcn_004104af）
                    if (optUi.hkOpen)
                        hotkeyUiMouseDown(optUi, lx, ly, muteArg ? nullptr : &audio, !muteArg);
                    else
                        optionsUiMouseDown(optUi, lx, ly, &game, muteArg ? nullptr : &audio, !muteArg);
                    if (optUi.helpRequest) {
                        optUi.helpRequest = false;
                        helpUiOpen(helpUi, assets);
                    }
                    if (optUi.resultAction != 0) {
                        const int ra = optUi.resultAction;
                        optUi.resultAction = 0;
                        viewGroup = optUi.view;
                        calendarSub = optUi.calendar;
                        if (ra == 1) { // M1.30 重新遊戲 → 回標題主選單（停止遊戲更新）
                            setupActive = false;
                            titleActive = true;
                            titleHover = -1;
                        } else if (ra == 2) { // M1.30 結束遊戲 → 退出程式
                            running = false;
                        }
                    } else if (!optUi.open) {
                        viewGroup = optUi.view;
                        calendarSub = optUi.calendar;
                    }
                    mouseDown = false;
                    continue;
                }
                if (bankSlideLocked()) {
                    mouseDown = false;
                    continue;
                }
                if (gKeypad.open && gKeypadPurpose != 0) {
                    // M1.25：股市/认股数量键盘左键按下（掩码码：1=背景开始拖动、16=滑条、2..15=按键高亮）
                    float klx = 0, kly = 0;
                    klx = (float)ev.button.x; kly = (float)ev.button.y;
                    const int kx = (int)std::lround(klx), ky = (int)std::lround(kly);
                    const int code = keypadCodeAt(assets, kx, ky);
                    if (code == 1) {
                        gKeypad.pressed = 1;
                        gKeypad.dragDX = kx - gKeypad.x;
                        gKeypad.dragDY = ky - gKeypad.y;
                    } else if (code == 16) {
                        gKeypad.pressed = 16;
                        if (keypadSliderDrag(assets, kx, ky)) audio.playSfx(9);
                    } else if (code >= 2 && code <= 15) {
                        gKeypad.pressed = code;
                        audio.playSfx(7);
                    } else {
                        gKeypad.pressed = 0;
                    }
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                // M1.07/M1.12：商店（09 §7.4）——按住说话/滑入阶段时左键点击跳过；第 3 阶段才记录页签/EXIT/持有格按下态
                if (game.asking() && game.askKind() == Game::AskKind::Shop) {
                    shopSlideSync(game);
                    if (gShopByePending) {
                        mouseDown = false;
                        continue;
                    }
                    if (gShopTalking) {
                        // M1.12：第 1 阶段「说话」中点击跳过说话 → 进入滑入阶段
                        shopTalkEnd();
                        gShopSkipClick = true;
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    if (shopSliding()) {
                        gShopSkipClick = true;
                        shopSlideFinish();
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    float slx = 0, sly = 0;
                    slx = (float)ev.button.x; sly = (float)ev.button.y;
                    if (slx >= 542 && slx < 628 && sly >= 13 && sly < 99) {
                        gShopTabPress = 1;
                    } else if (slx >= 556 && slx < 636 && sly >= 246 && sly < 286) {
                        gShopExitPress = 1;
                    } else if (slx >= 233 && slx < 632 && sly >= 299 && sly < 466) {
                        const int cell = (int)((sly - 298) / 56) * 5 + (int)((slx - 232) / 80);
                        if (game.shopPage() == 0) {
                            if (cell >= 0 && cell < 15 && game.player(game.current()).cards[cell] > 0)
                                gShopPressCell = cell;
                        } else if (game.shopHeldToolId(cell) > 0) {
                            gShopPressCell = cell;
                        }
                    } else if (game.shopPage() == 0 && slx >= 14 && slx < 216 && sly >= 81 && sly < 442) {
                        // M1.17：09 §7.4 商品行「立即买」——左键按下即买入，松开不再触发
                        game.shopBuyCard((int)((sly - 81) / 24));
                        gShopSkipClick = true;
                    } else if (game.shopPage() == 1 && slx >= 12 && slx < 214 && sly >= 80 && sly < 465) {
                        game.shopBuyTool((int)((sly - 80) / 48));
                        gShopSkipClick = true;
                    }
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                // M1.23：银行（09 §7.7）——董事长室左键按下：台词显示中点击跳过台词；否则记录按下的按钮
                // （按下只记录，松开时才执行；银行窗口期间吞掉该次点击）
                if (game.asking() && (game.askKind() == Game::AskKind::BankAtm ||
                                      game.askKind() == Game::AskKind::BankCounter ||
                                      game.askKind() == Game::AskKind::BankChairman)) {
                    if (bankPrompt != 0) {
                        // M1.24：键盘左键按下（掩码码：1=背景开始拖动、16=滑条、2..15=按键高亮）
                        float klx = 0, kly = 0;
                        klx = (float)ev.button.x; kly = (float)ev.button.y;
                        const int kx = (int)std::lround(klx), ky = (int)std::lround(kly);
                        const int code = keypadCodeAt(assets, kx, ky);
                        if (code == 1) {
                            gKeypad.pressed = 1;
                            gKeypad.dragDX = kx - gKeypad.x;
                            gKeypad.dragDY = ky - gKeypad.y;
                        } else if (code == 16) {
                            gKeypad.pressed = 16;
                            if (keypadSliderSet(kx)) audio.playSfx(9);
                        } else if (code >= 2 && code <= 15) {
                            gKeypad.pressed = code;
                            audio.playSfx(7);
                        } else {
                            gKeypad.pressed = 0;
                        }
                    } else if (game.askKind() == Game::AskKind::BankChairman) {
                        if (gChairSpeech != 0) {
                            chairSpeechEnd();
                        } else {
                            float blx = 0, bly = 0;
                            blx = (float)ev.button.x; bly = (float)ev.button.y;
                            if (blx >= 11 && blx < 125 && bly >= 305 && bly < 345) {
                                gChairPress = 1;
                                uiSfx(1);
                            } else if (blx >= 11 && blx < 125 && bly >= 362 && bly < 402) {
                                gChairPress = 2;
                                uiSfx(1);
                            } else if (blx >= 11 && blx < 91 && bly >= 419 && bly < 459) {
                                gChairPress = 3;
                                uiSfx(1);
                            }
                        }
                    } else if (game.askKind() == Game::AskKind::BankAtm) {
                        float alx = 0, aly = 0;
                        alx = (float)ev.button.x; aly = (float)ev.button.y;
                        const int sfx = atmMouseDown(game, bankInput, (int)std::lround(alx), (int)std::lround(aly));
                        if (sfx) audio.playSfx(sfx);
                    } else {
                        uiSfx(1); // 柜台：左键按下音
                    }
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (game.asking() && game.askKind() == Game::AskKind::SurrenderDeathGod) {
                    // M2.36：原版死亡之神目标选择在 WM_LBUTTONDOWN（0x201/0x203）即选定：
                    // state4 且 hover 有效时播 UI[1]（ref_00482322），随后画 frame2 + #0041。
                    // 其他阶段左键无动作；对话框没有通用点击音。
                    if (game.surrenderStage() == 3) {
                        float slx = 0, sly = 0;
                        slx = (float)ev.button.x; sly = (float)ev.button.y;
                        const auto &tg = game.deathTargets();
                        const int n = std::min(3, (int)tg.size());
                        static const int kX2[2] = {238, 330};
                        static const int kX3[3] = {211, 284, 357};
                        const int *xs = (n == 2) ? kX2 : kX3;
                        for (int k = 0; k < n; ++k) {
                            if (slx >= xs[k] && slx <= xs[k] + 72 && sly >= 348 && sly <= 420) {
                                uiSfx(1);
                                game.chooseDeathTarget(tg[(size_t)k]);
                                break;
                            }
                        }
                    }
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (game.asking() && game.askKind() == Game::AskKind::Lottery) {
                    // M2.46：原版 fcn_0042f7fc 在 WM_LBUTTONDOWN/DBLCLK 判定选号（loc_0042fe8c）：
                    // 命中未售号码立即购买并播 Effect#31（chooseLotto 内）；无通用点击音、不显示悬停，
                    // 已售/界外点击无动作，按下事件整段吞掉。
                    float llx = 0, lly = 0;
                    llx = (float)ev.button.x; lly = (float)ev.button.y;
                    const int number = lotteryTicketNumberAt(llx, lly);
                    // M2.64：开场中任意左键先跳到选号；收尾中点击由 chooseLotto 忽略
                    if (game.lotteryIntroStage() < 2) {
                        if (!muteArg) audio.stopVoice();
                        game.clearVoiceQueue();
                        game.clearVoiceId();
                    }
                    game.skipLotteryIntro();
                    if (number >= 1 && number <= 36)
                        game.chooseLotto(number);
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                float lx = 0, ly = 0;
                lx = (float)ev.button.x; ly = (float)ev.button.y;
                // M2.91：子窗口自行播放点击音时，不再叠加主窗口通用 UI[1]。
                // 这些分支原先在通用点击音之后又调用 uiSfx(1)，导致同一音效被立刻重启。
                bool ownClickSound = false;
                // 12-audio §2.5：道具店、医院、监狱没有点击音效，只有音乐和语音（M0.98）
                if (game.asking() && (game.askKind() == Game::AskKind::Shop || game.askKind() == Game::AskKind::Bail))
                    ownClickSound = true;
                if (aiUi.open) ownClickSound = true;
                if (saveUiOpen) ownClickSound = true;
                if (gKeypad.open && gKeypadPurpose != 0) ownClickSound = true;
                if (game.asking()) {
                    const auto k = game.askKind();
                    if (k == Game::AskKind::BankAtm || k == Game::AskKind::BankCounter ||
                        k == Game::AskKind::BankChairman || k == Game::AskKind::SurrenderDeathGod ||
                        k == Game::AskKind::DiceSelect || k == Game::AskKind::Research ||
                        k == Game::AskKind::FacilityType)
                        ownClickSound = true;
                }
                if (setupActive) {
                    if (ngUi.autoFill || ngUi.transition) {
                        ownClickSound = true;
                    } else {
                        const int mx = (int)std::lround(lx), my = (int)std::lround(ly);
                        if (ngUi.dropRow >= 0) {
                            const SetupHitRect &dr = kSetupDropRects[ngUi.dropRow];
                            if (mx >= dr.x1 && mx < dr.x2 && my >= dr.y1 && my < dr.y2) {
                                int idx = (my - dr.y1) / 23;
                                if (idx >= 0 && idx < kSetupDropCount[ngUi.dropRow]) ownClickSound = true;
                            }
                        } else {
                            const int hit = setupHitAt(mx, my);
                            if (hit == 0) {
                                const int ch = setupCharAt(mx, my);
                                if (ch >= 0 && ch < 12) {
                                    int order = -1;
                                    for (int k = 0; k < ngUi.numChosen; ++k)
                                        if (ngUi.chosen[k] == ch) order = k;
                                    if (order >= 0) {
                                        if (!ngUi.chosenAi[order]) ownClickSound = true;
                                    } else if (ngUi.numChosen < ngUi.numPlayersIdx + 2) {
                                        ownClickSound = true;
                                    }
                                }
                            } else if (hit >= 9 && hit <= 12) {
                                if (ngUi.mapIdx != hit - 9) ownClickSound = true;
                            }
                        }
                    }
                }
                if (!game.asking() && (game.cardPanelOpen() || game.toolPanelOpen()) &&
                    lx >= 19 && lx < 419 && ly >= 135 && ly < 303)
                    ownClickSound = true;
                if (goVisible(game) && !gGoMask.empty()) {
                    const int gx = (int)std::lround(lx) - gGoX;
                    const int gy = (int)std::lround(ly) - gGoY;
                    if (gx >= 0 && gx < 72 && gy >= 0 && gy < 67) ownClickSound = true;
                }
                // M3.39：小游戏命中/空枪各自播放自己的音效（气球#20/#21 等），
                // 不能再叠加通用 UI[1] 的“叮”声。
                if (mini.active()) ownClickSound = true;
                if (!ownClickSound) uiSfx(1);
                if (game.stockOpen() && !game.stockClosedScreen() && game.stockView() != 2 &&
                    game.stockInputMode() == 0 && !game.stockCardMode())
                    gStockBtnPress = stockBtnAt(lx, ly);
                if (mini.active()) {
                    mini.onClick((int)lx, (int)ly);
                    mouseDown = false;
                    continue;
                }
                if (setupActive) {
                    // M1.26：原版新游戏设置界面——角色/地图在按下时生效，OK/EXIT/箭头在松开时生效
                    if (ngUi.autoFill || ngUi.transition) { // M1.27/1.28：自动补位/过渡阶段（原版状态非 0 时不处理鼠标）
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    const int mx = (int)std::lround(lx), my = (int)std::lround(ly);
                    const int hit = setupHitAt(mx, my);
                    ngUi.hoverHit = hit;
                    ngUi.hoverChar = (hit == 0) ? setupCharAt(mx, my) : -1;
                    if (ngUi.dropRow >= 0) {
                        const SetupHitRect &dr = kSetupDropRects[ngUi.dropRow];
                        if (mx >= dr.x1 && mx < dr.x2 && my >= dr.y1 && my < dr.y2) {
                            int idx = (my - dr.y1) / 23;
                            if (idx >= 0 && idx < kSetupDropCount[ngUi.dropRow]) {
                                setupApplyOption(ngUi.dropRow, idx);
                                uiSfx(1);
                            }
                        }
                        ngUi.dropRow = -1;
                        ngUi.dropHover = -1;
                    } else if (hit == 0) {
                const int before = ngUi.numChosen;
                setupToggleChar(ngUi, ngUi.hoverChar);
                if (ngUi.numChosen != before) uiSfx(1); // M1.60：新游戏设置点击 UI[1]
                    } else if (hit >= 1 && hit <= 8) {
                        ngUi.pressed = hit;
                    } else if (hit >= 9 && hit <= 12) {
                        int m = hit - 9;
                        if (ngUi.mapIdx != m) {
                            ngUi.mapIdx = m;
                            uiSfx(1);
                        }
                    }
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (saveUiOpen) {
                    // M1.98：原版存/讀檔窗口在 WM_LBUTTONDOWN（0x201/0x203）即選定並執行
                    // （rich4_ui_save_load.asm fcn_0040363a loc_004038eb / fcn_004039c2），不依賴鬆開
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    std::error_code ec;
                    std::filesystem::create_directories("rich4_saves", ec);
                    if (saveUiMode == 1) {
                        int row = (int)((ly - 24) / 72);
                        if (lx >= 130 && lx < 576 && ly >= 25 && ly < 455 && row >= 0 && row < 6 &&
                            saveSlots[row].valid) {
                            // M2.25：原版 fcn_0040363a loc_004038eb 确认即播 UI[2]（0x48232a），
                            // 再返回槽位由调用方读档；读档失败不另播 Effect#3。
                            uiSfx(2);
                            const std::string loadPath = slotPathFor(row);
                            bool ok = false;
                            SavePreview pv;
                            if (peekSaveInfo(loadPath, pv) && pv.valid) {
                                if (loadMapForGmap(pv.gmap)) {
                                    game.setMapIndex(pv.gmap);
                                    ok = pv.original ? game.loadOriginalSave(loadPath) : game.loadFromFile(loadPath);
                                    if (ok) game.setMapIndex(pv.gmap);
                                }
                            } else {
                                ok = game.loadFromFile(loadPath);
                            }
                            std::printf("load slot %d -> %d\n", row, ok ? 1 : 0);
                            if (ok) {
                                openingActive = false;
                                openingPending = false;
                                saveUiOpen = false;
                                titleActive = false;
                                titleHover = -1;
                                // M1.43：已落地玩家不触发空降；原版存档里未首次落地的玩家按原版首回合空降。
                                resetStartDropUnplaced(game, dropAnimArg || game.animationEnabled());
                                gPlayAgainUi = false;
                                gEndFlowHandled = false;
                                gStageClear.active = false;
                                gGodFx = GodFxState();
                                gGodFxPending.clear();
                                refreshPlayerFrames();
                                st.camX = game.player(game.current()).x;
                                st.camY = game.player(game.current()).y;
                                follow = true;
                                if (shot.empty() && simTicks == 0) loadingUntil = SDL_GetTicks() + 1000;
                            }
                            refreshSaveSlots();
                        }
                    } else if (saveUiMode == 2) {
                        int row = (int)((ly - 57) / 72) + 1;
                        if (lx >= 130 && lx < 576 && ly >= 58 && ly < 416 && row >= 1 && row < 6) {
                            // M2.25：原版 fcn_004039c2 loc_00403c7f 确认即播 UI[2]（0x48232a），再写档。
                            uiSfx(2);
                            bool ok = game.saveToFile(saveSlotPath(row));
                            std::printf("save slot %d -> %d\n", row, ok ? 1 : 0);
                            refreshSaveSlots();
                            if (ok) saveUiOpen = false;
                        }
                    }
                    saveUiPressConsumed = true;
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (monthUi.active) {
                    mouseDown = false;
                    continue;
                }
                if (mapUiOpen) {
                    mouseDown = false;
                    continue;
                }
                if (infoUi.open) {
                    // M3.00：09 §7.10 查询面板——分类按钮/EXIT 按下时只显示按下帧，松开才切换/关闭；
                    // 玩家页签与翻页钮按下即生效；筛选页签按原版点击即切换。
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    const int np = std::max(1, game.numPlayers());
                    bool handled = false;
                    for (int i = 0; i < np && !handled; ++i) {
                        const int tx = 16 + 88 * i;
                        if (lx >= tx && lx < tx + 88 && ly >= 14 && ly < 47) {
                            infoUi.player = i;
                            uiSfx(1);
                            handled = true;
                        }
                    }
                    if (!handled) {
                        for (int p = 0; p < 3; ++p) {
                            const int by = 282 + 64 * p;
                            if (lx >= 12 && lx < 109 && ly >= by && ly < by + 40) {
                                infoUi.press = p;
                                uiSfx(1);
                                handled = true;
                                break;
                            }
                        }
                    }
                    if (!handled && lx >= 492 && lx < 602 && ly >= 9 && ly < 38) {
                        infoUi.press = 3;
                        uiSfx(1);
                        handled = true;
                    }
                    if (!handled && infoUi.page == 1 && ly >= 64 && ly < 97) {
                        for (int f = 0; f < 5 && !handled; ++f) {
                            const int fx = 120 + 75 * f;
                            if (lx >= fx && lx < fx + 75) {
                                infoUi.filter = f;
                                infoUi.scroll = 0;
                                uiSfx(1);
                                handled = true;
                            }
                        }
                    }
                    if (!handled && infoUi.page == 1 && lx >= 594 && lx < 622) {
                        if (ly >= 370 && ly < 398) { infoUiScrollPage(game, infoUi, true); infoUi.press = 4; uiSfx(1); }
                        else if (ly >= 418 && ly < 446) { infoUiScrollPage(game, infoUi, false); infoUi.press = 5; uiSfx(1); }
                    }
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (tradeUi.open) {
                    tradeHoverUpdate(tradeUi, game, lx, ly, muteArg ? nullptr : &audio);
                    tradeUiMouseDown(game, tradeUi, lx, ly);
                    toolHover = -1;
                } else if (aiUi.open) {
                    aiUiMouseDown(aiUi, lx, ly);
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (tradeUi.open) {
                    mouseDown = false;
                    continue;
                }
                if (game.stockDividendScreen()) {
                    game.stockDismissDividends();
                    mouseDown = false;
                    continue;
                }
                if (game.auctionOpen()) {
                    // M1.90：结果语音阶段点击可跳过（原版 fcn_004544f6 停语音即结束等待）；进行中按原版 WM_0x201
                    // 只记录按下按钮（M1.69 原本误放在左键松开分支里，导致交互左键出价实际不可用，此处移到按下）。
                    if (!game.auctionRunning()) {
                        if (!game.auctionSkipResultSpeech() && !game.auctionCelebrating()) game.auctionDismiss();
                        gAuctionBtnDown = -1;
                    } else {
                        int t = game.auctionTurn();
                        if (t >= 0 && t < game.numPlayers() && !game.players()[t].ai) {
                            const int btn = auctionButtonAt(lx, ly);
                            if (btn >= 0) gAuctionBtnDown = btn;
                        } else {
                            gAuctionBtnDown = -1;
                        }
                    }
                    mouseDown = false;
                    continue;
                }
                if (!game.asking() && (game.cardPanelOpen() || game.toolPanelOpen())) {
                    // M1.04：卡片/道具面板按下态（09 §7.2/§7.3）——左键按下只移入 1px 并压暗，
                    // 松开时才选定（松开处理在 MOUSEBUTTONUP 分支）；右键取消也在松开时
                    if (lx >= 19 && lx < 419 && ly >= 135 && ly < 303) {
                        int col = std::clamp((int)((lx - 19) / 80), 0, 4);
                        int row = std::clamp((int)((ly - 135) / 56), 0, 2);
                        int cell = row * 5 + col;
                        if (game.cardPanelOpen()) {
                            if (game.player(game.current()).cards[cell] > 0) {
                                gPanelPressKind = 1;
                                gPanelPressSlot = cell;
                                uiSfx(1); // M1.60：卡片格按下播 UI[1]（09 §7.2 / 12 §2.5）
                            }
                        } else {
                            const PlayerState &pp = game.player(game.current());
                            const bool offVehicleHit = (pp.vehicle == 1 || pp.vehicle == 2) &&
                                                       lx >= 339 && lx < 419 && ly >= 247 && ly < 303;
                            if (offVehicleHit) {
                                // M1.10：第 14 格「下车」按下态，松开即下车（09 §7.1/§7.3）
                                gPanelPressKind = 2;
                                gPanelPressSlot = 14;
                                uiSfx(1);
                            } else {
                                int k = 0;
                                bool has = false;
                                for (int id = 1; id <= 13; ++id) {
                                    if (pp.tools[id] <= 0) continue;
                                    if (k == cell) { has = true; break; }
                                    ++k;
                                }
                                if (has) {
                                    gPanelPressKind = 2;
                                    gPanelPressSlot = cell;
                                    uiSfx(1); // M1.60：道具格按下播 UI[1]
                                }
                            }
                        }
                    }
                    mouseDown = false;
                    continue;
                }
                if (game.asking() && game.askKind() == Game::AskKind::Research) {
                    // M2.10：研发选单按下态（rich4_event_ui.asm fcn_004402d7 WM_LBUTTONDOWN）：
                    // 命中 x35..406 / y297..351，idx=(x-35)/76，仅 idx<level 播 UI[1] 并记录按下格；
                    // 松开时由下方松开处理直接选择（原版 WM_LBUTTONUP 不复查位置）。
                    const int fidx = game.askIndex();
                    const int fcount = (int)game.facilities().size();
                    const int lvl = (fidx >= 0 && fidx < fcount)
                                        ? std::clamp((int)game.facilities()[(size_t)fidx].level, 0, 5)
                                        : 0;
                    if (lx >= 35 && lx <= 406 && ly >= 297 && ly <= 351) {
                        const int idx = (int)((lx - 35.0) / 76.0);
                        if (idx >= 0 && idx < 5 && idx < lvl) {
                            gPanelPressKind = 6;
                            gPanelPressSlot = idx;
                            uiSfx(1); // 原版 WM_LBUTTONDOWN UI[1]=0x482322
                        }
                    }
                    mouseDown = false;
                    continue;
                }
                if (game.asking() && (game.askKind() == Game::AskKind::BirthdayCard ||
                                      game.askKind() == Game::AskKind::StealPick)) {
                    // M1.10：生日/抢夺选卡窗口按下态（09 §7.2/§7.5 共享选卡窗口）——左键按下记录按下格，松开时选定
                    if (lx >= 19 && lx < 419) {
                        if (game.askKind() == Game::AskKind::BirthdayCard) {
                            const auto &hand = game.birthdayHand();
                            if (ly >= 75 && ly < 75 + 3 * 56) {
                                int col = (int)((lx - 19) / 80), row = (int)((ly - 75) / 56);
                                int k = row * 5 + col;
                                if (col >= 0 && col < 5 && row >= 0 && row < 3 && k < (int)hand.size()) {
                                    gPanelPressKind = 3;
                                    gPanelPressSlot = k;
                                }
                            }
                        } else {
                            const int t = game.stealTarget();
                            if (t >= 0 && t < game.numPlayers()) {
                                const PlayerState &q = game.player(t);
                                if (ly >= 75 && ly < 75 + 3 * 56) {
                                    int col = (int)((lx - 19) / 80), row = (int)((ly - 75) / 56);
                                    if (col >= 0 && col < 5 && row >= 0 && row < 3) {
                                        int s = row * 5 + col;
                                        if (q.cards[s] > 0) {
                                            gPanelPressKind = 4;
                                            gPanelPressSlot = s;
                                        }
                                    }
                                } else if (ly >= 275 && ly < 275 + 3 * 56) {
                                    int col = (int)((lx - 19) / 80), row = (int)((ly - 275) / 56);
                                    int k = row * 5 + col;
                                    if (col >= 0 && col < 5 && row >= 0 && row < 3) {
                                        int idx = 0, targetId = 0;
                                        for (int id = 1; id <= 13; ++id) {
                                            if (q.tools[id] <= 0) continue;
                                            if (idx == k) { targetId = id; break; }
                                            ++idx;
                                        }
                                        if (targetId > 0) {
                                            gPanelPressKind = 5;
                                            gPanelPressSlot = targetId;
                                        }
                                    }
                                }
                            }
                        }
                    }
                    mouseDown = false;
                    continue;
                }
                if (game.asking() && game.askKind() == Game::AskKind::DiceSelect) {
                    // M2.44：原版 fcn_00446774 WM_LBUTTONDOWN（rich4_ui_use_tool.asm:1215-1242）：
                    // 命中骰面（[0x48c598]!=0）→ UI[1] 并立即返回点数 i+1；未命中（未悬停骰面）→
                    // Effect#3 错误音，窗口保持打开。原版没有按下态，也不在 WM_LBUTTONUP 处理。不播悬停音。
                    const int cell = diceSelectCellAt(lx, ly);
                    if (cell >= 0) {
                        uiSfx(1);
                        game.chooseDiceNumber(cell + 1);
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else {
                        uiSfx(3);
                    }
                    mouseDown = false;
                    continue;
                }
                if (goVisible(game)) {
                    // M1.14：GO 按钮（09 §5）掩码 Panel#8 分派
                    const int gx = (int)std::lround(lx) - gGoX;
                    const int gy = (int)std::lround(ly) - gGoY;
                    if (gx >= 0 && gx < 72 && gy >= 0 && gy < 67 && !gGoMask.empty()) {
                        const int zone = gGoMask[(size_t)(gy * 72 + gx)];
            if (zone == 3) {
                uiSfx(1); // M1.60：GO 面点击 UI[1]（12 §2.5）
                game.requestRoll(); // 3 = GO 面：播点击音、隐藏 GO、开始回合
                        } else if (zone == 2) {
                            gGoDrag = true; // 2 = 紫色外框：开始拖动
                            gGoDragOffX = gx;
                            gGoDragOffY = gy;
                        } else if (zone == 1) {
                            // 1 = 骰子暗槽：機車/汽車选择骰子数（停留中不可改）
                            const PlayerState &gp = game.cur();
                            if (gp.stopDays == 0 && (gp.vehicle == 1 || gp.vehicle == 2)) {
                                const int slots = (gp.vehicle == 1) ? 2 : 3;
                                const int y0 = (gp.vehicle == 1) ? 16 : 9;
                                const int step = (gp.vehicle == 1) ? 19 : 16;
                                for (int i = 0; i < slots; ++i) {
                                    const int relY = gy - (y0 + step * i);
                                    if (relY >= 0 && relY < 16) {
                game.setDiceCount(i + 1);
                uiSfx(1); // M1.60：骰子数 UI[1]
                break;
                                    }
                                }
                            }
                        }
                        mouseDown = false;
                        continue;
                    }
                }
                // 小地圖旋轉鈕 / 「看別處」在左鍵按下時就開始：按著拖動才會連續移動鏡頭；
                // 鬆開只負責旋轉或退出（避免鬆開時才激活導致第一次拖動拖動主地圖、鏡頭回彈）。
                if (drawUI && viewGroup != 0) {
                    const float blx = (float)ev.button.x, bly = (float)ev.button.y;
                    const int mb = minimapRotButtonAt(blx, bly, viewGroup);
                    if (mb > 0) {
                        uiSfx(1);
                        mapRotPress = mb;
                        mapLookClickPending = false;
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    const int mtop = (viewGroup == 1) ? 280 : 80;
                    if (bly >= mtop && bly < mtop + 200 && blx >= 440 && blx < 640 &&
                        game.phase() == Game::Phase::Idle && !game.player(game.current()).ai &&
                        !game.gameOver()) {
                        const double wx = std::clamp((double)(blx - 440) * 761856.0 / 65536.0, 220.0, 2084.0);
                        const double wy = std::clamp((double)(bly - mtop) * 761856.0 / 65536.0, 220.0, 2084.0);
                        // 左鍵按下：移動觀察點/開始拖動；若正好點在目前觀察點上，先記為待定，
                        // 鬆開且未拖動才退出「看別處」（09 §3.5 再次點同一個位置退出），
                        // 這樣拖動時不會誤觸發退出再回彈。
                        const bool sameLookPoint = mapLookActive &&
                            std::fabs(wx - mapLookX) <= 50.0 && std::fabs(wy - mapLookY) <= 50.0;
                        if (sameLookPoint) {
                            mapLookClickPending = true;
                            mouseDown = true;
                            lastMx = ev.button.x;
                            lastMy = ev.button.y;
                            noDismissUntil = SDL_GetTicks() + 150;
                            continue;
                        }
                        mapLookActive = true;
                        mapLookClickPending = false;
                        mapLookX = wx;
                        mapLookY = wy;
                        st.camX = wx;
                        st.camY = wy;
                        // 按著小地圖拖動由 MOUSEMOTION+mapLookActive 更新觀察點
                        mouseDown = true;
                        lastMx = ev.button.x;
                        lastMy = ev.button.y;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                }
                const bool missilePickPan = game.pickActive() &&
                    (game.pickTool() == 7 || game.pickTool() == 13);
                if (game.asking() || game.cardPanelOpen() || game.toolPanelOpen() ||
                    (game.pickActive() && !missilePickPan) || game.stockOpen()) {
                    mouseDown = false; // no panning while a question / card panel is open
                    continue;
                }
                // M1.53：地图点选资讯框（fcn_00417559）——左键点地图视图区显示，移动/松开关闭
                if (drawUI && goVisible(game) && !gMapInfo.active && lx >= kViewX && lx < kViewX + kViewW &&
                    ly >= kViewY && ly < kViewY + kViewH) {
                    const int ix = (int)std::lround(lx), iy = (int)std::lround(ly);
                    const int id = mapInfoPickAt(ix, iy);
                    if (mapInfoShowAt(game, map, id, ix, iy)) {
                        uiSfx(1);
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                }
                mouseDown = true;
                lastMx = ev.button.x;
                lastMy = ev.button.y;
        } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_LEFT && !game.lotteryDrawActive()) {
                mouseDown = false;
                if (game.reactionActive()) {
                    audio.stopVoice();
                    game.endReaction();
                    noDismissUntil = SDL_GetTicks() + 150;
                    // 选点模式下，同一次左键松开既结束反应台词也尝试落点；否则
                    // 玩家点目标时只会关闭气泡，看起来像工具/卡片“没反应”。
                    if (!game.pickActive()) continue;
                }
                if (saveUiPressConsumed) {
                    // M1.99：存/讀檔已在左鍵按下時處理，吞掉對應的鬆開事件
                    saveUiPressConsumed = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (helpUi.open) {
                    // M2.01：說明窗口上/下捲與翻頁在原版 WM_LBUTTONUP 執行
                    helpUiMouseUp(helpUi, assets);
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (game.auctionOpen()) { // M1.69：拍卖按钮松开执行（WM_0x407 动作）
                    if (game.auctionRunning() && gAuctionBtnDown >= 0) {
                        const int t = game.auctionTurn();
                        const int btn = gAuctionBtnDown;
                        gAuctionBtnDown = -1;
                        if (t >= 0 && t < game.numPlayers() && !game.players()[t].ai) {
                            const int adds[5] = {100, 500, 1000, 5000, 10000};
                            if (btn == 0) game.auctionPass(t);
                            else if (btn == 6) game.auctionFold(t);
                            else if (btn >= 1 && btn <= 5) game.auctionBid(t, adds[btn - 1]);
                            uiSfx(63);
                        }
                    } else {
                        gAuctionBtnDown = -1;
                    }
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (gMapInfo.active) { // M1.53：松开关闭资讯框
                    mapInfoHide();
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (mapLookActive && viewGroup != 0) {
                    const float ulx = (float)ev.button.x, uly = (float)ev.button.y;
                    const int mtop = (viewGroup == 1) ? 280 : 80;
                    if (ulx >= 440 && ulx < 640 && uly >= mtop && uly < mtop + 200) {
                        if (mapLookClickPending) {
                            mapLookActive = false;
                            const PlayerState &cp = game.player(game.current());
                            st.camX = cp.x;
                            st.camY = cp.y;
                        }
                        mapLookClickPending = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                }
                mapLookClickPending = false;
                if (mapRotPress != 0) { // M1.52：小地圖旋轉鈕鬆開才旋轉
                    minimapRotRelease(mapRotPress, st.rot);
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (optUi.open && optUi.hkOpen) { // M1.34：快捷鍵窗口鬆開執行按下碼
                    hotkeyUiMouseUp(optUi);
                    continue;
                }
                if (optUi.open) { // M1.35：原版 fcn_004103a3 鬆開處理 3..8 與是/否確認
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    optionsUiMouseUp(optUi, lx, ly, &game, muteArg ? nullptr : &audio, !muteArg);
                    if (optUi.helpRequest) {
                        optUi.helpRequest = false;
                        helpUiOpen(helpUi, assets);
                    }
                    if (optUi.resultAction != 0) {
                        const int ra = optUi.resultAction;
                        optUi.resultAction = 0;
                        viewGroup = optUi.view;
                        calendarSub = optUi.calendar;
                        if (ra == 1) { // 重新遊戲 → 回標題主選單
                            setupActive = false;
                            titleActive = true;
                            titleHover = -1;
                        } else if (ra == 2) { // 結束遊戲 → 退出程式
                            running = false;
                        }
                    } else if (!optUi.open) {
                        viewGroup = optUi.view;
                        calendarSub = optUi.calendar;
                    }
                    continue;
                }
                if (gGoDrag) { gGoDrag = false; continue; } // M1.14：结束 GO 按钮拖动
                if (festAnimActive) {
                    // M3.21：松开跳过节日 FLC（原版 fcn_0045144f 认 WM_LBUTTONUP）。
                    festAnimActive = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (gCardAnnounce) {
                    gPanelPressKind = 0;
                    gPanelPressSlot = -1;
                    finishCardAnnounceUi();
                    continue;
                }
                if (gAiAnnounce) {
                    finishAiAnnounce(); // M1.11：电脑宣告鼠标左键松开结束
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (gPassiveAnnounce) {
                    finishPassiveAnnounce(&game); // M2.50：被动卡宣告鼠标左键松开结束
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (infoUi.open) {
                    // M3.00：09 §7.10 查询面板——分类按钮/EXIT 在松开时生效，按下期间显示按下帧；
                    // 玩家页签在按下时切换，翻页钮按下即翻页并保持按下帧到松开。
                    if (infoUi.press >= 0 && infoUi.press <= 2) {
                        infoUi.page = infoUi.press;
                        infoUi.scroll = 0;
                    } else if (infoUi.press == 3) {
                        infoUi.open = false;
                    }
                    infoUi.press = -1;
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                gStockBtnPress = -1; // M0.99：松开鼠标清除股市按钮按下态
                const int releasedPanelKind = gPanelPressKind; // M1.04：松开选定不复查位置（09 §7.2）
                const int releasedPanelSlot = gPanelPressSlot;
                gPanelPressKind = 0; // M1.04：松开鼠标清除卡片/道具面板按下态
                gPanelPressSlot = -1;
                if (wheel.active) {
                    wheelStopInput(SDL_GetTicks());
                    continue;
                }
                if (slot.active) {
                    slotPull(SDL_GetTicks());
                    continue;
                }
                if (setupActive) {
                    // M1.26：松开鼠标 → 确认的按下按钮生效
                    if (ngUi.transition) {
                        // M1.28：过渡中松开鼠标 → 立即结束过渡开局（原版 WM_LBUTTONUP，loc_00405f6a）
                        finishSetupTransition();
                        ngUi.pressed = 0;
                        mouseDown = false;
                        continue;
                    }
                    if (ngUi.autoFill) {
                        ngUi.pressed = 0;
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    const int pr = ngUi.pressed;
                    ngUi.pressed = 0;
                    if (pr == 1) { // OK
                        if (ngUi.numChosen >= 1) {
                            // M1.27：原版按 OK 后进入自动补位阶段（100ms 定时器，每 ~1.1 秒补 1 个电脑角色）
                            ngUi.autoFill = true;
                            ngUi.autoTimer = 0;
                            ngUi.transition = false;
                            ngUi.dropRow = -1;
                            ngUi.dropHover = -1;
                            ngUi.hoverChar = -1;
                            ngUi.hoverHit = -1;
                        } else {
                            uiSfx(4);
                        }
                    } else if (pr == 2) { // EXIT → 回标题
                        setupActive = false;
                        titleActive = true;
                        titleHover = -1;
                        ngUi.dropRow = -1;
                        ngUi.dropHover = -1;
                    } else if (pr >= 3 && pr <= 8) { // 下拉箭头
                        ngUi.dropRow = pr - 3;
                        ngUi.dropHover = -1;
                    }
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (mini.active()) continue;
                if (optUi.open) continue;
                if (monthUi.active) {
                    audio.stopVoice();
                    monthUi.wait = 0.0;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (saveUiOpen) {
                    // M1.98：存/讀檔已在左鍵按下時處理，鬆開只吞掉事件
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (mapUiOpen) {
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (aiUi.open) {
                    aiUiMouseUp(aiUi, game);
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (tradeUi.open && !(gKeypad.open && gKeypadPurpose != 0)) { // 数量键盘（含交易 purpose 3/4）优先
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    tradeUiClick(game, tradeUi, lx, ly, muteArg ? nullptr : &audio);
                    tradeUi.pressBtn = 0;
                    tradeUi.hoverSub = 0;
                    tradeUi.subBtn = 0;
                    tradeUi.subPress = 0;
                    tradeHoverUpdate(tradeUi, game, lx, ly, muteArg ? nullptr : &audio);
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (game.stockDividendScreen()) {
                    game.stockDismissDividends();
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (gKeypad.open && gKeypadPurpose != 0) {
                    // M1.25：股市/认股数量键盘左键松开（不复查位置；2..15 执行，3=Enter 提交）
                    const int pressed = gKeypad.pressed;
                    gKeypad.pressed = 0;
                    if (pressed >= 2 && pressed <= 15) {
                        if (pressed == 3) {
                            // M2.34：原版 fcn_00452c02 仅在按下/键盘阶段播 Effect#7（ref_0048234a），
                            // 左键松开 Enter 分支直接 Post_0402_Message，不另播 Effect#2。
                            keypadCommit();
                        } else {
                            keypadApply(pressed);
                        }
                    }
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (game.stockOpen()) {
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    if (game.stockClosedScreen()) {
                        // M3.39：点击工具栏打开休市画面时，同一次点击的松开事件会立刻把它关掉。
                        // 只有不是刚打开的那一下，左键松开才关闭休市画面。
                        if (SDL_GetTicks() >= noDismissUntil && stockCloseHolidayScreen(game) == 3) uiSfx(3);
                    } else if (game.stockView() == 2) {
                        game.stockCloseInfo();
                    } else if (game.stockInputMode() != 0) {
                        // ignore board clicks while the amount dialog is open
                    } else if (game.stockCardMode()) {
                        if (lx >= 15 && lx < 625 && ly >= 80 && ly < 464) {
                            int row = (int)((ly - 80) / 32);
                            if (row >= 0 && row < 12) game.stockCardPick(row);
                        }
                    } else {
                        int view = game.stockView();
                        if (ly >= 8 && ly < 40) {
                            if (lx >= 16 && lx < 124) game.stockSetView(view ? 0 : 1);
                            else if (lx >= 128 && lx < 198) {
                                int s = game.stockSelected();
                                if (s >= 0) stockHumanBuyClick(game, s);
                            } else if (lx >= 202 && lx < 272) {
                                int s = game.stockSelected();
                                if (s >= 0) stockHumanSellClick(game, s);
                            } else if (lx >= 276 && lx < 410) {
                                game.stockOpenInfo();
                            } else if (lx >= 552 && lx < 624) {
                                game.closeStockMarket();
                            }
                        } else if (lx >= 15 && lx < 625 && ly >= 80 && ly < 464) {
                            int row = (int)((ly - 80) / 32);
                            if (row >= 0 && row < 12) {
                                if (game.stockSelected() == row) game.stockOpenInfo();
                                else game.stockSelectRow(row);
                            }
                        }
                    }
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (game.pickActive()) {
                    if (gPickScrollActive) { // M1.55：边缘卷动计时期间忽略点击（原版 WM_202 先判计时器）
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    Projection pkp;
                    pkp.setRotation(st.rot);
                    pkp.zoom = st.zoom;
                    double wx = 0, wy = 0;
                    int inst = pickInstanceAt(game, map, st, pkp, lx, ly, wx, wy);
                    if (inst != 0 && game.pickAt(inst, wx, wy)) {
                        uiSfx(2); // 选点有效 UI[2]
                        if (game.hasPendingFxAnim()) game.focusFxOn(wx, wy);
                    }
                    else uiSfx(3);                                       // 无效 UI[4]（错误）
                    pickScrollReset();
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (!game.asking() && game.toolPanelOpen()) {
                    const PlayerState &p0 = game.player(game.current());
                    if (releasedPanelKind == 2 && releasedPanelSlot == 14 &&
                        (p0.vehicle == 1 || p0.vehicle == 2)) {
                        // M1.10：第 14 格「下车」按下态松开即下车，不复查松开位置（09 §7.1/§7.3）
                        game.getOffVehicle();
                        mapLookActive = false; // 使用交通工具后镜头回到玩家
                    } else if (releasedPanelKind == 2 && releasedPanelSlot >= 0 && releasedPanelSlot < 14) {
                        // M1.04：按下态道具格松开即选定，不复查松开位置（09 §7.3）
                        if (game.useToolSlot(releasedPanelSlot)) mapLookActive = false;
                    }
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (!game.asking() && game.cardPanelOpen()) {
                    // M1.04：按下态卡片格松开即选定，不复查松开位置（09 §7.2）
                    // M1.05：选定后先播「使用%s」宣告（Effect#62）1500ms，届时或松开鼠标/按键才执行卡片函数；
                    // 宣告结束后卡片函数返回 0 则播错误音 UI[4]（Effect#3），面板保持打开。
                    if (releasedPanelKind == 1 && releasedPanelSlot >= 0 &&
                        game.player(game.current()).cards[releasedPanelSlot] > 0) {
                        beginCardAnnounce(game, releasedPanelSlot);
                        mapLookActive = false; // 使用卡片后镜头回到当前主角
                        if (gCardAnnounce) uiSfx(62);
                    }
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                // M1.07：商店（09 §7.4）——松开生效：滑入跳过；页签换页；EXIT 离开；持有格卖出（不复查位置）；商品行购买
                if (game.asking() && game.askKind() == Game::AskKind::Shop) {
                    shopSlideSync(game);
                    if (gShopByePending) {
                        mouseDown = false;
                        continue;
                    }
                    if (gShopSkipClick) {
                        gShopSkipClick = false;
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    if (shopSliding()) {
                        shopSlideFinish();
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    const int tabPress = gShopTabPress;
                    const int exitPress = gShopExitPress;
                    const int cellPress = gShopPressCell;
                    gShopTabPress = 0;
                    gShopExitPress = 0;
                    gShopPressCell = -1;
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    if (tabPress) {
                        game.shopSetPage(game.shopPage() ? 0 : 1);
                    } else if (exitPress) {
                        // M1.17：EXIT 松开 → 店主挥手帧 + 再见气泡/台词，告别阶段结束后才真正离开
                        gShopByePending = true;
                        gShopByeStart = SDL_GetTicks();
                    } else if (cellPress >= 0) {
                        if (game.shopPage() == 0) {
                            game.shopSellCard(cellPress);
                        } else {
                            const int id = game.shopHeldToolId(cellPress);
                            if (id > 0) game.shopSellTool(id);
                        }
                    }
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (game.asking()) {
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    if (bankPrompt != 0 && gKeypad.open) {
                        // M1.24：键盘左键松开（不复查位置；2..15 执行，3=Enter 提交）
                        const int pressed = gKeypad.pressed;
                        gKeypad.pressed = 0;
                        if (pressed >= 2 && pressed <= 15) {
                            if (pressed == 3) {
                                // M2.34：同上，原版键鼠混合路径无额外的 Effect#2。
                                bankPromptEnter();
                            } else {
                                keypadApply(pressed);
                            }
                        }
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    if (game.askKind() == Game::AskKind::Shop) {
                        if (lx >= 542 && lx < 628 && ly >= 13 && ly < 99) {
                            game.shopSetPage(game.shopPage() ? 0 : 1);
                        } else if (lx >= 556 && lx < 636 && ly >= 246 && ly < 286) {
                            game.shopLeave();
                        } else if (lx >= 233 && lx < 632 && ly >= 299 && ly < 466) {
                            int cell = (int)((ly - 298) / 56) * 5 + (int)((lx - 232) / 80);
                            if (game.shopPage() == 0) {
                                if (cell >= 0 && cell < 15) game.shopSellCard(cell);
                            } else {
                                int id = game.shopHeldToolId(cell);
                                if (id > 0) game.shopSellTool(id);
                            }
                        } else if (game.shopPage() == 0 && lx >= 14 && lx < 216 && ly >= 81 && ly < 442) {
                            game.shopBuyCard((int)((ly - 81) / 24));
                        } else if (game.shopPage() == 1 && lx >= 12 && lx < 214 && ly >= 80 && ly < 465) {
                            game.shopBuyTool((int)((ly - 80) / 48));
                        }
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    } else if (game.askKind() == Game::AskKind::BankAtm) {
                        if (bankPrompt == 0) atmMouseUp(game, bankInput);
                    } else if (game.askKind() == Game::AskKind::BankCounter) {
                        if (bankPrompt == 0) {
                            const int clickSfx = bankLobbyClick(lx, ly);
                            if (clickSfx != 0) uiSfx(clickSfx);
                        }
                    } else if (game.askKind() == Game::AskKind::BankChairman) {
                        if (bankPrompt == 0) {
                            // M1.23：松开时执行按下记录的按钮（不复查位置；09 §7.7）
                            const int pressed = gChairPress;
                            gChairPress = 0;
                            if (pressed == 1) {
                                const PlayerState &cp = game.player(game.current());
                                int t = 0, u = 0, l = 0;
                                game.bankFinanceInfo(t, u, l);
                                if (cp.bankStopDays == 0 && l > 0) {
                                    chairSay(2); // #0087：請輸入您要週轉的金額～
                                    game.enqueueVoice(87);
                                }
                            } else if (pressed == 2) {
                                const PlayerState &cp = game.player(game.current());
                                if (cp.specialFinance > 0) {
                                    chairSay(3); // #0089：請輸入您要還款的金額～
                                    game.enqueueVoice(89);
                                }
                            } else if (pressed == 3) {
                                gBankHover = 0;
                                chairSay(5); // #0091：董事長慢走！
                                game.enqueueVoice(91);
                            }
                        }
                    } else if (game.askKind() == Game::AskKind::SurrenderDeathGod) {
                        // M2.36：目标选择已在左键按下处理；松开直接吞掉，不触发其它点击逻辑。
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (game.askKind() == Game::AskKind::Lottery) {
                        // M2.46：原版 fcn_0042f7fc 无 WM_LBUTTONUP；选号已在按下处理，松开只吞掉。
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (game.askKind() == Game::AskKind::Bail) {
                        bailUiClick(game, lx, ly);
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (game.askKind() == Game::AskKind::FacilityType) {
                        // M2.11：原版 fcn_0043fae4 命中区 x∈[50,390)、y∈[286,354)，格宽 68 (0x44)
                        if (lx >= 50 && lx < 390 && ly >= 286 && ly < 354) {
                            int cell = (int)((lx - 50) / 68);
                            if (cell < 0) cell = 0;
                            if (cell > 4) cell = 4;
                            uiSfx(1);
                            game.chooseFacility(cell); // 0..4 = park/hotel/mall/gas/lab
                            noDismissUntil = SDL_GetTicks() + 150;
                        }
                    } else if (game.askKind() == Game::AskKind::Research) {
                        const int fidx = game.askIndex();
                        const int fcount = (int)game.facilities().size();
                        if (fidx >= 0 && fidx < fcount && lx >= 35 && lx <= 406 && ly >= 297 && ly <= 351) {
                            const int idx = (int)((lx - 35.0) / 76.0);
                            if (idx >= 0 && idx < 5 && idx < (int)game.facilities()[(size_t)fidx].level) {
                                // 原版 WM_LBUTTONUP 不播音（点击音 UI[1] 已在 WM_LBUTTONDOWN 的按下分支播放）
                                game.chooseResearch(idx + 1);
                                noDismissUntil = SDL_GetTicks() + 150;
                            }
                        }
                    } else if (game.askKind() == Game::AskKind::MagicHouse) {
                        if (gMagicUi.step < 3) {
                            // M2.12：原版 WM_LBUTTONDOWN state<3 跳过开场（无音效），停语音并清待播队列
                            audio.stopVoice();
                            game.clearVoiceQueue();
                            gMagicUi.skipFlag = true;
                            gMagicUi.lineId = 0;
                            gMagicUi.lineTime = 0.0;
                            gMagicUi.step = 4;
                            gMagicUi.countdown = 1;
                            gMagicUi.tickTime = 0.0;
                            gMagicUi.mouthHold = 0;
                            noDismissUntil = SDL_GetTicks() + 150;
                        } else if (gMagicUi.step == 7) {
                            const int m = magicMaskAt((int)lx, (int)ly);
                            if (m >= 1 && m <= 12) {
                                // 原版点符号即施法（无二次确认、无点击音效）：state=8、切 excited 占卜师并播 #0041
                                gMagicUi.selected = m - 1;
                                gMagicUi.step = 8;
                                gMagicUi.castTime = 0.0;
                                gMagicUi.flcStarted = false;
                                gMagicUi.lineId = 41;
                                gMagicUi.lineTime = 0.0;
                                gMagicUi.mouthHold = 0;
                                audio.stopVoice();
                                game.clearVoiceQueue();
                                game.enqueueVoice(41);
                            } else if (m == 13) {
                                // 原版 loc_00432ff7：点中央水晶球区 → state=6 重播对象组台词
                                gMagicUi.step = 6;
                                gMagicUi.lineId = 46 + std::clamp(game.magicGroup(), 0, 11);
                                gMagicUi.lineTime = 0.0;
                                gMagicUi.tickTime = 0.0;
                                gMagicUi.mouthHold = 0;
                                audio.stopVoice();
                                game.clearVoiceQueue();
                                game.enqueueVoice(gMagicUi.lineId);
                            }
                            noDismissUntil = SDL_GetTicks() + 150;
                        }
                    } else if (game.askKind() == Game::AskKind::PassiveJiaHuoPick) {
                        const auto &cand = game.jiaHuoCandidates();
                        // M1.58：Data#518 对话框格内点击（格内左上 (12+80k,12)）
                        const int k = jiaHuoPickCellAt(assets, (int)cand.size(), lx, ly);
                        if (k >= 0 && k < (int)cand.size()) {
                            uiSfx(1); // M1.60：图标选择（嫁祸选对象）选中 UI[1]（fcn_00440e1a WM_LBUTTONUP 0x482322）
                            game.chooseJiaHuoTarget(k);
                            noDismissUntil = SDL_GetTicks() + 150;
                        }
                    } else if (game.askKind() == Game::AskKind::BirthdayCard) {
                        // M1.10：按下态松开即选定，不复查松开位置（09 §7.2/§7.5 共享选卡窗口）
                        if (releasedPanelKind == 3 && releasedPanelSlot >= 0 &&
                            releasedPanelSlot < (int)game.birthdayHand().size()) {
                            // M2.47：共享选卡窗口原版 fcn_004413ec 无任何音效调用
                            game.chooseBirthdayCard(releasedPanelSlot);
                            noDismissUntil = SDL_GetTicks() + 150;
                        }
                    } else if (game.askKind() == Game::AskKind::StealPick) {
                        const int t = game.stealTarget();
                        if (t >= 0 && t < game.numPlayers()) {
                            const PlayerState &q = game.player(t);
                            if (releasedPanelKind == 4 && releasedPanelSlot >= 0 &&
                                releasedPanelSlot < 15 && q.cards[releasedPanelSlot] > 0) {
                                // M2.47：共享选卡窗口原版 fcn_004413ec 无音效
                                game.chooseStealCard(releasedPanelSlot);
                                noDismissUntil = SDL_GetTicks() + 150;
                            } else if (releasedPanelKind == 5 && releasedPanelSlot >= 1 &&
                                       releasedPanelSlot <= 13) {
                                // M2.47：共享选卡窗口原版 fcn_004413ec 无音效
                                game.chooseStealTool(releasedPanelSlot);
                                noDismissUntil = SDL_GetTicks() + 150;
                            }
                        }
                    } else if (game.askKind() == Game::AskKind::DiceSelect) {
                        // M2.44：原版 fcn_00446774 不处理 WM_LBUTTONUP（左键按下时已选择/报错）
                    } else if (lx >= 172 && lx < 268 && ly >= 296 && ly < 344) {
                        uiSfx(lx < 220 ? 2 : 4);
                        game.answer(lx < 220); // original: YES / NO decided on left button release
                        noDismissUntil = SDL_GetTicks() + 150;
                    }
                } else {
                    float lx = 0, ly = 0;
                    lx = (float)ev.button.x; ly = (float)ev.button.y;
                    // 右側大面板分頁點擊（M0.91，09 §4.5）：視窗組 ≠ 2，x ≥ 616 且 y < 280 → 頁 = ⌊y/70⌋
                    if (drawUI && viewGroup != 2 && lx >= 616 && lx < 640 && ly >= 0 && ly < 280) {
                        const int cur = game.current();
                        const int np = std::clamp((int)(ly / 70), 0, 3);
                        if (cur >= 0 && cur < 12 && gPanelPage[cur] != np) {
                            gPanelPage[cur] = np;
                            uiSfx(1);
                        }
                        mouseDown = false;
                        noDismissUntil = SDL_GetTicks() + 150;
                        continue;
                    }
                    // 日曆日/月切換（09 §3.4）：視窗組 ≠ 1，x > 440、288 ≤ y < 314
                    // 448..474 = 太陽（月視圖→日視圖）；478..504 = 月亮（日視圖→月視圖）
                    if (drawUI && viewGroup != 1 && ly >= 288 && ly < 314) {
                        if (lx >= 448 && lx < 474 && calendarSub != 0) {
                            calendarSub = 0;
                            optUi.calendar = 0;
                            optionsSaveConfig(optUi);
                        } else if (lx >= 478 && lx < 504 && calendarSub == 0) {
                            calendarSub = 1;
                            optUi.calendar = 1;
                            optionsSaveConfig(optUi);
                        }
                    }
                    // top toolbar: card button (i=8, x 320..359, y 0..39) opens the card panel (human, before roll)
                    if (drawUI && ly >= 0 && ly < 40 && lx >= 0 && lx < 40 && game.phase() == Game::Phase::Idle &&
                        !game.player(game.current()).ai && !game.gameOver()) {
                        helpUiOpen(helpUi, assets);
                        toolHover = -1;
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 40 && lx < 80 && game.phase() == Game::Phase::Idle &&
                        !game.player(game.current()).ai && !game.gameOver()) {
                        optUi.open = true;
                        optUi.mode = 1;
                        optUi.resultAction = 0;
                        optUi.dateOpen = false;
                        optUi.dateYear = game.dateYear();
                        optUi.dateMonth = game.dateMonth();
                        optUi.dateDay = game.dateDay();
                        optUi.pressHZ = -1;
                        optUi.hover = -1;
                        optUi.notice.clear();
                        toolHover = -1;
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 120 && lx < 160 &&
                        game.phase() == Game::Phase::Idle &&
                        !game.player(game.current()).ai && !game.gameOver()) {
                        saveUiMode = 1;
                        saveUiHover = -1;
                        refreshSaveSlots();
                        saveUiOpen = true;
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 160 && lx < 200 &&
                        game.phase() == Game::Phase::Idle && !game.player(game.current()).ai && !game.gameOver()) {
                        saveUiMode = 2;
                        saveUiHover = -1;
                        refreshSaveSlots();
                        saveUiOpen = true;
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 200 && lx < 240 &&
                        game.phase() == Game::Phase::Idle && !game.player(game.current()).ai && !game.gameOver()) {
                        mapUiOpen = true;
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 240 && lx < 280 &&
                        game.phase() == Game::Phase::Idle && !game.player(game.current()).ai && !game.gameOver()) {
                        infoUi = InfoUiState();
                        infoUi.open = true;
                        infoUi.player = game.current();
                        infoUi.page = 0;
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 360 && lx < 400 &&
                        game.phase() == Game::Phase::Idle && !game.player(game.current()).ai && !game.gameOver()) {
                        tradeUi = TradeUiState();
                        tradeUi.open = true;
                        tradeUi.viewer = game.current();
                        tradeUi.tab = game.current();
                        toolHover = -1;
                        game.tradeRefreshBoard();
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 80 && lx < 120 &&
                        game.phase() == Game::Phase::Idle && !game.player(game.current()).ai && !game.gameOver()) {
                        aiUiLoad(aiUi, game, game.current());
                        aiUi.open = true;
                        toolHover = -1;
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 280 && lx < 320 && game.phase() == Game::Phase::Idle &&
                        !game.player(game.current()).ai && !game.gameOver()) {
                        game.openToolPanel();
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 320 && lx < 360 &&
                        game.phase() == Game::Phase::Idle &&
                        !game.player(game.current()).ai && !game.gameOver()) {
                        game.openCardPanel();
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (drawUI && ly >= 0 && ly < 40 && lx >= 400 && lx < 440 &&
                        game.phase() == Game::Phase::Idle &&
                        !game.player(game.current()).ai && !game.gameOver()) {
                        game.openStockMarket();
                        noDismissUntil = SDL_GetTicks() + 150;
                    } else if (SDL_GetTicks() >= noDismissUntil) {
                        if (game.messageLeft() > 0) {
                            audio.stopVoice();
                            game.clearVoiceId();
                        }
                        game.dismissMessage(); // a notice ends on mouse release
                    }
                }
        } else if (ev.type == SDL_MOUSEBUTTONUP && ev.button.button == SDL_BUTTON_RIGHT && !game.lotteryDrawActive()) {
                if (gGoDrag) { gGoDrag = false; mouseDown = false; continue; } // M1.14：结束 GO 按钮拖动
                // M3.39：休市画面优先响应右键退出（即使同时有残留提示/反应），避免右键被其他分支吞掉。
                if (game.stockOpen() && game.stockClosedScreen()) {
                    stockCloseHolidayScreen(game);
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (game.reactionActive()) {
                    audio.stopVoice();
                    game.endReaction();
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (gMapInfo.active) { // M1.53：右键关闭资讯框
                    mapInfoHide();
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                if (gKeypad.open && gKeypadPurpose != 0) {
                    // M1.25：股市/认股数量键盘——右键松开取消输入（同原版窗口右键关闭）
                    keypadCancel();
                    uiSfx(4);
                    mouseDown = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                    continue;
                }
                gPanelPressKind = 0; // M1.04：右键取消/关闭也清除按下态
                gPanelPressSlot = -1;
                if (gCardAnnounce) {
                    finishCardAnnounceUi();
                    mouseDown = false;
                } else if (gAiAnnounce) {
                    finishAiAnnounce(); // M1.11：电脑宣告鼠标右键松开结束
                    mouseDown = false;
                } else if (gPassiveAnnounce) {
                    finishPassiveAnnounce(&game); // M2.50：被动卡宣告鼠标右键松开结束
                    mouseDown = false;
                } else if (bankSlideLocked()) {
                    mouseDown = false;
                } else if (festAnimActive) {
                    festAnimActive = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (slot.active) {
                    slotPull(SDL_GetTicks());
                } else if (wheel.active) {
                    wheelStopInput(SDL_GetTicks());
                } else if (setupActive) {
                    // M1.26：右键=关闭下拉；无下拉时等同 EXIT 返回标题
                    if (ngUi.transition) {
                        // M1.28：过渡中右键松开 → 立即结束过渡开局（原版 WM_RBUTTONUP，loc_00405f6a）
                        finishSetupTransition();
                        mouseDown = false;
                        continue;
                    }
                    if (ngUi.autoFill) { mouseDown = false; continue; }
                    if (ngUi.dropRow >= 0) {
                        ngUi.dropRow = -1;
                        ngUi.dropHover = -1;
                    } else {
                        setupActive = false;
                        titleActive = true;
                        titleHover = -1;
                        ngUi.pressed = 0;
                    }
                    mouseDown = false;
                } else if (monthUi.active) {
                    // 右键松开与左键相同：fcn_0044ee18(1) 停当前语音并结束本句/本步等待
                    audio.stopVoice();
                    monthUi.wait = 0.0;
                } else if (saveUiOpen) {
                    saveUiOpen = false;
                    saveUiPressConsumed = false; // M2.00
                    uiSfx(4);
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (helpUi.open) {
                    helpUi.open = false;
                    uiSfx(4);
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (optUi.open) {
                    // M1.49：確認框右鍵=否；日期/快捷鍵/選項窗口維持原流程
                    optionsUiRightClick(optUi, &game, muteArg ? nullptr : &audio, !muteArg);
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (mapUiOpen) {
                    mapUiOpen = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (aiUi.open) {
                    aiUi.open = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (tradeUi.open) {
                    tradeUi.pressBtn = 0;
                    tradeUi.hoverSub = 0;
                    tradeUi.subBtn = 0;
                    tradeUi.subPress = 0;
                    tradeUi.saleMenu = false;
                    if (!gTradeNotice.empty()) {
                        gTradeNotice.clear(); // fcn_004528b9：等待提示被右键打断，不关窗
                    } else if (tradeUi.priceOpen) {
                        tradeUi.priceOpen = false;
                    } else if (tradeUi.detailConfirm) {
                        tradeUi.detailConfirm = false;
                        tradeUi.detailConfirmHover = 0;
                    } else if (tradeUi.detailPlayer >= 0) {
                        tradeUi.detailPlayer = -1;
                        tradeUi.detailSlot = -1;
                        tradeUi.detailHover = 0;
                        tradeUi.detailPress = 0;
                    } else if (tradeUi.subWin != 0) {
                        tradeUi.subWin = 0;
                        tradeUi.subHover = -1;
                        tradeUi.subHoverRow = -1;
                        tradeUi.subHoverBtn = 0;
                    } else if (tradeUi.saleMenu) {
                        tradeUi.saleMenu = false;
                    } else if (tradeUi.sellList) {
                        tradeUi.sellList = false;
                        tradeUi.sellKind = 0;
                        tradeUi.scroll = 0;
                    } else {
                        tradeUi.open = false;
                    }
                    uiSfx(4);
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (infoUi.open) {
                    infoUi.open = false;
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (mapLookActive && viewGroup != 0) {
                    // 右鍵在小地圖內：退出「看別處」，鏡頭回到當前行動者
                    float rlx = 0, rly = 0;
                    rlx = (float)ev.button.x; rly = (float)ev.button.y;
                    const int rtop = (viewGroup == 1) ? 280 : 80;
                    if (rlx >= 440 && rlx < 640 && rly >= rtop && rly < rtop + 200) {
                        mapLookActive = false;
                        const PlayerState &cp = game.player(game.current());
                        st.camX = cp.x;
                        st.camY = cp.y;
                        noDismissUntil = SDL_GetTicks() + 150;
                    }
                } else if (game.auctionOpen()) {
                    // M2.29：原版拍賣窗口沒有 WM_RBUTTONUP；進行中右鍵放棄不是原版
                    // （放弃需点击 Give up 按钮）。结果语音等待阶段可点击跳过语音。
                    if (auctionRightClick(game)) noDismissUntil = SDL_GetTicks() + 150;
                } else if (game.stockDividendScreen()) {
                    game.stockDismissDividends();
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (game.stockOpen()) {
                    // M2.28：原版右鍵行为（loc_0042b22f / fcn_00429d65）
                    const int sfx = stockRightClick(game);
                    if (sfx > 0) uiSfx(sfx);
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (game.pickActive()) {
                    if (gPickScrollActive) { // M1.55：边缘卷动计时期间忽略右键取消（原版 WM_205）
                    } else {
                        game.cancelPick();
                        uiSfx(4);
                        pickScrollReset();
                    }
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (game.asking()) {
                    if (game.askKind() == Game::AskKind::Shop) {
                        shopSlideSync(game);
                        if (gShopByePending) {
                            // M1.17：告别阶段吞掉右键
                        } else if (gShopSkipClick) {
                            gShopSkipClick = false;
                        } else if (gShopTalking) {
                            shopTalkEnd(); // M1.12：说话阶段右键松开只跳过说话，不离开商店
                        } else if (shopSliding()) {
                            shopSlideFinish(); // M1.07：滑入中右键点击只跳过滑入
                        } else {
                            gShopTabPress = 0;
                            gShopExitPress = 0;
                            gShopPressCell = -1;
                            game.shopLeave(); // 右键松开立即离开
                        }
                    } else if (game.askKind() == Game::AskKind::BankAtm) {
                        if (bankPrompt != 0) {
                            closeBankPrompt();
                        } else {
                            gAtmPressIdx = -1;
                            gAtmSliderDrag = false;
                            bankInput = 0;
                            game.bankFinishAtm(); // 不交易离开 ATM → 柜台（无音效）
                        }
                    } else if (game.askKind() == Game::AskKind::BankCounter) {
                        if (bankPrompt != 0) {
                            closeBankPrompt();
                        } else {
                            game.bankCounterLeave();
                        }
                    } else if (game.askKind() == Game::AskKind::BankChairman) {
                        if (bankPrompt != 0) {
                            closeBankPrompt();
                            gChairSpeech = 0;
                            gChairPress = 0;
                            uiSfx(4);
                        } else if (gChairSpeech != 0) {
                            chairSpeechEnd(); // 跳过当前台词（离开台词会随即回大厅）
                        } else {
                            // M1.23：右键 = “董事長慢走！”后返回大厅（09 §7.7）
                            uiSfx(4);
                            gChairPress = 0;
                            gBankHover = 0;
                            chairSay(5);
                            game.enqueueVoice(91);
                        }
                } else if (game.askKind() == Game::AskKind::FacilityType) { uiSfx(4); game.chooseFacility(-1); } // cancel -> park
                    else if (game.askKind() == Game::AskKind::Research) { uiSfx(4); game.chooseResearch(-1); } // M2.09：右键取消研发
                    else if (game.askKind() == Game::AskKind::Lottery) {
                        // M2.46：原版 loc_0043003d 自己播 Effect#4（chooseLotto(-1) 内 pushSfx(4)），不额外加音。
                        game.answer(false);
                    }
                    else if (game.askKind() == Game::AskKind::MagicHouse) {
                        // M2.12：原版 WM_RBUTTONUP 仅 state<3 跳过开场（与左键相同，无音效），之后无动作
                        if (gMagicUi.step < 3) {
                            audio.stopVoice();
                            game.clearVoiceQueue();
                            gMagicUi.skipFlag = true;
                            gMagicUi.lineId = 0;
                            gMagicUi.lineTime = 0.0;
                            gMagicUi.step = 4;
                            gMagicUi.countdown = 1;
                            gMagicUi.tickTime = 0.0;
                            gMagicUi.mouthHold = 0;
                        }
                    }
                    // M2.47：共享选卡窗口原版 fcn_004413ec 右键只关闭窗口（无音效）并返回 0；抢夺取消、生日跳过当前给卡者
                    else if (game.askKind() == Game::AskKind::StealPick) { game.cancelStealPick(); }
                    else if (game.askKind() == Game::AskKind::BirthdayCard) { game.cancelBirthdayCard(); }
                    else if (game.askKind() == Game::AskKind::DiceSelect) { uiSfx(4); game.chooseDiceNumber(0); }
                    else if (game.askKind() == Game::AskKind::SurrenderDeathGod) {
                        // M2.36：原版 loc_00433763 右鍵：Effect#4 → 停止語音 fcn_0044ee18(1) → Post 0。
                        // 施法 FLC（stage5）中不处理。
                        uiSfx(4);
                        if (game.surrenderStage() >= 1 && game.surrenderStage() <= 4) {
                            audio.stopVoice();
                            game.clearVoiceQueue();
                            game.surrenderDeathDecline();
                        }
                    }
                    else if (game.askKind() == Game::AskKind::Bail) {
                        if (gBailUi.finishing) {
                            // 结束台词播放中，忽略右键
                        } else if (gBailUi.pick >= 0) {
                            gBailUi.pick = -1;
                            gBailUi.hoverBtn = -1;
                            gBailMsg = 0;
                            uiSfx(4);
                        } else {
                            uiSfx(4);
                            game.chooseBail(-1);
                        }
                    }
                    else { uiSfx(4); game.answer(false); } // right button release = NO
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (game.cardPanelOpen()) {
                    game.closeCardPanel();
                    uiSfx(4);
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (game.toolPanelOpen()) {
                    game.closeToolPanel();
                    uiSfx(4);
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (SDL_GetTicks() >= noDismissUntil) {
                    if (game.messageLeft() > 0) {
                        audio.stopVoice();
                        game.clearVoiceId();
                    }
                    game.dismissMessage();
                }
            } else if (ev.type == SDL_MOUSEMOTION && gAtmSliderDrag &&
                       game.asking() && game.askKind() == Game::AskKind::BankAtm) {
                // M2.20：滑条拖动（原版 zone==4 的 WM_MOUSEMOVE 会 PostMessage 按下坐标）
                float alx = 0, aly = 0;
                alx = (float)ev.motion.x; aly = (float)ev.motion.y;
                const int sfx = atmMouseDrag(game, bankInput, (int)std::lround(alx), (int)std::lround(aly));
                if (sfx) audio.playSfx(sfx);
            } else if (ev.type == SDL_MOUSEMOTION && gMapInfo.active) {
                mapInfoHide(); // M1.53：鼠标移动关闭资讯框
            } else if (ev.type == SDL_MOUSEMOTION && setupActive && !ngUi.autoFill && !ngUi.transition) {
                float lx = 0, ly = 0;
                lx = (float)ev.motion.x; ly = (float)ev.motion.y;
                // M1.26：原版新游戏设置界面鼠标移动——角色格悬停与下拉列表悬停
                const int mx = (int)std::lround(lx), my = (int)std::lround(ly);
                const int hit = setupHitAt(mx, my);
                const int oldHit = ngUi.hoverHit;
                const int oldChar = ngUi.hoverChar;
                ngUi.hoverHit = hit;
                ngUi.hoverChar = (hit == 0) ? setupCharAt(mx, my) : -1;
                if (ngUi.dropRow >= 0) {
                    const SetupHitRect &dr = kSetupDropRects[ngUi.dropRow];
                    if (mx >= dr.x1 && mx < dr.x2 && my >= dr.y1 && my < dr.y2)
                        ngUi.dropHover = std::clamp((my - dr.y1) / 23, 0, kSetupDropCount[ngUi.dropRow] - 1);
                    else
                        ngUi.dropHover = -1;
                }
                if ((ngUi.hoverChar != oldChar && ngUi.hoverChar >= 0) ||
                    (hit >= 0 && hit != oldHit && hit != 0))
                    uiSfx(0);
            } else if (ev.type == SDL_MOUSEMOTION && gKeypad.open && gKeypad.pressed != 0) {
                // M1.24：键盘窗口拖动 / 滑条拖动
                float klx = 0, kly = 0;
                klx = (float)ev.motion.x; kly = (float)ev.motion.y;
                const int mx = (int)std::lround(klx), my = (int)std::lround(kly);
                if (gKeypad.pressed == 1) {
                    gKeypad.x = std::clamp(mx - gKeypad.dragDX, 0, 512);
                    gKeypad.y = std::clamp(my - gKeypad.dragDY, 0, 288);
                } else if (gKeypad.pressed == 16) {
                    // M2.23：仅在当前坐标仍命中滑条掩码 16 时更新并播音（每次命中都播，原版不分值是否改变）
                    if (keypadSliderDrag(assets, mx, my)) audio.playSfx(9);
                }
            } else if (ev.type == SDL_MOUSEMOTION && gGoDrag) {
                // M1.14：GO 按钮拖动（紫色外框，位置夹紧到 (0..568, 0..413)）
                float lx = 0, ly = 0;
                lx = (float)ev.motion.x; ly = (float)ev.motion.y;
                gGoX = std::clamp((int)std::lround(lx) - gGoDragOffX, 0, 568);
                gGoY = std::clamp((int)std::lround(ly) - gGoDragOffY, 0, 413);
            } else if (ev.type == SDL_MOUSEMOTION && mouseDown && !game.asking() && !game.cardPanelOpen() &&
                       !game.toolPanelOpen() && !game.stockOpen() &&
                       !(game.pickActive() && !(game.pickTool() == 7 || game.pickTool() == 13)) && !game.auctionOpen() &&
        !saveUiOpen && !mapUiOpen && !infoUi.open && !setupActive && !mini.active() && !slot.active && !wheel.active &&
                       !monthUi.active && !aiUi.open && !tradeUi.open && !optUi.open) {
                int mx = ev.motion.x, my = ev.motion.y;
                double dxs = (mx - lastMx), dys = (my - lastMy);
                lastMx = mx;
                lastMy = my;
                bool lookDrag = false;
                if (viewGroup != 0 && mapLookActive) {
                    mapLookClickPending = false;
                    float mlx = 0, mly = 0;
                    mlx = (float)mx; mly = (float)my;
                    const int mtop = (viewGroup == 1) ? 280 : 80;
                    if (mlx >= 440 && mlx < 640 && mly >= mtop && mly < mtop + 200) {
                        mapLookX = std::clamp((double)(mlx - 440) * 761856.0 / 65536.0, 220.0, 2084.0);
                        mapLookY = std::clamp((double)(mly - mtop) * 761856.0 / 65536.0, 220.0, 2084.0);
                        st.camX = mapLookX;
                        st.camY = mapLookY;
                    }
                    lookDrag = true;
                }
                if (!lookDrag) {
                    Projection p;
                    p.setRotation(st.rot);
                    double invS = 1.0 / (st.zoom * Projection::kScale);
                    double invSk = 1.0 / (st.zoom * Projection::kSquash * Projection::kScale);
                    double dWx = dxs * invS * p.cosA + dys * invSk * p.sinA;
                    double dWy = -dxs * invS * p.sinA + dys * invSk * p.cosA;
                    st.camX -= dWx;
                    st.camY -= dWy;
                }
            } else if (ev.type == SDL_MOUSEMOTION) {
                float lx = 0, ly = 0;
                lx = (float)ev.motion.x; ly = (float)ev.motion.y;
                if (game.pickActive()) pickEdgeUpdate(pickEdgeDirAt(lx, ly)); // M1.55：点选器边缘检测
                {
                    bool inAskBtn = false;
                    if (game.asking()) {
                        const auto k = game.askKind();
                        if (k != Game::AskKind::Shop && k != Game::AskKind::BankAtm &&
                            k != Game::AskKind::BankCounter && k != Game::AskKind::BankChairman &&
                            k != Game::AskKind::Lottery &&
                            k != Game::AskKind::FacilityType && k != Game::AskKind::MagicHouse &&
                            k != Game::AskKind::BirthdayCard && k != Game::AskKind::StealPick &&
                            k != Game::AskKind::SurrenderDeathGod)
                            inAskBtn = lx >= 172 && lx < 268 && ly >= 296 && ly < 344;
                    }
                    if (inAskBtn != askBtnHover) {
                        if (inAskBtn) uiSfx(0);
                        askBtnHover = inAskBtn;
                    }
                }
                if (helpUi.open) {
                    helpUiHover(lx, ly, helpUi); // M2.06：原版無懸停音效
                    toolHover = -1;
                } else if (optUi.open) {
                    // M1.35：原版主選項窗口無懸停回饋；只有是/否確認條（_rich4_ui_yesno）有 UI[0] 懸停音
                    optUi.hover = -1;
                    if (optUi.confirm != 0)
                        optionsConfirmHoverAt(optUi, lx, ly, muteArg ? nullptr : &audio, !muteArg);
                    toolHover = -1;
                } else if (aiUi.open) {
                    aiUiMouseMove(aiUi, lx);
                    toolHover = -1;
                } else {
                    int nh = -1;
                    if (drawUI && ly >= 0 && ly < 40 && lx >= 0 && lx < 440) nh = (int)(lx / 40);
                    if (nh != toolHover) {
            if (nh >= 0 && !setupActive && !saveUiOpen && !mapUiOpen && !infoUi.open && !mini.active() &&
                !slot.active && !wheel.active && !monthUi.active && !game.gameOver())
                            uiSfx(0);
                        toolHover = nh;
                    }
                    // 股市面板按钮悬停音效（UI[0]）；面板打开时不再触发工具列高亮音效
                    if (game.stockOpen()) {
                        int nhs = -1;
                        if (!game.stockClosedScreen() && game.stockView() != 2 && game.stockInputMode() == 0 &&
                            !game.stockCardMode())
                            nhs = stockBtnAt(lx, ly);
                        if (nhs != gStockBtnHover) {
                            if (nhs >= 0) uiSfx(0);
                            gStockBtnHover = nhs;
                        }
                    }
                }
        } else if (ev.type == SDL_MOUSEWHEEL && !game.lotteryDrawActive()) {
                if (helpUi.open) {
                    // M2.07：原版說明窗口回調無 WM_MOUSEWHEEL 分支（rich4_ui_help.asm），滾輪忽略、也不穿透縮放地圖
                }
                // M2.98（用户第 5 项）：原版视野固定，滚轮缩放会改变选卡/选地时的命中范围；
                // 这里不再响应滚轮缩放。
            }
        }
        // keyboard pan（M0.57：使用可重設的游標熱鍵 0 上 /1 右 /2 下 /3 左）
        Projection p;
        p.setRotation(st.rot);
        double step = 8.0 / st.zoom;
        if (!game.asking() && !game.cardPanelOpen() && !game.toolPanelOpen() && !game.stockOpen() &&
            !game.stockDividendScreen() && !game.pickActive() && !game.auctionOpen() && !saveUiOpen && !mapUiOpen && !setupActive &&
            !titleActive &&
            !infoUi.open && !helpUi.open &&
            !festAnimActive &&
        !mini.active() && !slot.active && !wheel.active && !monthUi.active && !aiUi.open && !tradeUi.open && !optUi.open) {
            if (hotkeyHeld(optUi, 3)) { st.camX -= p.cosA * step; st.camY += p.sinA * step; }
            if (hotkeyHeld(optUi, 1)) { st.camX += p.cosA * step; st.camY -= p.sinA * step; }
            if (hotkeyHeld(optUi, 0)) { st.camX -= p.sinA * step; st.camY -= p.cosA * step; }
            if (hotkeyHeld(optUi, 2)) { st.camX += p.sinA * step; st.camY += p.cosA * step; }
        }
        // M1.55：地图点选器的边缘自动卷动（原版 50ms 定时；进入点选时按当前指针位置补一次移动判定）
        if (game.pickActive()) {
            if (!gPickPrevActive) {
                int wx0 = 0, wy0 = 0;
                SDL_GetMouseState(&wx0, &wy0);
                float lx0 = 0, ly0 = 0;
                SDL_RenderWindowToLogical(ren, wx0, wy0, &lx0, &ly0);
                pickEdgeUpdate(pickEdgeDirAt(lx0, ly0));
            }
            pickScrollAdvance(st, 1.0 / 60.0);
        } else {
            pickScrollReset();
        }
        gPickPrevActive = game.pickActive();

    game.setView(st.rot, st.zoom);
        // M1.26：新游戏设置背景滚动（每 100ms +4px，滚动整幅 640px 取模）
        if (setupActive) {
            setupScrollT += 1.0 / 60.0;
            while (setupScrollT >= 0.1) {
                setupScrollT -= 0.1;
                if (!ngUi.transition) setupAdvanceIconFrames(assets, ngUi); // 100ms 拍：底栏图标帧
                ngUi.scroll = (ngUi.scroll + 4) % 640;
                // M1.27：OK 后的自动补位（原版 WM_TIMER 状态 1：每 11 个 100ms tick 动作一次）
                if (ngUi.autoFill) {
                    const int beforeChosen = ngUi.numChosen;
                    if (setupAutoFillTick(ngUi, setupRng)) {
                        ngUi.autoFill = false;
                        setupStartTransition(ngUi); // M1.28：补位完成 → 50ms 过渡（原版状态 1→2）
                        setupTransT = 0.0;
                        uiSfx(5); // M2.04：原版过渡计时器启动时播 Effect#5（rich4.asm:6608-6618）
                    }
                    // M2.03：自動補位每放入一個電腦角色播一次 UI[2]（rich4_new_game.asm:3269-3271）
                    if (ngUi.numChosen != beforeChosen) uiSfx(2);
                }
            }
            // M1.28：OK 后 50ms 过渡（角色格上移、设置面板/玩家图标右移，均离屏后开始游戏）
            if (ngUi.transition) {
                setupTransT += 1.0 / 60.0;
                while (setupTransT >= 0.05) {
                    setupTransT -= 0.05;
                    setupTransitionTick(ngUi);
                    setupAdvanceIconFrames(assets, ngUi);
                    if (setupTransitionFinished(&assets, ngUi)) {
                        finishSetupTransition();
                        break;
                    }
                }
            } else {
                setupTransT = 0.0;
            }
        } else {
            setupScrollT = 0.0;
            setupTransT = 0.0;
        }
        // M1.07/M1.12：商店（09 §7.4）——第 1 阶段说话（≤2000ms/语音结束/点击跳过）→ 第 2 阶段滑入动画 → 第 3 阶段交互
        shopSlideSync(game);
        if (gShopTalking) {
            if ((Uint32)(SDL_GetTicks() - gShopTalkStart) >= kShopTalkMaxMs) shopTalkEnd();
        } else if (shopSliding()) shopSlideTick();
        // M1.17：EXIT 松开后的挥手告别阶段结束 → 真正离开商店（此时 board 才入队告别语音）
        if (gShopByePending && (Uint32)(SDL_GetTicks() - gShopByeStart) >= kShopByeMs) {
            gShopByePending = false;
            game.shopLeave();
        }
        // M1.19：店主脸部动画（50ms 定时器，奇数拍步进；说话 = 招呼/告别/气泡显示中）
        shopFaceUpdate(gShopTalking || gShopByePending ||
                           (game.messageLeft() > 0 && !game.message().empty()),
                       std::clamp(game.shopPage(), 0, 1));
        // M1.23：董事长室台词（2000ms，fcn_0044ee18）——到期自动结束并推进状态；离开董事长室时清理
        if (!(game.asking() && game.askKind() == Game::AskKind::BankChairman)) {
            if (gChairSpeech) gChairSpeech = 0;
            gChairPress = 0;
        } else if (gChairSpeech && (Uint32)(SDL_GetTicks() - gChairSpeechStart) >= kChairSpeechMs) {
            chairSpeechEnd();
        }
        // M1.20/M1.23：银行柜台 / 董事长室脸部动画（50ms / 100ms；说话 = 柜台语音/消息、董事长室台词框显示中）
        bankFaceUpdate((game.asking() && game.askKind() == Game::AskKind::BankCounter) || game.loanReminderActive(),
                       game.asking() && game.askKind() == Game::AskKind::BankChairman,
                       audio.voiceBusy() || (game.messageLeft() > 0 && !game.message().empty()) || game.loanReminderActive(),
                       gChairSpeech != 0);
        // M1.05：卡片使用宣告计时——1500ms 到期执行卡片函数（09 §7.2 / fcn_00441f73）
        if (gCardAnnounce && (Uint32)(SDL_GetTicks() - gCardAnnounceStart) >= kCardAnnounceMs) {
            finishCardAnnounceUi();
        }
        // M1.11：电脑使用卡片/道具宣告（09 §7.2/§7.3）——取走事件并逐条显示 1500ms，
        // 期间暂停 game.update；计时到或任意键/鼠标松开结束。
        {
            auto evs = game.takeAiAnnounceEvents();
            for (const auto &e : evs) gAiAnnouncePending.push_back(e);
        }
        if (gAiAnnounce && (Uint32)(SDL_GetTicks() - gAiAnnounceStart) >= kAiAnnounceMs) finishAiAnnounce();
        if (!gAiAnnounce && !gCardAnnounce && !festAnimActive && !gStartDrop.active && !gGodFx.active && !slot.active && !game.asking() &&
            !gAiAnnouncePending.empty() &&
            !game.gameOver() && !game.bankruptcyActive()) {
        beginAiAnnounce(gAiAnnouncePending.front().first, gAiAnnouncePending.front().second);
        gAiAnnouncePending.erase(gAiAnnouncePending.begin());
        uiSfx(62); // M1.60：电脑卡片/道具宣告 Effect#62（fcn_00441f73）
    }
        // M2.50：被动卡宣告/普通消息框——1500ms 或按键/鼠标松开结束
        if (gPassiveAnnounce && (Uint32)(SDL_GetTicks() - gPassiveAnnounceStart) >= gPassiveAnnounceDurationMs)
            finishPassiveAnnounce(&game);
        if (!gFateUi && !gPassiveAnnounce && !gAiAnnounce && !gCardAnnounce && !festAnimActive && !game.hasPendingFestivalAnim() && !gStartDrop.active &&
            !gGodFx.active && !slot.active && !gNewsUi && !game.asking() &&
            !game.reactionActive() &&
            !gPassiveAnnouncePending.empty() && !game.gameOver() && !game.bankruptcyActive() &&
            !(gPassiveAnnouncePending.front().afterReaction && game.hasQueuedReaction())) {
            const int pid = gPassiveAnnouncePending.front().cardId;
            const int pdur = gPassiveAnnouncePending.front().durationMs;
            const int pxo = gPassiveAnnouncePending.front().xOffset;
            const int pstyle = gPassiveAnnouncePending.front().style;
            beginPassiveAnnounce(pid, std::move(gPassiveAnnouncePending.front().text), pdur, pxo, pstyle,
                                 gPassiveAnnouncePending.front().reactionPlayer,
                                 gPassiveAnnouncePending.front().reactionPrice);
            gPassiveAnnouncePending.erase(gPassiveAnnouncePending.begin());
            if (gPassiveAnnounceCardId != 0) uiSfx(62); // fcn_00441f73 播 Effect#62
        }
        // M2.61：原版新闻窗口——显示 2400ms（fcn_004544f6 0x960），等待期间暂停游戏推进。
        if (gNewsUi && (Uint32)(SDL_GetTicks() - gNewsUiStart) >= 2400 && (muteArg || !audio.voiceBusy()))
            newsUiFinish(game);
        {
            for (const auto &nd : game.takeNewsDisplayEvents()) gNewsUiPending.push_back(nd);
        }
        if (!gNewsUi && !gFateUi && !gNewsUiPending.empty() && !gPassiveAnnounce && !gAiAnnounce && !gCardAnnounce && !festAnimActive &&
            !gStartDrop.active && !gGodFx.active && !slot.active && !game.asking() && !game.gameOver() && !game.bankruptcyActive()) {
            newsUiStart(gNewsUiPending.front());
            gNewsUiPending.erase(gNewsUiPending.begin());
        }
        // M2.85：原版命运全屏卡（fcn_0044db81）——卡片 1.6s → 执行效果 → 0.8s；两段均可跳过。
        if (gFateUi && !gFateUiApplied && (Uint32)(SDL_GetTicks() - gFateUiStart) >= 1600) {
            if (game.hasPendingFate()) game.applyPendingFate();
            gFateUiApplied = true;
        }
        if (gFateUi && gFateUiApplied && (Uint32)(SDL_GetTicks() - gFateUiStart) >= 2400) fateUiClose();
        {
            for (const auto &fd : game.takeFateDisplayEvents()) gFateUiPending.push_back(fd);
        }
        if (!gFateUi && !gFateUiPending.empty() && !gPassiveAnnounce && !gNewsUi && !gAiAnnounce && !gCardAnnounce && !festAnimActive &&
            !gStartDrop.active && !gGodFx.active && !slot.active && !game.asking() && !game.gameOver() && !game.bankruptcyActive()) {
            fateUiStart(gFateUiPending.front());
            gFateUiPending.erase(gFateUiPending.begin());
        }
        // M1.16：神明附身宣告（11 §3.2 / fcn_0040e2a2）——事件到达后播放 Data#540..551 FLC + 白字 2400ms，
        // 期间暂停 game.update；FLC 阶段不可跳过，文字阶段任意键/鼠标按下跳过。
        {
            auto gevs = game.takeGodFxEvents();
            if (game.animationEnabled())
                for (const auto &e : gevs) gGodFxPending.push_back(e);
        }
        if (gGodFx.active) {
            gGodFx.time += 1.0 / 60.0;
            if (gGodFx.time >= gGodFx.flcDur + 2.4) {
                gGodFx.active = false;
                game.finishGodFxEffect();
                // M2.97：神明一次性效果可能立刻产生消息框，先收入待显示队列，
                // 避免同一帧先排队的反应台词越过消息框先播。
                for (auto &pe : game.takePassiveAnnounceEvents())
                    gPassiveAnnouncePending.push_back(std::move(pe));
            }
        }
        // M2.97：交互询问（买地/升级/选卡等）与神明附身动画、拉霸期间，
        // 角色反应气泡/语音、消息框都必须等待；原版事件→提问→消息框→角色情绪的顺序。
        const bool passiveBeforeReaction = !gPassiveAnnouncePending.empty() &&
            !gPassiveAnnouncePending.front().afterReaction && !game.reactionActive();
        // M0.59 角色反应台词（对话气泡）：播放期间暂停游戏推进，等待语音播完且至少 1 秒（09 §6.3）
        if (!gPassiveAnnounce && !gNewsUi && !gFateUi && !gGodFx.active && !slot.active && !wheel.active &&
            !game.asking() && !gCardAnnounce && !gAiAnnounce && !gStartDrop.active && !gStageClear.active &&
            !gPlayAgainUi && !festAnimActive && !passiveBeforeReaction) {
            if (game.reactionActive()) {
                game.pollReaction(1.0 / 60.0);
                if (game.reaction().msLeft <= 0.0 && !audio.voiceBusy()) game.endReaction();
            } else {
                int rv = game.pollReaction(1.0 / 60.0);
                if (rv >= 0 && !muteArg) audio.playVoice(rv);
            }
        }
        // 2026-12-27 送医/入狱（用户反馈：以前人物与镜头会立刻瞬移到医院/监狱，救护车/警车抓空气）：
        // 事件台词播完后才让 Game 传送人物并排队救护车/警车 Flc；通关/破产等流程为安全起见一并等待。
        if (game.custodyWaitingReaction() && !game.reactionActive() && !game.hasQueuedReaction() &&
            !gPassiveAnnounce && gPassiveAnnouncePending.empty() && !gNewsUi && gNewsUiPending.empty() &&
            !gFateUi && gFateUiPending.empty() && !gCardAnnounce && !gAiAnnounce &&
            !gGodFx.active && gGodFxPending.empty() && !gStartDrop.active && !gStageClear.active &&
            !gPlayAgainUi && !slot.active && !wheel.active && !festAnimActive &&
            !game.hasPendingFestivalAnim() && !game.hasPendingFxAnim() &&
            !saveUiOpen && !mapUiOpen && !infoUi.open && !helpUi.open && !setupActive && !titleActive &&
            !mini.active() && !monthUi.active && !aiUi.open && !tradeUi.open && !optUi.open &&
            !shopSliding() && !gShopTalking && !gShopByePending &&
            !game.gameOver() && !game.bankruptcyPending() && !game.bankruptcyAuctionActive()) {
            game.advanceCustodyAfterReaction();
        }
        const bool reactionHold = game.reactionActive();
        // M3.35: magic-house "three fate cards" queue - start the next target only after
        // the current target's message, fate cards, asks and reactions have all finished.
        if (game.magicFateActive() && !game.hasPendingFate() && !game.asking() &&
            !gPassiveAnnounce && gPassiveAnnouncePending.empty() &&
            !gFateUi && gFateUiPending.empty() &&
            !gNewsUi && gNewsUiPending.empty() && !gCardAnnounce && !gAiAnnounce &&
            !game.reactionActive() && !game.hasQueuedReaction() &&
            !gGodFx.active && gGodFxPending.empty() && !gStartDrop.active && !gStageClear.active &&
            !slot.active && !wheel.active && !festAnimActive && !game.hasPendingFestivalAnim() &&
            !saveUiOpen && !mapUiOpen && !infoUi.open && !helpUi.open && !setupActive && !titleActive &&
            !mini.active() && !monthUi.active && !aiUi.open && !tradeUi.open && !optUi.open &&
            !shopSliding() && !gShopTalking && !gShopByePending && !gPlayAgainUi &&
            !game.gameOver() && !game.bankruptcyPending() && !game.bankruptcyAuctionActive()) {
            game.beginNextMagicFateTarget();
        }
        // M1.08：破产 Data#555 动画期间仍要让 game.update 推进 2s 计时；破产拍卖期间同理。
        const bool bankruptBypass = game.bankruptcyPending() || game.bankruptcyAuctionActive();
        if (!game.magicFateActive() && !game.custodyWaitingReaction() && !game.custodyAnimating() &&
            !gGodFx.active && !reactionHold && !game.hasQueuedReaction() && !game.asking() && !festAnimActive && !gCardAnnounce && !gAiAnnounce && !gPassiveAnnounce && !gNewsUi && !gFateUi && !gStartDrop.active &&
            !saveUiOpen && !mapUiOpen && !infoUi.open && !helpUi.open && !setupActive && !mini.active() && !slot.active &&
            !wheel.active && !monthUi.active && !aiUi.open && !tradeUi.open && !optUi.open && !shopSliding() && !gShopTalking &&
            !gShopByePending &&
            !gPlayAgainUi && !gStageClear.active && !game.gameOver() && game.animationEnabled() && !gGodFxPending.empty()) {
            const int gg = gGodFxPending.front().second;
            gGodFxPending.erase(gGodFxPending.begin());
            beginGodFx(assets, gg);
            if (int sid = godFxSfx(gg); sid > 0 && !muteArg) audio.playSfx(sid);
        }
        // M1.06：开局空降（11 §6.4）——每位玩家首回合开始时播放 Data#(559+角色)，期间不推进游戏。
        if (gStartDrop.active) {
            const FlcAnimation *fa = startDropAnim(assets, game, gStartDrop.player);
            gStartDrop.time += 1.0 / 60.0;
            if (!fa || gStartDrop.time >= startDropSeconds(fa)) finishStartDropPlayer(game);
        } else if (gDropEnabled && game.phase() == Game::Phase::Idle && !game.asking()) {
            const int cur = game.current();
            if (cur >= 0 && cur < game.numPlayers() && gStartDrop.pending[cur]) beginStartDrop(game, cur);
        }
        if (!saveUiOpen && !mapUiOpen && !infoUi.open && !helpUi.open && !setupActive && !titleActive && !mini.active() && !slot.active && !wheel.active &&
            (!festAnimActive || bankruptBypass) && !monthUi.active && !aiUi.open && !tradeUi.open && !optUi.open && (!reactionHold || bankruptBypass) && !gCardAnnounce && !gAiAnnounce && !gPassiveAnnounce && !gNewsUi && !gFateUi &&
            !gStartDrop.active && !shopSliding() && !gShopTalking && !gShopByePending && !gStageClear.active && !gGodFx.active)
        {
            // M1.91/M1.96：原版拍賣結果語音等待（fcn_0044ee18 逾時 0x7d0=2.0s 輪詢 / fcn_004544f6）——語音未播完且已到 2.0 秒時凍結本幀，
            // 使等待 = max(語音長, 2.0s)；無頭/靜音（voiceBusy=false）路径与原先一致。
            double gdt = 1.0 / 60.0;
            if (game.auctionOpen() && !game.auctionRunning() &&
                game.auctionResultStage() >= 1 && audio.voiceBusy() && game.auctionResultElapsed() >= 2.0)
                gdt = 0.0;
            // M2.05/M2.13：樂透開獎所有台詞階段原版等待 = max(2.0s 訊息計時, 語音長)
            // （rich4_ui_letou.asm fcn_0043010c 每个 50ms tick 先 fcn_0044ee18(0)，返回 0 不推进状态）
            if (gdt != 0.0 && game.lotteryDrawActive()) {
                const LotteryDraw &ld = game.lotteryDraw();
                const bool speechStage =
                    ld.stage == 0 || ld.stage == 1 ||
                    (ld.stage == 3 && ld.winner >= 0) ||
                    (ld.stage == 4 && ld.winner < 0) ||
                    (ld.stage == 5 && ld.winner < 0) ||
                    (ld.winner >= 0 && ld.stage >= 6 && ld.stage <= 8) ||
                    (ld.winner < 0 && (ld.stage == 6 || ld.stage == 7));
                if (speechStage && ld.stageFrame >= 120 && (audio.voiceBusy() || game.hasQueuedVoice()))
                    gdt = 0.0;
            }
            if (game.tollFlashPending()) game.tickLandFlash(gdt);
            else game.update(gdt);
        }
        for (auto &pe : game.takePassiveAnnounceEvents())
            gPassiveAnnouncePending.push_back(std::move(pe));
        if (game.auctionOpen())
            gAuctionFace.advance(1.0 / 60.0,
                                 gAuctionSpeakForced || auctionSpeechActiveNow(game),
                                 gAuctionSpeakForced || auctionSpeakingNow(game));
        else gAuctionFace.reset();
        shopSlideSync(game); // M1.07：本帧 update 中刚打开商店时立即进入滑入起点（避免闪一帧终态）
        // M2.12 魔法屋原版状态机（rich4_magic_house.asm fcn_004325c2 WM_TIMER 100ms）
        if (game.asking() && game.askKind() == Game::AskKind::MagicHouse)
            magicUiTick(gMagicUi, game, audio, assets, 1.0 / 60.0);
        // M2.36 死神召唤：台词 #0042/#0043（≥2s 且語音完）→ 頭像選擇 → #0041 → Panel#20 施法 FLC/Effect#59
        if (game.asking() && game.askKind() == Game::AskKind::SurrenderDeathGod)
            surrenderUiTick(game, gSdUi, 1.0 / 60.0, assets, muteArg ? nullptr : &audio,
                            !muteArg && audio.voiceBusy(), !muteArg && game.hasQueuedVoice());
        // M2.70 探视(保释)完成台词：医院 #0129 → 1.8s → #0130 → 1.8s → 关闭。
        bailUiTick(game, muteArg, muteArg ? false : audio.voiceBusy());
        // M2.98：m_voicePending 必须等消息气泡真正出现在画面上才播；
        // 宣告/命运/新闻等全屏面板会盖住棋盘消息框，提前接入会导致“语音说下一句、气泡显示上一句”。
        {
            const bool msgOnScreen = game.messageLeft() > 0 && !game.message().empty() &&
                !gPassiveAnnounce && !gCardAnnounce && !gAiAnnounce && !gFateUi && !gNewsUi &&
                !gGodFx.active && !slot.active && !wheel.active && !gStartDrop.active &&
                !gStageClear.active && !gPlayAgainUi && !festAnimActive && !game.asking() &&
                !gShopTalking && !gShopByePending;
            int vid = game.peekVoiceId();
            if (vid >= 0 && (muteArg || msgOnScreen)) {
                game.clearVoiceId();
                if (!muteArg) audio.playVoice(vid);
            }
        }
        int qv = -1;
        if (muteArg) {
            while (game.takeQueuedVoice(qv)) {}
        } else if (!audio.voiceBusy() && gPassiveAnnouncePending.empty() && gNewsUiPending.empty() &&
                   gFateUiPending.empty() && game.takeQueuedVoice(qv)) {
            audio.playVoice(qv);
        }
        if (audio.voiceBusy() && game.messageLeft() > 0) game.extendMessage(1.0 / 60.0); // 语音播完才计时结束消息
        if (gShopTalking && !audio.voiceBusy() && (Uint32)(SDL_GetTicks() - gShopTalkStart) >= 400)
            shopTalkEnd(); // M1.12：第 1 阶段语音结束（至少显示 400ms）→ 进入滑入（第 2 阶段）
        int fxRes = 0, fxSfx = 0, fxX = 0, fxY = 40;
        bool hasFxAnim = game.takeFestivalAnim(fxRes, fxSfx);
        if (!hasFxAnim) hasFxAnim = game.takeFxAnim(fxRes, fxSfx, fxX, fxY);
        if (hasFxAnim) {
            festAnimRes = fxRes;
            festAnimSfx = fxSfx;
            festAnimX = fxX;
            festAnimY = fxY;
            if (festAnimSfx > 0 && !muteArg) audio.playSfx(festAnimSfx);
            if (game.animationEnabled() && festAnimRes > 0) {
                festAnimActive = true;
                festAnimTime = 0.0;
                if (game.custodyAnimating() && festAnimRes == game.custodyFxRes())
                    game.markCustodyFxStarted();
                std::printf("flc res=%d sfx=%d at (%d,%d)\n", festAnimRes, festAnimSfx, festAnimX, festAnimY);
                std::fflush(stdout);
            } else {
                festAnimActive = false;
                game.clearFxFocus();
            }
        }
        if (festAnimActive) {
            festAnimTime += 1.0 / 60.0;
            double total = 2.0;
            if (const FlcAnimation *fa = assets.flc(Archive::Data, festAnimRes)) {
                if (!fa->frames.empty())
                    total = (double)fa->frames.size() * (fa->delayMs > 0 ? (int)fa->delayMs : 100) / 1000.0;
            }
            if (festAnimTime >= total) {
                festAnimActive = false;
                if (game.custodyAnimating() && festAnimRes == game.custodyFxRes())
                    game.finishCustodyAnimation();
                else
                    game.clearFxFocus();
            }
            // 2026-12-31 用户反馈：救护车/警车抓走动画必须完整播完再切到医院/监狱。
            // 原版 flags 的 redo 帧（救护车 30、警车 18）用于角色消失，不再提前结束整段 FLC。
        }
        if (gStageClear.active) {
            // M1.15：过关画面 50ms 定时器（fcn_004060e9 WM_TIMER）推进；state==1 收尾
            gStageClear.acc += 1.0 / 60.0;
            while (gStageClear.acc >= 0.05) {
                gStageClear.acc -= 0.05;
                stageClearTick(gStageClear);
                if (gStageClear.state == 1) break;
            }
            if (gStageClear.state == 1) {
                // M1.28：回到新游戏设置前复位界面几何与过渡状态（保留选项/角色选择）
                ngUi.transition = false;
                ngUi.autoFill = false;
                ngUi.pressed = 0;
                ngUi.dropRow = -1;
                ngUi.dropHover = -1;
                ngUi.hoverHit = -1;
                ngUi.hoverChar = -1;
                ngUi.gridY = 10;
                ngUi.panelX = 445;
                for (int &f : ngUi.iconFrame) f = 0;
                setupLayoutIcons(ngUi);
                if (gStageClear.picked >= 0) ngUi.mapIdx = gStageClear.picked & 3; // 下一张地图（0..3）
                gStageClear.active = false;
                // M1.45：原版过关画面结束后按结束码回到新游戏设置（code 2）或主菜单（code 3）
                if (gStageClear.after == 1) {
                    setupActive = false;
                    titleActive = true;
                    titleHover = -1;
                } else {
                    setupActive = true;
                }
            }
        }
        // M1.13：游戏结束后的原版流程（01 §8.3）——失败流程先播 Data#556 再弹「PLAY AGAIN?」；
        // 结束码 4 打开读档界面；结束码 2 显示过关画面（M1.15）；结束码 1/3 回标题主菜单（M1.18）。
        if (game.gameOver() && !gEndFlowHandled) {
            if (game.failureFlow()) {
                if (!festAnimActive && !game.reactionActive() && !gCardAnnounce && !gAiAnnounce && !gPassiveAnnounce && !gPlayAgainUi && !gFateUi && !gNewsUi) {
                    gPlayAgainUi = true;
                    gPlayAgainStart = SDL_GetTicks();
                }
            } else {
                gEndFlowHandled = true;
                const EndFlowAction act = endFlowAction(game, gmap);
                if (act == EndFlowAction::LoadDialog) {
                    saveUiMode = 1; // 读档
                    saveUiHover = -1;
                    refreshSaveSlots();
                    saveUiOpen = true;
                    noDismissUntil = SDL_GetTicks() + 150;
                } else if (act == EndFlowAction::StageClearNewGame || act == EndFlowAction::StageClearTitle) {
                    // 单人人类过关：标记本阶段地图通关并进入原版过关画面（fcn_004075c1 / fcn_004060e9）
                    stageClearStart(game, gmap, act == EndFlowAction::StageClearTitle ? 1 : 0);
                } else if (act == EndFlowAction::Ending) {
                    // 四图全通结局：原版按顺序播放 END%02d.AVI + THANKS.AVI 或 END.AVI + OVER.AVI，
                    // 这里播放预解码后的 .r4v/.wav（不可跳过），播完退出。
                    const int stage = gmap >> 2;
                    const int ci = [&]() {
                        for (int i = 0; i < game.numPlayers(); ++i) {
                            const PlayerState &p = game.player(i);
                            if (p.active && !p.bankrupt) return p.character;
                        }
                        return 0;
                    }();
                    std::printf("ending: stage=%d avi=%s exit=1\n", stage, endingAviLog(stage, ci));
                    std::fflush(stdout);
                    beginEndingPlayback(stage, ci);
                } else {
                    setupActive = false;
                    titleActive = true;
                    titleHover = -1;
                }
            }
        }
        if (gPlayAgainUi && (Uint32)(SDL_GetTicks() - gPlayAgainStart) >= kPlayAgainTimeoutMs) {
            gPlayAgainUi = false;
            if (game.failureFlow()) game.resolveFailureFlow(false); // 超时 → 返回 1（回主画面）
        }
        if (!monthUi.active && game.monthReportOpen() && !gGodFx.active && !setupActive && !saveUiOpen && !mapUiOpen && !infoUi.open && !helpUi.open &&
        !mini.active() && !slot.active && !wheel.active && !festAnimActive && !aiUi.open && !tradeUi.open && !optUi.open &&
        !gPassiveAnnounce && gPassiveAnnouncePending.empty() && !gNewsUi && gNewsUiPending.empty() &&
        !gFateUi && gFateUiPending.empty() && !gCardAnnounce && !gAiAnnounce && !gStartDrop.active &&
        !gStageClear.active && !gPlayAgainUi && !game.asking() && !game.reactionActive() && !game.hasQueuedReaction() &&
        !game.custodyWaitingReaction() && !game.custodyAnimating() && !game.hasPendingFestivalAnim() &&
        !game.hasPendingFxAnim() && !game.hasPendingFate() && !game.magicFateActive()) {
        monthUiStart(monthUi, game, assets);
        }
        if (monthUi.active) monthUiUpdate(monthUi, 1.0 / 60.0, false, game, audio);
        if (monthUi.active) monthUiFaceUpdate(monthUi, 1.0 / 60.0); // M1.21 脸部 100ms 一拍
        monthUiAudio(monthUi, audio);
        if (game.miniGamePending() && !mini.active() && !gGodFx.active && !setupActive && !saveUiOpen && !mapUiOpen && !infoUi.open && !helpUi.open &&
            !monthUi.active && !festAnimActive && !aiUi.open && !tradeUi.open && !optUi.open) {
            const PlayerState &cp = game.player(game.current());
            int wmx = 0, wmy = 0;
            SDL_GetMouseState(&wmx, &wmy);
            float lx = 0, ly = 0;
            SDL_RenderWindowToLogical(ren, wmx, wmy, &lx, &ly);
            mini.start(game.miniGameKind(), cp.character,
                       (uint32_t)(SDL_GetTicks() * 2654435761u + 7u + (unsigned)game.current()), (int)lx);
            if (mini.kind() == 8) {
                giftPrevMouseX = (int)lx;
                giftSeenTicks = mini.debugTicks();
            }
        }
        if (mini.active()) {
            int wmx = 0, wmy = 0;
            SDL_GetMouseState(&wmx, &wmy);
            float lx = 0, ly = 0;
            SDL_RenderWindowToLogical(ren, wmx, wmy, &lx, &ly);
            mini.setMouseX((int)lx);
            mini.update(1.0 / 60.0);
            if (mini.kind() == 8 && mini.debugTicks() != giftSeenTicks) {
                giftSeenTicks = mini.debugTicks();
                if (mini.debugStage() == 2 && !mini.debugGiftBoom()) {
                    if (giftPrevMouseX < 0) giftPrevMouseX = (int)lx;
                    const int warp = giftMouseWarpTarget(giftPrevMouseX, (int)lx);
                    if (warp >= 0) {
                        int wx = 0, wy = 0;
                        SDL_RenderLogicalToWindow(ren, (float)warp, ly, &wx, &wy);
                        SDL_WarpMouseInWindow(win, wx, wy);
                        giftPrevMouseX = warp;
                    }
                }
            }
            if (mini.finished()) {
                int sc = mini.score();
                int kind = mini.kind();
                mini.stop();
                game.finishMiniGame(sc);
                std::printf("minigame kind=%d score=%d\n", kind, sc);
            }
        }
        // ---- 财神/穷神拉霸（M0.28）：附身挂起后由这里驱动 ----
        if (game.slotPending() && !slot.active && !gGodFx.active && !game.asking() && !game.reactionActive() &&
            !game.hasQueuedReaction() && !gPassiveAnnounce && !gNewsUi && !gFateUi && !gCardAnnounce && !gAiAnnounce &&
            !setupActive && !saveUiOpen && !mapUiOpen && !infoUi.open && !helpUi.open &&
            !monthUi.active && !festAnimActive && !aiUi.open && !tradeUi.open && !optUi.open) {
            slot.active = true;
            slot.god = game.slotGod();
            slot.big = (slot.god == 2 || slot.god == 6);
            slot.human = game.slotHuman();
            slot.waitFrames = 0;
            slot.pulled = false;
            slot.pull = 39;
            slot.frame = 0;
            for (int r = 0; r < 4; ++r) slot.fakePos[r] = r * 3;
            slot.lastMs = SDL_GetTicks();
            slot.infoText = slotTextForGod(slot.god);
            if (slot.infoText.empty()) slot.infoText = game.message();
            slot.run = SlotRun();
        }
        if (slot.active) {
            const Uint64 now = SDL_GetTicks();
            while (slot.active && now - slot.lastMs >= 30) {
                slot.lastMs += 30;
                if (!slot.pulled) {
                    ++slot.waitFrames;
                    for (int r = 0; r < 4; ++r) slot.fakePos[r] = (slot.fakePos[r] + 1) % 20;
                    if (!slot.human && slot.waitFrames >= 39) {
                        slot.run = runSlotMachine([&]() { return game.gameRandom(); }, slot.big, 39);
                        slot.pulled = true;
                        slot.pull = 39;
                        slot.frame = 39;
                        audio.playSfx(1);
                    }
                } else if (slot.frame < slot.run.end) {
                    ++slot.frame;
                    if (slot.frame >= slot.run.end) {
                        const int amount = slot.run.amount;
                        const int gid = slot.god;
                        slot.active = false;
                        game.finishSlotMachine(amount);
                        std::printf("slot god=%d amount=%d\n", gid, amount);
                    }
                } else {
                    break;
                }
            }
        }
        // ---- 转盘（M1.00，02 §4.4）：挂起后由这里驱动 ----
        if (game.wheelPending() && !wheel.active && !slot.active && !gGodFx.active && !setupActive && !saveUiOpen && !mapUiOpen &&
            !infoUi.open && !helpUi.open && !monthUi.active && !festAnimActive && !aiUi.open && !tradeUi.open &&
            !optUi.open && !game.lotteryDrawActive()) {
            wheel.active = true;
            wheel.kind = game.wheelKind();
            wheel.name = game.wheelName();
            wheel.start = ((game.wheelStartCell() % 12) + 12) % 12;
            wheel.stop = 39;
            wheel.run = WheelRun();
            wheel.frame = 0;
            wheel.pressed = false;
            wheel.shotCell = -1;
            if (game.current() >= 0 && game.current() < game.numPlayers()) {
                const PlayerState &cp = game.player(game.current());
                wheel.human = !cp.ai && cp.sleepwalkDays == 0;
            } else {
                wheel.human = false;
            }
            wheel.lastMs = SDL_GetTicks();
        }
        if (wheel.active) {
            const Uint64 now = SDL_GetTicks();
            while (wheel.active && now - wheel.lastMs >= 36) {
                wheel.lastMs += 36;
                ++wheel.frame;
                if (!wheel.pressed) {
                    if (!wheel.human && wheel.frame >= 39) {
                        wheel.stop = 39;
                        wheel.pressed = true;
                        wheel.run = runWheel(wheel.kind, wheel.start, 39);
                        audio.playSfx(1);
                    }
                } else if (!wheel.run.cells.empty() && wheel.frame >= wheel.run.end) {
                    wheelClose();
                }
            }
        }
        if (game.takeAutoSaveFlag()) {
            // M1.08：破产流程（555 动画/资产拍卖）进行中不存档
            if (optUi.autosave && !game.gameOver() && !game.bankruptcyActive()) {
                std::error_code ec;
                std::filesystem::create_directories("rich4_saves", ec);
                game.saveToFile("rich4_saves\\SAVE0.DAT");
                refreshSaveSlots();
            }
        }
        // ---- audio (M0.26) ----
        for (int id : game.takeSfxEvents()) audio.playSfx(id);
        for (int id : mini.takeSfx()) audio.playSfx(id);
        {
            int loopId = -1;
            if (!setupActive && !saveUiOpen && !mapUiOpen && !infoUi.open && !game.gameOver() && !slot.active &&
                !aiUi.open && !optUi.open && !helpUi.open) {
                if (game.phase() == Game::Phase::Move && game.remainingSteps() > 0) {
                    const PlayerState &mp = game.player(game.current());
                    int veh = mp.vehicle;
                    loopId = veh == 1 ? 45 : (veh == 2 ? 46 : (veh == 3 ? 53 : 44));
                    // 12-audio §2.2：水路节点使用快艇循环声 Effect#47（槽 15）。
                    if (game.map() && mp.node > 0 && mp.node < (int)game.map()->nodes.size() &&
                        (game.map()->nodes[(size_t)mp.node].state & 0x80000000u) && mp.sleepwalkDays == 0)
                        loopId = 47;
                } else if (game.phase() == Game::Phase::ToolMove) {
                    loopId = 38; // 機器娃娃走路
                }
            }
            if (mini.active()) loopId = mini.loopSfx();
            if (slot.active && (!slot.pulled || slot.frame < slot.run.result)) loopId = 51;
            if (wheel.active && (wheel.run.result < 0 || wheel.frame < wheel.run.result)) loopId = 52;
            if (tradeUi.open) loopId = -1;
            if (optUi.open) loopId = -1;
            if (loopId != curLoopSfx) {
                if (curLoopSfx >= 0) audio.setLoopSfx(curLoopSfx, false);
                curLoopSfx = loopId;
                if (curLoopSfx >= 0) audio.setLoopSfx(curLoopSfx, true);
            }
        }
        {
        if (optUi.open) {
            // 原版选项窗口打开时继续播放当前音乐；曲目列表只在点击时切换背景曲，
            // 高亮行来自当前实际播放的背景曲（fcn_00454f5b）。
            if (!muteArg) {
                if (audio.theme() == 0) {
                    const int bi = audio.backgroundIndex();
                    optUi.preview = bi >= 1 ? std::clamp(bi, 1, 8) - 1 : -1;
                } else {
                    optUi.preview = -1;
                }
            }
        } else {
            int wantTheme = 0;
            if (aiUi.open || tradeUi.open) wantTheme = 0;
            else if (game.festivalMusic() != 0) wantTheme = game.festivalMusic() + 1; // 原版 0 基表 13/14 -> MIDI14-1/MIDI14-2
            else if (game.lotteryDrawActive()) wantTheme = 9; // 开奖 MIDI09（12-audio §1.2）
            else if (monthUi.active) wantTheme = 10;
            else if (mini.active()) wantTheme = mini.theme();
            else if (titleActive) wantTheme = 1; // M1.18 标题画面 MIDI01（ui_main.asm:483）
            else if (setupActive) wantTheme = 2;
            else if (game.shopOpen()) wantTheme = 7;
            else if (askingUsesMagicMusic(game)) wantTheme = 8; // M2.38：魔法屋/召唤死神 MIDI08
            else if (game.asking() && game.askKind() == Game::AskKind::Lottery) wantTheme = 7; // 乐透购买 MIDI07
            else if (game.asking() && (game.askKind() == Game::AskKind::BankCounter ||
                                       game.askKind() == Game::AskKind::BankChairman || bankPrompt != 0))
                wantTheme = 5;
            else if (game.asking() && game.askKind() == Game::AskKind::Bail)
                wantTheme = game.bailHospital() ? 17 : 16;
            else if (game.auctionOpen()) wantTheme = 6;
            else if (game.gameOver()) wantTheme = 7;
            if (wantTheme == 0 && !setupActive && !titleActive) audio.playBackground(0);
            audio.setTheme(wantTheme);
        }
            audio.pump();
        }
        if (game.asking() && !wasAsking && game.askKind() == Game::AskKind::MagicHouse) {
            if (!gMagicMaskLoaded) {
                gMagicMaskLoaded = true;
                std::vector<uint8_t> raw;
                if (assets.archive(Archive::Panel).readResource(19, raw) && raw.size() >= 640u * 480u)
                    gMagicMask.assign(raw.begin(), raw.begin() + 640 * 480);
            }
            gMagicUi = MagicUiState();
            gMagicUi.step = 1;
            gMagicUi.lineId = 37;
            gMagicUi.lineTime = 0.0;
            audio.stopVoice();
            game.clearVoiceQueue();
            game.enqueueVoice(37);
        }
        if (game.asking() && !wasAsking && game.askKind() == Game::AskKind::SurrenderDeathGod)
            gSdUi = SurrenderUiState();
        if (game.asking() && !wasAsking && game.askKind() != Game::AskKind::BankAtm &&
            game.askKind() != Game::AskKind::BankCounter && game.askKind() != Game::AskKind::BankChairman &&
            game.askKind() != Game::AskKind::Shop && game.askKind() != Game::AskKind::StockAmount) {
            if (game.askKind() != Game::AskKind::MagicHouse) {
            // question popped up: original moves the cursor into the dialog (194,318) and ignores drags
            mouseDown = false;
            int wx = 0, wy = 0;
            // M1.09：遙控骰子面板的指针落在面板中央 (220,320)（09 §7.5）
            // M1.58：嫁禍對象對話框 WM_401 SetCursorPos(220,320)（fcn_0043ff56）
            // M2.11：设施类别选单 fcn_0043fae4 / 研究所研发 fcn_004402d7 的 WM_401 也 SetCursorPos(220,320)
            const bool centerWarp = game.askKind() == Game::AskKind::DiceSelect ||
                                    game.askKind() == Game::AskKind::PassiveJiaHuoPick ||
                                    game.askKind() == Game::AskKind::FacilityType ||
                                    game.askKind() == Game::AskKind::Research;
            const float warpX = centerWarp ? 220.0f : 194.0f;
            const float warpY = centerWarp ? 320.0f : 318.0f;
            SDL_RenderLogicalToWindow(ren, warpX, warpY, &wx, &wy);
            SDL_WarpMouseInWindow(win, wx, wy);
            if (game.askKind() == Game::AskKind::DiceSelect) gDiceHover = -1;
            }
        }
        wasAsking = game.asking();
        // M1.49：原版 fcn_0045367e WM_CREATE 把游標移到確認框 (left+22, top+22) = (294,198)
        if (optUi.confirm != 0 && !wasOptConfirm) {
            int wx = 0, wy = 0;
            SDL_RenderLogicalToWindow(ren, 294.0f, 198.0f, &wx, &wy);
            SDL_WarpMouseInWindow(win, wx, wy);
        }
        wasOptConfirm = optUi.confirm != 0;
        // M1.80：原版 fcn_0045367e WM_401 SetCursorPos(left+0x16, top+0x16) = (294,238)
        if (tradeUi.open && tradeUi.detailConfirm && !wasTradeDetailConfirm) {
            int wx = 0, wy = 0;
            SDL_RenderLogicalToWindow(ren, 294.0f, 238.0f, &wx, &wy);
            SDL_WarpMouseInWindow(win, wx, wy);
        }
        wasTradeDetailConfirm = tradeUi.open && tradeUi.detailConfirm;
        // M1.25：一级市场认股询问（AskKind::StockAmount）沿用原版数量键盘（fcn_00453544，0..上限）
        if (game.asking() && game.askKind() == Game::AskKind::StockAmount && !gKeypad.open) {
            keypadOpen((long long)game.stockSubscribeMax());
            gKeypadPurpose = 2;
        }
        if ((!game.asking() || game.askKind() != Game::AskKind::StockAmount) && gKeypadPurpose == 2) {
            gKeypadPurpose = 0;
            keypadClose();
        }
        if (gKeypadPurpose == 1 && (!game.stockOpen() || game.stockInputMode() == 0)) {
            gKeypadPurpose = 0;
            keypadClose();
        }
        if (!game.asking()) gBankHover = 0;
        if (!game.asking() || game.askKind() != Game::AskKind::BankAtm) {
            gAtmPressIdx = -1;
            gAtmSliderDrag = false;
        }
        if (!game.stockOpen() || game.stockClosedScreen() || game.stockView() == 2 ||
            game.stockInputMode() != 0 || game.stockCardMode()) {
            gStockBtnHover = -1;
            gStockBtnPress = -1;
        }
        {
            static bool wasBailAsk = false;
            const bool bailNow = game.asking() && game.askKind() == Game::AskKind::Bail;
            if (bailNow && !wasBailAsk) {
                gBailUi = BailUiState();
                gBailMsg = 0;
            }
            wasBailAsk = bailNow;
        }
        // M2.98：小地圖觀察模式只在回合待機時有效；一旦擲骰/進入行動或提問流程，
        // 立刻回正到當前行動者（使用者：擲骰前移動小地圖視野，擲骰後不回正）。
        if (mapLookActive &&
            (game.phase() != Game::Phase::Idle || game.asking() || titleActive || setupActive)) {
            mapLookActive = false;
            mapLookClickPending = false;
            if (game.current() >= 0 && game.current() < game.numPlayers()) {
                const PlayerState &cp = game.player(game.current());
                st.camX = cp.x;
                st.camY = cp.y;
            }
        }
        if (follow) {
            if (gMissileMapView) {
                st.camX = ground.width * 0.5;
                st.camY = ground.height * 0.5;
            } else if (game.custodyWaitingReaction() || game.custodyAnimating()) {
                // 2026-12-27 用户反馈：送医/入狱时镜头必须先留在事发地看救护车/警车，
                // 动画结束后再跟随被传送到医院/监狱的角色看事件台词。
                st.camX = game.custodyCamX();
                st.camY = game.custodyCamY();
            } else if (game.fxFocusActive()) {
                // M3.41：拆除卡/机器工人等目标型动画播放时把镜头聚焦到目标位置。
                st.camX = game.fxFocusX();
                st.camY = game.fxFocusY();
            } else if (game.newsFocusActive()) {
                // 新闻毁房/外星人攻击：镜头切到被毁地块，停留片刻后再回到行动者。
                st.camX = game.newsFocusX();
                st.camY = game.newsFocusY();
            } else if (game.landFlashActive()) {
                // 同街区过路费联动：镜头先框住整组地块再结算（02 §3.3）。
                const auto &fl = game.flashLands();
                if (!fl.empty()) {
                    double fx = 0, fy = 0;
                    int fn = 0;
                    for (int li : fl) {
                        if (li <= 0 || li >= (int)game.lands().size()) continue;
                        fx += game.lands()[(size_t)li].x;
                        fy += game.lands()[(size_t)li].y;
                        ++fn;
                    }
                    if (fn > 0) {
                        st.camX = fx / fn;
                        st.camY = fy / fn;
                    }
                }
            } else if (gStartDrop.active) {
                // M1.06：空降期间镜头对准正在空降的玩家节点（11 §6.4）
                const PlayerState &dp = game.player(gStartDrop.player);
                st.camX = dp.x;
                st.camY = dp.y;
            } else if (mapLookActive) {
                st.camX = mapLookX;
                st.camY = mapLookY;
            } else {
                // M2.98（用户第 4 项）：多人事件/卡片效应会按顺序让不同玩家说话，
                // 镜头跟随当前正在反应的角色，而不是始终锁在当前回合角色。
                int camPlayer = game.current();
                if (game.reactionActive() && game.reaction().player >= 0 &&
                    game.reaction().player < game.numPlayers())
                    camPlayer = game.reaction().player;
                const PlayerState &p = game.player(camPlayer);
                if (game.dollActive()) {
                    st.camX = game.dollX();
                    st.camY = game.dollY();
                } else {
                    st.camX = p.x;
                    st.camY = p.y;
                }
            }
        }
        int yesHover = -1;
        if (game.asking()) {
            int mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            float lx = 0, ly = 0;
            SDL_RenderWindowToLogical(ren, mx, my, &lx, &ly);
            if (game.askKind() == Game::AskKind::FacilityType) {
                // M2.11：原版 fcn_0043fae4 WM_MOUSEMOVE 命中区 x∈[50,390)、y∈[286,354)，格宽 68
                if (lx >= 50 && lx < 390 && ly >= 286 && ly < 354) {
                    int cell = (int)((lx - 50) / 68);
                    if (cell < 0) cell = 0;
                    if (cell > 4) cell = 4;
                    yesHover = cell;
                }
            } else if (game.askKind() == Game::AskKind::BankCounter) {
                int nh = 0;
                if (game.bankChairmanAvailable() && lx >= 268 && lx < 592 && ly >= 51 && ly < 274) nh = 4;
                else if (lx >= 282 && lx < 408 && ly >= 324 && ly < 366) nh = 1;
                else if (lx >= 470 && lx < 590 && ly >= 326 && ly < 366) nh = 2;
                else if (lx >= 548 && lx < 628 && ly >= 431 && ly < 471) nh = 3;
                if (nh != gBankHover) {
                    if (nh > 0) uiSfx(0);
                    gBankHover = nh;
                }
            } else if (game.askKind() == Game::AskKind::BankChairman) {
                int nh = 0;
                if (lx >= 11 && lx < 125 && ly >= 305 && ly < 345) nh = 1;
                else if (lx >= 11 && lx < 125 && ly >= 362 && ly < 402) nh = 2;
                else if (lx >= 11 && lx < 91 && ly >= 419 && ly < 459) nh = 3;
                if (nh != gBankHover) {
                    if (nh > 0) uiSfx(0);
                    gBankHover = nh;
                }
            } else if (game.askKind() == Game::AskKind::Bail) {
                const bool hosp = game.bailHospital();
                const int hx[4] = {297, 297, 297, 297};
                const int hy[4] = {1, 121, 241, 361};
                const int pxp[4] = {33, 185, 336, 487};
                const int pyp[4] = {24, 24, 24, 24};
                const int oldHover = gBailUi.hover, oldBtn = gBailUi.hoverBtn;
                gBailUi.hover = -1;
                gBailUi.hoverBtn = -1;
                if (!gBailUi.finishing) {
                    for (int pi : game.bailCandidates()) {
                        if (pi < 0 || pi >= 4) continue;
                        const int sx = hosp ? hx[pi] : pxp[pi];
                        const int sy = hosp ? hy[pi] : pyp[pi];
                        const int sw = hosp ? 147 : 121, sh = hosp ? 102 : 137;
                        if (lx >= sx && lx < sx + sw && ly >= sy && ly < sy + sh) {
                            gBailUi.hover = pi;
                            break;
                        }
                    }
                    if (gBailUi.pick >= 0) {
                        if (lx >= 272 && lx < 320 && ly >= 216 && ly < 264) gBailUi.hoverBtn = 0;
                        else if (lx >= 320 && lx < 368 && ly >= 216 && ly < 264) gBailUi.hoverBtn = 1;
                    }
                }
                if ((gBailUi.hover >= 0 && gBailUi.hover != oldHover) ||
                    (gBailUi.hoverBtn >= 0 && gBailUi.hoverBtn != oldBtn))
                    uiSfx(0);
            } else if (game.askKind() == Game::AskKind::SurrenderDeathGod) {
                const int stage = game.surrenderStage();
                const int oldT = gSdUi.hoverTarget;
                gSdUi.hoverTarget = -1;
                if (stage == 3) {
                    // M2.36：原版 WM_MOUSEMOVE y∈[0x15a..0x1a4]=[346..420]（实际命中y>=348），
                    // x∈[x0, x0+72]；Data#2 頭像 72×72 @ y=348，x 表 2人{238,330}/3人{211,284,357}。
                    const auto &tg = game.deathTargets();
                    const int n = std::min(3, (int)tg.size());
                    static const int kX2[2] = {238, 330};
                    static const int kX3[3] = {211, 284, 357};
                    const int *xs = (n == 2) ? kX2 : kX3;
                    for (int k = 0; k < n; ++k) {
                        if (lx >= xs[k] && lx <= xs[k] + 72 && ly >= 348 && ly <= 420) {
                            gSdUi.hoverTarget = k;
                            break;
                        }
                    }
                }
                if (gSdUi.hoverTarget >= 0 && gSdUi.hoverTarget != oldT) uiSfx(0);
            } else if (game.askKind() == Game::AskKind::MagicHouse) {
                // M2.15：原版 rich4_magic_house.asm:1768-1966，WM_MOUSEMOVE 只在 state==7 用 Panel#19 掩码更新悬停；
                // 悬停值变化且新值为 1..12 符号时播 Effect#39（ref_004757e7: db 0x27），13 中央/0 区域不播。
                const int nh = (gMagicUi.step == 7) ? magicMaskAt((int)lx, (int)ly) : 0;
                if (nh != gMagicUi.hover && nh >= 1 && nh <= 12) uiSfx(39);
                gMagicUi.hover = nh;
        } else if (game.askKind() == Game::AskKind::Shop && !shopSliding() && !gShopTalking && !gShopByePending) {
                if (lx >= 233 && lx < 632 && ly >= 299 && ly < 466) {
                    int cell = (int)((ly - 298) / 56) * 5 + (int)((lx - 232) / 80);
                    if (game.shopPage() == 0) {
                        if (cell >= 0 && cell < 15 && game.player(game.current()).cards[cell]) yesHover = 1200 + cell;
                    } else if (game.shopHeldToolId(cell) > 0) {
                        yesHover = 1200 + cell;
                    }
                } else if (game.shopPage() == 0 && lx >= 14 && lx < 216 && ly >= 81 && ly < 442) {
                    int row = (int)((ly - 81) / 24);
                    if (row >= 0 && row < game.shopCardRows() && !game.shopCardSold(row)) yesHover = 1000 + row;
                } else if (game.shopPage() == 1 && lx >= 12 && lx < 214 && ly >= 80 && ly < 465) {
                    int row = (int)((ly - 80) / 48);
                    if (row >= 0 && row < game.shopToolRows() && !game.shopToolSold(row)) yesHover = 1100 + row;
                }
            } else if (game.askKind() == Game::AskKind::PassiveJiaHuoPick) {
                const auto &cand = game.jiaHuoCandidates();
                const int k = jiaHuoPickCellAt(assets, (int)cand.size(), lx, ly);
                if (k >= 0 && k < (int)cand.size()) yesHover = 700 + k;
            } else if (game.askKind() == Game::AskKind::BirthdayCard) {
                const auto &hand = game.birthdayHand();
                if (lx >= 19 && lx < 419 && ly >= 75 && ly < 75 + 3 * 56) {
                    int col = (int)((lx - 19) / 80), row = (int)((ly - 75) / 56);
                    int k = row * 5 + col;
                    if (col >= 0 && col < 5 && row >= 0 && row < 3 && k < (int)hand.size()) yesHover = 800 + k;
                }
            } else if (game.askKind() == Game::AskKind::StealPick && lx >= 19 && lx < 419) {
                const int t = game.stealTarget();
                if (t >= 0 && t < game.numPlayers()) {
                    const PlayerState &q = game.player(t);
                    if (ly >= 75 && ly < 75 + 3 * 56) {
                        int col = std::clamp((int)((lx - 19) / 80), 0, 4);
                        int row = std::clamp((int)((ly - 75) / 56), 0, 2);
                        int s = row * 5 + col;
                        if (q.cards[s] > 0) yesHover = 1400 + s;
                    } else if (ly >= 275 && ly < 275 + 3 * 56) {
                        int col = std::clamp((int)((lx - 19) / 80), 0, 4);
                        int row = std::clamp((int)((ly - 275) / 56), 0, 2);
                        int k = row * 5 + col;
                        int idx = 0, targetId = 0;
                        for (int id = 1; id <= 13; ++id) {
                            if (q.tools[id] <= 0) continue;
                            if (idx == k) { targetId = id; break; }
                            ++idx;
                        }
                        if (targetId > 0) yesHover = 1500 + targetId;
                    }
                }
            } else if (game.askKind() == Game::AskKind::DiceSelect) {
                // M2.44：原版 fcn_00446774 WM_MOUSEMOVE 只更新高亮骰面与逻辑选择，不播放悬停音效
                gDiceHover = diceSelectCellAt(lx, ly);
            } else if (game.askKind() == Game::AskKind::Research) {
                // M2.09 研究所研发：命中区 x∈[35,406]、y∈[297,351]，格宽 76 → idx=(x-35)/76
                if (lx >= 35 && lx <= 406 && ly >= 297 && ly <= 351) {
                    const int idx = (int)((lx - 35.0) / 76.0);
                    if (idx >= 0 && idx < 5) yesHover = 2000 + idx;
                }
            } else if (game.askKind() != Game::AskKind::BankAtm && game.askKind() != Game::AskKind::BankCounter &&
                       game.askKind() != Game::AskKind::BankChairman && game.askKind() != Game::AskKind::StealPick &&
                       game.askKind() != Game::AskKind::DiceSelect &&
                       lx >= 172 && lx < 268 && ly >= 296 && ly < 344) {
            yesHover = (lx < 220) ? 0 : 1;
        }
    }
    if (!(game.asking() && game.askKind() == Game::AskKind::DiceSelect)) gDiceHover = -1;
        // M0.95：选单/格子类问答的悬停音效（YES/NO 已由上述按钮区处理）
        if (!game.asking()) {
            gAskYesHover = -1;
        } else if (yesHover != gAskYesHover) {
            const auto ak = game.askKind();
            const bool gridAsk = ak == Game::AskKind::FacilityType ||
                                 ak == Game::AskKind::Shop || ak == Game::AskKind::PassiveFree ||
                                 ak == Game::AskKind::PassiveJiaHuo || ak == Game::AskKind::PassiveJiaHuoPick ||
                                 ak == Game::AskKind::BirthdayCard || ak == Game::AskKind::StealPick ||
                                 ak == Game::AskKind::Research;
            if (gridAsk && yesHover >= 0) uiSfx(0);
            gAskYesHover = yesHover;
        }
        if (saveUiOpen) {
            int mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            float lx = 0, ly = 0;
            SDL_RenderWindowToLogical(ren, mx, my, &lx, &ly);
            const int oldSaveHover = saveUiHover;
            saveUiHover = -1;
            if (saveUiMode == 1) {
                if (lx >= 130 && lx < 576 && ly >= 25 && ly < 455) saveUiHover = (int)((ly - 24) / 72);
            } else if (lx >= 130 && lx < 576 && ly >= 58 && ly < 416) {
                saveUiHover = (int)((ly - 57) / 72) + 1;
            }
            if (saveUiHover >= 0 && saveUiHover != oldSaveHover) uiSfx(0);
        }
        // M0.95：交易/查询/帮助面板的悬停音效
        if (tradeUi.open) {
            int mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            float lx = 0, ly = 0;
            SDL_RenderWindowToLogical(ren, mx, my, &lx, &ly);
            const int oldIcon = tradeUi.hoverIcon;
            const int oldTab = tradeUi.hoverTab, oldRow = tradeUi.hoverRow, oldBtn = tradeUi.hoverBtn;
            tradeHoverUpdate(tradeUi, game, lx, ly, muteArg ? nullptr : &audio);
            if ((tradeUi.hoverTab != oldTab || tradeUi.hoverRow != oldRow || tradeUi.hoverBtn != oldBtn ||
                 tradeUi.hoverIcon != oldIcon) &&
                (tradeUi.hoverTab >= 0 || tradeUi.hoverRow >= 0 || tradeUi.hoverBtn != 0 || tradeUi.hoverIcon >= 0))
                uiSfx(0);
        }
        if (infoUi.open) {
            int mx = 0, my = 0;
            SDL_GetMouseState(&mx, &my);
            float lx = 0, ly = 0;
            SDL_RenderWindowToLogical(ren, mx, my, &lx, &ly);
            const int np = std::max(1, game.numPlayers());
            int h = -1;
            for (int i = 0; i < np; ++i) {
                const int tx = 16 + 88 * i;
                if (lx >= tx && lx < tx + 88 && ly >= 14 && ly < 47) { h = 100 + i; break; }
            }
            if (h < 0 && lx >= 492 && lx < 602 && ly >= 9 && ly < 38) h = 199;
            if (h < 0 && lx >= 12 && lx < 109) {
                for (int p = 0; p < 3; ++p) {
                    const int by = 282 + 64 * p;
                    if (ly >= by && ly < by + 40) { h = 200 + p; break; }
                }
            }
            if (h < 0 && infoUi.page == 1 && ly >= 64 && ly < 96 && lx >= 120 && lx < 495) {
                int f = (int)((lx - 120) / 75);
                if (f >= 0 && f < 5) h = 300 + f;
            }
            if (h < 0 && infoUi.page == 1 && lx >= 594 && lx < 622) {
                if (ly >= 370 && ly < 398) h = 400;
                else if (ly >= 418 && ly < 446) h = 401;
            }
            if (h != infoUi.hover) {
                if (h >= 0) uiSfx(0);
                infoUi.hover = h;
            }
        }
        // M2.08：舊版說明懸停區塊（22px 列 + UI[0] 懸停音）已清除；M2.01/M2.06 起
        // 說明窗口懸停只更新 hoverHit（helpHitAt 六矩形），不播任何音效。
        if (!helpUi.open) helpUi.hover = -1;
        // M3.29：原版进入银行大厅时账户卡在 x=640 屏外；仅点申请/偿还打开数量键盘后从 640→440
        // 每 50ms 滑 40px 滑入，关闭键盘后再滑回 640（rich4_ui_bank.asm / 09 §7.7）
        {
            const bool bankCounter = game.asking() && game.askKind() == Game::AskKind::BankCounter;
            const bool cardShown = bankCounter && bankPrompt != 0;
            const int nowTicks = (int)SDL_GetTicks();
            if (!bankCounter) {
                gBankCardDx = 200;
                wasBankCardShown = false;
            } else {
                if (cardShown != wasBankCardShown) {
                    bankSlideFromDx = gBankCardDx;
                    bankSlideStart = nowTicks;
                    wasBankCardShown = cardShown;
                }
                const int steps = (nowTicks - bankSlideStart) / 50;
                const int dx = bankSlideFromDx + (cardShown ? -steps * 40 : steps * 40);
                gBankCardDx = std::clamp(dx, 0, 200);
            }
        }
        gLotTalking = audio.voiceBusy(); // 乐透选号女郎说话嘴型（帧 5/6）
        // M1.22 乐透选号女郎脸部动画：进入选号画面时重置，按 100ms 拍推进（rich4_ui_letou.asm 0x42fa2f）
        {
            const bool lotScene = game.asking() && game.askKind() == Game::AskKind::Lottery;
            if (lotScene && !gLotFace.active) {
                lotFaceReset(gLotFace);
                gLotFace.active = true;
            }
            if (!lotScene) gLotFace.active = false;
            else lotFaceUpdate(gLotFace, 1.0 / 60.0, gLotTalking);
        }
        // M1.34：快捷鍵監聽中鍵格白塊 250ms 閃爍（原版 SetTimer 0xfa=250ms + xor 0x48bbaa）；
        // 進入監聽後第一拍延遲 250ms（hkFlashNext==0 時先設定下一拍）。
        if (optUi.open && optUi.hkOpen && optUi.hkListen) {
            const unsigned int now = SDL_GetTicks();
            if (optUi.hkFlashNext == 0) optUi.hkFlashNext = now + 250;
            else if (now >= optUi.hkFlashNext) {
                optUi.hkFlash = !optUi.hkFlash;
                optUi.hkFlashNext = now + 250;
            }
        } else {
            optUi.hkFlash = false;
            optUi.hkFlashNext = 0;
        }
        if (gStageClear.active) {
            renderStageClear(fb, assets, game, gStageClear);
        } else if (titleActive) {
            // M1.18 标题主菜单：底图 Data#1.0 + 常态按钮 + 悬停按钮；选项/读档面板叠在其上
            renderTitleScreen(fb, assets, titleHover);
            if (optUi.open) renderOptionsUi(fb, assets, optUi, &game);
            if (saveUiOpen) renderSaveLoadUi(fb, assets, saveUiMode, saveUiHover, saveSlots);
        } else if (setupActive) {
            renderSetupScreen(fb, assets, ngUi, (setupGroup >> 2) & 1);
        } else {
            renderFrame(fb, ground, map, assets, st, gmap, drawUI, &game, ((SDL_GetTicks() / 500) & 1) != 0, yesHover,
                        bankPrompt, bankInput, saveUiOpen ? saveUiMode : 0, saveUiOpen ? saveUiHover : -1, saveSlots, mapUiOpen,
                        infoUi.open ? &infoUi : nullptr, monthUi.active ? &monthUi : nullptr,
                        aiUi.open ? &aiUi : nullptr, toolHover, tradeUi.open ? &tradeUi : nullptr,
                        optUi.open ? &optUi : nullptr, viewGroup, mapLookActive, mapLookX, mapLookY, calendarSub,
                        mapRotPress);
            if (festAnimActive) {
                if (const FlcAnimation *fa = assets.flc(Archive::Data, festAnimRes)) {
                    if (!fa->frames.empty()) {
                        const int delay = fa->delayMs > 0 ? (int)fa->delayMs : 100;
                        int fi = (int)(festAnimTime * 1000.0 / delay);
                        if (fi >= (int)fa->frames.size()) fi = (int)fa->frames.size() - 1;
                        fb.blit(fa->frames[(size_t)fi], festAnimX, festAnimY);
                    }
                }
            }
            if (mini.active()) {
                int wmx = 0, wmy = 0;
                SDL_GetMouseState(&wmx, &wmy);
                float lx = 0, ly = 0;
                SDL_RenderWindowToLogical(ren, wmx, wmy, &lx, &ly);
                mini.render(fb, assets, (int)lx, (int)ly);
            }
            if (slot.active) renderSlotUi(fb, assets, slot);
            if (wheel.active) renderWheelUi(fb, assets, wheel);
            if (helpUi.open) renderHelpUi(fb, assets, helpUi);
        }
        // M1.56：原版软件鼠标指针：隐藏系统指针，按当前逻辑鼠标坐标绘制 Data#0 光标帧
        {
            int wmx = 0, wmy = 0;
            SDL_GetMouseState(&wmx, &wmy);
            float clx = 0, cly = 0;
            SDL_RenderWindowToLogical(ren, wmx, wmy, &clx, &cly);
            int cshape = 41;
            if (!titleActive && !setupActive && !gStageClear.active) {
                if (mini.active()) {
                    cshape = minigameCursorShape(mini, (unsigned long)SDL_GetTicks());
                } else if (game.asking() &&
                           (windowCursorShapeFor((int)game.askKind(), game.cur().bankStopDays) != 0)) {
                    // M1.62：原版 ATM 窗口手形 27（可贷款时）、乐透选号窗口红笔 28
                    cshape = windowCursorShapeFor((int)game.askKind(), game.cur().bankStopDays);
                } else if (gKeypad.open) {
                    // M1.66：原版通用数量键盘窗口 fcn_00452c02 WM_401 把手形光标设为 27
                    cshape = 27;
                } else if (gPickScrollActive && gPickEdgeDir != 0) {
                    cshape = cursorShapeForEdgeDir(gPickEdgeDir);
                } else if (game.pickActive()) {
                    Projection cp;
                    cp.setRotation(st.rot);
                    cp.zoom = st.zoom;
                    double wx = 0, wy = 0;
                    const int inst = pickInstanceAt(game, map, st, cp, clx, cly, wx, wy);
                    cshape = inst ? cursorShapeForPick(game) : 5;
                } else if (game.stockCardMode()) {
                    // M1.63：紅卡/黑卡选股窗口动画光标帧 12..26（50ms/帧）
                    if (!gStockCardCursorWas) {
                        gStockCardCursorWas = true;
                        gStockCardCursorBase = (unsigned long)SDL_GetTicks();
                    }
                    cshape = stockCardCursorShape((unsigned long)SDL_GetTicks() - gStockCardCursorBase);
                }
            }
            if (!game.stockCardMode()) gStockCardCursorWas = false;
            drawSoftwareCursor(fb, assets, (int)std::lround(clx), (int)std::lround(cly), cshape);
        }
        SDL_UpdateTexture(tex, nullptr, fb.px.data(), kScreenW * 4);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, tex, nullptr, nullptr);
        SDL_RenderPresent(ren);
        {
            const Uint64 target = frameBegin + frameInterval;
            Uint64 now = SDL_GetPerformanceCounter();
            if (now < target) {
                const Uint64 remainMs = (target - now) * 1000 / perfFreq;
                if (remainMs > 1) SDL_Delay((Uint32)(remainMs - 1));
                // 不再调用 SDL_Delay(0)：它在 Windows 上会触发 15.6ms 级等待。
                while (SDL_GetPerformanceCounter() < target) {
#ifdef _WIN32
                    YieldProcessor();
#endif
                }
            }
        }
    }
#ifdef _WIN32
    timeEndPeriod(1);
#endif
    audio.shutdown();
    SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    return 0;
}
