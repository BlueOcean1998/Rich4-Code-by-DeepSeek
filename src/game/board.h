#pragma once
// Game rules: players, dice, node-to-node movement and landing settlement
// (property purchase / upgrade / toll / bankruptcy).
#include "core/mapdata.h"
#include <algorithm>
#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace r4 {

// Character palette colours (0x00RRGGBB) and UTF-8 display names (index = character id 0..11).
extern const uint32_t kCharacterColors[12];
extern const char *const kCharacterNames[12];
// Card names (Simplified Chinese, index 1..30; index 0 unused).
extern const char *const kCardNames[31];
int cardPrice(int id);
// Tool names and prices (index 1..13; see 05-tools-and-shop.md §1).
extern const char *const kToolNames[14];
int toolPrice(int id);
// Magic house spell names (0..11, see 06-events-gods-places.md §6.2).
extern const char *const kMagicNames[12];
// God names (Simplified Chinese, index 1..15; index 0 unused). See 06 §5.
extern const char *const kGodNames[16];

struct PlayerState {
    int character = 0;
    double x = 0, y = 0;       // world position
    int node = 0, lastNode = 0;
    int dir = 0;               // 0 down, 1 down-right, 2 right, ... (clockwise from down)
    int cash = 150000, deposit = 150000, loan = 0;
    int specialFinance = 0;    // 特别融资余额（原版 +40，银行企业控制者的无息无期限借款）
    bool ai = false;
    bool active = true;
    bool bankrupt = false;
    int points = 0;            // 点券
    int vehicle = 0;           // 0 walk, 1 moto, 2 car, 3 engineering vehicle
    int hospitalDays = 0, prisonDays = 0, transitDays = 0; // 住院 / 坐牢 / 出国·绑架 (turns)
    int hotelDays = 0;         // 旅馆住宿：0 无，>0 剩余回合，0x80 = 本回合退房走出
    int stopDays = 0;          // 停留天数 (one-turn stop etc.)
    int insuranceDays = 0;     // 保险天数
    int loanDue = 0;           // 贷款到期日 (day serial, 0 = 无到期日)
    int bankRejectDays = 0;    // 拒絕往來（原版 0x80 编码，见 bankTurnStart）
    int bankStopDays = 0;      // 暫停放款（原版 0x80 编码）
    int spriteSlot = 0;        // 0 walk, 3 moto, 6 car, 9 eng ...
    int animFrame = 0;
    int framesPerDir[21] = {1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
    int cards[15] = {0};       // 手牌：卡 ID 1..30，0 = 空（原版 15 槽）
    int sleepDays = 0;         // 冬眠（0x80 编码：0x80 表示“本回合仍生效，下回合清除”）
    int sleepwalkDays = 0;     // 梦游
    int turtleDays = 0;        // 乌龟
    int ally = 0;              // 同盟对象（玩家编号+1，0 = 无）
    int allyDays = 0;          // 同盟剩余天数
    int tools[14] = {0};       // 道具库存 1..13（每件上限 9）
    int origVehicle = 0;       // 工程車：使用前的交通工具
    int origDice = 1;          // 工程車：使用前的骰子数
    int engTurns = 0;          // 工程車剩余自身回合数（7 → 0）
    int godId = 0;             // 附身神明类型 1..15（0 = 无）
    int godDays = 0;           // 附身剩余天数（日结递减）
    int aiTemper = 0;          // AI 性格侵略性（07 §AI 性格表，kCharTemper[character]）
    bool aiUseCard = true;     // AI 是否使用卡片（原版 +0x16 bit0，默认开）
    bool aiUseTool = true;     // AI 是否使用道具（原版 +0x16 bit1，默认开）
    bool autopilot = false;    // 托管：人类玩家交由 AI 操作（原版 control bit2；托管时 ai=true）
    int aiCashPct = 50;        // 现金/存款目标比例 0..100（原版 +0x19，AI 设置界面可改）
    int aiStockPct = 30;       // 股票占总资金目标比例 0..100（原版 +0x1a，AI 设置界面可改）
    int hostility[4] = {0, 0, 0, 0}; // 对其他玩家的敌意（07 行为表）
    int monthLoss = 0;         // 本月意外損失（02 §8.5，月初结算后清零）
    int monthGain = 0;         // 本月意外之財（月初结算后清零）
    int monthBadDays = 0;      // 本月沉睡类倒楣天數（09 §7.12，月初结算后清零）
};

// 每月銀行結算報告（02 §8.5 / 09 §7.12）：updateDay 跨月时生成并冻结游戏，界面按 timer 推进。
struct MonthReport {
    bool open = false;
    bool animation = false;
    int timer = 0;             // 帧计数（60 帧/秒）
    int duration = 180;        // 关闭前的总帧数
    int count = 0;             // 存活玩家数（按编号顺序）
    int player[4] = {-1, -1, -1, -1};
    int cash[4] = {0, 0, 0, 0};           // 统计时现金
    int depositBefore[4] = {0, 0, 0, 0};  // 加息前存款
    int depositAfter[4] = {0, 0, 0, 0};   // 加息后存款
    int interest[4] = {0, 0, 0, 0};       // trunc(加息前存款×0.1)
    bool hasLoan[4] = {false, false, false, false};
    int unlucky = -1;          // 本月悲情人物下标（在 player[] 中的位置），-1 = 无
    int champion = -1;         // 本月冠军下标，-1 = 无
    int uLoss = 0, uGain = 0, uDays = 0;
    int cCash = 0, cBank = 0, cWealth = 0;
};

// 每月15日樂透開獎畫面（09 §7.8）：日期推进后冻结游戏，界面按 60 帧计时自动播放。
struct LotteryDraw {
    bool active = false;
    int stage = 0;             // 0 hello / 1 now / 2 spin / 3 who(或等待) / 4 victory(或sorry) / 5 confetti(或carry) / 6 winText
    int stageFrame = 0;        // 当前阶段已过帧数（60 帧/秒）
    int winner = -1;           // 中奖玩家下标（0 基）；-1 = 无人中奖
    int number = 0;            // 开出的号码 1..36
    int prize = 0;             // 奖池快照
    int playerCount = 0;
    int owners[36] = {0};      // 开奖前号码归属快照（玩家号+1，0 = 未售）
};

// 地图放置物（08 §3.5 / 05 §4）：类型 16 = 路障、17 = 地雷、18 = 定時炸彈（Data#395+type）。
struct MapObject {
    int type = 0;
    int node = 0;
    int dir = 0;               // 朝向（0..7）
    int host = -1;             // 附着的玩家（定時炸彈），-1 = 在节点上
    int timer = 0;             // 定時炸彈剩余步数（只在携带者移动时递减）
};

// 股票（03-stocks.md §1.1）：每局 12 支，按地图组取表。
struct Stock {
    std::string name;          // UTF-8
    int companyId = 0;         // 关联企业（commercials 下标，1 起；0 = 非企业股）
    int suspendDays = 0;       // 停牌剩余天数
    int forced = 0;            // 高 4 位涨停剩余天数，低 4 位跌停剩余天数
    int floatPool = 0;         // 市场流通池
    int turnQuota = 0;         // 本回合可买量
    double basePrice = 0;      // 初始价
    double prevClose = 0;      // 昨收
    double price = 0;          // 现价
    double volatility = 0;     // 波动系数
    double momentum = 0;       // 涨跌动量（百分比，-10..+10）
    double lastImpulse = 0;    // 当日个股随机扰动（仅记录）
};
struct PlayerStock {
    int shares = 0;
    double avgCost = 0;        // 平均成本（浮点）
};

// 交易公布栏（02 §11）：每名玩家 7 个挂牌位。
struct TradeSlot {
    int32_t kind = 0;     // 0 空；1 股票 / 2 地产 / 3 道具 / 4 卡片
    int32_t ageDays = 0;  // 挂牌天数（每日 +1）
    int32_t item = 0;     // 股票 0..11 / 地产引用 2001..5999 / 道具 1..13 / 卡片 1..30
    int32_t price = 0;    // 总售价
    int32_t shares = 0;   // 股票股数
    int32_t chain = 0;    // 挂牌时地产连锁标志快照
    int32_t level = 0;    // 挂牌时地产等级快照
};

// 新游戏设置（01-turn-and-movement.md §2）：玩法规则参数，不涉及界面布局。
struct GameSettings {
    int numPlayers = 4;
    int characters[4] = {4, 9, 3, 0}; // 阿土伯、錢夫人、孫小美、約翰喬
    bool isAi[4] = {false, true, true, true};
    int fundIndex = 1;      // 总资金下标：300000/200000/100000/50000/30000/10000
    int traffic = 0;        // 行进方式：0 步行 / 1 機車 / 2 汽車
    int landDeadline = 0;   // 土地权限：0 无限期 / 1 二年 / 2 一年 / 3 六个月 / 4 三个月 / 5 一个月
    int timeIndex = 0;      // 游戏时间：0 无限 / 730 / 365 / 182 / 91 / 30 天
    int winIndex = 0;       // 胜利条件：0 无限 / 100x / 50x / 10x / 5x / 3x 总资金
    int stockGroup = 0;
    unsigned seed = 0;
    bool animation = true;  // 动画过程：小游戏由玩家亲自玩（false = 自动结算 50+rand%20）
};
constexpr int kFundTable[6] = {300000, 200000, 100000, 50000, 30000, 10000};
constexpr int kTimeLimitTable[6] = {0, 730, 365, 182, 91, 30};
constexpr int kWinMultiplierTable[6] = {0, 100, 50, 10, 5, 3};

class Game {
public:
    enum class Phase { Idle, Dice, Move, ToolMove, Settle, Ask, EndWait, PickTarget };
    enum class AskKind { None, LandBuy, LandUpgrade, FacilityBuy, FacilityUpgrade, FacilityType, Bail, Lottery,
                         BankAtm, BankCounter, BankChairman, DiceSelect, Shop, StockSubscribe, MagicHouse,
                         PassiveFree, PassiveJiaHuo, PassiveJiaHuoPick, BirthdayCard, StealPick, SurrenderDeathGod,
                         StockAmount, Research };
    static constexpr double kTickSeconds = 0.120;
    static constexpr double kWalkSpeed = 8.0;

    void init(const MapData *map, int numPlayers, const int *characters, const bool *isAi, unsigned seed,
              int stockGroup = 0);
    void init(const MapData *map, const GameSettings &settings);

    const MapData *map() const { return m_map; }
    int count() const { return (int)m_players.size(); }
    int numPlayers() const { return (int)m_players.size(); }
    const PlayerState &player(int i) const { return m_players[(size_t)i]; }
    PlayerState &player(int i) { return m_players[(size_t)i]; }
    int remainingSteps() const { return m_steps; }
    int current() const { return m_current; }
    int day() const { return m_day; }
    int hostility(int victim, int actor) const; // 敌意数值（测试/界面用）
    int aiTemperOf(int pi) const { return (pi >= 0 && pi < (int)m_players.size()) ? m_players[(size_t)pi].aiTemper : 0; }
    // 托管 AI 设置（07 §3.1）：列出/修改人类玩家（含托管中）的 AI 参数。
    bool isHumanPlayer(int pi) const {
        if (pi < 0 || pi >= (int)m_players.size()) return false;
        const PlayerState &p = m_players[(size_t)pi];
        return p.active && !p.bankrupt && (!p.ai || p.autopilot);
    }
    void setAutopilot(int pi, bool on);
    void setAiConfig(int pi, int temper, bool useCard, bool useTool, int cashPct, int stockPct);
    bool aiTurnTried() const { return m_aiTurnTried; }
    const std::vector<PlayerState> &players() const { return m_players; }
    const PlayerState &cur() const { return m_players[m_current]; }
    Phase phase() const { return m_phase; }
    int stepsLeft() const { return m_steps; }
    double phaseLeft() const { return m_phaseLeft; }
    int diceFaces() const { return m_diceCount; }
    // M2.95：原版掷骰动画（08 §2.4 / rich4.asm fcn_00419572）
    // stage 0 = 角色掷骰动作，1 = Panel#4/5/6 翻滚 FLC，2 = Panel#3 点数面停留 500ms
    int diceAnimStage() const { return m_diceAnimStage; }
    int diceRollFrame() const { return m_diceRollFrame; }
    int dieValue(int i) const { return (i >= 0 && i < 3) ? m_diceValues[i] : 0; }
    void setDiceCount(int n); // M1.14：GO 按钮骰子数槽（09 §5）
    int priceIndex() const { return m_priceIndex; }
    int fund() const { return m_fund; }
    const std::vector<Land> &lands() const { return m_lands; }
    std::vector<Land> &lands() { return m_lands; }
    const std::vector<Facility> &facilities() const { return m_facilities; }
    std::vector<Facility> &facilities() { return m_facilities; }
    int wealth(int pi) const;
    int dateYear() const { return m_year; }
    int dateMonth() const { return m_month; }
    int dateDay() const { return m_dayOfMonth; }
    int daySerial() const { return todaySerial(); }      // M0.91：当前日期日序数（供界面算贷款剩余天数）
    const std::string &message() const { return m_message; }
    double messageLeft() const { return m_msgLeft; }
    bool gameOver() const { return m_gameOver; }
    // M1.13 原版结束流程（01 §8.1–§8.3）
    int endCode() const { return m_endCode; }      // 0 无；1 回主菜单；2 过关；3 过关后回主菜单；4 再来一局
    int failCode() const { return m_failCode; }    // -1 非失败流程；0 破产失败（先播 Data#556）；1 电脑获胜失败
    bool failureFlow() const { return m_failCode >= 0; }
    int failPlayer() const { return m_failPlayer; }
    void resolveFailureFlow(bool again);           // PLAY AGAIN? 按键→4+输家台词；超时→1
    // M1.08 破产流程（02 §9.3 / 11 §6.3）：Data#555 等待 2 秒 → 判定 → 释放资产 → 至多 3 场拍卖
    bool bankruptcyPending() const { return m_bankruptPending; }
    bool bankruptcyAuctionActive() const { return m_bankruptAucActive; }
    bool bankruptcyActive() const { return m_bankruptPending || m_bankruptAucActive; }
    int bankruptcyPlayer() const { return m_bankruptPlayer; }
    const std::vector<std::string> &log() const { return m_log; }
    int diceTotal() const { return m_diceTotal; }
    // 音频事件（Effect.mkf 编号），main 每帧取走播放（M0.26）
    void pushSfx(int id) { if (id >= 0) m_sfxEvents.push_back(id); }
    std::vector<int> takeSfxEvents() { std::vector<int> v; v.swap(m_sfxEvents); return v; }
    // M1.11：电脑使用卡片/道具的宣告事件（09 §7.2/§7.3）——(kind,id)，kind 1 卡片 / 2 道具；
    // main 取走后显示 1500ms「使用%s」画面（卡片另显示 Data#570+卡号 大图）。
    void pushAiAnnounce(int kind, int id) { if (kind > 0) m_aiAnnounceEvents.push_back({kind, id}); }
    std::vector<std::pair<int, int>> takeAiAnnounceEvents() {
        std::vector<std::pair<int, int>> v;
        v.swap(m_aiAnnounceEvents);
        return v;
    }
    // M2.50/M2.55：原版宣告事件——cardId 1..30 显示原版框+卡图+文案（fcn_00441f73）；
    // cardId 0 显示普通消息框（fcn_00440cac），durationMs 为原版等待毫秒数，
    // xOffset=100 对应参数高位 0x80000000（原版消息框左右各右移 100px）。
    struct PassiveAnnounce {
        int cardId = 0;
        std::string text;
        int durationMs = 1500;
        int xOffset = 0;
        int style = 0; // 0=卡片/普通消息框；1=交易消息框(fcn_00424502 flag=1)
        bool afterReaction = false; // M2.62：原版 fcn_00440cac 在随机哀叫(对白云)结束后才弹框
        // M3.20：节日随机卡事件——每条告示结束后，紧接着播放该玩家的得卡反应；
        // main 在 finishPassiveAnnounce 中调用 queueGainReaction，再按 afterReaction 串行。
        int reactionPlayer = -1;
        int reactionPrice = 0;
    };
    void pushPassiveAnnounce(int cardId, const std::string &text, int durationMs = 1500, int xOffset = 0, int style = 0,
                             bool afterReaction = false, int reactionPlayer = -1, int reactionPrice = 0) {
        m_passiveAnnounceEvents.push_back({cardId, text, durationMs, xOffset, style, afterReaction,
                                           reactionPlayer, reactionPrice});
    }
    void queueGainReaction(int pi, int price) { gainReactionLine(pi, price); }
    std::vector<PassiveAnnounce> takePassiveAnnounceEvents() {
        std::vector<PassiveAnnounce> v;
        v.swap(m_passiveAnnounceEvents);
        return v;
    }
    // M2.61：原版新闻窗口（fcn_0044b6df）事件——resolveNews 选中第 idx 条新闻后，
    // 由 main 读取并显示 Panel#66 + Data#(441+idx) 新闻图 2.4s（可点击/按键跳过）。
    struct NewsDisplay {
        int index = -1;
        std::string text;
        int paramA = -1;        // M2.90：阶段 1 延后执行所需目标（地/设施/玩家/公司）
        int paramB = -1;
        bool needsStage1 = false;
    };
    void pushNewsDisplay(int idx, const std::string &text) {
        if (idx >= 0 && idx < 36) m_newsDisplayEvents.push_back({idx, text});
    }
    std::vector<NewsDisplay> takeNewsDisplayEvents() {
        std::vector<NewsDisplay> v;
        v.swap(m_newsDisplayEvents);
        return v;
    }
    // M2.65：原版命运全屏卡（fcn_0044db81）——resolveFate 选定第 t 张后，由 main 读取并显示
    // Panel#66 frame1 + Data 插图（表 0x475fb4）+ 正文（左上 24,330），停留 1.6s+0.8s。
    struct FateDisplay {
        int index = -1;
        int illustration = -1;
        std::string text;
    };
    int fateIllustration(int t) const;
    std::string fateCardText(int t) const;
    void pushFateDisplay(int t) {
        if (t < 0 || t > 36) return;
        m_fateDisplayEvents.push_back({t, fateIllustration(t), fateCardText(t)});
    }
    std::vector<FateDisplay> takeFateDisplayEvents() {
        std::vector<FateDisplay> v;
        v.swap(m_fateDisplayEvents);
        return v;
    }
    // M2.85：命运卡效果延迟到卡片显示 1.6s 后执行（fcn_0044db81 分段回调）
    struct PendingFate { int player = 0; int type = -1; bool magic = false; };
    bool hasPendingFate() const { return !m_pendingFates.empty(); }
    void applyPendingFate();
    // M2.89：原版贷款到期前 3 天的人类银行大厅提醒（fcn_0043695e / fcn_00436034）。
    bool loanReminderActive() const { return m_loanReminderActive; }
    int loanReminderPlayer() const { return m_loanReminderPlayer; }
    int loanReminderStage() const { return m_loanReminderStage; }
    void advanceLoanReminder();
    // M1.16：神明附身宣告事件（11-map-effects §3.2 / fcn_0040e2a2）——(player, god)；
    // main 取走后播放 Data#(540+映射) FLC + 28px 白字（2.4 秒，可点击跳过）。
    void pushGodFx(int player, int god) { if (god > 0) m_godFxEvents.push_back({player, god}); }
    std::vector<std::pair<int, int>> takeGodFxEvents() {
        std::vector<std::pair<int, int>> v;
        v.swap(m_godFxEvents);
        return v;
    }
    // 动画模式下，神明的一次性效果（拉霸/给卡/丢卡/死神卖光）要等附身 FLC + 2.4 秒文字结束后再执行
    void finishGodFxEffect();

    void requestRoll();
    void update(double dt);
    // 小游戏（13-mini-games.md）：事件 6/7/8 在人类玩家且开启动画时挂起，等待界面回传分数。
    bool miniGamePending() const { return m_miniPending; }
    int miniGameKind() const { return m_miniRequest; }
    void finishMiniGame(int score);
    void setAnimationEnabled(bool on) { m_animation = on; }
    bool animationEnabled() const { return m_animation; }
    // 遊戲速度 0..2（慢/中/快）：原版時間基 0x46cb20 = {6,4,2} tick × 20ms → 120/80/40ms
    void setSpeedIndex(int idx);
    double tickSeconds() const { return m_tickSeconds; }
    // 财神/穷神拉霸（06 §5.7）：附身时挂起，由界面回传金额后结算。
    // 挂起期间 Game::update 不推进任何状态。
    bool slotPending() const { return m_slotPending; }
    int slotGod() const { return m_slotGod; }
    int slotPlayer() const { return m_slotPlayer; }
    bool slotHuman() const { return m_slotHuman; }
    void finishSlotMachine(int amount);
    // 转盘（02 §4.4 / 09 §6.5）：旅馆天数、购物倍数、航空天数、保险天数
    bool wheelPending() const { return m_wheelPending; }
    int wheelKind() const { return m_wheelKind; }
    const std::string &wheelName() const { return m_wheelName; }
    int wheelStartCell() const { return m_wheelStartCell; }
    void finishWheel(int stopCell);
    int gameRandom() { return nextRandom(); }
    // 每月銀行結算報告（02 §8.5 / 09 §7.12）
    bool monthReportOpen() const { return m_monthReport.open; }
    const MonthReport &monthReport() const { return m_monthReport; }
    void advanceMonthReport();     // 点击/回车：关闭报告（动画中先跳到颁奖阶段）
    void debugMonthReport();       // 测试钩子：以当前状态生成并显示报告
    // 每月乐透开奖画面（09 §7.8）
    bool lotteryDrawActive() const { return m_lotteryDraw.active; }
    const LotteryDraw &lotteryDraw() const { return m_lotteryDraw; }
    void debugGiveTicket(int player, int number); // 测试钩子：设置一个号归属并 +1000 奖池
    void debugLottery(int stage);                 // 测试钩子：以当前奖池/号码强制开奖并跳到阶段 stage
    void answer(bool yes); // respond to the pending YES/NO question (human player)
    void chooseFacility(int type); // 0..4 when the facility type menu is open; <0 = cancel (treated as park)
    // M2.09 研究所研发：1..level 开始研发（researchItem=option, researchTurns=5），<1 取消
    void chooseResearch(int option);
    // 探监 / 探病：保释名单。chooseBail(pi) 保释指定玩家，<0 = 不保释。
    // keepOpen=true 时由界面自行播放原版完成台词（M2.70），完成后再调 finishBailAsk()。
    const std::vector<int> &bailCandidates() const { return m_bailCandidates; }
    bool bailHospital() const { return m_bailHospital; }
    void chooseBail(int pi, bool keepOpen = false);
    void finishBailAsk();
    // 乐透：号码 1..36，owner 值为 玩家号+1（0 = 未售）；chooseLotto 选号购买，<1 或 >36 = 放弃
    int lotteryPool() const { return m_lotteryPool; }
    int lotteryOwner(int number) const { return (number >= 1 && number <= 36) ? m_lotteryOwner[number - 1] : 0; }
    int lotteryPick() const { return m_lotteryPick; }
    void chooseLotto(int number);
    void skipLotteryIntro();
    // 银行：ATM 与柜台。m_bankMode: 0 = 提款, 1 = 存款。
    int bankMode() const { return m_bankMode; }
    void setBankMode(int mode) { m_bankMode = mode ? 1 : 0; }
    bool bankRejected() const { return cur().bankRejectDays != 0; }
    void bankDeposit(int amount);
    void bankWithdraw(int amount);
    void bankFinishAtm();        // ATM 离开 → 柜台
    void bankLeave();            // 离开 ATM/柜台，结束银行流程
    void bankLoan(int amount);
    void bankRepay(int amount);
    void bankCounterLeave();
    static int bankDaysLeft(int v) { return v ? (v & 0x7f) + 1 : 0; }
    // 特别融资（02 §8.7）：银行企业控制者（仅人类）在董事长室周转/归还
    bool bankChairmanAvailable() const; // 当前玩家是否控制脚下银行格所属的类别 7 企业
    int bankOperator() const;           // 最后一家有控制者的类别 7 企业的控制者（玩家号，-1 无）
    void bankFinanceInfo(int &total, int &used, int &left) const; // 客户存款总额 / 目前融资 / 尚可融资
    void bankEnterChairman();           // 柜台大厅 → 董事长室（#86）
    void bankChairmanLeave();           // 董事长室 → 柜台大厅（#77 柜台语音；#91 由界面台词层播放）
    void bankFinanceBorrow(int amount); // 週轉現金（成功结束整个银行流程）
    bool bankFinanceRepay(int amount);  // 歸還款項；现金+存款不足返回 false（#90）
    void debugCustody(int pi, bool hospital, int days); // test hook: put a player into hospital / prison

    // 卡片（04-cards.md）：15 槽手牌、全局库存、获得/消耗/使用。
    bool cardPanelOpen() const { return m_cardPanel; }
    void openCardPanel();
    void closeCardPanel() { m_cardPanel = false; }
    int cardCount(int pi) const;             // 手牌数量
    bool hasCard(int pi, int id) const;
    int cardPool(int id) const { return (id >= 1 && id <= 30) ? m_cardPool[id] : 0; }
    int giveRandomCard(int pi);              // 库存加权随机 1 张，返回卡 ID（0 = 库存空）
    bool useCardSlot(int slot);              // 当前玩家使用槽 slot 的卡；成功消耗并返回 true
    void debugGiveCard(int id) { receiveCard(m_current, id); } // test hook (current player)

    // 道具（05-tools-and-shop.md）：库存 1..13、全局供应池 1..8（各 10 件）、获得/消耗/使用。
    bool toolPanelOpen() const { return m_toolPanel; }
    void openToolPanel() { m_toolPanel = true; m_cardPanel = false; }
    void closeToolPanel() { m_toolPanel = false; }
    int toolCount(int pi, int id) const;
    int toolPool(int id) const { return (id >= 1 && id <= 8) ? m_toolPool[id] : 0; }
    bool receiveTool(int pi, int id);
    bool useToolSlot(int slot);              // 面板槽位（按道具号升序紧凑排列）使用，成功返回 true
    bool useToolId(int id);                  // 当前玩家使用道具 id
    void getOffVehicle();                    // 下车：機車/汽車回库存，工程車只置 0
    void chooseDiceNumber(int number);       // 遙控骰子：1..6 选择点数，其他值取消
    void destroyVehicle(int pi);             // 毁车（受伤）
    void debugGiveTool(int id) { receiveTool(m_current, id); } // test hook (current player)
    void debugDiceSelect() { // M1.09 test hook: open the remote-dice face chooser
        m_toolPanel = false;
        m_pendingTool = 8;
        m_askKind = AskKind::DiceSelect;
        m_askText = "\u8ACB\u9078\u64C7\u9AB0\u5B50\u9EDE\u6578";
        m_phase = Phase::Ask;
        m_phaseLeft = 0;
    }
    bool debugJiaHuoAsk() { // M1.58 test hook: open the JiaHuo victim chooser the original way
        return beginJiaHuoPrompt(1, 0, 1, 100, 0, 1);
    }
    int vehicleDiceMax(const PlayerState &p) const { return p.vehicle == 1 ? 2 : (p.vehicle == 2 ? 3 : 1); }
    bool dollActive() const { return m_phase == Phase::ToolMove; }
    double dollX() const { return m_dollX; }
    double dollY() const { return m_dollY; }
    // M3.41：机器娃娃推走地图物件时的滑出动画（对象先从地图移除，由 UI 层沿行进方向绘制）。
    bool pushAnimActive() const { return m_pushActive; }
    int pushAnimType() const { return m_pushType; }
    int pushAnimDir() const { return m_pushDir; }
    double pushAnimFromX() const { return m_pushFromX; }
    double pushAnimFromY() const { return m_pushFromY; }
    double pushAnimToX() const { return m_pushToX; }
    double pushAnimToY() const { return m_pushToY; }
    double pushAnimProgress() const { return m_pushDur > 0 ? std::clamp(m_pushT / m_pushDur, 0.0, 1.0) : 1.0; }
    int dollDir() const { return m_dollDir; }
    int dollAnim() const { return m_dollAnim; }

    // 地图放置物与目标选择（道具 2/3/4/7/9/13）
    const std::vector<MapObject> &objects() const { return m_objects; }
    int objectAtNode(int node) const;
    bool hasBomb(int pi) const;
    bool pickActive() const { return m_phase == Phase::PickTarget; }
    int pickTool() const { return m_pickTool; }
    int pickCard() const { return m_pickCard; }
    int pickStage() const { return m_pickStage; }
    int pickSource() const { return m_pickSrc; }
    std::vector<int> pickCandidates() const;
    bool pickAt(int instance, double wx, double wy); // 1..1999 节点 / 2001..3999 用地 / 4001..5999 设施 / 0x8000|...
    void cancelPick();
    void setView(int rot, double zoom) { m_viewRot = rot; m_viewZoom = zoom; }
    void debugPlaceObject(int type, int node); // test hook
    void debugArrive(int pi) {
        if (pi < 0 || pi >= (int)m_players.size() || !m_players[(size_t)pi].active) return;
        bool stopHere = true;
        handleArrival(m_players[(size_t)pi], stopHere);
    } // M2.69 test hook: run one-step arrival handling on current node
    void debugArrivePass(int pi) {
        if (pi < 0 || pi >= (int)m_players.size() || !m_players[(size_t)pi].active) return;
        bool stopHere = false;
        handleArrival(m_players[(size_t)pi], stopHere);
    } // M2.87 test hook: run a pass-through (non-stop) arrival
    void debugStand(int node);                 // test hook: move current player to node
    void debugStandPlayer(int pi, int node);   // M0.97 test hook: move player pi to a board node
    int debugStandPlayerOnRef(int pi, uint32_t ref) {
        if (!m_map || pi < 0 || pi >= (int)m_players.size()) return -1;
        for (int n = 1; n < (int)m_map->nodes.size(); ++n) {
            if (m_map->nodes[(size_t)n].typeAndIdx != (uint16_t)ref) continue;
            PlayerState &p = m_players[(size_t)pi];
            p.node = n;
            p.lastNode = 0;
            p.x = m_map->nodes[(size_t)n].x;
            p.y = m_map->nodes[(size_t)n].y;
            return n;
        }
        return -1;
    }
    void debugSetLandOwner(int idx, int owner, int level);        // test hook
    void debugSetFacilityOwner(int idx, int owner, int level, int type); // test hook
    void debugAttachBomb(int pi);              // test hook: attach a timed bomb to a player
    void debugGiveCardTo(int pi, int id) { if (pi >= 0 && pi < (int)m_players.size()) receiveCard(pi, id); }
    void debugGiveToolTo(int pi, int id) { if (pi >= 0 && pi < (int)m_players.size()) receiveTool(pi, id); }
    // 测试钩子：按原版叠加规则给保险天数（(现值 + n) & 0x7f，清除 0x80 到期标记）
    void debugGiveInsurance(int pi, int days) {
        if (pi >= 0 && pi < (int)m_players.size()) m_players[(size_t)pi].insuranceDays = (m_players[(size_t)pi].insuranceDays + days) & 0x7f;
    }
    void debugSetPointsTo(int pi, int n) { if (pi >= 0 && pi < (int)m_players.size()) m_players[(size_t)pi].points = n; }
    void debugHolidayEffects() { holidayEffects(); }
    void debugAdvanceTurns(int n) { for (int i = 0; i < n; ++i) endTurn(); }
    void debugSetDeposit(int pi, int n) { if (pi >= 0 && pi < (int)m_players.size()) m_players[(size_t)pi].deposit = std::max(0, n); }
    void debugSetSpecialFinance(int pi, int n) { if (pi >= 0 && pi < (int)m_players.size()) m_players[(size_t)pi].specialFinance = std::max(0, n); }
    void debugSetVehicle(int pi, int n) { if (pi >= 0 && pi < (int)m_players.size()) m_players[(size_t)pi].vehicle = n; }
    void debugSetDiceTotal(int n) {
        m_diceTotal = n;
        int left = n;
        for (int i = 0; i < m_diceCount && i < 3; ++i) {
            int remain = m_diceCount - i - 1;
            int v = left - remain;
            if (v < 1) v = 1;
            if (v > 6) v = 6;
            m_diceValues[i] = v;
            left -= v;
        }
    }
    void debugSetStopDays(int n) { if (!m_players.empty()) m_players[(size_t)m_current].stopDays = n; } // M1.14 test hook
    void debugSetTurtleDays(int n) { if (!m_players.empty()) m_players[(size_t)m_current].turtleDays = n; } // M1.14 test hook
    void debugAdmitHospital(int pi, int days) { addDaysHospital(pi, days); }
    void debugAdmitPrison(int pi, int days) { addDaysPrison(pi, days); }
    void debugBankrupt(int pi) { bankrupt(pi); }
    // M1.45 test hook: force game-over with a given end code (1..4, see endCode()).
    void debugForceEnd(int code) {
        m_gameOver = true;
        m_endCode = code;
        m_failCode = -1;
        m_failPlayer = -1;
    }
    // 测试钩子：把玩家 P 安置进地图上第一家有住宿能力的旅馆（days 为住宿天数 1..6），
    // 按原版入住编码写 hotelDays（days-1，0 写 0x80），坐标设到旅馆建筑处。
    void debugHotelStay(int pi, int days);
    void debugAiShop(int pi) {
        if (pi < 0 || pi >= (int)m_players.size()) return;
        int saveCur = m_current;
        m_current = pi;
        resolveShop();
        m_current = saveCur;
    }
    // test hook: 让当前玩家站到企业 ci（节点引用 6000+ci）并执行商店结算（赠品/营业额测试）
    void debugShopAt(int ci) {
        if (ci < 1 || m_players.empty() || !m_map) return;
        for (int n = 0; n < (int)m_map->nodes.size(); ++n)
            if (m_map->nodes[(size_t)n].typeAndIdx == (uint16_t)(6000 + ci)) {
                m_players[(size_t)m_current].node = n;
                break;
            }
        resolveShop();
    }
    void debugSetShopOwner(int ci, int owner) {
        if (ci >= 1 && ci < (int)m_commercials.size()) m_commercials[(size_t)ci].controller = owner;
    }
    // test hook: 站到企业 ci（节点引用 6000+ci）并执行银行结算（特别融资入口测试）
    void debugBankAt(int ci) {
        if (ci < 1 || m_players.empty() || !m_map) return;
        for (int n = 0; n < (int)m_map->nodes.size(); ++n)
            if (m_map->nodes[(size_t)n].typeAndIdx == (uint16_t)(6000 + ci)) {
                m_players[(size_t)m_current].node = n;
                break;
            }
        resolveBank();
    }
    // test hook: 模拟“路过”银行事件格（仍有剩余步数），并验证退出 ATM 后恢复移动
    bool debugBankPass() {
        if (!m_map || m_players.empty()) return false;
        for (int n = 1; n < (int)m_map->nodes.size(); ++n) {
            if ((int)(m_map->nodes[(size_t)n].state & 0xFFu) != 14) continue;
            PlayerState &p = m_players[(size_t)m_current];
            p.node = n;
            m_steps = 3;
            return passBankAt(p);
        }
        return false;
    }
    // test hook: 强制下一张命运牌为类型 t（0..36）并立即结算
    void debugFate(int t) {
        if (t < 0 || t > 36 || m_fateDeck.empty()) return;
        m_fateDeck[(size_t)m_fatePtr] = t;
        resolveFate();
        while (!m_pendingFates.empty()) applyPendingFate();
    }
    // 测试用：把当前玩家站到该地产/设施对应的道路节点上并走完整落地流程（结算 + 神明落地效果）。
    bool debugStandOnRef(uint32_t ref) {
        if (!m_map || m_current < 0 || m_current >= (int)m_players.size()) return false;
        for (int n = 1; n < (int)m_map->nodes.size(); ++n) {
            if (m_map->nodes[(size_t)n].typeAndIdx != (uint16_t)ref) continue;
            PlayerState &p = m_players[(size_t)m_current];
            p.node = n;
            p.lastNode = 0;
            p.x = m_map->nodes[(size_t)n].x;
            p.y = m_map->nodes[(size_t)n].y;
            return true;
        }
        return false;
    }
    void debugSettleLand(int idx) {
        if (idx < 1 || idx >= (int)m_lands.size()) return;
        if (debugStandOnRef((uint32_t)(2000 + idx))) { resolveLanding(); return; }
        settleLand(idx);
    }
    void debugSettleFacility(int idx) {
        if (idx < 1 || idx >= (int)m_facilities.size()) return;
        if (debugStandOnRef((uint32_t)(4000 + idx))) { resolveLanding(); return; }
        settleFacility(idx);
    }
    // M2.09 测试：直接写入某研究所的研发选项与回合数。
    void debugSetResearch(int idx, int item, int turns) {
        if (idx < 1 || idx >= (int)m_facilities.size()) return;
        m_facilities[(size_t)idx].researchItem = (uint8_t)item;
        m_facilities[(size_t)idx].researchTurns = (uint8_t)turns;
    }
    // M2.09 测试：手动调用一次回合开始的研发倒计时。
    void debugTickResearch(int pi) { tickResearchTurns(pi); }
    // 時光機快照（每名人类玩家 1 槽）：保存全局游戏状态。
    struct Snapshot {
        bool valid = false;
        std::vector<PlayerState> players;
        std::vector<Land> lands;
        std::vector<Facility> facilities;
        std::vector<MapObject> objects;
        int cardPool[31] = {0};
        int toolPool[9] = {0};
        int priceIndex = 1, fund = 150000;
        int day = 1, year = 2000, month = 1, dayOfMonth = 1;
        int lotteryPool = 0;
        int lotteryOwner[36] = {0};
        std::vector<Stock> stocks;
        PlayerStock playerStocks[4][12];
        std::vector<Commercial> commercials;
        float history[12][144] = {};
        int historyCursor = 0;
        int marketClosedDays = 0;
        int marketIndex = 0;
        int monthCount = 0, dayCount = 0;
        std::vector<int> fateDeck, newsDeck;
        int fatePtr = 0, newsPtr = 0;
        unsigned rng = 1;
        int current = 0;
        // M1.47：原版快照区（07 §5.5）才有的字段。
        int baseIndex = 0;
        TradeSlot trade[4][7];
        bool original = false;   // 来自原版快照区：还原时 fund/current/rng 不在快照内
    };
    bool snapshotValid(int pi) const { return pi >= 0 && pi < (int)m_snapshots.size() && m_snapshots[(size_t)pi].valid; }
    void debugSaveSnapshot() { saveSnapshot(); }
    void debugRestoreSnapshot(int pi) { restoreSnapshot(pi); }

    // 存档 / 读档（自定义 R4SV0001 二进制格式，保存全部规则状态，M1.46 起含時光機快照 SNAP1 块；不含提示消息）
    std::vector<uint8_t> serializeState() const;
    bool deserializeState(const std::vector<uint8_t> &data);
    bool saveToFile(const std::string &path) const;
    bool loadFromFile(const std::string &path);
    // M1.40：原版 SAVE*.DAT 只读导入（0x26 魔数布局，见 07-characters-ai-savefile.md §5）
    bool loadOriginalSave(const std::string &path);
    // M1.41：把当前状态按原版 SAVE*.DAT 布局写出（读档指针/未知字段用合理默认值）
    bool saveOriginalFile(const std::string &path) const;
    // M1.43：原版存档中「尚未首次落地」的玩家（active 且 node/x/y 为全 0，原版 control=0 且 aux0≠0）。
    // 首回合开始时按原版 fcn_0040829d 随机空降到空节点。
    bool playerUnplaced(int pi) const;
    bool placeUnplacedPlayer(int pi);
    bool takeAutoSaveFlag(); // 日推进后置位，由宿主写入自动存档 SAVE0
    int stockGroup() const { return m_stockGroup; }
    int stage() const { return m_stage; }
    // 新游戏设置（M0.23）
    int maxDays() const { return m_maxDays; }
    long long targetAsset() const { return m_targetAsset; }
    int landDeadlineIndex() const { return m_landDeadline; }
    int trafficMode() const { return m_traffic; }
    int winner() const { return m_winner; } // 获胜玩家号，-1 = 无
    int daysElapsed() const { return m_dayCount; }

    // 商店（E=15，05-tools-and-shop.md §8 / 09-ui-layout.md §7.4）：卡片页(page 0) / 道具页(page 1)。
    bool shopOpen() const { return m_shopOpen; }
    int shopPage() const { return m_shopPage; }
    void shopSetPage(int page) {
        int np = page ? 1 : 0;
        if (np == m_shopPage) return;
        m_shopPage = np;
        clearVoiceQueue(); // 切换页签时丢掉上一页还没播出的台词
        enqueueVoice(np == 0 ? 1 : 6); // 12-audio / voices.ts: 卡片页 1「請挑選…卡片」、道具页 6「您要兌換什麼道具？」
    }
    int shopCardRows() const { return (int)m_shopCards.size(); }
    int shopCardId(int row) const { return (row >= 0 && row < (int)m_shopCards.size()) ? m_shopCards[(size_t)row] : 0; }
    bool shopCardSold(int row) const { return row >= 0 && row < (int)m_shopCardSold.size() && m_shopCardSold[(size_t)row]; }
    int shopToolRows() const { return (int)m_shopTools.size(); }
    int shopToolId(int row) const { return (row >= 0 && row < (int)m_shopTools.size()) ? m_shopTools[(size_t)row] : 0; }
    bool shopToolSold(int row) const { return row >= 0 && row < (int)m_shopToolSold.size() && m_shopToolSold[(size_t)row]; }
    bool shopBuyCard(int row);
    bool shopBuyTool(int row);
    bool shopSellCard(int handSlot);         // 卖出手牌槽 handSlot 的卡
    bool shopSellTool(int id);               // 卖出 1 个持有道具 id（1..8 回供应池，9..13 消失）
    int shopHeldToolId(int nth) const;       // 第 nth 个持有道具（按 id 升序，0 起）
    void shopLeave();

    // 股票（03-stocks.md）：12 支股票、玩家持股、企业与股市
    const std::vector<Stock> &stocks() const { return m_stocks; }
    const PlayerStock &playerStock(int pi, int slot) const { return m_playerStocks[pi & 3][slot & 15]; }
    const std::vector<Commercial> &commercials() const { return m_commercials; }
    int stockCompanyOf(int slot) const { return (slot >= 0 && slot < (int)m_stocks.size()) ? m_stocks[(size_t)slot].companyId : 0; }
    bool stockMarketClosed() const;            // 本日休市（marketClosedDays / 星期日）
    int festivalMusic() const { return m_festMusicDays > 0 ? m_festMusicTheme : 0; }
    // 節日效果位 1：播放畫面（資源號 res，音效號 sfx；01 §4.4 / 12-audio §1.3）
    bool takeFestivalAnim(int &res, int &sfx) {
        if (!m_festAnimPending) return false;
        m_festAnimPending = false;
        res = m_festAnimRes;
        sfx = m_festAnimSfx;
        return true;
    }
    // M3.20：节日 FLC 必须先于其后的逐人发卡告示播放（原版顺序：节日画面 -> 告示 -> 反应）。
    bool hasPendingFestivalAnim() const { return m_festAnimPending; }
    bool hasPendingFxAnim() const { return !m_fxAnimQueue.empty(); }
    // 原版 fcn_0040b0cd：房子/设施升到 5 级时的烟花特效（Data#523 + Effect#90；由 UI 层消费）
    // 其余地图 FLC（Data#525/532/552/536/537 等）也走此队列，带屏幕位置。
    bool takeFxAnim(int &res, int &sfx, int &x, int &y) {
        if (m_fxAnimQueue.empty()) return false;
        res = m_fxAnimQueue.front().res;
        sfx = m_fxAnimQueue.front().sfx;
        x = m_fxAnimQueue.front().x;
        y = m_fxAnimQueue.front().y;
        m_fxAnimQueue.pop_front();
        return true;
    }
    int stockStatus(int slot) const;           // 0 涨 1 涨停 2 跌 3 跌停 4 平
    bool stockSuspended(int slot) const { return (slot >= 0 && slot < (int)m_stocks.size()) && m_stocks[(size_t)slot].suspendDays != 0; }
    int stockValue(int pi) const;              // Σ shares × 现价（逐股截断）
    int stockCostValue(int pi) const;          // Σ shares × 平均成本（逐股截断）
    int stockHistoryAt(int slot, int idx) const { return (int)m_history[slot & 15][idx & 255]; }
    int stockHistoryCursor() const { return m_historyCursor; }
    double stockAvgHistoryPublic(int slot, int count) const { return stockAvgHistory(slot, count); }
    int stockMonthCount() const { return m_monthCount; }
    int stockDayCount() const { return m_dayCount; }
    int stockTurnQuota(int slot) const { return (slot >= 0 && slot < (int)m_stocks.size()) ? m_stocks[(size_t)slot].turnQuota : 0; }
    // 交易公布栏（02 §11）：挂牌/自动下架/购买/电脑行为。
    const TradeSlot &tradeSlot(int pi, int slot) const {
        static const TradeSlot kEmpty;
        if (pi < 0 || pi >= 4 || slot < 0 || slot >= 7) return kEmpty;
        return m_trade[(size_t)pi][(size_t)slot];
    }
    int tradeMarketPrice(int pi, int slot) const;                 // 按当前市价计算的市值
    int tradeAdd(int pi, int kind, int item, int price, int shares = 0); // 挂牌（同类同物覆盖）；返回槽位或 -1
    void tradeRemove(int pi, int slot);                           // 下架
    void tradeRefreshBoard();                                     // 自动下架校验
    int tradeBuy(int buyer, int seller, int slot);                // 0 成功; 1 现金不足; 2 道具满; 3 卡片满; 4 无效
    void aiTradeTick();                                           // 电脑回合开始的公布栏行为
    static double stockAdjustPrice(double prev, double pct); // 供界面显示涨跌停价
    // 交易：market=true 从流通池买入（扣存款），false 为企业一级市场认购（扣现金）
    void buyStock(int pi, int slot, int n, bool market);
    // mode: 1 = 市场卖出进存款；0 = 进乐透奖金池；2 = 进存款（命运 194）
    void sellStock(int pi, int slot, int n, int mode);
    // 原版 _rich4_player_sell_all_the_card / _rich4_player_sell_all_tools：
    // 清空全部卡片或道具（含交通工具），返回按原价折算的点券总值；不直接加点券。
    long long sellAllCards(int pi);
    long long sellAllTools(int pi);
    void debugGiveStock(int pi, int slot, int shares, double avgCost = 0);
    void debugSetStock(int slot, double price, double prevClose, int forced, int suspend);
    void debugStockDividends() { stockDividends(); }
    void debugStockDaily() { updateStocksDaily(); }
    bool debugAiStockSell(int pi) { return aiStockSell(pi); }
    bool debugAiStockBuy(int pi) { return aiStockBuy(pi); }
    // 股市界面（人类玩家）
    bool stockOpen() const { return m_stockOpen; }
    int stockView() const { return m_stockView; } // 0 股价表 / 1 持股表 / 2 公司资讯 / 3 本日休市
    int stockSelected() const { return m_stockSelected; }
    int stockInputMode() const { return m_stockInputMode; } // 0 无 / 1 买进 / 2 卖出
    const std::string &stockInputText() const { return m_stockInputText; }
    bool stockClosedScreen() const { return m_stockClosedScreen; }
    int stockInfoFrom() const { return m_stockInfoFrom; }
    bool stockDividendScreen() const { return m_stockDivOpen; }
    int stockLastDiv(int pi, int slot) const { return m_lastDiv[pi & 3][slot & 15]; }
    void stockDismissDividends();
    void openStockMarket();          // 人类回合 Idle 时打开
    void closeStockMarket();
    void stockSetView(int v);        // 0/1
    void stockSelectRow(int slot);   // 0..11，<0 取消选中
    void stockOpenInput(int mode);   // 1 买进 / 2 卖出（需已选中行）
    void stockInputKey(char k);      // '0'-'9' / 'b' backspace / 'c' clear
    void stockInputCommit();
    void stockInputCancel();
    long long stockInputMax() const; // M1.25：买进=min(当日可买, 存款/股价) / 卖出=持股
    void stockCommitQuantity(int n); // M1.25：原版数量键盘提交（0 张不成交但关闭输入）
    int stockSubscribeMax() const { return m_stockAmount; } // M1.25：一级市场认购上限
    void stockSubscribeCommit(int shares); // M1.25：一级市场数量键盘确认（0 张 = 取消认购）
    void stockSubscribeCancel();           // M1.25：一级市场数量键盘取消
    void stockOpenInfo();            // 打开选中行的公司资讯
    void stockCloseInfo();
    bool stockCardMode() const { return m_stockCard != 0; }
    bool stockCardPick(int slot);    // 红/黑卡：确认选股并消耗卡
    void stockCardCancel();          // 红/黑卡：取消（不消耗）

    // 拍卖（02-property-bank-bankruptcy.md §10）：拍賣卡 8、魔法屋 11、新闻公告等共用
    bool auctionOpen() const { return m_aucOpen; }
    bool auctionRunning() const { return m_aucOpen && m_aucResult == 0; }
    int auctionKind() const { return m_aucKind; }   // 0 土地 / 1 设施
    int auctionRef() const { return m_aucRef; }     // 2001.. 土地 / 4001.. 设施
    int auctionSeller() const { return m_aucSeller; }
    int auctionStart() const { return m_aucStart; }
    int auctionPrice() const { return m_aucPrice; }
    int auctionHighBidder() const { return m_aucHigh; }
    int auctionTurn() const { return m_aucTurn; }
    int auctionResult() const { return m_aucResult; } // 0 进行中 / 1 成交 / 2 流拍
    int auctionWinner() const { return m_aucWinner; }
    const std::string &auctionMessage() const { return m_aucMessage; }
    // M1.83：竞拍者气泡（rich4.asm fcn_0043a2dd WM_TIMER loc_0043a6d5）：
    // 1 = 出價 %d元 / 2 = ＰＡＳＳ / 3 = 放棄，10 拍×100ms 后消失；slot 为行动者。
    int auctionSpeech() const { return m_aucSpeech; }
    int auctionSpeechSlot() const { return m_aucSpeechSlot; }
    int auctionSpeechPrice() const { return m_aucSpeechPrice; }
    double auctionSpeechTimer() const { return m_aucSpeechTimer; }
    // M1.88：成交後の原版 60 拍（6 秒）得標者慶祝階段（rich4.asm 76500-76800 WM_TIMER）
    bool auctionCelebrating() const { return m_aucCeleb > 0; }
    // M1.93：慶祝階段已過的 100ms 拍數（0 起；-1 表示不在慶祝）。原版 WM_TIMER 以拍計，
    // 得標者慶祝立繪幀序改由此值決定，不再依賴 SDL_GetTicks()。
    int auctionCelebTicks() const;
    // M1.89：成交結果語音分段（原版狀態 9/10：0 無、1 成交語音 135、2 恭喜語音 136+角色）
    int auctionResultStage() const { return m_aucStage; }
    // M1.91：當前結果語音階段已計時秒數（互動循環用來在語音未播完時暫停階段推進）
    double auctionResultElapsed() const { return m_aucTimer; }
    void setAuctionAiDelay(double seconds) { m_aucAiDelay = seconds; }
    // M1.92：成交所有權/現金移交延到慶祝與兩段結果語音之後（原版狀態 11 fcn_00401966）
    bool auctionTransferPending() const { return m_aucPendingTransfer; }
    // M1.90：成交結果語音階段可被點擊/按鍵提前結束（原版 fcn_004544f6 等語音、左右鍵/按鍵停語音）：
    // stage 1 -> 立刻進入 stage 2（136+角色 恭喜）；stage 2 -> 立刻 auctionDismiss()。慶祝階段與流拍不受影響。
    bool auctionSkipResultSpeech();
    std::string auctionPropertyName() const;
    int auctionPropertyLevel() const;
    // M1.75：原版状态码（rich4_ui_auction.asm 2700-2790）：
    // 0 可出价 / 1 住宿中（PASS 也置 1）/ 2 消失中 / 3 坐牢中 / 4 住院中 / 5 冬眠中 / 6 夢遊中 / 7 賣方 / 8 现金不足；
    // -1 = 不显示（已放弃或未参与，原版从列表移除）
    int auctionPlayerState(int pi) const;
    bool auctionPlayerPassed(int pi) const {
        return pi >= 0 && pi < 4 && m_aucPassed[pi];
    }
    void startAuction(int seller, int refInstance); // seller -1 = 系统（流拍归无主）
    void auctionBid(int pi, int add);
    void auctionPass(int pi);
    void auctionFold(int pi);
    void auctionDismiss();
    void debugAuction(int refInstance) { startAuction(m_current, refInstance); }

    AskKind askKind() const { return m_askKind; }
    int askIndex() const { return m_askIdx; }
    int lotteryIntroStage() const { return m_lotteryIntroStage; }
    int lotteryClosing() const { return m_lotteryClosing; }
    void chooseMagic(int e); // answer a magic house spell choice (0..11)
    // M3.35: magic "draw three fate cards" processes one target at a time (fcn_00431caa).
    bool magicFateActive() const { return m_magicFateActive; }
    int magicFatePlayer() const { return m_magicFateActive ? m_magicFatePlayer : -1; }
    int magicFateTargetCount() const { return (int)m_magicFateTargets.size(); }
    bool beginNextMagicFateTarget();
    // M3.40：对象（礼物/宝箱/炸弹等）的宣告与台词播完后再结算脚下的格子事件。
    bool landingPending() const { return m_landingPending; }
    void flushPendingLanding();
    int magicGroup() const { return m_magicGroup; } // M0.76 魔法屋画面：当前对象组 0..11
    const std::vector<int> &magicTargets() const { return m_magicTargets; }
    void enqueueMagicCastVoice() { enqueueVoice(41); } // M0.76 施法 FLC 开始时播「天靈靈地靈靈～」
    bool chooseJiaHuoTarget(int k); // 人类嫁禍卡选人：k = 候选下标，<0 表示不使用
    const std::vector<int> &jiaHuoCandidates() const { return m_pendCandidates; }
    // 命运 5 生日卡（06 §3.1 / fcn_0044c3b7）：人类向每个持卡玩家收一张，逐人弹出选卡列表
    void chooseBirthdayCard(int k); // k = 当前给卡者手牌下标；无效值取第一张
    void cancelBirthdayCard();      // M2.47：右键取消当前给卡者，跳过并询问下一位（原版 fcn_0044192a 返回0）
    const std::vector<int> &birthdayHand() const { return m_birthHand; }
    int birthdayGiver() const { return (m_birthGiverPos < m_birthGivers.size()) ? m_birthGivers[m_birthGiverPos] : -1; }
    // M0.87 搶奪卡（04 §3.13 / fcn_0044192a）：人类在“对方的卡片与道具”窗口中点选
    void chooseStealCard(int slot);   // slot = 对方手牌槽 0..14（须非空）
    void chooseStealTool(int toolId); // toolId = 1..13（须对方持有）
    void cancelStealPick();           // 取消：不消耗搶奪卡
    int stealTarget() const { return m_stealTarget; }
    // M0.89 投降与死神召唤（01 §8.2 / 06 §5.3 / 11 §3.5 / rich4_player_surrender）
    bool surrenderCurrent();       // 当前人类玩家认输（破产；必要时弹出死神询问/目标选择）
    // M2.36：原版死神召唤流程（_rich4_call_god_of_death_callback）阶段
    // 1=#0042 台词，2=#0043 台词，3=选择目标，4=#0041 施法台词，5=施法 FLC
    int surrenderStage() const { return m_surrenderStage; }
    const std::vector<int> &deathTargets() const { return m_deathTargets; }
    int deathTarget() const { return m_deathTarget; }
    void advanceDeathGodDialog(); // 台词阶段计满后前进（1→2→3，4→5）
    void chooseDeathTarget(int pi); // 选定被死神附身的玩家下标
    void surrenderDeathDecline();   // 右键取消：不召唤死神，继续破产
    void finishDeathGodCast();      // 施法 FLC 结束：死神附身 + 破产结算

    void openFacilityMenuForTest(int idx); // UI test hook: shows the facility type menu without a gameplay trigger
    // M2.74：原版特殊格落地音效（core:322-345）：仅 E2..16 发声；E10..13 → 48，其余 E2..9/E14..16 → 43。
    static int landingEventSfx(int ev) {
        if (ev < 2 || ev > 16) return 0;
        return (ev >= 10 && ev <= 13) ? 48 : 43;
    }
    void debugEvent(int ev) {
        if (int sfx = landingEventSfx(ev)) pushSfx(sfx);
        resolveEvent(ev);
    } // test hook: run a landing event for the current player
    void debugNews(int t) { applyNews(t); }       // test hook: apply a news item directly
    std::string debugNewsBody(int t) const;       // test hook: render news body template with sample values
    void debugResolveNews() { resolveNews(); }    // M2.61 test hook: run original news draw selection (queues display window)
    std::string debugPrepareNews(int t);          // M2.90 test hook: 只执行 callback(ev,0)，阶段 1 留待 applyPendingNewsStage1
    bool hasPendingNewsStage1() const { return m_hasPendingNewsStage1; }
    void applyPendingNewsStage1();
void debugCompany(int ci);                    // test hook: run a company landing (visit + subscription)
void debugSubscribe(int ci);                  // M1.25 test hook: force 一级市场认购 for current player
void debugSetCompany(int ci, int controller, int category, int baseFee); // test hook
void debugMagicHouse(int group, int magic); // test hook: group <0 random, magic <0 = normal (AI picks / human asks)
    void debugSetDay(int d) { m_dayOfMonth = d; } // test hook
    void debugSetDate(int y, int m, int d) {
        if (y >= 1998 && y <= 2200 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
            m_year = y; m_month = m; m_dayOfMonth = d;
        }
    } // test hook
    // M1.80：测试确定性——开新局前的初始日期。`Game::init` 会先按系统日期执行首日股价更新
    // （updateStocksDaily 依 stockMarketClosed 依赖星期/节日），因此必须在 init 之前设置。
    void debugSetStartDate(int y, int m, int d) {
        if (y >= 1998 && y <= 2200 && m >= 1 && m <= 12 && d >= 1 && d <= 31) {
            m_startYear = y; m_startMonth = m; m_startDay = d;
        }
    }
    // test hook: give the current player a loan (deposit += amount) due N days from today
    void debugSetLoan(int amount, int dueDays) {
        PlayerState &p = m_players[(size_t)m_current];
        p.loan = std::max(0, amount);
        p.deposit += p.loan;
        p.loanDue = p.loan > 0 ? todaySerial() + dueDays : 0;
    }
    void dismissMessage() { if (m_msgLeft > 0) m_msgLeft = 0; } // original: mouse/key release ends a notice early
    void postMessage(const std::string &msg, double seconds = 2.5); // test / scripted messages
    // M0.58 语音（12-audio.md §3）：消息/台词可带 "#NNNN" 前缀，主循环取走语音号播放
    int takeVoiceId() { int v = m_voicePending; m_voicePending = -1; return v; }
    int peekVoiceId() const { return m_voicePending; }
    void clearVoiceId() { m_voicePending = -1; } // M2.98：消息框未真正显示时不抢先播语音
    // M0.66 拍卖公告等无消息框语音（12-audio.md §3，0131–0148）：逐条排队，主循环在语音空闲时取走
    void enqueueVoice(int id) { if (id >= 0) m_voiceQueue.push_back(id); }
    void clearVoiceQueue() { m_voiceQueue.clear(); } // M2.12 魔法屋跳过/进入时清空待播语音
    bool hasQueuedVoice() const { return !m_voiceQueue.empty(); } // M2.13 乐透台词等待：还有排队未播的语音
    bool takeQueuedVoice(int &out) {
        if (m_voiceQueue.empty()) return false;
        out = m_voiceQueue.front();
        m_voiceQueue.pop_front();
        return true;
    }
    void extendMessage(double seconds) { if (m_msgLeft > 0) m_msgLeft += seconds; }
    void setMapIndex(int g) { m_mapIndex = g; m_stage = (g >> 2) & 1; }
    int mapIndex() const { return m_mapIndex; }
    // M1.45：原版单阶段 4 图通关标记（0x4990f0[4]，fcn_004075c1 通关时置 1；回主菜单清零；随存档保存）
    bool mapCleared(int m) const { return m >= 0 && m < 4 && m_mapCleared[m] != 0; }
    void setMapCleared(int m, bool v) { if (m >= 0 && m < 4) m_mapCleared[m] = v ? 1 : 0; }
    void clearMapCleared() { for (int m = 0; m < 4; ++m) m_mapCleared[m] = 0; }
    bool allMapsCleared() const { return m_mapCleared[0] && m_mapCleared[1] && m_mapCleared[2] && m_mapCleared[3]; }
    // M0.59 角色反应台词（15-reactions.md / 11 §0.5）：对白云 + 表情头像 + 原版台词/语音。
    // 以队列顺序播放，主循环在 reactionActive() 期间暂停 game.update。
    struct Reaction {
        bool active = false;
        int player = -1;
        int face = 0;
        int voice = -1;
        std::string text;
        double msLeft = 0;
    };
    const Reaction &reaction() const { return m_reaction; }
    bool reactionActive() const { return m_reaction.active; }
    bool hasQueuedReaction() const { return m_reaction.active || !m_reactionQueue.empty(); }
    void sayReaction(int pi, int face, int voice, const std::string &text, double ms = 1000.0);
    int pollReaction(double dt); // 返回新开始台词的语音号（-1 = 无）
    void endReaction() { m_reaction.active = false; }
    // M3.38：伤病/入狱过场（11 §6.1）。原版先在事发地播入场台词、派救护车/警车，
    // 然后才把角色放到医院/监狱并说事件台词。这里用队列把传送与镜头切换延后到
    // 台词/动画结束，保证画面不会“抓空气”。
    bool custodyWaitingReaction() const {
        return !m_custodyQueue.empty() && m_custodyQueue.front().stage == 0;
    }
    bool custodyAnimating() const {
        return !m_custodyQueue.empty() &&
               (m_custodyQueue.front().stage == 1 || m_custodyQueue.front().stage == 2);
    }
    double custodyCamX() const { return m_custodyQueue.empty() ? 0.0 : m_custodyQueue.front().x; }
    double custodyCamY() const { return m_custodyQueue.empty() ? 0.0 : m_custodyQueue.front().y; }
    // M3.41：目标型卡牌/道具的地图 FLC 播放期间把镜头聚焦到目标位置（原版 fcn_0041d476 语义）。
    bool fxFocusActive() const { return m_fxFocusActive; }
    double fxFocusX() const { return m_fxFocusX; }
    double fxFocusY() const { return m_fxFocusY; }
    bool godLeaveActive() const { return m_godLeaveActive; }
    double godLeaveProgress() const { return m_godLeaveT / m_godLeaveDur; }
    int godLeaveType() const { return m_godLeaveType; }
    double godLeaveX() const { return m_godLeaveX; }
    double godLeaveY() const { return m_godLeaveY; }
    bool newsFocusActive() const { return m_newsFocusActive; }
    double newsFocusX() const { return m_newsFocusX; }
    double newsFocusY() const { return m_newsFocusY; }
    bool landFlashActive() const { return m_landFlashActive; }
    double landFlashTimer() const { return m_landFlashTimer; }
    const std::vector<int> &flashLands() const { return m_flashLands; }
    bool tollFlashPending() const { return m_tollPending; }
    void tickLandFlash(double dt);
    void startNewsFocus(double x, double y) {
        m_newsFocusActive = true;
        m_newsFocusX = x;
        m_newsFocusY = y;
        m_newsFocusTimer = 1.5;
    }
    void focusFxOn(double x, double y) {
        m_fxFocusActive = true;
        m_fxFocusX = x;
        m_fxFocusY = y;
    }
    void clearFxFocus() { m_fxFocusActive = false; }
    int custodyFxRes() const { return m_custodyQueue.empty() ? 0 : m_custodyQueue.front().fxRes; }
    void advanceCustodyAfterReaction();
    void markCustodyFxStarted();
    void finishCustodyAnimation();
    void settleCustodyImmediate();
    bool asking() const { return m_phase == Phase::Ask; }
    const std::string &askText() const { return m_askText; }
    // 神明（06-events-gods-places.md §5）
    int godId(int pi) const { return (pi >= 0 && pi < (int)m_players.size()) ? m_players[(size_t)pi].godId : 0; }
    int godDays(int pi) const { return (pi >= 0 && pi < (int)m_players.size()) ? m_players[(size_t)pi].godDays : 0; }
    int godLuckMoney(int pi) const;
    int godLuckFate(int pi) const;
    void debugGiveGod(int godId); // test hook: attach a god to the current player
    void cycleDiceCount();
    static int directionBetween(double x0, double y0, double x1, double y1);
    // M1.77：交易公布栏地产子窗口（原版 fcn_00424aea 土地费用列）复用
    int calcLandToll(int ownerPlus1, const char *name) const;

private:
    bool openStockForCard(int id);
    void beginSegment();
    bool passBankAt(PlayerState &p);
    int playerSpriteSlot(const PlayerState &p, int mode) const;
    void endTurn();
    int chooseNextNode() const;
    int nextRandom() const;
    void resolveLanding();
    void applyLandingGodOnce(PlayerState &p);
    void settleLand(int idx);
    void settleFacility(int idx);
    void maybeResearch(int idx);     // M2.09：落点后研究所研发询问/电脑自动下单
    void tickResearchTurns(int pi);  // M2.09：回合开始研发倒计时与完成发放
    void resolveEvent(int ev);
    void resolveNews();
    bool newsPrecondition(int t) const;
    // M2.90：prep 非空时仅执行原版 callback(ev,0) 的显示阶段，阶段 1 效果延后到 applyPendingNewsStage1()。
    std::string applyNews(int t, NewsDisplay *prep = nullptr);
    void resolveFate(bool fromMagic = false);
    bool fatePrecondition(int &t) const;
    void resolveMagicHouse(int forcedGroup, int forcedMagic);
    std::vector<int> magicTargetList(int g) const;
    void applyMagic(int e, const std::vector<int> &targets);
    bool magicUpgradeAtNode(int pi, bool sayMaxLevel = false);
    void scheduleGodExtraUpgrade(int pi) {
        m_godExtraPending = true;
        m_godExtraPi = pi;
        m_godExtraDelay = 0.50;
    }
    bool magicDemolishAtNode(int pi);
    // 06 §5.5 神明落地：天使免费加盖一层（不检查地主、设施空地不建）；恶魔拆一层（不含敌意）。
    bool freeUpgradeAtNode(int pi);
    void damageOneLevelAtNode(uint32_t ref);
    void downgradeLand(int idx);     // mode 0: one level down (chain -> cleared)
    void downgradeFacility(int idx); // mode 0: one level down (type cleared at 0)
    void clearLand(int idx);         // mode 1: owner / level / type cleared
    void clearFacility(int idx);
    int propertyCount(int pi) const; // lands + facilities owned
    int luckRoll(int kind); // 0 gain, 1 loss, 2 bad luck; 0 = no modifier
    void gainMoney(int amount, int type); // type: 0 normal, 1 luck gain
    void loseMoneyToSystem(int amount, int type); // 1 luck loss + insurance
    // 保险理赔（06 §2.3）：由地图上第一家类别 4（保险）企业出钱，钱进玩家现金
    void insuranceClaim(int pi, int amount);
    void addDaysHospital(int pi, int days);
    void addDaysPrison(int pi, int days);
    void addDaysTransit(int pi, int days, int type = 0); // type: 0 出国、1 外星人（06 §2.4 fcn_0040d375）
    void admitToPlace(int pi, int nodeType);
    void releaseFromPlace(int pi, bool hospital);
    void resolveVisit(bool hospital);
    void drawLottery();
    void advanceLotteryDraw();
    void skipAbsentTurn(PlayerState &p);
    void startDoorExit(PlayerState &p); // 06 §9.3.1：出院/出狱时先从建筑坐标走到门口格
    int wheelResult(int kind) const;
    void startWheel(int kind, const std::string &name, int cont, int arg, int arg2, int slot);
    void settleFacilityAfterWheel(int idx, int owner, int multDays);
    void transfer(int from, int to, int amount, int flags);
    void bankrupt(int pi);
    void moveBeggar(int pi, int refNode); // 01 §7.1 第 2 步：乞丐被移到远处随机空节点
    void updateDay();
    void advanceDate();
    void holidayEffects();          // 節日效果：效果位 8 = 每名在世玩家隨機得 1 張卡（01 §4.4）
    uint32_t packDate() const;
    void say(const std::string &msg, double seconds = 1.5);
    bool aiWantsBuy(int price) const;
    void applyBankTurnStart(int pi);
    void aiBankAtm(PlayerState &p);
    void aiBankCounter(PlayerState &p);
    void forceLoanRepay(int pi, int amount);
    int todaySerial() const;
    void resolveBank();
    void forcedDebit(int pi, int amount);   // 02 §8.7 垫付/强制偿还：先存款后现金，可破产
    void financeReserve();                  // 银行资金准备检查（对应 fcn_00436b0a(1)）
    void financeRecall();                   // 银行经营权易主强制偿还（对应 fcn_00436b0a(0)）
    // 股票
    void initStocks(int group);
    void updateStockQuotas();
    void updateStocksDaily();
    void updateCommercialOwner(int slot);
    void applyForcedStock(int slotOrAll);   // 0 = 全部 12 支，否则 slot+1
    int stockSlotOfCompany(int ci) const;  // 企业对应的股票槽（未上市 = -1）
    void applyNewsForced(int slot, int forced); // 新闻强制涨跌停并立即重算当日价/历史
    void stockDividends();
    bool aiStockBuy(int pi);   // 返回是否实际成交（用于特别融资易主检查）
    bool aiStockSell(int pi);
    void resolveCompany(int ci);             // 企业格（6001..7999）：一级市场认购
    void companySubscribe(int ci, int slot); // 企业停留后的股票认购询问（类别 11 选地完成后复用）
    int aiBestBuildPlot() const;             // 类别 11 建设服务：电脑选价值最高的自有地产
    bool freeBuildAt(int instance, bool &capped); // 类别 11 免费加盖一次；capped = 已达上限/无法再盖
    void finishConstructionPick(int ci, int instance, bool controller, bool built, bool capped); // 类别 11 选地完成后的结算
    double stockAvgHistory(int slot, int count) const;
    // 卡片
    void receiveCard(int pi, int id);
    void consumeCard(int pi, int id);
    // Passive-card chain (04-cards.md §2.6): 免罪 21 / 嫁祸 19 / 免费 20.
    bool tryUseMianZui(int pi);
    int tryJiaHuo(int pi, int mode, int amount);
    bool tryMianFei(int pi, int payee, int fee);
    int penaltyBearer(int target, int mode); // 免罪→-1, 嫁祸换人, 否则原目标
    // 人类被动卡询问挂起状态（M0.51）：过路费/设施费先问免費卡再问嫁禍卡。
    void beginPassiveFree(int site, int idx, int owner, int fee, int stayDays, const std::string &text);
    bool beginJiaHuoPrompt(int site, int idx, int owner, int fee, int stayDays, int mode);
    void answerPassiveFree(bool yes);
    void finishPassivePrompt();
    void passivePaySite(int payer);
    void payLandToll(int idx, int owner, int toll, int payer);
    void payFacilityFee(int idx, int owner, int fee, int stayDays, int payer);
    void completeFacilityPayment(int idx, int owner, int baseAmount, const std::string &feeName, int stayDays);
    void pushNotice(const std::string &msg, double seconds = 1.5);
    bool ownerFeeExempts(int owner, unsigned char tmpState, const std::string &feeName);
    long long godModifyFee(int payer, long long amount, const std::string &feeName, long long *originalOut = nullptr);
    int deathPaySubstitute(int exclude, const std::string &feeName);
    void eventReactionLine(int pi, int face, int idx); // 15-reactions §3 事件台词（按角色表）
    void toolReactionLine(int pi, int face, int idx); // 15-reactions §3.5 道具台词（按角色表）
    void gainReactionLine(int pi, int price); // 原版 fcn_0044f230：得到东西的台词分级
    void payMoneyReactions(int payer, int owner, int amount); // §3.3 付钱/收钱台词
    void companyFeeReaction(int pi, int amount); // 原版 fcn_0044f42d：企业收费付款人台词
    void admitReactionLine(int pi, int days); // 11 §6 / 15 §3.4 住院/坐牢/出国入场台词（按天数）
    void avoidReactionLine(int pi, int amount); // 原版 fcn_0044f567：厄运被神明化解时的庆幸台词
    void sameStreetReactionLine(int pi, int landIdx, bool upgrading); // 原版 fcn_0044f627：同名地段自有>=3块时的台词
    bool applyCardEffect(int pi, int id);
    bool cardNeedsTarget(int id) const;
    bool cardTargetValid(int id, int inst) const;
    std::vector<int> cardTargetList(int id) const;
    bool applyCardTarget(int id, int inst);
    bool tickTurnCounters(PlayerState &p); // 返回 true 表示本回合是出院/出狱回合（先走门口格）
    // 道具
    void consumeTool(int pi, int id, bool toPool);
    void tickEngineering(PlayerState &p);
    void beginDollSegment();
    void engineeringDemolish(PlayerState &p);
    void handleArrival(PlayerState &p, bool &stop);
    void handleDollArrival();
    void removeObjectAt(int idx, bool toPool);
    void applyMissile(double tx, double ty, bool nuclear);
    void saveSnapshot();
    void restoreSnapshot(int slot);
    bool applyTeleport(int src, int dst);
    // 神明与地图对象（06 §5）
    int giveRandomTool(int pi);
    int randomFreeNode(int originNode, bool distant) const;
    void spawnGodObject(int type, int originNode);
    void spawnInitialObjects();
    void resetMonthlyObjects();
    void tickGods();
    void attachGod(int pi, int godId);
    void applySlotResult(int godId, int pi, int amount);
    void detachGod(int pi, bool quiet);
    void handleGodArrival(PlayerState &p, bool stop);
    void applyLandingGod(PlayerState &p);
    // 商店
    void resolveShop();
    // AI 主动用卡/道具与敌意（07 行为表、04 §5、05 §10）
    void aiPreRoll();
    bool aiCardGate(int cardId) const;
    bool aiToolGate(int toolId) const;
    bool aiFindCardTarget(int cardId, int &inst) const;
    bool aiPlayStockCard(int cardId);
    bool aiTryUseCard();
    bool aiUseToolOnce(int toolId);
    bool aiTryUseTool();
    void aiShop();
    void updateHostility(int victim, int actor, long long amount);
    int mostHostile(int pi) const;
    bool aiNodeAhead(const PlayerState &p, int steps, std::vector<int> &nodes) const;

    const MapData *m_map = nullptr;
    std::vector<PlayerState> m_players;
    std::vector<Land> m_lands;
    std::vector<Facility> m_facilities;
    int m_current = 0;
    Phase m_phase = Phase::Idle;
    double m_phaseLeft = 0;
    int m_steps = 0;
    int m_diceCount = 1;
    int m_diceTotal = 0;
    int m_diceValues[3] = {1, 1, 1};
    int m_diceAnimStage = 0;
    int m_diceRollFrame = 0;
    double m_diceAnimTimer = 0;
    int m_diceFrameMs = 50;
    int m_segTick = 0;
    int m_segTicks = 1;
    double m_segX0 = 0, m_segY0 = 0, m_segX1 = 0, m_segY1 = 0;
    double m_timer = 0;
    double m_animTimer = 0;
    double m_segTimer = 0;
    int m_fund = 150000;
    int m_priceIndex = 1;
    int m_day = 1;
    int m_year = 2000, m_month = 1, m_dayOfMonth = 1;
    int m_startYear = 0, m_startMonth = 0, m_startDay = 0; // 0 = 使用系统日期
    bool m_monthChanged = false;
    std::string m_message;
    double m_msgLeft = 0;
    std::vector<std::pair<std::string, double>> m_noticeQueue;
    int m_voicePending = -1;
    std::deque<int> m_voiceQueue;
    std::deque<Reaction> m_reactionQueue;
    struct FxAnim { int res; int sfx; int x; int y; };
    std::deque<FxAnim> m_fxAnimQueue;
    bool m_fxFocusActive = false;
    double m_fxFocusX = 0.0;
    double m_fxFocusY = 0.0;
    bool m_godLeaveActive = false;
    double m_godLeaveT = 0.0;
    double m_godLeaveDur = 0.9;
    int m_godLeaveType = 0;
    double m_godLeaveX = 0.0;
    double m_godLeaveY = 0.0;
    bool m_newsFocusActive = false;
    double m_newsFocusX = 0.0;
    double m_newsFocusY = 0.0;
    double m_newsFocusTimer = 0.0;
    bool m_landFlashActive = false;
    double m_landFlashTimer = 0.0;
    std::vector<int> m_flashLands;
    bool m_tollPending = false;
    bool m_godExtraPending = false;
    int m_godExtraPi = -1;
    double m_godExtraDelay = 0.0;
    int m_tollPayer = -1;
    int m_tollOwner = -1;
    int m_tollAlly = -1;
    int m_tollAllyShare = 0;
    long long m_tollAmount = 0;
    void startSameStreetFlash(int idx);
    void startLandFlashOne(int idx);
    struct CustodyEvent {
        int player = 0;
        int kind = 0; // 0 hospital, 1 prison
        int days = 0;
        double x = 0.0, y = 0.0; // incident position where the player was arrested
        int fxRes = 0, fxSfx = 0, fxX = 0, fxY = 0;
        int stage = 0; // 0 waiting initial reaction, 1 fx queued, 2 fx playing
    };
    std::deque<CustodyEvent> m_custodyQueue;
    bool m_landingGodApplied = false;
    Reaction m_reaction;
    void queueFxAnim(int res, int sfx, int x, int y) { m_fxAnimQueue.push_back({res, sfx, x, y}); }
    void queueUpgradeFireworks() {
        m_fxAnimQueue.push_back({523, 90, 0, 40});
        m_log.push_back("[fx] upgrade fireworks (Data#523, sfx 90)");
    }
    int m_lastReactionVoice = -1;
    std::string m_lastReactionText;
    bool cardReaction(int speaker, int cardId, int mode, int face); // mode 0 使用者 / 1 对自己 / 2 受害人
    int m_voiceHint = -1;
    int m_mapIndex = 0;
    bool m_animation = true;
    double m_tickSeconds = kTickSeconds;
    bool m_miniPending = false;
    int m_miniRequest = 0;
    bool m_slotPending = false;
    int m_slotGod = 0;
    int m_slotPlayer = 0;
    bool m_slotHuman = false;
    bool m_wheelPending = false;
    int m_wheelKind = 0;
    std::string m_wheelName;
    int m_wheelStartCell = 0;
    int m_wheelCont = 0;
    int m_wheelArg = 0;
    int m_wheelArg2 = 0;
    int m_wheelSlot = 0;
    bool m_wheelResumeLanding = false;
    std::vector<std::string> m_log;
    bool m_gameOver = false;
    AskKind m_askKind = AskKind::None;
    int m_askIdx = 0;
    int m_researchAfterAsk = 0; // M2.09：落点设施询问（建设/升级）结束后补查研究所研发
    std::string m_askText;
    int m_lotteryIntroStage = 0; // 原版 fcn_0042f7fc：0=#0011,1=#0012,2=#0013
    double m_lotteryIntroTime = 0.0;
    int m_lotteryClosing = 0; // M2.64：1=#0014成交,2=#0015現金不足,3=#0016取消
    double m_lotteryClosingTime = 0.0;
    int m_lotteryPick = 0; // 本窗口已圈選的號碼（1..36；0=未選）
    std::vector<int> m_bailCandidates;
    bool m_bailHospital = false;
    std::vector<int> m_magicTargets; // magic house: chosen target group
    int m_magicGroup = 0;
    std::vector<int> m_magicRest;    // M0.97: magic-house targets still pending after a FacilityType ask
    int m_magicRestSpell = -1;
    bool m_magicFateActive = false;
    std::vector<int> m_magicFateTargets;
    size_t m_magicFateNext = 0;
    int m_magicFatePlayer = -1;
    int m_magicFateRemaining = 0;
    int m_magicFateVisitor = -1;
    bool m_landingPending = false;
    bool m_roadblockForcedLand = false; // 路障拦停后仍需结算停靠格（如命运）
    bool m_objectForcedStop = false;
    // 人类被动卡询问挂起状态（M0.51）
    bool m_pendActive = false;
    int m_pendSite = 0; // 1 = 土地过路费, 2 = 设施费
    int m_pendIdx = 0;
    int m_pendOwner = 0;
    int m_pendFee = 0;
    int m_pendStayDays = 0;
    int m_pendMode = 1;
    std::vector<int> m_pendCandidates;
    std::vector<int> m_birthGivers; // 生日卡：先固定的给卡者列表
    std::vector<int> m_birthHand;   // 当前给卡者手牌（供界面展示）
    size_t m_birthGiverPos = 0;
    int m_birthGot = 0;
    // 设施类型选单来源（原版 fcn_0040b110 内对空地人类弹 fcn_00440aac，选择同步返回后继续流程）
    bool m_askFreeBuild = false;   // 免费建设（不扣地价）
    bool m_askFreeSecond = false;  // 建设服务控制者：选完类型后再免费加盖一次
    int m_askFreeCompany = 0;      // 建设服务企业编号（完成后继续认购/结算）
    bool m_askFreeTool9 = false;   // 機器工人（工具 9）：选完类型后消耗道具
    // 天使/福神/魔法屋：人类玩家停在空地设施上的免费加盖先弹设施类型选单（原版 fcn_0040b110 → fcn_00440aac）
    bool m_magicFreeBuild = false;
    int m_magicFreePi = 0;
    int m_magicFreeGid = 0;
    bool m_magicFreeSay = false;
    void startBirthdayAsk();
    void finishBirthdayAsk();
    int m_stealTarget = -1; // 搶奪卡对象（人类选择窗口期间）
    int m_surrenderStage = 0;
    int m_surrenderPlayer = -1;
    int m_deathTarget = -1;
    std::vector<int> m_deathTargets;
    int m_lotteryPool = 0;
    int m_lotteryOwner[36] = {0};
    mutable unsigned m_rng = 1;
    std::vector<int> m_fateDeck;   // 0..36 shuffled once per game, drawn cyclically
    int m_fatePtr = 0;
    std::vector<int> m_newsDeck;   // 0..35 shuffled once per game, drawn cyclically
    int m_newsPtr = 0;
    int m_stage = 0;               // 0 = first stage (classic 4-map group); map-specific prison cards apply
    uint8_t m_mapCleared[4] = {0, 0, 0, 0}; // M1.45：本阶段 4 图通关标记（原版 0x4990f0）
    int m_bankMode = 0;            // 0 = 提款, 1 = 存款
    bool m_bankPass = false;       // 路过银行只进 ATM，退出后继续本回合剩余步数（02 §8.1）
    bool m_turnStarted = false;    // per-player turn-start work done
    bool m_turnDoorReady = false;  // M2.89：本回合开始时的医院/监狱门口 exit 标记（提醒窗口跨越多个 tick）
    int m_cardPool[31] = {0};      // 卡片库存 1..30
    bool m_cardPanel = false;      // 人类卡片面板打开
    int m_toolPool[9] = {0};       // 道具全局供应池 1..8
    bool m_toolPanel = false;      // 人类道具面板打开
    int m_pendingTool = 0;         // 等待参数的道具（遙控骰子 = 8）
    bool m_shopOpen = false;
    int m_shopPage = 0;            // 0 = 卡片页, 1 = 道具页
    std::vector<int> m_shopCards;  // 卡片货架（行号 → 卡 ID）
    std::vector<char> m_shopCardSold;
    std::vector<int> m_shopTools;  // 道具货架（行号 → 道具 ID 1..8）
    std::vector<char> m_shopToolSold;
    int m_shopCi = 0;                        // 本次商店对应企业编号（0 = 非企业商店）
    // 機器娃娃（工具 1）：临时行动者，沿道路走 9 步
    double m_dollX = 0, m_dollY = 0, m_dollX0 = 0, m_dollY0 = 0, m_dollX1 = 0, m_dollY1 = 0;
    bool m_pushActive = false;
    int m_pushType = 0, m_pushDir = 0;
    double m_pushFromX = 0, m_pushFromY = 0, m_pushToX = 0, m_pushToY = 0, m_pushT = 0, m_pushDur = 0.32;
    double m_dollTimer = 0;
    int m_dollNode = 0, m_dollLast = 0, m_dollDir = 0, m_dollSteps = 0, m_dollSegTick = 0, m_dollSegTicks = 1,
        m_dollAnim = 0;
    std::vector<MapObject> m_objects;
    std::vector<uint8_t> m_origTemplate; // M1.42: 原版存档原始字节模板（导出时保留未知字段与快照）
    int m_pickTool = 0;
    int m_pickCard = 0;             // 卡片目标选择：正在选目标的卡 ID（0 = 无）
    int m_pickStage = 0;            // 傳送機：0 选源，1 选目的地
    int m_pickSrc = 0;
    int m_pickCompany = 0;          // 类别 11 建设服务选地：正在处理的企业索引（0 = 无）
    std::vector<Snapshot> m_snapshots; // 4 槽（玩家 0..3 的人类玩家）
    int m_viewRot = 0;
    double m_viewZoom = 1.0;
    // 股票
    std::vector<Stock> m_stocks;
    PlayerStock m_playerStocks[4][12];
    std::vector<Commercial> m_commercials;
    float m_history[12][144] = {};
    int m_historyCursor = 0;
    int m_marketClosedDays = 0;
    int m_festMusicTheme = 0;                  // 节日音乐主题（12-audio §1.3，+10 曲目 13/14）
    int m_festMusicDays = 0;                   // 节日音乐剩余天数（低 4 位计数，01 §4.1 步 1）
    bool m_festAnimPending = false;            // 节日画面待播（效果位 1；由 UI 层消费）
    int m_festAnimRes = 0;                     // 节日画面 FLC 资源号（Data#）
    int m_festAnimSfx = 0;                     // 节日画面音效号（Effect#）
    int m_marketIndex = 0;
    int m_baseIndex = 0;
    int m_monthCount = 0;
    int m_dayCount = 0;
    int m_stockGroup = 0;
    int m_stockRank[12][4] = {}; // 每支关联企业的股东名次（玩家号+1，0=空）
    bool m_aiStockDone = false;
    int m_stockAmount = 0;       // 一级市场认购询问中的最大可认购股数
    bool m_stockOpen = false;
    bool m_stockTraded = false;  // 人类本次打开股市后是否成交过（关闭时做易主检查）
    int m_stockCard = 0; // 24 紅卡 / 25 黑卡选股模式
    int m_stockView = 0;
    int m_stockSelected = -1;
    int m_stockInputMode = 0;
    std::string m_stockInputText;
    bool m_stockClosedScreen = false;
    int m_stockInfoFrom = 0;
    bool m_stockDivOpen = false;
    double m_stockDivTimer = 0;
    bool m_lotteryPending = false; // 15 日分红表关闭后等待开奖（01 §4.2 第 12 步）
    int m_lastDiv[4][12] = {};
    TradeSlot m_trade[4][7];      // 交易公布栏挂牌位（02 §11，不计入 POD 快照）
    // 拍卖
    bool m_aucOpen = false;
    int m_aucKind = 0, m_aucRef = 0, m_aucSeller = -1;
    int m_aucPostSayPlayer = -1; // M2.53：魔法屋拍賣魔法的收尾 player_say("？？？...")
    int m_aucStart = 0, m_aucPrice = 0;
    int m_aucHigh = -1, m_aucTurn = -1, m_aucResult = 0, m_aucWinner = -1;
    bool m_aucIn[4] = {false, false, false, false};
    bool m_aucFold[4] = {false, false, false, false};
    bool m_aucPassed[4] = {false, false, false, false};
    int m_aucMax[4] = {0, 0, 0, 0};
    int m_aucReason[4] = {0, 0, 0, 0};
    double m_aucTimer = 0;
    double m_aucAiDelay = 0.45;
    double m_aucCeleb = 0;
    int m_aucStage = 0;
    std::string m_aucMessage;
    int m_aucSpeech = 0, m_aucSpeechSlot = -1, m_aucSpeechPrice = 0; // M1.83
    double m_aucSpeechTimer = 0;
    // M1.92：待移交的成交（auctionFinish 設定，auctionDismiss 時應用）
    bool m_aucPendingTransfer = false;
    int m_aucPendingWinner = -1, m_aucPendingPrice = 0;
    void applyAuctionTransfer();
    int auctionAiMax(int pi) const;
    void auctionAdvance();
    void auctionFinish(int result, int winner);
    void updateAuction(double dt);
    bool m_autoSaveFlag = false;
    // 每月銀行結算報告（02 §8.5 / 09 §7.12）
    MonthReport m_monthReport;
    void buildMonthReport();
    void closeMonthReport();
    LotteryDraw m_lotteryDraw;
    bool m_aiTurnTried = false;      // AI 本回合已尝试过主动用卡/道具/商店
    bool m_aiShopDone = false;       // AI 本回合已在商店购物
    // 新游戏设置 / 胜负（01 §2、§8）
    int m_maxDays = 0;
    long long m_targetAsset = 0;
    int m_landDeadline = 0;
    int m_traffic = 0;
    int m_winner = -1;
    // M1.13 原版结束流程
    int m_endCode = 0;
    int m_failCode = -1;
    int m_failPlayer = -1;
    int humanPlayerIndex() const;
    void applyEndCodeForWinner(int winner);
    uint32_t landExpireDate() const;
    void checkVictory();
    // M1.08 破产流程
    void finishBankruptcy();
    void releaseBankruptAssets(int pi);
    void startNextBankruptAuction();
    bool m_bankruptPending = false;
    double m_bankruptTimer = 0.0;
    int m_bankruptPlayer = -1;
    bool m_bankruptWasHuman = false;
    bool m_bankruptEndTurn = false;
    std::vector<int> m_bankruptAucQueue;
    bool m_bankruptAucActive = false;
    bool m_stockDivDeferred = false;
    int m_humanCount = 0;
    std::vector<int> m_sfxEvents;
    std::vector<std::pair<int, int>> m_aiAnnounceEvents;
    std::vector<PassiveAnnounce> m_passiveAnnounceEvents;
    std::vector<NewsDisplay> m_newsDisplayEvents;
    bool m_hasPendingNewsStage1 = false;
    NewsDisplay m_pendingNews;
    std::vector<FateDisplay> m_fateDisplayEvents;
    std::vector<PendingFate> m_pendingFates;
    bool m_loanReminderActive = false;
    int m_loanReminderPlayer = -1;
    int m_loanReminderStage = 0;
    double m_loanReminderTimer = 0.0;
    std::vector<std::pair<int, int>> m_godFxEvents;
    std::vector<std::pair<int, int>> m_godFxEffects; // (player, god)，等待附身宣告结束后结算
    void applyGodEffect(int pi, int gid);
    bool m_doorExit = false; // 本回合正在走「医院/监狱门口格」（hospitalDays/prisonDays == 0x80）
};

struct SavePreview {
    bool valid = false;
    bool original = false; // M1.40：原版 0x26 格式
    int gmap = 0;          // 阶段×4 + 阶段内地图号（0..7）
    int stockGroup = 0, stage = 0;
    int year = 0, month = 0, day = 0;
    int numPlayers = 0;
    int characters[4] = {0, 0, 0, 0};
};
bool peekSaveInfo(const std::string &path, SavePreview &out);

} // namespace r4
