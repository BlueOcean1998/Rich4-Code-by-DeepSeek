#pragma once
// 13-mini-games.md: the three mini-games triggered by event tiles 6/7/8.
//   6 = 企鹅挖宝 (penguin treasure hunt)
//   7 = 射气球   (balloon shooting)
//   8 = 喜从天降 (treasure falls from the sky)
// The class owns its own RNG (does not consume Game::m_rng) and is driven by
// fixed timer ticks: 100 ms for kinds 6/7 and 50 ms for kind 8.
#include "core/assets.h"
#include "core/gfx.h"

#include <cstdint>
#include <string>
#include <vector>

namespace r4 {

class MiniGame {
public:
    void start(int kind, int character, uint32_t seed, int mouseX = 320);
    void stop();
    bool active() const { return m_active; }
    bool finished() const { return m_finished; }
    int kind() const { return m_kind; }
    int character() const { return m_char; }
    int score() const { return m_score; }
    int theme() const { return m_kind == 6 ? 13 : (m_kind == 7 ? 12 : 11); }
    int loopSfx() const;
    bool over() const;

    // Real-time advance (intro countdown, READY GO playback, game ticks, result).
    void update(double dt);
    void onClick(int x, int y);
    void render(Framebuffer &fb, Assets &assets, int mouseX, int mouseY);

    // Test hooks.
    void debugSkipIntro(); // jump straight into Play
    void debugTick(int ticks);
    void setMouseX(int x) { m_mouseX = x; }
    void debugSetMouseX(int x) { m_mouseX = x; }
    int debugRemaining() const { return m_remaining; }
    int debugStage() const;
    int debugTicks() const { return m_ticks; }
    bool debugGiftBoom() const { return m_boom; }
    int debugCount(int type) const; // penguin treasure counts / item counts
    int debugActiveItems() const;
    std::vector<int> takeSfx() { std::vector<int> v; v.swap(m_sfx); return v; }
    std::string debugState() const;

private:
    // Stages
    enum Stage { StIntro = 0, StReady = 1, StPlay = 2, StEndAnim = 3, StResult = 4, StDone = 5 };
    // Penguin status (original modes: 0 idle, 1 bomb found, 2 walking, 3 digging, 4 happy end, 5 sad end, 6 plain end)
    enum PMode { PIdle = 0, PBomb = 1, PWalk = 2, PDig = 3, PHappy = 4, PSad = 5, PFlat = 6 };

    int rnd(int n); // libc-like rand() % n (n > 0)
    double tickSeconds() const { return m_kind == 8 ? 0.05 : 0.10; }
    void enterPlay();
    void tick();
    void tickPenguin();
    void tickBalloon();
    void tickGift();
    void finishResult();
    void addSfx(int id) { if (id >= 0) m_sfx.push_back(id); }

    // Penguin
    void penguinInit(Assets &assets);
    void penguinFieldInit();
    void penguinClick(int x, int y);
    bool penguinAim(int c, int r);
    void penguinStep();
    void penguinUpdate();
    void penguinTimeUp();
    void penguinRender(Framebuffer &fb, Assets &assets);
    void balloonRender(Framebuffer &fb, Assets &assets);
    void giftRender(Framebuffer &fb, Assets &assets);
    void giftUpdate();
    void giftSpawn(int x, bool bomb);
    void drawClock(Framebuffer &fb, Assets &assets, int t);
    void giftPlayerBox(int &x0, int &y0, int &x1, int &y1);
    void drawBigScore(Framebuffer &fb, Assets &assets, int y);
    void drawDigits(Framebuffer &fb, Assets &assets, int value, int digits, int x0, int stride, int y);
    int cellX(int c, int r) const { return 48 * (c + r) - 64; }
    int cellY(int c, int r) const { return 24 * (r - c) + 225; }
    static bool cellWalkable(int c, int r);
    static bool cellIglooHidden(int c, int r);

    // ---- common state ----
    bool m_active = false;
    bool m_finished = false;
    int m_kind = 6;
    int m_char = 0;
    uint32_t m_rng = 1;
    int m_mouseX = 320;
    int m_score = 0;
    int m_stage = StIntro;
    int m_introLeft = 0;
    double m_acc = 0.0;
    double m_readyElapsed = 0.0;
    int m_remaining = 0;
    int m_resultTicks = 0;
    int m_ticks = 0;
    std::vector<int> m_sfx;
    bool m_assetsInit = false;
    int m_count[6] = {0, 0, 0, 0, 0, 0}; // penguin treasure counts (by type)
    int m_buried[6] = {0, 0, 0, 0, 0, 0};
    int m_giftCount[4] = {0, 0, 0, 0};

    // ---- penguin ----
    struct PTreasure { int type = 0; bool buried = true; };
    PTreasure m_treasure[9][9]; // [row][col]
    int m_pCol = 2, m_pRow = 6;
    int m_pMode = PIdle;
    int m_pAnim = 0;   // bits 0-3 frame, 4-7 facing, 8-11 rising item frame
    int m_pEnd = 0;    // 0 none, 1 ending, 2 result
    int m_pFound = 0;
    int m_pPopKind = 0;
    int m_pPopX = 0, m_pPopY = 0;
    // position / next cell / step in 16.16 cells (original 0x48bd04.. fixed point)
    int m_pPx = 0x20000, m_pPy = 0x60000;
    int m_pNx = 0x20000, m_pNy = 0x60000;
    int m_pSx = 0, m_pSy = 0;
    int m_pTx = 2, m_pTy = 6;
    bool m_pDetour = false;
    bool m_pScoreShown = false;
    bool m_hole[9][9] = {};
    // last computed sprite (drawn by penguinRender until the next tick)
    int m_pDrawRes = 80, m_pDrawFrame = 1;
    double m_pDrawX = 0, m_pDrawY = 0;
    int m_pDrawCol = 2, m_pDrawRow = 6;
    int m_pRiseRes = 0, m_pRiseFrame = 0;
    double m_pRiseX = 0, m_pRiseY = 0;

    // ---- balloon ----
    struct Balloon { bool used = false; double x = 0, y = 0; int kind = 0; int pop = 0; double top = 0; };
    Balloon m_balloons[16];
    int m_freeze = 0;
    int m_speedMode = 0; // 0 normal, 1 x2, 2 /2
    bool m_ending = false; // time is up, waiting for balloons to clear

    // ---- gift (original state machine, 13-mini-games.md §4 + mini-logic.ts Gifts) ----
    struct Drop {
        bool used = false;
        int x = 0, y = 0, vy = 0;
        int w = 0; // bits 0-3 kind, 4-6 rotation frame, 8-15 signed drift (int8)
    };
    struct GiftSprite { int res = 0, frame = 0; double x = 0, y = 0, scale = 1.0; };
    Drop m_drops[16];
    std::vector<GiftSprite> m_giftSprites;
    int m_giftEnd = 0;         // 0 running, 1 ending, 2 settle (pose + result)
    int m_tX = 110, m_tSt = 3, m_tStep = 4, m_tAt = 0; // thrower: x, state, step, throw step
    int m_bF = -1, m_bX = 0, m_bombs = 0;              // imp bomb thrower: frame (-1 = away), x, bombs in flight
    int m_playerX = 320;
    int m_playerDir = 0;       // 0 stand, 1 left, 2 right
    int m_playerPf = 0;        // walk frame
    int m_playerPose = 0;
    int m_frameN = 1;          // body frames of the catcher (Panel#100+char)
    int m_giftWalkFrames = 1;
    bool m_boom = false;
    int m_boomX = 0, m_boomY = 295, m_boomFrame = 0;
    // gift: cached body-frame boxes of the catcher character (Panel#100+char), filled by giftRender
    struct BodyBox { int ax = 0, ay = 0, w = 0, h = 0; };
    std::vector<BodyBox> m_bodyFrames;
    int m_bodyRes = -1;
    Image m_bg92;
    bool m_bg92Ready = false;
};

} // namespace r4
