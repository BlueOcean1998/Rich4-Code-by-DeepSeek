// 13-mini-games.md: 企鹅挖宝(6) / 射气球(7) / 喜从天降(8).
#include "game/minigame.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace r4 {

static const Rect kSky{0, 0, 640, 387};

static void blitAnchor(Framebuffer &fb, Assets &assets, Archive a, int res, int frame, double x, double y,
                       Rect clip = Rect{}, double scale = 0.0) {
    const Image *img = assets.frame(a, res, frame);
    const SpriteFrame *fi = assets.frameInfo(a, res, frame);
    if (!img || !fi) return;
    if (scale > 0.0 && scale != 1.0) {
        int dx = (int)std::lround(x - fi->anchorX);
        int dy = (int)std::lround(y - fi->anchorY);
        fb.blitScaled(*img, dx, dy, scale, clip);
    } else {
        int dx = (int)std::lround(x) - fi->anchorX;
        int dy = (int)std::lround(y) - fi->anchorY;
        fb.blit(*img, dx, dy, clip);
    }
}

static int frameCount(Assets &assets, Archive a, int res) {
    int n = 0;
    for (int i = 0; i < 500; ++i) {
        if (!assets.frameInfo(a, res, i)) break;
        n = i + 1;
    }
    return n;
}

int MiniGame::rnd(int n) {
    m_rng = m_rng * 214013u + 2531011u;
    int r = (int)((m_rng >> 16) & 0x7fff);
    if (n <= 1) return 0;
    return (int)(((unsigned)r * (unsigned)n) >> 15);
}

bool MiniGame::cellWalkable(int c, int r) {
    if (c < 0 || c > 8 || r < 0 || r > 8) return false;
    if (c == 4 && r == 4) return false; // 冰屋
    static const char *kField[9] = {
        "...####..", ".#######.", ".########", "#########", "####.####",
        "#########", "########.", ".#######.", "..####...",
    };
    return kField[r][c] == '#';
}

bool MiniGame::cellIglooHidden(int c, int r) {
    return (r == 3 && c >= 3 && c <= 5) || (r == 4 && c == 5) || (r == 5 && c == 5);
}

void MiniGame::start(int kind, int character, uint32_t seed, int mouseX) {
    m_active = true;
    m_finished = false;
    m_kind = (kind == 6 || kind == 7 || kind == 8) ? kind : 6;
    m_char = std::clamp(character, 0, 11);
    m_rng = seed ? seed : 1u;
    m_mouseX = mouseX;
    m_score = 0;
    m_stage = StIntro;
    m_introLeft = (m_kind == 7) ? 5 : 10;
    m_remaining = (m_kind == 8) ? 360 : 150;
    m_resultTicks = 0;
    m_ticks = 0;
    m_acc = 0.0;
    m_readyElapsed = 0.0;
    m_sfx.clear();
    // penguin
    std::memset(m_treasure, 0, sizeof(m_treasure));
    std::memset(m_hole, 0, sizeof(m_hole));
    m_pCol = 2;
    m_pRow = 6;
    m_pMode = PIdle;
    m_pAnim = 0;
    m_pEnd = 0;
    m_pFound = 0;
    m_pPopKind = 0;
    m_pPopX = m_pPopY = 0;
    m_pPx = m_pNx = 0x20000;
    m_pPy = m_pNy = 0x60000;
    m_pSx = m_pSy = 0;
    m_pTx = 2;
    m_pTy = 6;
    m_pDetour = false;
    m_pScoreShown = false;
    m_pDrawRes = 80;
    m_pDrawFrame = 1;
    m_pDrawX = 320;
    m_pDrawY = 321;
    m_pDrawCol = 2;
    m_pDrawRow = 6;
    m_pRiseRes = 0;
    m_pRiseFrame = 0;
    m_pRiseX = m_pRiseY = 0;
    m_count[0] = m_count[1] = m_count[2] = m_count[3] = m_count[4] = m_count[5] = 0;
    // balloon
    for (auto &b : m_balloons) b = Balloon();
    m_freeze = 0;
    m_speedMode = 0;
    m_ending = false;
    // gift
    for (auto &d : m_drops) d = Drop();
    m_giftSprites.clear();
    m_giftEnd = 0;
    m_tX = 110;
    m_tSt = 3;
    m_tStep = 4;
    m_tAt = 0;
    m_bF = -1;
    m_bX = 0;
    m_bombs = 0;
    m_playerX = 320;
    m_playerDir = 0;
    m_playerPf = 0;
    m_playerPose = 0;
    m_frameN = 1;
    m_giftWalkFrames = 1;
    m_boom = false;
    m_boomX = 0;
    m_boomY = 295;
    m_boomFrame = 0;
    for (int &g : m_giftCount) g = 0;
    m_bodyFrames.clear();
    m_bodyRes = -1;
    if (m_kind == 6) penguinFieldInit();
    // 原版构造时通过 tick 例程画出第一张画面（fcn_0041473b）
    if (m_kind == 8) giftUpdate();
}

void MiniGame::stop() {
    m_active = false;
    m_sfx.clear();
}

int MiniGame::debugStage() const { return m_stage; }

int MiniGame::debugCount(int type) const {
    if (m_kind == 6) return (type >= 1 && type <= 5) ? m_count[type] : 0;
    return 0;
}

int MiniGame::debugActiveItems() const {
    int n = 0;
    if (m_kind == 7) {
        for (const auto &b : m_balloons)
            if (b.used) ++n;
    } else if (m_kind == 8) {
        for (const auto &d : m_drops)
            if (d.used) ++n;
    }
    return n;
}

std::string MiniGame::debugState() const {
    char buf[256];
    std::snprintf(buf, sizeof(buf), "kind=%d stage=%d score=%d ticks=%d remaining=%d items=%d pstate=%d col=%d row=%d",
                  m_kind, m_stage, m_score, m_ticks, m_remaining, debugActiveItems(), m_pMode, m_pCol, m_pRow);
    return buf;
}

int MiniGame::loopSfx() const {
    if (!m_active || m_finished) return -1;
    if (m_kind == 6) {
        if (m_stage == StPlay && m_pMode == PWalk) return 11;
        if (m_stage == StPlay && m_pMode == PHappy) return 13;
        if (m_stage == StPlay && m_pMode == PSad) return 14;
    }
    if (m_kind == 8) {
        if (m_stage == StPlay && m_bombs > 0) return 24;
    }
    return -1;
}

void MiniGame::enterPlay() {
    m_acc = 0.0;
    if (m_kind == 7) {
        m_remaining = 150;
        m_freeze = 0;
        m_speedMode = 0;
        m_ending = false;
        for (auto &b : m_balloons) b = Balloon();
    } else if (m_kind == 8) {
        m_remaining = 360;
    } else {
        m_remaining = 150;
    }
}

void MiniGame::debugSkipIntro() {
    if (!m_active || m_finished) return;
    m_stage = StPlay;
    enterPlay();
}

void MiniGame::debugTick(int ticks) {
    for (int i = 0; i < ticks && m_active && !m_finished; ++i) tick();
}

void MiniGame::update(double dt) {
    if (!m_active || m_finished) return;
    if (dt < 0) dt = 0;
    if (m_stage == StReady) {
        m_readyElapsed += dt;
        if (m_readyElapsed >= 20 * 0.114) {
            m_stage = StPlay;
            enterPlay();
        }
        return;
    }
    m_acc += dt;
    const double ts = tickSeconds();
    int guard = 0;
    while (m_acc >= ts && guard < 100000) {
        m_acc -= ts;
        ++guard;
        tick();
        if (m_finished || m_stage == StReady) break;
    }
}

void MiniGame::tick() {
    ++m_ticks;
    switch (m_stage) {
    case StIntro:
        if (--m_introLeft <= 0) {
            m_stage = StReady;
            m_readyElapsed = 0.0;
            m_acc = 0.0;
        }
        break;
    case StPlay:
        if (m_kind == 6) tickPenguin();
        else if (m_kind == 7) tickBalloon();
        else tickGift();
        break;
    case StResult:
        if (--m_resultTicks <= 0) finishResult();
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------- penguin

void MiniGame::penguinFieldInit() {
    m_count[0] = m_count[1] = m_count[2] = m_count[3] = m_count[4] = m_count[5] = 0;
    for (int &b : m_buried) b = 0;
    std::vector<int> free;
    for (int r = 0; r < 9; ++r)
        for (int c = 0; c < 9; ++c)
            if (cellWalkable(c, r)) free.push_back(r * 9 + c);
    static const int kCounts[6] = {0, 3, 12, 3, 9, 1};
    for (int t = 1; t <= 5; ++t) {
        for (int k = 0; k < kCounts[t]; ++k) {
            if (free.empty()) break;
            int pick = rnd((int)free.size());
            int cell = free[(size_t)pick];
            free.erase(free.begin() + pick);
            m_treasure[cell / 9][cell % 9].type = t;
            m_treasure[cell / 9][cell % 9].buried = true;
            // total count of buried treasures (shown in the count strip)
            ++m_buried[t];
        }
    }
    (void)kCounts;
}

void MiniGame::penguinInit(Assets &) {}

void MiniGame::tickPenguin() {
    // 原版 tick：先到时间触发结束动画，再更新当前模式；end==1 进入结算（结果画面可点击跳过）。
    if (m_remaining > 0 && --m_remaining == 0) penguinTimeUp();
    penguinUpdate();
    if (m_pEnd == 1) {
        m_pEnd = 2;
        m_stage = StResult;
        m_resultTicks = 20;
    }
}

void MiniGame::penguinTimeUp() {
    m_pAnim &= 0xf00;
    if (m_score < 40) m_pMode = PSad;
    else if (m_score > 55) m_pMode = PHappy;
    else m_pMode = PFlat;
    m_pEnd = 0;
}

static int dirBetween(int dc, int dr) {
    if (dc > 0) return 3 - dr;
    if (dc == 0) return dr > 0 ? 1 : 5;
    return (dr + 7) & 7;
}

// 原版 fcn_0041211c：从当前格中心沿较长轴一步到目标格；目标格不可走或与当前同格则返回 false。
bool MiniGame::penguinAim(int c, int r) {
    int cc = (int)(m_pPx >> 16), cr = (int)(m_pPy >> 16);
    if (!cellWalkable(c, r) || (c == cc && r == cr)) return false;
    m_pPx = (m_pPx & ~0xffff) + 0x8000;
    m_pPy = (m_pPy & ~0xffff) + 0x8000;
    m_pTx = c;
    m_pTy = r;
    int dx = c - (int)(m_pPx >> 16), dy = r - (int)(m_pPy >> 16);
    int n = std::max(std::abs(dy), std::abs(dx));
    m_pSx = (int)(((int64_t)dx * 65536) / n);
    m_pSy = (int)(((int64_t)dy * 65536) / n);
    return true;
}

// 原版 fcn_00412287：下一步；不可走时按主轴整格侧移绕行（重制取捨：仍不可走则取最近可走邻格）。
void MiniGame::penguinStep() {
    int nx = m_pPx + m_pSx, ny = m_pPy + m_pSy;
    if (cellWalkable(nx >> 16, ny >> 16)) {
        m_pNx = nx;
        m_pNy = ny;
        return;
    }
    if (std::abs(m_pSx) == 0x10000) {
        m_pNx = nx;
        if ((m_pNy >> 16) == (ny >> 16)) {
            if (m_pSy == 0) m_pSy = 1;
            m_pNy += (m_pSy < 0 ? -1 : 1) * 0x10000;
        }
    } else {
        m_pNy = ny;
        if ((m_pNx >> 16) == (nx >> 16)) {
            if (m_pSx == 0) m_pSx = 1;
            m_pNx += (m_pSx < 0 ? -1 : 1) * 0x10000;
        }
    }
    m_pDetour = true;
    if (!cellWalkable(m_pNx >> 16, m_pNy >> 16)) {
        int c0 = (int)(m_pPx >> 16), r0 = (int)(m_pPy >> 16);
        int bestC = c0, bestR = r0, bestD = 0x7fffffff;
        bool have = false;
        for (int dr = -1; dr <= 1; ++dr)
            for (int dc = -1; dc <= 1; ++dc) {
                int c = c0 + dc, r = r0 + dr;
                if ((dc || dr) && cellWalkable(c, r)) {
                    int d = (c - m_pTx) * (c - m_pTx) + (r - m_pTy) * (r - m_pTy);
                    if (d < bestD) { bestD = d; bestC = c; bestR = r; have = true; }
                }
            }
        if (have) {
            m_pNx = (bestC << 16) + 0x8000;
            m_pNy = (bestR << 16) + 0x8000;
        }
    }
}

// 原版 fcn_004124c8：每 tick 计算一个精灵（企鹅/挖洞/上下跳跃），并推进固定点行走。
void MiniGame::penguinUpdate() {
    int cc = (int)(m_pPx >> 16), cr = (int)(m_pPy >> 16);
    int atX = cellX(cc, cr), atY = cellY(cc, cr);
    m_pDrawCol = cc;
    m_pDrawRow = cr;
    int res = 80, frame = 1;
    double dx = atX, dy = atY;
    switch (m_pMode) {
    case PIdle:
        break;
    case PBomb:
        frame = (m_pAnim & 0xf) < 3 ? 1 : 2;
        if (((++m_pAnim) & 0xf) == 0xf) m_pEnd = 1;
        break;
    case PWalk: {
        int dir;
        if (!(m_pAnim & 3)) {
            int dc = (int)(m_pNx >> 16) - cc;
            int dr = (int)(m_pNy >> 16) - cr;
            dir = dirBetween(dc, dr);
            m_pAnim = (m_pAnim & 0xf0f) | (dir << 4);
        } else {
            dir = (m_pAnim >> 4) & 0xf;
        }
        int nxCell = (int)(m_pNx >> 16), nyCell = (int)(m_pNy >> 16);
        int toX = cellX(nxCell, nyCell), toY = cellY(nxCell, nyCell);
        int k = m_pAnim & 3;
        res = 82;
        frame = dir * 4 + k;
        dx = atX + ((toX - atX) >> 2) * k;
        dy = atY + ((toY - atY) >> 2) * k;
        m_pAnim = (m_pAnim + 1) & 0xff3;
        if (!(m_pAnim & 3)) {
            m_pPx = m_pNx;
            m_pPy = m_pNy;
            m_pCol = (int)(m_pPx >> 16);
            m_pRow = (int)(m_pPy >> 16);
            if (m_pCol == m_pTx && m_pRow == m_pTy) {
                addSfx(12);
                m_pMode = PDig;
            } else {
                if (m_pDetour) { penguinAim(m_pTx, m_pTy); m_pDetour = false; }
                penguinStep();
            }
        }
        break;
    }
    case PDig: {
        int k = m_pAnim & 3;
        if (k == 2) m_hole[cr][cc] = true;
        if (k == 3) {
            PTreasure &tr = m_treasure[cr][cc];
            if (tr.buried && tr.type) {
                m_pAnim = (m_pAnim & 0xff) | 0x100;
                m_pFound = tr.type;
                m_pPopKind = m_pFound;
                m_pPopX = atX;
                m_pPopY = atY;
                tr.type = 0;
            } else {
                m_pFound = 0;
            }
        }
        res = 83;
        frame = ((m_pAnim & 0xf0) >> 4) * 4 + k;
        m_pAnim = (m_pAnim + 1) & 0xff3;
        if (!(m_pAnim & 3)) {
            if (!m_pFound) {
                m_pMode = PIdle;
            } else if (m_pFound == 1) {
                m_pMode = PBomb;
                addSfx(15);
            } else {
                m_pMode = PIdle;
                addSfx(m_pFound == 5 ? 18 : (m_pFound == 2 ? 16 : 17));
                int pts = m_pFound == 2 ? 5 : (m_pFound == 3 ? 12 : (m_pFound == 4 ? 8 : 20));
                m_score += pts;
                if (m_count[m_pFound] < 99) ++m_count[m_pFound];
            }
        }
        break;
    }
    case PHappy:
    case PSad: {
        int n = (m_pMode == PHappy) ? 8 : 6;
        res = (m_pMode == PHappy) ? 84 : 85;
        frame = m_pAnim & 0xf;
        m_pAnim += 1;
        if ((m_pAnim & 0xf) == n) m_pAnim = (m_pAnim & 0xf0) + 0x10;
        if ((m_pAnim & 0xf0) == 0x40) m_pEnd = 1;
        break;
    }
    case PFlat:
        if (((++m_pAnim) & 0xf) == 0xf) m_pEnd = 1;
        break;
    }
    m_pDrawRes = res;
    m_pDrawFrame = frame;
    m_pDrawX = dx;
    m_pDrawY = dy;
    // 从洞里升起の物品：Panel#(85 + kind) 的 0..5 帧
    m_pRiseRes = 0;
    if (m_pAnim & 0xf00) {
        m_pRiseRes = 85 + m_pPopKind;
        m_pRiseFrame = ((m_pAnim & 0xf00) >> 8) - 1;
        m_pRiseX = m_pPopX;
        m_pRiseY = m_pPopY;
        m_pAnim += 0x100;
        if ((m_pAnim & 0xf00) == 0x700) m_pAnim &= 0xff;
    }
    if (((m_pMode == PBomb || m_pMode == PFlat) && (m_pAnim & 0xf) == 4) || m_pMode == PHappy || m_pMode == PSad)
        m_pScoreShown = true;
}

void MiniGame::penguinClick(int x, int y) {
    if (m_pMode != PIdle || m_pEnd != 0) return;
    double su = (x + 64) / 48.0;
    double du = (y - 225) / 24.0;
    int r = (int)std::floor((su + du) / 2.0 + 0.5);
    int c = (int)std::floor((su - du) / 2.0 + 0.5);
    if (!cellWalkable(c, r)) return;
    if (!penguinAim(c, r)) return;
    penguinStep();
    m_pMode = PWalk;
    addSfx(11);
}
void MiniGame::onClick(int x, int y) {
    if (!m_active || m_finished) return;
    if (m_stage == StResult) {
        if (m_kind == 6) {
            finishResult();
        }
        return; // balloon / gift: busy wait, clicks ignored
    }
    if (m_stage != StPlay) return;
    if (m_kind == 6) {
        penguinClick(x, y);
        return;
    }
    if (m_kind == 7) {
        bool anyHit = false, missed = false;
        for (auto &b : m_balloons) {
            if (!b.used || b.pop > 0) continue;
            int dx = (int)std::lround(x - b.x);
            int dy = (int)std::lround(y - b.y);
            int bx = b.kind >= 6 ? 18 : 22;
            int by = b.kind >= 6 ? 26 : 30;
            if (std::abs(dx) <= bx && std::abs(dy) <= by) {
                if (b.kind <= 8) {
                    m_score += b.kind + 1;
                    if (m_score > 999) m_score = 999;
                } else if (b.kind == 9) {
                    m_score *= 2;
                } else if (b.kind == 10) {
                    m_score >>= 1;
                } else {
                    m_freeze = 0;
                    m_speedMode = 0;
                    int r = rnd(6);
                    if (r == 0) m_remaining = 1;
                    else if (r == 1) m_freeze = 20;
                    else if (r == 2) m_speedMode = 1;
                    else if (r == 3) m_speedMode = 2;
                    else if (r == 4) m_score = 0;
                    else m_score *= 2;
                }
                b.pop = 3;
                anyHit = true;
            } else {
                missed = true;
            }
        }
        if (anyHit) addSfx(21);
        if (missed) addSfx(20);
        return;
    }
    // kind 8 has no click input (mouse x controls the character)
}

// ---------------------------------------------------------------- balloon

void MiniGame::tickBalloon() {
    if (m_freeze > 0) --m_freeze;
    if (!m_ending) {
        if (m_remaining > 0) --m_remaining;
        if (m_remaining <= 0) m_ending = true;
    }
    static const int kSpeed[12] = {15, 15, 15, 15, 18, 18, 18, 24, 24, 24, 24, 18};
    for (auto &b : m_balloons) {
        if (!b.used) {
            if (!m_ending) {
                int r = rnd(1000);
                int kind = -1;
                if (r < 20) kind = r >> 2;
                else if (r < 28) kind = ((27 - r) >> 1) + 5;
                else if (r == 28 || r == 29) {
                    static const int kSpecial[10] = {9, 9, 10, 10, 10, 10, 10, 11, 11, 11};
                    kind = kSpecial[rnd(10)];
                }
                if (kind >= 0) {
                    int cols[8], ncol = 0;
                    for (int n = 0; n < 8; ++n) {
                        int cx = 40 + 80 * n;
                        bool occupied = false;
                        for (const auto &o : m_balloons)
                            if (o.used && o.y > 300 && (int)o.x == cx) { occupied = true; break; }
                        if (!occupied) cols[ncol++] = cx;
                    }
                    if (ncol > 0) {
                        b.used = true;
                        b.x = cols[rnd(ncol)];
                        b.y = 420;
                        b.kind = kind;
                        b.pop = 0;
                    }
                }
            }
            continue;
        }
        if (b.pop > 0) {
            --b.pop;
            if (b.pop == 0) b.used = false;
            continue;
        }
        if (m_freeze == 0) {
            int sp = kSpeed[std::clamp(b.kind, 0, 11)];
            if (m_speedMode == 1) sp *= 2;
            else if (m_speedMode == 2) sp >>= 1;
            b.y -= sp;
            if (b.y < -80) {
                // 用户反馈：气球未被打爆就飞走时补上消失音效（槽 19 此前误用于生成时）。
                addSfx(19);
                b.used = false;
                continue;
            }
        }
    }
    if (m_ending) {
        bool any = false;
        for (const auto &b : m_balloons)
            if (b.used) { any = true; break; }
        if (!any) {
            m_stage = StResult;
            m_resultTicks = 20; // busy wait 2 s, not skippable
        }
    }
}

// ---------------------------------------------------------------- gift

static const int kGiftThrowerFrames[36] = {
    0, 1, 2, 3, 5, 6,
    0, 1, 2, 4, 5, 6,
    7, 8, 9, 10, 11, 0,
    11, 10, 9, 8, 7, 0,
    12, 13, 14, 15, 17, 18,
    12, 13, 14, 16, 17, 18,
};

void MiniGame::drawClock(Framebuffer &fb, Assets &assets, int t) {
    // 原版时钟：'%03d' 的 x 为 49, 69, 94，固定 frame 0 在 114
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%03d", std::max(0, t));
    static const int kX[3] = {49, 69, 94};
    for (int i = 0; i < 3; ++i) {
        int d = buf[i] - '0';
        if (d < 0 || d > 9) d = 0;
        blitAnchor(fb, assets, Archive::Panel, 79, d, kX[i], 421);
    }
    blitAnchor(fb, assets, Archive::Panel, 79, 0, 114, 421);
}

void MiniGame::giftPlayerBox(int &x0, int &y0, int &x1, int &y1) {
    if (m_bodyRes != 100 + m_char || m_bodyFrames.empty()) {
        x0 = y0 = x1 = y1 = -10000;
        return;
    }
    int frames = m_giftWalkFrames > 0 ? m_giftWalkFrames : 1;
    int f = m_playerPose;
    if (m_playerDir != 0) {
        f = (m_playerDir - 1) * frames + 5 + m_playerPf;
    }
    if (f < 0 || f >= (int)m_bodyFrames.size()) {
        x0 = y0 = x1 = y1 = -10000;
        return;
    }
    const BodyBox &b = m_bodyFrames[(size_t)f];
    int px = m_playerX;
    x0 = px - b.ax;
    y0 = 380 - b.ay;
    x1 = x0 + b.w;
    y1 = y0 + b.h;
}

void MiniGame::giftSpawn(int x, bool bomb) {
    Drop *it = nullptr;
    for (auto &d : m_drops) {
        if (!d.used) { it = &d; break; }
    }
    if (!it) return;
    int kind = 4;
    if (!bomb) {
        int r = rnd(20);
        kind = r < 9 ? 3 : (r < 15 ? 2 : (r < 18 ? 1 : 0));
    } else {
        ++m_bombs;
    }
    int t = x - 320;
    int drift = (int)std::trunc((t / 210.0) * 260.0 - t);
    it->used = true;
    it->x = x;
    it->y = 100;
    it->vy = -16;
    it->w = (kind + (drift << 8)) & 0xffff;
}

void MiniGame::giftUpdate() {
    static const int kGiftFall[5] = {24, 18, 15, 12, 15};
    m_giftSprites.clear();
    bool any = false;
    int bx0 = -10000, by0 = -10000, bx1 = -10000, by1 = -10000;
    if (m_playerDir != 0) giftPlayerBox(bx0, by0, bx1, by1);
    for (auto &it : m_drops) {
        if (!it.used) continue;
        // 透视：y 130→380 时从一半大小长到原始大小并向外漂移（f=(y-130)/250）
        float ff = (it.y >= 130) ? ((float)(it.y - 130) / 250.0f) : 0.0f;
        double f = ff;
        int drift = (int)(int8_t)((it.w >> 8) & 0xff);
        int xd = it.x + (int)std::trunc(drift * f);
        int kind = it.w & 0xf;
        int scale = (int)std::trunc(f * 32768.0 + 32768.0);
        if (m_playerDir != 0 && !m_boom) {
            if (xd > bx0 && xd < bx1 && it.y > by0 && it.y < by1) {
                if (kind == 4) {
                    m_bombs = 0; // 停 #24
                    addSfx(15);
                    m_boom = true;
                    m_boomX = m_playerX - 55;
                    m_boomY = 295;
                    m_boomFrame = 0;
                    m_playerDir = 0;
                    m_playerPose = 4;
                    m_giftEnd = 1;
                } else if (kind >= 0 && kind < 4) {
                    ++m_giftCount[kind];
                }
                it.used = false;
            }
        }
        if (it.used) {
            GiftSprite sp;
            sp.res = 95 + std::min(4, kind);
            sp.frame = (it.w >> 4) & 7;
            sp.x = xd;
            sp.y = it.y;
            sp.scale = scale / 65536.0;
            m_giftSprites.push_back(sp);
            it.w = (it.w & 0xff00) | ((it.w + 0x10) & 0x7f);
            if (it.y < 130) {
                it.vy = std::min(16, it.vy + 2);
                it.y += it.vy;
            } else {
                it.y += kGiftFall[std::min(4, kind)];
            }
            if (it.y > 380) {
                if (kind == 4 && --m_bombs <= 0) m_bombs = 0;
                it.used = false;
            }
            if (it.used) any = true;
        }
    }
    // 小鬼（帧在推进之前画出）
    if (m_bF != -1) m_giftSprites.push_back(GiftSprite{94, m_bF, (double)m_bX, 125, 1.0});
    // 财神（本 tick 状态转换之前的帧）
    int tf = (m_tSt >= 0 && m_tSt < 6 && m_tStep >= 0 && m_tStep < 6) ? kGiftThrowerFrames[m_tSt * 6 + m_tStep] : 0;
    m_giftSprites.push_back(GiftSprite{93, tf, (double)m_tX, 126, 1.0});
    // 角色：距光标 > 8 px 每 tick 走 10 px；停下后方向保持
    if (m_giftEnd != 2 && !m_boom) {
        int d = m_playerX - m_mouseX;
        if (std::abs(d) > 8) {
            if (d > 0) { m_playerDir = 1; m_playerX -= 10; }
            else { m_playerDir = 2; m_playerX += 10; }
            ++m_playerPf;
            if (m_playerPf >= m_giftWalkFrames) m_playerPf = 0;
        }
    }
    {
        int pframe = m_playerDir != 0 ? (m_playerDir - 1) * m_giftWalkFrames + 5 + m_playerPf : m_playerPose;
        m_giftSprites.push_back(GiftSprite{100 + m_char, pframe, (double)m_playerX, 380, 1.0});
    }
    // 小鬼：财神远离某半场时每 tick 30% 机率出现在另一半场（8 帧时丢炸弹，12 帧后消失）
    if (m_bF == -1) {
        bool away = (m_tSt < 2 && m_tX > 320) || (m_tSt > 3 && m_tX < 320);
        if (away && rnd(10) >= 7 && m_giftEnd != 1) {
            int r = rnd(140);
            m_bF = 0;
            m_bX = r + (m_tX > 320 ? 160 : 360);
        }
    } else {
        ++m_bF;
        if (m_bF == 8 && !m_boom) {
            addSfx(22);
            giftSpawn(m_bX, true);
        }
        if (m_bF == 12) m_bF = -1;
    }
    // 财神状态机：0 向右 / 2 转左 / 3 转右 / 4 向左（状态×6+步 为帧表下标）
    if (m_giftEnd == 1) {
        m_tSt = 2;
        m_tStep = 2; // 结束中固定面朝前（第 9 帧）
    } else {
        switch (m_tSt) {
        case 0:
        case 4: {
            int v = (m_tSt == 0) ? 12 : -12;
            if (m_tStep < 5) {
                if (m_tStep == m_tAt) giftSpawn(m_tX, false);
                ++m_tStep;
                m_tX += v;
            } else {
                bool past = (m_tSt == 0) ? (m_tX > 320) : (m_tX < 320);
                bool turn = false;
                if (past && rnd(4) == 0) turn = true;
                else if (m_tX == ((m_tSt == 0) ? 530 : 110)) turn = true;
                if (turn) {
                    m_tSt = (m_tSt == 0) ? 2 : 3;
                    m_tStep = 0;
                } else {
                    m_tAt = rnd(5);
                    m_tX += v;
                    m_tStep = 0;
                }
            }
            break;
        }
        case 2:
            if (++m_tStep == 5) { m_tSt = 4; m_tStep = 0; }
            break;
        case 3:
            if (++m_tStep == 5) { m_tSt = 0; m_tStep = 0; }
            break;
        default:
            break;
        }
    }
    m_score = m_giftCount[0] * 10 + m_giftCount[1] * 5 + m_giftCount[2] * 3 + m_giftCount[3];
    // 结束：时间到或被炸后，等所有掉落物落地/爆炸播完（原版：无剩余物且 end==1）
    if (!any && m_giftEnd == 1 && !m_boom) m_giftEnd = 2;
}

void MiniGame::tickGift() {
    // WM_TIMER：先减 ticks（到 0 进入结束），再更新；end==2 时定姿势、再更新一次并进入结果（2 s 忙等）
    if (m_remaining > 0 && --m_remaining == 0) m_giftEnd = 1;
    giftUpdate();
    if (m_giftEnd == 2) {
        if (m_playerPose != 4) {
            int s = m_score;
            m_playerDir = 0;
            m_playerPose = s < 40 ? 1 : (s < 50 ? 2 : (s < 60 ? 0 : 3));
        }
        giftUpdate();
        m_stage = StResult;
        m_resultTicks = 40;
        m_boom = false;
        return;
    }
    if (m_boom && ++m_boomFrame >= 8) {
        m_boom = false;
        m_giftEnd = 2;
    }
}

void MiniGame::finishResult() {
    m_finished = true;
    m_stage = StDone;
}

// ---------------------------------------------------------------- rendering

void MiniGame::drawDigits(Framebuffer &fb, Assets &assets, int value, int digits, int x0, int stride, int y) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%0*d", digits, std::max(0, value));
    for (int i = 0; i < digits; ++i) {
        int d = buf[i] - '0';
        if (d < 0 || d > 9) d = 0;
        blitAnchor(fb, assets, Archive::Panel, 79, d, x0 + i * stride, y);
    }
}

void MiniGame::drawBigScore(Framebuffer &fb, Assets &assets, int y) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%d", std::max(0, m_score));
    int n = (int)std::strlen(buf);
    int x = 353 - n * 33;
    for (int i = 0; i < n; ++i) {
        int d = buf[i] - '0';
        if (d < 0 || d > 9) d = 0;
        blitAnchor(fb, assets, Archive::Panel, 79, 10 + d, x + i * 66, y);
    }
}

void MiniGame::render(Framebuffer &fb, Assets &assets, int mouseX, int mouseY) {
    (void)mouseY;
    if (!m_active) return;
    m_mouseX = mouseX;
    if (m_kind == 6) penguinRender(fb, assets);
    else if (m_kind == 7) balloonRender(fb, assets);
    else giftRender(fb, assets);
    // READY GO FLC over the scene
    if (m_stage == StReady) {
        const FlcAnimation *flc = assets.flc(Archive::Panel, 78);
        if (flc && !flc->frames.empty()) {
            int fi = (int)(m_readyElapsed / 0.114);
            if (fi < 0) fi = 0;
            if (fi >= (int)flc->frames.size()) fi = (int)flc->frames.size() - 1;
            const Image &img = flc->frames[(size_t)fi];
            fb.blit(img, (fb.w - img.w) / 2, (fb.h - img.h) / 2);
        }
    }
    // big score display (penguin end animation + all result stages)
    if (m_stage == StResult || (m_stage == StPlay && m_kind == 6 && m_pScoreShown))
        drawBigScore(fb, assets, 150);
}

void MiniGame::penguinRender(Framebuffer &fb, Assets &assets) {
    penguinInit(assets);
    blitAnchor(fb, assets, Archive::Panel, 80, 0, 0, 0); // background (top-left)
    // holes left by previous digs
    for (int r = 0; r < 9; ++r)
        for (int c = 0; c < 9; ++c)
            if (m_hole[r][c]) blitAnchor(fb, assets, Archive::Panel, 80, 9, cellX(c, r), cellY(c, r));
    // treasure icons during intro memory phase
    if (m_stage == StIntro) {
        for (int r = 0; r < 9; ++r)
            for (int c = 0; c < 9; ++c) {
                const PTreasure &tr = m_treasure[r][c];
                if (tr.buried && tr.type >= 1 && tr.type <= 5)
                    blitAnchor(fb, assets, Archive::Panel, 80, tr.type + 3, cellX(c, r), cellY(c, r));
            }
    }
    // penguin / end animation / digging (state computed by penguinUpdate)
    blitAnchor(fb, assets, Archive::Panel, m_pDrawRes, m_pDrawFrame, m_pDrawX, m_pDrawY);
    // item rising out of the hole
    if (m_pRiseRes) blitAnchor(fb, assets, Archive::Panel, m_pRiseRes, std::max(0, std::min(5, m_pRiseFrame)), m_pRiseX, m_pRiseY);
    // igloo front covers the penguin standing on hidden cells
    if (cellIglooHidden(m_pDrawCol, m_pDrawRow)) blitAnchor(fb, assets, Archive::Panel, 80, 3, 320, 225);
    // HUD numbers (y = 421)
    int rem = std::clamp(m_remaining, 0, 150);
    drawClock(fb, assets, rem);
    drawDigits(fb, assets, m_count[5], 2, 185, 20, 421);
    drawDigits(fb, assets, m_count[3], 2, 276, 20, 421);
    drawDigits(fb, assets, m_count[4], 2, 367, 20, 421);
    drawDigits(fb, assets, m_count[2], 2, 458, 20, 421);
    drawDigits(fb, assets, std::min(m_score, 999), 3, 549, 20, 421);
}
void MiniGame::balloonRender(Framebuffer &fb, Assets &assets) {
    blitAnchor(fb, assets, Archive::Panel, 91, 0, 0, 0);
    for (const auto &b : m_balloons) {
        if (!b.used) continue;
        int f = b.pop > 0 ? 13 : b.kind + 1;
        blitAnchor(fb, assets, Archive::Panel, 91, f, b.x, b.y, kSky);
    }
    int rem = std::clamp(m_remaining, 0, 150);
    drawClock(fb, assets, rem);
    int sc = std::min(m_score, 9999);
    drawDigits(fb, assets, sc, 4, 529, 20, 421);
}

void MiniGame::giftRender(Framebuffer &fb, Assets &assets) {
    // RAW16 background Panel#92 (640x480 RGB555)
    if (!m_bg92Ready) {
        std::vector<uint8_t> raw;
        if (assets.archive(Archive::Panel).readResource(92, raw) && raw.size() >= 640u * 480u * 2u) {
            m_bg92.resize(640, 480, kOpaque);
            for (int i = 0; i < 640 * 480; ++i) {
                uint16_t v = (uint16_t)(raw[(size_t)i * 2] | (raw[(size_t)i * 2 + 1] << 8));
                m_bg92.px[(size_t)i] = rgb555ToArgb(v);
            }
        }
        m_bg92Ready = true;
    }
    if (!m_bg92.empty()) fb.blit(m_bg92, 0, 0);
    // cache the body-frame boxes of the catcher character (tickGift uses the current frame box)
    int res = 100 + m_char;
    if (m_bodyRes != res) {
        m_bodyFrames.clear();
        int n = frameCount(assets, Archive::Panel, res);
        for (int i = 0; i < n; ++i) {
            const SpriteFrame *fi = assets.frameInfo(Archive::Panel, res, i);
            const Image *img = assets.frame(Archive::Panel, res, i);
            if (!fi || !img) break;
            BodyBox b;
            b.ax = fi->anchorX;
            b.ay = fi->anchorY;
            b.w = img->w;
            b.h = img->h;
            m_bodyFrames.push_back(b);
        }
        m_bodyRes = res;
        int fr = n > 5 ? (n - 5) >> 1 : 1;
        if (fr < 1) fr = 1;
        m_frameN = fr;
        m_giftWalkFrames = fr;
    }
    // sprites in original draw order: drops, imp, thrower, player
    for (const auto &sp : m_giftSprites) {
        const Image *img = assets.frame(Archive::Panel, sp.res, sp.frame);
        const SpriteFrame *fi = assets.frameInfo(Archive::Panel, sp.res, sp.frame);
        if (!img || !fi) continue;
        if (sp.scale < 0.999) {
            int dx = (int)std::lround(sp.x - fi->anchorX);
            int dy = (int)std::lround(sp.y - fi->anchorY);
            fb.blitScaled(*img, dx, dy, sp.scale, kSky);
        } else {
            blitAnchor(fb, assets, Archive::Panel, sp.res, sp.frame, sp.x, sp.y);
        }
    }
    // explosion FLC (Data#526) 叠画在最上面 (x-55, 295)
    if (m_boom) {
        const FlcAnimation *flc = assets.flc(Archive::Data, 526);
        if (flc && !flc->frames.empty()) {
            int fi = std::clamp(m_boomFrame, 0, (int)flc->frames.size() - 1);
            fb.blit(flc->frames[(size_t)fi], m_boomX, m_boomY);
        }
    }
    // HUD
    drawClock(fb, assets, std::clamp(m_remaining, 0, 360) / 2);
    drawDigits(fb, assets, m_giftCount[0], 2, 185, 20, 421);
    drawDigits(fb, assets, m_giftCount[1], 2, 276, 20, 421);
    drawDigits(fb, assets, m_giftCount[2], 2, 367, 20, 421);
    drawDigits(fb, assets, m_giftCount[3], 2, 458, 20, 421);
    drawDigits(fb, assets, std::min(m_score, 999), 3, 549, 20, 421);
}

} // namespace r4
