#include "game/board.h"
#include "game/holidays.h"
#include "game/lines.h"
#include "game/slotmachine.h"

#include "core/mapdata.h"
#include "core/fsutil.h"
#include "core/projection.h"
#include "core/text.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <ctime>
#include <fstream>
#include <utility>

namespace r4 {

// M1.40：读取原版存档（UTF-8 路径安全）。
static bool origReadWholeFile(const std::string &path, std::vector<uint8_t> &out) {
    FILE *fp = openFileUtf8(path, L"rb");
    if (!fp) return false;
    std::fseek(fp, 0, SEEK_END);
    const long len = std::ftell(fp);
    std::fseek(fp, 0, SEEK_SET);
    if (len < 0) {
        std::fclose(fp);
        return false;
    }
    out.assign((size_t)len, 0);
    const size_t rd = len > 0 ? std::fread(out.data(), 1, (size_t)len, fp) : 0;
    std::fclose(fp);
    return rd == (size_t)len;
}

const uint32_t kCharacterColors[12] = {
    0x946126, 0xbdc3c6, 0x41323b, 0xc626c3, 0xc5b830, 0xed9d9d,
    0x00f038, 0xffffa0, 0xe77c08, 0xcc1a20, 0x2017fe, 0x0ebdbd,
};
const char *const kCharacterNames[12] = {
    "約翰喬", "沙隆巴斯", "忍太郎",
    "錢夫人", "阿土伯", "莎拉公主",
    "宮本寶藏", "糖糖", "烏咪",
    "孫小美", "小丹尼", "金貝貝",
};
// Percentage of the starting fund held as cash at game start (the rest goes to the bank).
static const int kCashPercent[12] = {50, 40, 70, 60, 40, 70, 50, 40, 60, 50, 55, 80};
// AI 性格侵略性（07 行为表，下标 = 角色 id）：门槛计算 f7 − aiTemper；d>=2 不用，d==1 时 1/3 概率。
static const int kCharTemper[12] = {2, 1, 2, 2, 1, 1, 1, 0, 0, 0, 1, 2};

// 卡片总表（04-cards.md §1）：名称 / 价格 / 库存。
const char *const kCardNames[31] = {
    "", "均富卡", "均貧卡",
    "購地卡", "換地卡", "換屋卡",
    "轉向卡", "改建卡", "拍賣卡",
    "天使卡", "惡魔卡", "怪獸卡",
    "拆除卡", "搶奪卡", "停留卡",
    "冬眠卡", "夢遊卡", "陷害卡",
    "復仇卡", "嫁禍卡", "免費卡",
    "免罪卡", "送神符", "請神符",
    "紅卡", "黑卡", "查稅卡",
    "漲價卡", "查封卡", "同盟卡",
    "烏龜卡",
};
static const int kCardPrices[31] = {
    0, 200, 200, 35, 25, 20, 20, 15, 20, 160, 180, 60, 15, 25, 20,
    100, 25, 20, 20, 40, 25, 25, 10, 20, 50, 30, 35, 35, 35, 40, 70,
};
static const int kCardSupply[31] = {
    0, 1, 2, 4, 4, 4, 3, 8, 3, 2, 1, 2, 5, 4, 4,
    2, 4, 4, 4, 4, 4, 4, 3, 3, 3, 3, 4, 3, 3, 2, 3,
};
int cardPrice(int id) { return (id >= 1 && id <= 30) ? kCardPrices[id] : 0; }

// 道具总表（05-tools-and-shop.md §1）：名称 / 价格（点券）/ 全局供应（仅 1..8，各 10 件）。
const char *const kToolNames[14] = {
    "", "機器娃娃", "路障", "地雷",
    "定時炸彈", "機車", "汽車", "飛彈",
    "遙控骰子", "機器工人", "時光機", "傳送機",
    "工程車", "核子飛彈",
};
// M2.09：研究所五件道具的原版表名（fcn_004402d7 表 0x47ff22，繁體），用于研发完成提示。
static const char *const kResearchToolNames[5] = {
    "\u6A5F\u5668\u5DE5\u4EBA", "\u6642\u5149\u6A5F", "\u50B3\u9001\u6A5F",
    "\u5DE5\u7A0B\u8ECA", "\u6838\u5B50\u98DB\u5F48",
};
static const int kToolPrices[14] = {0, 15, 30, 25, 25, 80, 150, 100, 30, 30, 40, 95, 150, 250};
static const int kToolSupply[9] = {0, 10, 10, 10, 10, 10, 10, 10, 10};
int toolPrice(int id) { return (id >= 1 && id <= 13) ? kToolPrices[id] : 0; }

// 魔法屋魔法名（06-events-gods-places.md §6.2）。
const char *const kMagicNames[12] = {
    "\u8B8A\u8CE3\u6240\u6709\u5361\u7247", "\u62BD\u53D6\u547D\u904B\u4E09\u5F35", "\u7ACB\u523B\u5750\u7262\u4E09\u5929",
    "\u539F\u5730\u505C\u7559\u4E00\u56DE\u5408", "\u5B58\u5165\u6240\u6709\u73FE\u91D1", "\u5C31\u5730\u52A0\u84CB\u623F\u5C4B",
    "\u5F97\u4E00\u5F35\u5361\u7247", "\u5411\u5F8C\u8F49", "\u8B8A\u8CE3\u6240\u6709\u9053\u5177",
    "\u5C31\u5730\u62C6\u9664\u623F\u5C4B", "\u4F4F\u9662\u6AA2\u67E5\u4E09\u5929", "\u62CD\u8CE3\u7576\u683C\u571F\u5730",
};
// M2.12：魔法屋对象组名称（原版 #0046..#0057），AI 分支消息用
static const char *const kMagicGroupNames[12] = {
    "\u8CA1\u7522\u6700\u591A\u7684\u4EBA", "\u571F\u5730\u6700\u591A\u7684\u4EBA", "\u623F\u5C4B\u6700\u591A\u7684\u4EBA",
    "\u73FE\u91D1\u6700\u591A\u7684\u4EBA", "\u5B58\u6B3E\u6700\u591A\u7684\u4EBA", "\u9EDE\u5238\u6700\u591A\u7684\u4EBA",
    "\u8D70\u8DEF\u7684\u4EBA",     "\u9A0E\u6A5F\u8ECA\u7684\u4EBA", "\u958B\u6C7D\u8ECA\u7684\u4EBA",
    "\u795E\u660E\u9644\u8EAB\u7684\u4EBA", "\u6240\u6709\u7537\u751F", "\u6240\u6709\u5973\u751F",
};

// 神明名称与幸运值（06-events-gods-places.md §5.1）。
const char *const kGodNames[16] = {
    "", "小財神", "大財神", "小福神",
    "大福神", "小窮神", "大窮神", "小衰神",
    "大衰神", "天使", "小惡魔", "惡犬",
    "土地公", "禮物", "寶箱", "死神",
};
static const int kGodLuckMoney[16] = {0, 100, 150, 0, 0, -60, -100, 0, 0, 60, -60, 0, 0, 0, 0, -200};
static const int kGodLuckFate[16] = {0, 0, 0, 100, 150, 0, 0, -60, -100, 60, -60, 0, 0, 0, 0, -200};

// 股票表（03-stocks.md §2.2）：8 组 × 12 支。company = 关联企业槽（f4 标志）。
struct StockDef {
    const char *name;
    float base;
    float vol;
    int pool;
    bool company;
};
static const StockDef kStockTable[8][12] = {
    { // 0 台湾
        {"中國信託", 100, 1.0f, 10000, true}, {"台灣人壽", 40, 0.6f, 5000, true},
        {"大宇百貨", 25, 1.5f, 10000, true}, {"台積電", 180, 1.6f, 10000, false},
        {"大宇資訊", 80, 1.2f, 10000, false}, {"台灣塑膠", 60, 1.0f, 10000, false},
        {"裕隆汽車", 60, 1.4f, 10000, false}, {"遠東紡織", 27, 0.9f, 10000, false},
        {"統一超商", 310, 0.7f, 10000, false}, {"震旦行", 66, 1.0f, 10000, false},
        {"萊爾富", 171, 1.4f, 10000, false}, {"聯合報", 280, 0.8f, 10000, false},
    },
    { // 1 大陆
        {"上海銀行", 70, 1.2f, 10000, true}, {"中國人壽", 36, 1.0f, 5000, true},
        {"王府井百貨", 20, 1.6f, 10000, true}, {"中國石油", 15, 1.5f, 0, true},
        {"聯想科技", 300, 2.0f, 10000, false}, {"頂新食品", 296, 1.8f, 10000, false},
        {"東方實業", 133, 1.4f, 10000, false}, {"匯豐證券", 170, 1.5f, 10000, false},
        {"大慶石油", 121, 0.8f, 10000, false}, {"長城電機", 60, 0.4f, 10000, false},
        {"長江建設", 92, 0.6f, 10000, false}, {"大眾軟體", 366, 1.0f, 10000, false},
    },
    { // 2 日本
        {"富士銀行", 160, 0.8f, 10000, true}, {"三井生命", 99, 1.4f, 5000, true},
        {"三越百貨", 22, 2.0f, 10000, true}, {"日產建設", 28, 2.0f, 5000, true},
        {"SEGA", 300, 1.0f, 5000, true}, {"豐田汽車", 35, 1.2f, 5000, true},
        {"松下電機", 540, 1.0f, 10000, false}, {"日立機電", 830, 1.0f, 10000, false},
        {"SONY", 300, 1.2f, 10000, false}, {"三菱工業", 225, 0.7f, 10000, false},
        {"任天堂", 300, 1.0f, 10000, false}, {"德間書店", 150, 0.8f, 10000, false},
    },
    { // 3 美国
        {"花旗銀行", 200, 1.0f, 10000, true}, {"喬治亞人壽", 55, 0.8f, 5000, true},
        {"環球百貨", 20, 2.0f, 10000, true}, {"聯合航空", 18, 1.0f, 5000, true},
        {"福特汽車", 16, 1.4f, 5000, true}, {"IBM", 550, 2.0f, 5000, true},
        {"德州儀器", 245, 1.5f, 10000, false}, {"摩托羅拉", 166, 1.3f, 10000, false},
        {"迪士尼", 955, 1.4f, 10000, false}, {"可口可樂", 1030, 0.8f, 10000, false},
        {"麥當勞", 1440, 1.0f, 10000, false}, {"百事可樂", 310, 1.2f, 10000, false},
    },
    { // 4 星际
        {"行星銀行", 50, 1.0f, 10000, true}, {"銀河保險", 40, 0.6f, 5000, true},
        {"宇宙百貨", 25, 1.5f, 10000, true}, {"火星移民", 90, 1.6f, 10000, false},
        {"隕石礦業", 45, 1.2f, 10000, false}, {"星球電視", 60, 1.0f, 10000, false},
        {"金星科技", 60, 1.4f, 10000, false}, {"星海通訊", 27, 0.9f, 10000, false},
        {"銀河航運", 110, 0.7f, 10000, false}, {"月世界旅遊", 66, 1.0f, 10000, false},
        {"宇宙地產", 71, 1.4f, 10000, false}, {"太陽能電力", 80, 0.8f, 10000, false},
    },
    { // 5 武侠
        {"聚寶銀樓", 70, 1.2f, 10000, true}, {"狂徒鏢局", 70, 1.0f, 5000, true},
        {"南北貨場", 20, 1.6f, 10000, true}, {"少林派", 250, 1.5f, 3000, true},
        {"武当派", 101, 2.0f, 3000, true}, {"蜀山派", 96, 1.8f, 5000, true},
        {"嵩山派", 120, 1.4f, 6000, true}, {"恒山派", 47, 1.5f, 4000, true},
        {"泰山派", 40, 0.8f, 5000, true}, {"衡山派", 30, 0.4f, 4000, true},
        {"華山派", 90, 0.6f, 5000, true}, {"逍遙客棧", 300, 1.0f, 4000, true},
    },
    { // 6 恐龙
        {"黃金銀行", 60, 0.8f, 10000, true}, {"肥龍保險", 33, 1.4f, 5000, true},
        {"飛龍百貨", 22, 2.0f, 10000, true}, {"雷龍電子", 18, 2.0f, 10000, false},
        {"侏羅紀影業", 100, 1.0f, 10000, false}, {"長毛象紡織", 15, 1.2f, 10000, false},
        {"迅猛汽車", 40, 1.0f, 10000, false}, {"恐龍蛋食品", 30, 1.0f, 10000, false},
        {"火山岩保險", 100, 1.2f, 10000, false}, {"三葉蟲百貨", 25, 0.7f, 10000, false},
        {"始祖化石", 100, 1.0f, 10000, false}, {"翼龍航空", 50, 0.8f, 10000, false},
    },
    { // 7 假期
        {"假期銀行", 100, 1.0f, 10000, true}, {"假期百貨", 33, 0.8f, 10000, true},
        {"狂徒大飯店", 500, 2.0f, 3000, true}, {"豪華大飯店", 100, 1.0f, 5000, true},
        {"第一大飯店", 130, 1.4f, 5000, true}, {"金金大飯店", 150, 2.0f, 5000, true},
        {"世界大飯店", 70, 1.5f, 5000, true}, {"百事可樂", 66, 1.3f, 10000, false},
        {"狄士尼", 55, 1.4f, 10000, false}, {"可口可樂", 30, 0.8f, 10000, false},
        {"麥當勞", 44, 1.0f, 10000, false}, {"愛迪達", 30, 1.2f, 10000, false},
    },
};
// AI 投资比例（03 §9.1）：角色 0..11。
static const int kStockAiRatio[12] = {30, 45, 0, 30, 25, 30, 20, 35, 20, 0, 15, 0};

static constexpr double kTickSeconds = Game::kTickSeconds;
static constexpr double kWalkSpeed = Game::kWalkSpeed;

int Game::directionBetween(double x0, double y0, double x1, double y1) {
    // Original: angle = atan2(-dy, dx) in 16-bit turns; s = round(angle / 45 deg) & 7;
    // dir = (s + 2) & 7. (0,0) yields s = 0 -> dir 2.
    double dx = x1 - x0, dy = y1 - y0;
    double ang = std::atan2(-dy, dx);
    const double kPi = 3.14159265358979323846;
    if (ang < 0) ang += 2 * kPi;
    int s = (int)std::floor(ang / (kPi / 4.0) + 0.5) & 7;
    return (s + 2) & 7;
}

void Game::setSpeedIndex(int idx) {
    static const double ticks[3] = {0.120, 0.080, 0.040}; // 慢 / 中 / 快（原版 6/4/2 × 20ms）
    static const int diceMs[3] = {50, 30, 20};             // M2.95：原版 0x475264 {5,3,2}<<4|1
    m_tickSeconds = ticks[std::clamp(idx, 0, 2)];
    m_diceFrameMs = diceMs[std::clamp(idx, 0, 2)];
}

void Game::init(const MapData *map, int numPlayers, const int *characters, const bool *isAi, unsigned seed, int stockGroup) {
    m_map = map;
    m_origTemplate.clear();
    m_players.clear();
    m_lands.clear();
    m_facilities.clear();
    m_current = 0;
    m_day = 1;
    m_phase = Phase::Idle;
    m_phaseLeft = 0;
    m_steps = 0;
    m_diceCount = 1;
    m_diceTotal = 0;
    m_diceAnimStage = 0;
    m_diceRollFrame = 0;
    m_diceAnimTimer = 0;
    m_segTick = 0;
    m_segTicks = 1;
    m_segTimer = 0;
    m_timer = 0;
    m_animTimer = 0;
    m_gameOver = false;
    m_endCode = 0;
    m_failCode = -1;
    m_failPlayer = -1;
    m_animation = true;
    m_miniPending = false;
    m_miniRequest = 0;
    m_pendActive = false;
    m_pendCandidates.clear();
    m_slotPending = false;
    m_slotGod = 0;
    m_slotPlayer = 0;
    m_slotHuman = false;
    m_wheelPending = false;
    m_wheelKind = 0;
    m_wheelName.clear();
    m_wheelStartCell = 0;
    m_wheelCont = 0;
    m_wheelArg = m_wheelArg2 = m_wheelSlot = 0;
    m_wheelResumeLanding = false;
    std::memset(m_trade, 0, sizeof(m_trade));
    m_monthReport = MonthReport();
    m_maxDays = 0;
    m_targetAsset = 0;
    m_landDeadline = 0;
    m_traffic = 0;
    m_winner = -1;
    m_autoSaveFlag = false;
    m_aiTurnTried = false;
    m_aiShopDone = false;
    m_monthChanged = false;
    m_bankMode = 0;
    m_turnStarted = false;
    m_cardPanel = false;
    for (int i = 0; i < 31; ++i) m_cardPool[i] = kCardSupply[i];
    m_toolPanel = false;
    m_pendingTool = 0;
    for (int i = 0; i < 9; ++i) m_toolPool[i] = kToolSupply[i];
    m_shopOpen = false;
    m_shopPage = 0;
    m_shopCards.clear();
    m_shopCardSold.clear();
    m_shopTools.clear();
    m_shopToolSold.clear();
    m_objects.clear();
    m_pickTool = 0;
    m_pickStage = 0;
    m_pickSrc = 0;
    m_pickCompany = 0;
    m_snapshots.assign(4, Snapshot());
    m_askKind = AskKind::None;
    m_askText.clear();
    m_bankPass = false;
    m_message.clear();
    m_msgLeft = 0;
    m_noticeQueue.clear();
    m_log.clear();
    m_reactionQueue.clear();
    m_custodyQueue.clear();
    m_landingGodApplied = false;
    m_reaction = Reaction();
    m_lastReactionVoice = -1;
    m_lastReactionText.clear();
    m_fund = 150000;
    m_priceIndex = 1;
    m_rng = seed ? seed : 1u;

    // Fate deck: 0..36 shuffled once per game with the shared RNG, drawn cyclically forever.
    m_fateDeck.resize(37);
    for (int i = 0; i < 37; ++i) m_fateDeck[(size_t)i] = i;
    for (int k = 0; k < 36; ++k) {
        int r = nextRandom() % (37 - k);
        std::swap(m_fateDeck[(size_t)k], m_fateDeck[(size_t)(k + r)]);
    }
    m_fatePtr = 0;

    // News deck: 0..35, same shuffle/cyclic-draw model.
    m_newsDeck.resize(36);
    for (int i = 0; i < 36; ++i) m_newsDeck[(size_t)i] = i;
    for (int k = 0; k < 35; ++k) {
        int r = nextRandom() % (36 - k);
        std::swap(m_newsDeck[(size_t)k], m_newsDeck[(size_t)(k + r)]);
    }
    m_newsPtr = 0;
    m_stocks.clear();
    for (int pl = 0; pl < 4; ++pl)
        for (int sl = 0; sl < 12; ++sl) m_playerStocks[pl][sl] = PlayerStock();
    m_commercials.clear();
    for (int sl = 0; sl < 12; ++sl)
        for (int k = 0; k < 4; ++k) m_stockRank[sl][k] = 0;
    std::memset(m_history, 0, sizeof(m_history));
    m_historyCursor = 0;
    m_marketClosedDays = 0;
m_festMusicTheme = 0;
m_festMusicDays = 0;
m_festAnimPending = false;
m_festAnimRes = 0;
    m_festAnimSfx = 0;
    m_marketIndex = 0;
    m_baseIndex = 0;
    m_monthCount = 0;
    m_dayCount = 0;
    m_aiStockDone = false;
    m_stockGroup = stockGroup & 7;
    m_stage = (m_stockGroup >> 2) & 1; // 阶段 1 的 4 张图（宇宙等）使用对应监狱卡表
    m_lotteryPool = 0;
    for (auto &o : m_lotteryOwner) o = 0;
    m_lotteryDraw = LotteryDraw();
    m_lotteryPending = false;
    m_bankruptPending = false;
    m_bankruptTimer = 0.0;
    m_bankruptPlayer = -1;
    m_bankruptWasHuman = false;
    m_bankruptEndTurn = false;
    m_bankruptAucQueue.clear();
    m_bankruptAucActive = false;
    m_stockDivDeferred = false;
    m_humanCount = 0;
    if (!map) return;

    // Current local date (the HUD calendar shows the real date of the machine).
    if (m_startYear > 0) {
        m_year = m_startYear;
        m_month = m_startMonth;
        m_dayOfMonth = m_startDay;
    } else {
        std::time_t now = std::time(nullptr);
        std::tm *lt = std::localtime(&now);
        if (lt) {
            m_year = lt->tm_year + 1900;
            m_month = lt->tm_mon + 1;
            m_dayOfMonth = lt->tm_mday;
        }
    }

    // Working copies of the per-map property tables.
    m_lands = map->lands;
    for (auto &l : m_lands) {
        l.owner = 0;
        l.level = 0;
        l.tmpState = 0;
        l.expire = 0;
        l.lastToll = 0;
    }
    m_facilities = map->facilities;
    for (auto &f : m_facilities) {
        f.owner = 0;
        f.level = 0;
        f.type = 0;
        f.tmpState = 0;
        f.expire = 0;
        f.lastFee = 0;
        f.researchTurns = 0;
        f.researchItem = 0;
    }
    // Working copy of the commercial table (1-based with dummy at index 0).
    m_commercials = map->commercials;
    for (size_t i = 1; i < m_commercials.size(); ++i) {
        m_commercials[i].controller = 0;
    }
    initStocks(m_stockGroup);

    numPlayers = std::clamp(numPlayers, 1, 4);

    // Candidate spawn nodes: not occupied by anyone/anything, bit31 clear, has a neighbour.
    std::vector<int> cand;
    for (size_t i = 1; i < map->nodes.size(); ++i) {
        const MapNode &n = map->nodes[i];
        if ((n.state & 0x80ffff00u) != 0) continue;
        bool hasNeighbour = false;
        for (int j = 0; j < 4; ++j)
            if (n.adj[j] != 0) hasNeighbour = true;
        if (hasNeighbour) cand.push_back((int)i);
    }

    for (int p = 0; p < numPlayers; ++p) {
        PlayerState ps;
        ps.character = std::clamp(characters ? characters[p] : p, 0, 11);
        ps.aiTemper = kCharTemper[ps.character];
        ps.aiCashPct = kCashPercent[ps.character];
        ps.aiStockPct = kStockAiRatio[ps.character];
        ps.ai = isAi ? isAi[p] : (p != 0);
        ps.cash = m_fund * kCashPercent[ps.character] / 100;
        ps.deposit = m_fund - ps.cash;
        // random unoccupied node
        if (!cand.empty()) {
            int idx = nextRandom() % (int)cand.size();
            int node = cand[(size_t)idx];
            cand.erase(cand.begin() + idx);
            const MapNode &n = map->nodes[(size_t)node];
            int neighbours[4];
            int nc = 0;
            for (int j = 0; j < 4; ++j)
                if (n.adj[j] != 0) neighbours[nc++] = n.adj[j];
            int last = nc > 0 ? neighbours[nextRandom() % nc] : 0;
            ps.node = node;
            ps.lastNode = last;
            ps.x = n.x;
            ps.y = n.y;
            if (last > 0) {
                const MapNode &ln = map->nodes[(size_t)last];
                ps.dir = directionBetween(ln.x, ln.y, n.x, n.y);
            }
        }
        m_players.push_back(ps);
        // 开局固定发放 6 种道具：1 機器娃娃、2 路障、3 地雷、4 定時炸彈、8 遙控骰子、9 機器工人
        int pi = (int)m_players.size() - 1;
        static const int kGiftTools[6] = {1, 2, 3, 4, 8, 9};
        for (int g = 0; g < 6; ++g) receiveTool(pi, kGiftTools[g]);
    }
    // 01 §2 / fcn_0040cd87：开局人类人数（who_plays 低 2 位 == 1 的玩家数），托管不改它。
    m_humanCount = 0;
    for (const auto &p : m_players)
        if (!p.ai) ++m_humanCount;
    // 06 §5.2：开局把类型 1、3、5、7、9、11（小財神、小福神、小窮神、小衰神、天使、惡犬）与 13（礼物）、14（宝箱）各放到随机节点。
    spawnInitialObjects();
}

void Game::init(const MapData *map, const GameSettings &s) {
    int chars[4] = {s.characters[0], s.characters[1], s.characters[2], s.characters[3]};
    bool ai[4] = {s.isAi[0], s.isAi[1], s.isAi[2], s.isAi[3]};
    const int fund = kFundTable[std::clamp(s.fundIndex, 0, 5)];
    init(map, std::clamp(s.numPlayers, 1, 4), chars, ai, s.seed, s.stockGroup);
    m_fund = fund;
    // 01 §2.3：人类现金 = 存款 = 总资金 / 2（整数除法）；电脑现金 = trunc(ratio × 总资金 / 100)
    for (auto &p : m_players) {
        if (!p.ai) {
            p.cash = fund / 2;
            p.deposit = fund - p.cash;
        } else {
            p.cash = (int)((long long)fund * kCashPercent[std::clamp(p.character, 0, 11)] / 100);
            p.deposit = fund - p.cash;
        }
    }
    // 行进方式：设置值即起始载具（0 步行 / 1 機車 / 2 汽車），并从商店库存扣 1（不计入持有数）
    m_traffic = std::clamp(s.traffic, 0, 2);
    if (m_traffic != 0) {
        for (auto &p : m_players) {
            p.vehicle = m_traffic;
            p.origVehicle = m_traffic;
            p.origDice = m_traffic + 1;
            p.spriteSlot = m_traffic * 3;
        }
        const int toolId = 3 + m_traffic; // 1 → 工具 5 機車；2 → 工具 6 汽車
        if (toolId >= 1 && toolId <= 8 && m_toolPool[toolId] > 0) --m_toolPool[toolId];
    }
    if (!m_players.empty()) {
        m_players[0].origDice = std::clamp(m_players[0].origDice, 1, vehicleDiceMax(m_players[0]));
        m_diceCount = m_players[0].origDice;
    }
    m_landDeadline = std::clamp(s.landDeadline, 0, 5);
    m_maxDays = kTimeLimitTable[std::clamp(s.timeIndex, 0, 5)];
    const int wi = std::clamp(s.winIndex, 0, 5);
    m_targetAsset = (wi == 0) ? 0 : (long long)kWinMultiplierTable[wi] * m_fund;
    m_winner = -1;
    m_endCode = 0;
    m_failCode = -1;
    m_failPlayer = -1;
    m_animation = s.animation;
}

int Game::humanPlayerIndex() const {
    for (int i = 0; i < (int)m_players.size(); ++i)
        if (!m_players[(size_t)i].ai) return i;
    return -1;
}

void Game::applyEndCodeForWinner(int winner) {
    // 01 §8.1–§8.3 / 01 §8.2：结束码与失败流程
    const bool winnerHuman = winner >= 0 && winner < (int)m_players.size() &&
                             (!m_players[(size_t)winner].ai || m_players[(size_t)winner].autopilot);
    if (winnerHuman) {
        m_endCode = (m_humanCount == 1) ? 2 : 3;
    } else if (m_humanCount == 1) {
        m_failCode = 1; // 电脑获胜、只有一名人类 → fcn_00407842(1)
        m_failPlayer = humanPlayerIndex();
    } else {
        m_endCode = 1;
    }
}

void Game::resolveFailureFlow(bool again) {
    // fcn_00407842：PLAY AGAIN? 按任意键 → 输家台词 + 返回 4（再来一局）；超时 → 返回 1（回主菜单）
    if (m_failCode < 0) return;
    if (again) {
        if (m_failPlayer >= 0 && m_failPlayer < (int)m_players.size())
            eventReactionLine(m_failPlayer, 3, 26);
        m_endCode = 4;
    } else {
        m_endCode = 1;
    }
    m_failCode = -1;
}

uint32_t Game::landExpireDate() const {
    if (m_landDeadline <= 0) return 0;
    // 01 §2.1：期限增量 {0, 0x20000, 0x10000, 0x600, 0x300, 0x100} 直接加打包日期（不修正日）
    static const uint32_t kDelta[6] = {0u, 0x20000u, 0x10000u, 0x600u, 0x300u, 0x100u};
    const int idx = std::clamp(m_landDeadline, 0, 5);
    uint32_t d = packDate() + kDelta[idx];
    return d == 0 ? 1u : d;
}

void Game::checkVictory() {
    // 01 §8.1 每日检查：天数上限 与 目标资产
    if (m_gameOver) return;
    if (m_maxDays == 0 && m_targetAsset == 0) return;
    int best = -1;
    long long bestW = 0;
    for (int i = 0; i < (int)m_players.size(); ++i) {
        if (!m_players[(size_t)i].active) continue;
        const long long w = wealth(i);
        if (best < 0 || w > bestW) { best = i; bestW = w; }
    }
    if (best < 0) return;
    const bool byDays = (m_maxDays != 0 && m_dayCount >= m_maxDays);
    const bool byAsset = (m_targetAsset != 0 && bestW >= m_targetAsset);
    if (!byDays && !byAsset) return;
    m_winner = best;
    m_gameOver = true;
    for (int i = 0; i < (int)m_players.size(); ++i)
        if (i != best) m_players[(size_t)i].active = false;
    eventReactionLine(best, 3, 24); // 01 §8.1：最富者说胜利台词（15-reactions event[24] 获胜）
    applyEndCodeForWinner(best);    // 01 §8.1 / §8.3：结束码或单人失败流程
}

int Game::nextRandom() const {
    // Original: m_rng = m_rng * 1103515245 + 12345; return (m_rng >> 16) & 0x7fff.
    m_rng = m_rng * 1103515245u + 12345u;
    return (int)((m_rng >> 16) & 0x7fffu);
}

double Game::stockAdjustPrice(double prev, double pct) {
    double cand = prev * (pct + 100.0) / 100.0;
    double tick = cand < 5 ? 0.01 : cand < 15 ? 0.05 : cand < 50 ? 0.1 : cand < 150 ? 0.5 : 1.0;
    double result = pct > 0 ? cand - std::fmod(cand - prev, tick) : cand + std::fmod(prev - cand, tick);
    if (result < 1) result = 1;
    if (result > 9999) result = 9999;
    return result;
}

void Game::initStocks(int group) {
    group = ((group % 8) + 8) % 8;
    m_stocks.resize(12);
    for (int i = 0; i < 12; ++i) {
        const StockDef &d = kStockTable[group][i];
        Stock s;
        s.name = d.name;
        s.companyId = 0;
        s.floatPool = d.pool;
        s.basePrice = d.base;
        s.price = d.base;
        s.prevClose = d.base;
        s.volatility = d.vol;
        m_stocks[(size_t)i] = s;
    }
    // 关联企业：只按「股票槽号」把股票槽与商业企业对应（03 §3.1，后者覆盖前者）。
    for (int ci = 1; ci < (int)m_commercials.size(); ++ci) {
        Commercial &c = m_commercials[(size_t)ci];
        int slot = c.stockSlot;
        if (slot < 0 || slot >= 12) continue;
        if (!kStockTable[group][slot].company) continue;
        m_stocks[(size_t)slot].companyId = ci;
        c.raw30 = (uint32_t)(10000 - m_stocks[(size_t)slot].floatPool); // 一级市场剩余股数
    }
    long long baseSum = 0;
    for (const auto &s : m_stocks) baseSum += (long long)(s.basePrice * 10.0);
    m_baseIndex = (int)baseSum;
    // 开新局立即执行一次每日股价更新（第一天价格已在初始价上波动过一次）。
    updateStocksDaily();
    updateStockQuotas();
}

bool Game::stockMarketClosed() const {
    if (m_marketClosedDays != 0) return true;
    // 星期日或节日条目 flag != 0 即休市（03 §4.2 / 01 §4.3）。
    return rich4holiday::isRestDay(m_stockGroup & 7, m_year, m_month, m_dayOfMonth);
}

void Game::updateStockQuotas() {
    for (auto &s : m_stocks) {
        if (s.floatPool <= 1000) {
            s.turnQuota = s.floatPool;
        } else {
            s.turnQuota = (int)((long long)s.floatPool * (1000 + nextRandom() % 2000) / 10000);
        }
    }
}

void Game::updateStocksDaily() {
    if (stockMarketClosed()) return;
    double M = (nextRandom() - 16384) / 4097.0;
    double sum = 0;
    for (int i = 0; i < 12; ++i) {
        Stock &s = m_stocks[(size_t)i];
        s.prevClose = s.price;
        if (s.suspendDays != 0) {
            s.momentum = 0;
        } else if (s.forced != 0) {
            s.momentum = (s.forced & 0xF0) ? 10 : -10;
        } else {
            double r = (nextRandom() - 16384) / 1171.0;
            s.lastImpulse = r;
            s.momentum += r * s.volatility + M;
            double ref;
            double up, down;
            if (s.companyId > 0 && s.companyId < (int)m_commercials.size()) {
                ref = (double)m_commercials[(size_t)s.companyId].raw24 / 10000.0;
                up = 3.0;
                down = 0.85;
            } else {
                ref = s.basePrice;
                up = 8.0;
                down = 0.5;
            }
            if (s.prevClose > ref) {
                if (s.prevClose > ref * up) s.momentum *= (s.momentum > 0 ? 0.5 : 2.0);
            } else {
                if (s.prevClose < ref * down) s.momentum *= (s.momentum > 0 ? 2.0 : 0.5);
            }
            s.momentum = std::clamp(s.momentum, -10.0, 10.0);
        }
        s.price = stockAdjustPrice(s.prevClose, s.momentum);
        m_history[i][m_historyCursor] = (float)s.price;
        sum += s.price;
    }
    m_historyCursor = (m_historyCursor + 1) % 144;
    m_marketIndex = (int)(sum * 10.0);
}

int Game::stockStatus(int slot) const {
    if (slot < 0 || slot >= (int)m_stocks.size()) return 4;
    const Stock &s = m_stocks[(size_t)slot];
    const double eps = 1e-6;
    if (s.price > s.prevClose + eps) {
        return s.price >= stockAdjustPrice(s.prevClose, 10.0) - eps ? 1 : 0;
    }
    if (s.price < s.prevClose - eps) {
        return s.price <= stockAdjustPrice(s.prevClose, -10.0) + eps ? 3 : 2;
    }
    return 4;
}

double Game::stockAvgHistory(int slot, int count) const {
    if (slot < 0 || slot >= 12 || count <= 0) return 0;
    double sum = 0;
    int n = 0;
    for (int k = 1; k <= 144 && n < count; ++k) {
        int idx = (m_historyCursor - k + 144 * 2) % 144;
        float v = m_history[slot][idx];
        if (v <= 0) continue;
        sum += v;
        ++n;
    }
    return n > 0 ? sum / n : 0;
}

int Game::stockValue(int pi) const {
    if (pi < 0 || pi >= 4) return 0;
    long long v = 0;
    for (int s = 0; s < 12; ++s) {
        const PlayerStock &ps = m_playerStocks[pi][s];
        if (ps.shares > 0) v += (long long)(ps.shares * m_stocks[(size_t)s].price);
    }
    return (int)v;
}

int Game::stockCostValue(int pi) const {
    if (pi < 0 || pi >= 4) return 0;
    long long v = 0;
    for (int s = 0; s < 12; ++s) {
        const PlayerStock &ps = m_playerStocks[pi][s];
        if (ps.shares > 0) v += (long long)(ps.shares * ps.avgCost);
    }
    return (int)v;
}

void Game::updateCommercialOwner(int slot) {
    if (slot < 0 || slot >= 12) return;
    Stock &st = m_stocks[(size_t)slot];
    if (st.companyId <= 0 || st.companyId >= (int)m_commercials.size()) return;
    // 按持股降序重排名次表（同持股保持原有名次先后），第 0 位为经营者。
    int prev[4];
    for (int k = 0; k < 4; ++k) prev[k] = m_stockRank[slot][k];
    int rankPos[4] = {99, 99, 99, 99};
    for (int k = 0; k < 4; ++k)
        if (prev[k] >= 1 && prev[k] <= 4) rankPos[prev[k] - 1] = k;
    int np = (int)m_players.size();
    std::vector<int> order;
    for (int p = 0; p < np; ++p) order.push_back(p);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        int sa = m_playerStocks[a][slot].shares;
        int sb = m_playerStocks[b][slot].shares;
        if (sa != sb) return sa > sb;
        return rankPos[a] < rankPos[b];
    });
    int newRank[4] = {0, 0, 0, 0};
    int k = 0;
    for (int p : order) {
        if (m_playerStocks[p][slot].shares > 0 && k < 4) newRank[k++] = p + 1;
    }
    for (int i = 0; i < 4; ++i) m_stockRank[slot][i] = newRank[i];
    m_commercials[(size_t)st.companyId].controller = (uint8_t)newRank[0];
}

void Game::applyForcedStock(int slotOrAll) {
    int first = slotOrAll > 0 ? slotOrAll - 1 : 0;
    int last = slotOrAll > 0 ? slotOrAll - 1 : 11;
    for (int i = first; i <= last && i < 12; ++i) {
        Stock &s = m_stocks[(size_t)i];
        if (s.forced == 0) continue;
        s.momentum = (s.forced & 0xF0) ? 10.0 : -10.0;
        s.price = stockAdjustPrice(s.prevClose, s.momentum);
        int idx = (m_historyCursor - 1 + 144) % 144;
        m_history[i][idx] = (float)s.price;
    }
}

void Game::buyStock(int pi, int slot, int n, bool market) {
    if (pi < 0 || pi >= (int)m_players.size() || slot < 0 || slot >= 12 || n <= 0) return;
    PlayerState &p = m_players[(size_t)pi];
    Stock &s = m_stocks[(size_t)slot];
    if (market) {
        if (n > s.turnQuota) n = s.turnQuota;
        if (n > s.floatPool) n = s.floatPool;
        if (n <= 0) return;
        int cost = (int)(n * s.price);
        if (cost > p.deposit) {
            n = (int)(p.deposit / s.price);
            if (n <= 0) return;
            cost = (int)(n * s.price);
        }
        s.turnQuota -= n;
        s.floatPool -= n;
        p.deposit -= cost;
        PlayerStock &ps = m_playerStocks[pi][slot];
        int oldCost = (int)(ps.shares * ps.avgCost);
        ps.shares += n;
        ps.avgCost = (double)(oldCost + cost) / (double)ps.shares;
        updateCommercialOwner(slot);
        if (m_stockOpen) m_stockTraded = true;
    } else {
        if (s.companyId <= 0 || s.companyId >= (int)m_commercials.size()) return;
        Commercial &c = m_commercials[(size_t)s.companyId];
        int unit = (int)((double)c.raw24 / 10000.0);
        if (unit <= 0) return;
        if (n > (int)c.raw30) n = (int)c.raw30;
        if (n > 1000) n = 1000;
        if (n <= 0) return;
        int cost = n * unit;
        if (cost > p.cash) {
            n = p.cash / unit;
            if (n <= 0) return;
            cost = n * unit;
        }
        c.raw30 -= (uint32_t)n;
        p.cash -= cost;
        PlayerStock &ps = m_playerStocks[pi][slot];
        int oldCost = (int)(ps.shares * ps.avgCost);
        ps.shares += n;
        ps.avgCost = (double)(oldCost + cost) / (double)ps.shares;
        updateCommercialOwner(slot);
    }
}

void Game::sellStock(int pi, int slot, int n, int mode) {
    if (pi < 0 || pi >= (int)m_players.size() || slot < 0 || slot >= 12 || n <= 0) return;
    PlayerState &p = m_players[(size_t)pi];
    Stock &s = m_stocks[(size_t)slot];
    PlayerStock &ps = m_playerStocks[pi][slot];
    if (n > ps.shares) n = ps.shares;
    if (n <= 0) return;
    ps.shares -= n;
    if (ps.shares == 0) ps.avgCost = 0;
    int proceeds = (int)(n * s.price);
    s.turnQuota += n;
    s.floatPool += n;
    if (mode == 0) {
        m_lotteryPool += proceeds;
    } else {
        p.deposit += proceeds;
    }
    updateCommercialOwner(slot);
    if (m_stockOpen) m_stockTraded = true;
}

void Game::stockDividends() {
    int np = (int)m_players.size();
    std::vector<long long> payout((size_t)np, 0);
    bool any = false;
    for (int p = 0; p < 4; ++p)
        for (int s = 0; s < 12; ++s) m_lastDiv[p][s] = 0;
    for (int slot = 0; slot < 12; ++slot) {
        int ci = m_stocks[(size_t)slot].companyId;
        if (ci <= 0 || ci >= (int)m_commercials.size()) continue;
        Commercial &c = m_commercials[(size_t)ci];
        long long total = 0;
        for (int p = 0; p < np; ++p)
            if (m_players[(size_t)p].active) total += m_playerStocks[p][slot].shares;
        if (total == 0) continue;
        any = true;
        for (int p = 0; p < np; ++p) {
            if (!m_players[(size_t)p].active) continue;
            int sh = m_playerStocks[p][slot].shares;
            if (sh <= 0) continue;
            double ratio = (double)sh / (double)total;
            long long share = (long long)((double)c.raw28 * ratio);
            payout[(size_t)p] += share;
            m_lastDiv[p][slot] = (int)share;
        }
        c.raw28 = 0;
    }
    for (int p = 0; p < np && any; ++p) {
        if (!m_players[(size_t)p].active) continue;
        PlayerState &q = m_players[(size_t)p];
        long long np2 = q.deposit + payout[(size_t)p];
        q.deposit = (int)np2;
        if (q.deposit < 0) {
            q.cash += q.deposit;
            q.deposit = 0;
            if (q.cash < 0) {
                q.cash = 0;
                bankrupt(p);
            }
        }
    }
    if (m_bankruptPending) {
        // M1.08：分红扣款导致破产时，先完成破产流程（含拍卖），之后再显示分红表（02 §9.3）。
        m_stockDivDeferred = true;
        return;
    }
    if (any) pushSfx(61); // 12-audio §2.5：上市公司分红 Effect#61
    m_stockDivOpen = true;
    m_stockDivTimer = 3.0;
}

void Game::stockDismissDividends() {
    m_stockDivOpen = false;
    m_stockDivTimer = 0;
    if (m_lotteryPending) {
        m_lotteryPending = false;
        drawLottery();
    }
}

bool Game::aiStockBuy(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return false;
    PlayerState &p = m_players[(size_t)pi];
    if (!p.ai) return false; // 只有电脑玩家自动买卖股票，人类玩家必须手动操作
    if (nextRandom() % 3 != 0) return false;
    int ratio = p.aiStockPct;
    if (ratio == 0 || stockMarketClosed()) return false;
    int today = todaySerial();
    if (p.loanDue != 0 && (p.loanDue - today) < 15) return false;
    int sv = stockValue(pi);
    long long tv = (long long)p.deposit + p.cash + sv;
    int target = (int)(tv * ratio / 100);
    if (sv >= target) return false;
    int budget = std::min(target - sv, p.deposit);
    if (budget <= 0) return false;
    double score[12] = {};
    for (int slot = 0; slot < 12; ++slot) {
        Stock &s = m_stocks[(size_t)slot];
        if (s.suspendDays != 0 || s.turnQuota == 0 || stockStatus(slot) == 1) continue;
        double sc = 0;
        if (s.companyId > 0 && s.companyId < (int)m_commercials.size()) {
            if (p.deposit <= 20000 * m_priceIndex) continue;
            const Commercial &c = m_commercials[(size_t)s.companyId];
            long long avgProfit = m_monthCount ? c.raw2c / m_monthCount : c.raw2c;
            int nav = (int)((double)c.raw24 / 10000.0);
            if (avgProfit > 0 && avgProfit < 5000LL * m_priceIndex) sc += 1;
            else if (avgProfit >= 5000LL * m_priceIndex && avgProfit < 10000LL * m_priceIndex) sc += 2;
            else if (avgProfit >= 10000LL * m_priceIndex) sc += 3;
            int myShares = m_playerStocks[pi][slot].shares;
            if (c.raw28 > 0 && myShares < 5000 && s.price <= nav * 1.2) {
                sc += 1;
                int controller = c.controller;
                if (controller != 0 && controller != pi + 1) {
                    int opShares = m_playerStocks[controller - 1][slot].shares;
                    if ((long long)s.floatPool + myShares + (long long)c.raw30 > opShares) sc += 1;
                    if ((long long)myShares + s.turnQuota > opShares) sc += 2;
                }
            }
            if (s.price < nav * 0.85) sc += 3;
            if (s.price < nav * 0.7) sc += 5;
        } else {
            if (p.deposit <= 30000 * m_priceIndex) continue;
            double avg24 = stockAvgHistory(slot, 24);
            double avg6 = stockAvgHistory(slot, 6);
            if (s.price < s.basePrice * 2.5 && s.momentum > 2 && avg6 > avg24) sc += 2;
            if (s.price < s.basePrice * 0.6 && avg6 > avg24) sc += 4;
            if (avg6 < avg24 * 0.5) sc += 2;
        }
        score[slot] = sc;
    }
    std::vector<int> order(12);
    for (int i = 0; i < 12; ++i) order[(size_t)i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return score[a] > score[b]; });
    int chosen = -1;
    for (int rank = 0; rank < 12; ++rank) {
        int slot = order[(size_t)rank];
        if (score[slot] == 0) break;
        if (nextRandom() % 24 <= 12 - rank) {
            chosen = slot;
            break;
        }
    }
    if (chosen < 0) return false;
    Stock &s = m_stocks[(size_t)chosen];
    int n = std::min((int)(budget / s.price), s.turnQuota);
    if (n > 0) {
        int before = m_playerStocks[pi][chosen].shares;
        buyStock(pi, chosen, n, true);
        int bought = m_playerStocks[pi][chosen].shares - before;
        if (bought > 0)
            pushPassiveAnnounce(0, std::string(kCharacterNames[p.character]) + "\n\n\u8CB7\u9032" + m_stocks[(size_t)chosen].name +
                                       std::to_string(bought) + "\u5F35", 1500);
        return true;
    }
    return false;
}

bool Game::aiStockSell(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return false;
    PlayerState &p = m_players[(size_t)pi];
    if (!p.ai) return false;
    int today = todaySerial();
    bool urgent = p.loanDue != 0 && (p.loanDue - today) <= 6 && (p.deposit + p.cash) < p.loan;
    if (!urgent && nextRandom() % 3 != 0) return false;
    if (stockMarketClosed()) return false;
    bool soldAny = false;
    for (int guard = 0; guard < 12; ++guard) {
        int best = -1;
        double bestScore = 0;
        for (int slot = 0; slot < 12; ++slot) {
            Stock &s = m_stocks[(size_t)slot];
            const PlayerStock &ps = m_playerStocks[pi][slot];
            if (ps.shares <= 0 || s.suspendDays != 0 || stockStatus(slot) == 3) continue;
            double cost = ps.avgCost;
            if (cost <= 0) continue;
            double sc = 0;
            if (s.companyId > 0 && s.companyId < (int)m_commercials.size()) {
                const Commercial &c = m_commercials[(size_t)s.companyId];
                long long total = 0;
                for (int q = 0; q < (int)m_players.size(); ++q)
                    if (m_players[(size_t)q].active) total += m_playerStocks[q][slot].shares;
                double ratio = (double)total / (double)ps.shares;
                long long avgProfit = m_monthCount ? c.raw2c / m_monthCount : c.raw2c;
                int nav = (int)((double)c.raw24 / 10000.0);
                int day = m_dayOfMonth;
                if (c.raw28 <= -10000LL * m_priceIndex && ratio > 0.6 && day > 10 && day < 15) sc += 3;
                if (c.raw28 <= -6000LL * m_priceIndex && s.price > cost * 1.2 && c.controller != pi + 1 && day > 8 &&
                    day < 15)
                    sc += 2;
                if (avgProfit <= 10000LL * m_priceIndex && nav * 2.0 <= s.price && s.price > cost * 1.3 && ratio < 0.4)
                    sc += 1;
                int controller = c.controller;
                if (controller != 0 && controller != pi + 1) {
                    int opShares = m_playerStocks[controller - 1][slot].shares;
                    if ((long long)ps.shares + s.floatPool + (long long)c.raw30 < opShares && c.raw28 <= 0 &&
                        s.price >= cost * 1.5)
                        sc += 1;
                }
                if (s.price > nav * 2.0 && s.price > cost * 2.0 && s.price < s.prevClose && controller != pi + 1)
                    sc += 2;
                if (s.price > nav * 3.0 && s.price > cost * 3.0 && s.price < s.prevClose && controller == pi + 1)
                    sc += 2;
                if (urgent) sc += 1;
            } else {
                double pr = s.price / cost;
                double histMin = 0;
                for (int k = 0; k < 144; ++k) {
                    float v = m_history[slot][k];
                    if (v > 0 && (histMin <= 0 || v < histMin)) histMin = v;
                }
                double avg24 = stockAvgHistory(slot, 24);
                double avg6 = stockAvgHistory(slot, 6);
                if (pr > 1.6 && s.momentum < 1) sc += 2;
                if (histMin > 0 && s.price > histMin * 8 && histMin * 8 > cost * 1.25) sc += 2;
                if (avg24 > avg6 && s.price < s.prevClose) sc += 2;
                if (pr >= 2) sc += (int)((pr - 2) / 0.5 + 1);
                long long assets = (long long)p.cash + p.deposit;
                if (assets < 30000LL * m_priceIndex && pr > 0) sc += (int)(pr / 0.5 + 1);
                if (assets < 16000LL * m_priceIndex && pr > 0) sc += (int)(pr / 0.5 + 1);
                if (urgent) sc *= 2;
            }
            if (sc > bestScore) {
                bestScore = sc;
                best = slot;
            }
        }
        if (best < 0) break;
        int n = m_playerStocks[pi][best].shares;
        sellStock(pi, best, n, 1);
        pushPassiveAnnounce(0, std::string(kCharacterNames[p.character]) + "\n\n\u8CE3\u51FA" + m_stocks[(size_t)best].name +
                                   std::to_string(n) + "\u5F35", 1500);
        soldAny = true;
        if (!(urgent && (p.deposit + p.cash) < p.loan * 1.1)) break;
    }
    return soldAny;
}

void Game::debugGiveStock(int pi, int slot, int shares, double avgCost) {
    if (pi < 0 || pi >= (int)m_players.size() || slot < 0 || slot >= 12 || shares <= 1) return;
    m_playerStocks[pi][slot].shares += shares;
    if (avgCost > 0) m_playerStocks[pi][slot].avgCost = avgCost;
    else if (m_playerStocks[pi][slot].avgCost <= 0 && slot < (int)m_stocks.size())
        m_playerStocks[pi][slot].avgCost = m_stocks[(size_t)slot].price;
    updateCommercialOwner(slot);
}

void Game::debugSetStock(int slot, double price, double prevClose, int forced, int suspend) {
    if (slot < 0 || slot >= 12) return;
    Stock &s = m_stocks[(size_t)slot];
    if (price > 0) s.price = price;
    if (prevClose > 0) s.prevClose = prevClose;
    s.forced = forced;
    s.suspendDays = suspend;
}

int Game::chooseNextNode() const {
    const PlayerState &p = m_players[(size_t)m_current];
    const MapNode &n = m_map->nodes[(size_t)p.node];
    int cands[4];
    int nc = 0;
    for (int j = 0; j < 4; ++j) {
        int nb = n.adj[j];
        if (nb == 0) continue;
        if (nb == p.lastNode) continue;
        if (n.state & (0x40000000u >> j)) continue; // blocked / one-way for this slot
        cands[nc++] = nb;
    }
    if (nc == 0) return p.lastNode; // dead end: turn back without consuming a random number
    return cands[nextRandom() % nc];
}

int Game::playerSpriteSlot(const PlayerState &p, int mode) const {
    // 08 §1.2：梦游（16/17/2）优先于水路（13/14/15），水路优先于普通交通工具（3v/3v+1/3v+2）。
    if (p.sleepwalkDays != 0) return mode == 2 ? 2 : (mode == 1 ? 17 : 16);
    if (m_map && p.node > 0 && p.node < (int)m_map->nodes.size() &&
        (m_map->nodes[(size_t)p.node].state & 0x80000000u) != 0)
        return 13 + mode;
    return p.vehicle * 3 + mode;
}

void Game::beginSegment() {
    PlayerState &p = m_players[(size_t)m_current];
    int next = chooseNextNode();
    if (next <= 0 || next >= (int)m_map->nodes.size()) next = p.lastNode;
    const MapNode &from = m_map->nodes[(size_t)p.node];
    const MapNode &to = m_map->nodes[(size_t)next];
    p.lastNode = p.node;
    p.node = next;
    p.dir = directionBetween(from.x, from.y, to.x, to.y);
    m_segX0 = from.x;
    m_segY0 = from.y;
    m_segX1 = to.x;
    m_segY1 = to.y;
    double dist = std::hypot(m_segX1 - m_segX0, m_segY1 - m_segY0);
    double speed = p.vehicle == 1 ? 12.0 : (p.vehicle == 2 ? 16.0 : kWalkSpeed);
    m_segTicks = std::max(1, (int)(dist / speed)); // truncate toward zero, at least 1
    m_segTick = 0;
    m_segTimer = 0;
    p.x = m_segX0;
    p.y = m_segY0;
    p.spriteSlot = playerSpriteSlot(p, 1);
    p.animFrame = 0;
}

void Game::startDoorExit(PlayerState &p) {
    // 06 §9.3.1：出院/出狱不掷骰，剩 1 步，从建筑坐标走到门口格（p.node 已是 8001/8002 门口格）。
    const MapNode *door = (p.node >= 1 && p.node < (int)m_map->nodes.size()) ? &m_map->nodes[(size_t)p.node] : nullptr;
    const double tx = door ? (double)door->x : p.x;
    const double ty = door ? (double)door->y : p.y;
    m_segX0 = p.x;
    m_segY0 = p.y;
    m_segX1 = tx;
    m_segY1 = ty;
    p.dir = directionBetween((int)std::lround(p.x), (int)std::lround(p.y), (int)std::lround(tx), (int)std::lround(ty));
    double dist = std::hypot(m_segX1 - m_segX0, m_segY1 - m_segY0);
    double speed = p.vehicle == 1 ? 12.0 : (p.vehicle == 2 ? 16.0 : kWalkSpeed);
    m_segTicks = std::max(1, (int)(dist / speed));
    m_segTick = 0;
    m_segTimer = 0;
    p.x = m_segX0;
    p.y = m_segY0;
    p.spriteSlot = playerSpriteSlot(p, 1);
    p.animFrame = 0;
    m_doorExit = true;
    m_steps = 1;
    m_phase = Phase::Move;
    m_timer = 0;
    m_animTimer = 0;
    m_aiTurnTried = false;
    m_aiShopDone = false;
}

void Game::requestRoll() {
    if (m_phase != Phase::Idle || m_players.empty() || m_gameOver) return;
    if (m_bankruptPending || m_bankruptAucActive) return;
    PlayerState &p = m_players[(size_t)m_current];
    if (!p.active) return;
    if (p.hotelDays > 0 || p.hospitalDays > 0 || p.prisonDays > 0 || p.transitDays > 0) return;
    if (p.stopDays > 0) {
        // M1.14：停留中按 GO 只结束回合不移动（09 §5 / 停留卡设 0x80）
        --p.stopDays;
        if (p.stopDays >= 0x7f) p.stopDays = 0;
        m_phase = Phase::EndWait;
        m_phaseLeft = 0.35 - 0.2; // M2.62：原版停留不显示文字，约 2 拍后结束回合
        return;
    }
    m_cardPanel = false;
    m_toolPanel = false;
    m_message.clear();
    m_msgLeft = 0;
    m_noticeQueue.clear();
    if (!p.ai) saveSnapshot();
    if (p.turtleDays != 0) {
        // 乌龟：不掷骰，剩余步数固定为 1。
        m_steps = 1;
        m_diceTotal = 0;
        m_diceAnimStage = 0;
        m_diceRollFrame = 0;
        m_diceAnimTimer = 0;
        m_timer = 0;
        m_animTimer = 0;
        m_phase = Phase::Move;
        p.spriteSlot = playerSpriteSlot(p, 0);
        p.animFrame = 0;
        beginSegment();
        return;
    }
    m_phase = Phase::Dice;
    m_phaseLeft = 0;
    m_timer = 0;
    m_animTimer = 0;
    m_diceAnimStage = 0;
    m_diceRollFrame = 0;
    m_diceAnimTimer = 0;
    p.spriteSlot = playerSpriteSlot(p, 2);
    p.animFrame = 0;
    m_diceTotal = 0;
    for (int i = 0; i < m_diceCount; ++i) {
        m_diceValues[i] = nextRandom() % 6 + 1;
        m_diceTotal += m_diceValues[i];
    }
}

void Game::update(double dt) {
    if (m_players.empty() || !m_map) return;
    if (m_newsFocusActive) {
        m_newsFocusTimer -= dt;
        if (m_newsFocusTimer <= 0.0) m_newsFocusActive = false;
    }
    tickLandFlash(dt);
    if (m_godExtraPending) {
        m_godExtraDelay -= dt;
        if (m_godExtraDelay <= 0.0) {
            m_godExtraPending = false;
            const int gpi = m_godExtraPi;
            m_godExtraPi = -1;
            if (gpi >= 0) magicUpgradeAtNode(gpi, true);
        }
    }
    if (m_godLeaveActive) {
        m_godLeaveT += dt;
        if (m_godLeaveT >= m_godLeaveDur) m_godLeaveActive = false;
    }
    if (m_pushActive) {
        m_pushT += dt;
        if (m_pushT >= m_pushDur) m_pushActive = false;
    }
    if (!m_pendingFates.empty()) return; // M2.85：命运卡显示/效果等待期间挂起
    if (m_loanReminderActive) {
        // M2.89：原版 fcn_00436034 以 50ms 定时器和 fcn_0044ee18 逐句推进三段提醒；
        // 此处用 1.5s/句的显示时长冻结整局，点击/按键可提前推进。
        m_loanReminderTimer += dt;
        if (m_loanReminderTimer >= 1.5) advanceLoanReminder();
        return;
    }
    if (m_bankruptPending) {
        // M1.08：Data#555 入场动画（10×71ms）+ 等待至总计 2000ms（11 §6.3 / fcn_0040cd87）
        m_bankruptTimer -= dt;
        if (m_bankruptTimer <= 0.0) finishBankruptcy();
        return;
    }
    if (m_miniPending) return;
    if (m_slotPending) return;
    if (m_wheelPending) return;
    if (m_monthReport.open) {
        ++m_monthReport.timer;
        // 原版在「动画过程」开启时由结算报告窗口自己驱动关闭；无界面（无动画）时按计时自动关闭。
        if (!m_monthReport.animation && m_monthReport.timer >= m_monthReport.duration) closeMonthReport();
        return;
    }
    if (m_lotteryDraw.active) {
        advanceLotteryDraw();
        return;
    }
    if (m_phase == Phase::Ask && m_askKind == AskKind::Lottery) {
        if (m_lotteryClosing != 0) {
            // M2.64：原版 fcn_0042f7fc 收尾 state5，先等台詞/約2秒再關窗返回
            m_lotteryClosingTime -= dt;
            if (m_lotteryClosingTime <= 0.0) {
                m_lotteryClosing = 0;
                m_lotteryClosingTime = 0.0;
                m_lotteryPick = 0;
                m_askKind = AskKind::None;
                m_askText.clear();
                m_phase = Phase::EndWait;
                m_phaseLeft = 0.0;
                m_timer = 0;
            }
        } else if (m_lotteryIntroStage < 2) {
            m_lotteryIntroTime += dt;
            if (m_lotteryIntroTime >= 2.0) {
                m_lotteryIntroTime = 0.0;
                if (m_lotteryIntroStage == 0) {
                    m_lotteryIntroStage = 1;
                    enqueueVoice(12); // #0012：只要一千元，就有獲得大獎的機會！
                } else {
                    m_lotteryIntroStage = 2;
                    enqueueVoice(13); // #0013：請圈選您的幸運號碼～
                }
            }
        }
    }
    if (m_stockDivOpen) {
        m_stockDivTimer -= dt;
        if (m_stockDivTimer <= 0) stockDismissDividends();
        return;
    }
    if (m_aucOpen) { // 拍卖期间冻结游戏时钟
        // M1.83：竞拍者气泡 10 拍×100ms 计时（原版 fcn_0043a2dd WM_TIMER）
        if (m_aucSpeechTimer > 0) {
            m_aucSpeechTimer -= dt;
            if (m_aucSpeechTimer <= 0) {
                m_aucSpeechTimer = 0;
                m_aucSpeech = 0;
                m_aucSpeechSlot = -1;
                m_aucSpeechPrice = 0;
            }
        }
        // M1.95：原版 fcn_0043a2dd WM_TIMER 每 100ms 一拍：
        //   - 慶祝立繪計數 [0x48c4a6] 自結果確定起每拍照跑（76532 起，60 拍），
        //     與結果訊息/語音等待並行；
        //   - 結果狀態機 9→10→11 每拍先 fcn_0044ee18(0) 輪詢訊息空閒才推進，
        //     故成交訊息約 0.1s 後（狀態 9 / loc_0043b412）才顯示。
        // 慶祝倒數此處獨立遞減，不再串在結果語音之前。
        if (m_aucCeleb > 0.0) {
            m_aucCeleb -= dt;
            if (m_aucCeleb < 0.0) m_aucCeleb = 0.0;
        }
        if (m_aucResult == 0) {
            updateAuction(dt);
        } else if (m_aucResult == 1) {
            if (m_aucStage == 0) {
                // 結果確定（WM_TIMER 拍）後一拍由 loc_0043b412 進入狀態 9：落槌 Effect#29 與 135 成交語音
                m_aucTimer += dt;
                if (m_aucTimer >= 0.1) {
                    m_aucTimer = 0;
                    m_aucStage = 1;
                    pushSfx(29);
                    enqueueVoice(135);
                    m_aucMessage = std::to_string(m_aucPrice) + "\u5143\u6210\u4EA4";
                }
            } else if (m_aucStage == 1) {
                // 狀態 9 成交語音（135 #0135%d元成交）與訊息 display 等待結束 → 狀態 10
                // M1.96：原版 fcn_0044ee18(0) 等待結果訊息/語音結束的逾時為 0x7d0=2000ms（無語音時 2.0 秒一拍）
                m_aucTimer += dt;
                if (m_aucTimer >= 2.0) {
                    m_aucTimer = 0;
                    m_aucStage = 2;
                    if (m_aucWinner >= 0 && m_aucWinner < (int)m_players.size()) {
                        enqueueVoice(136 + m_players[(size_t)m_aucWinner].character);
                        m_aucMessage = "\u606D\u559C" + std::string(kCharacterNames[m_players[(size_t)m_aucWinner].character]) +
                                       "\u8CFC\u5F97\u6B64\u5730\uFF01";
                    }
                }
            } else {
                // 狀態 10（恭喜語音 136+角色）與訊息等待結束 → 狀態 11 移交並關閉
                m_aucTimer += dt;
                if (m_aucTimer >= 2.0) auctionDismiss();
            }
        } else {
            // 流拍：訊息+148 語音，維持 1.8s 後關閉
            m_aucTimer += dt;
            if (m_aucTimer > 1.8) auctionDismiss();
        }
        return;
    }
    if (m_msgLeft > 0) m_msgLeft = std::max(0.0, m_msgLeft - dt);
    if (m_msgLeft <= 0.0 && !m_noticeQueue.empty()) {
        say(m_noticeQueue.front().first, m_noticeQueue.front().second);
        m_noticeQueue.erase(m_noticeQueue.begin());
    }
    PlayerState &p = m_players[(size_t)m_current];
    switch (m_phase) {
    case Phase::Idle:
        if (m_gameOver) break;
        if (!m_turnStarted) {
            m_turnStarted = true;
            m_turnDoorReady = false;
            if (p.active && playerUnplaced(m_current)) placeUnplacedPlayer(m_current); // M1.43
            if (p.active) applyBankTurnStart(m_current);
            if (p.active) tickResearchTurns(m_current); // M2.09：回合开始研发倒计时
            if (m_gameOver) break;
            if (!m_players[(size_t)m_current].active) { endTurn(); break; }
            if (p.active) {
                updateStockQuotas();
                const bool absent = p.hotelDays != 0 || p.hospitalDays != 0 || p.prisonDays != 0 ||
                                    p.transitDays != 0 || p.sleepDays != 0;
                if (!absent) {
                    bool aiTraded = aiStockBuy(m_current);
                    aiTraded = aiStockSell(m_current) || aiTraded;
                    if (aiTraded && !m_gameOver) financeRecall(); // 02 §8.7：电脑买股/卖股后检查易主
                } else if (p.ai && p.sleepDays != 0) {
                    m_log.push_back("[ai-stock] skip sleeping player=" + std::to_string(m_current));
                }
            }
            tickEngineering(p);
            // M3.31：原版 +0x12 的骰数选择是每玩家持久字段；AI 仍按本作既有做法取满值。
            if (p.ai) p.origDice = vehicleDiceMax(p);
            else p.origDice = std::clamp(p.origDice, 1, vehicleDiceMax(p));
            m_diceCount = p.origDice;
    p.spriteSlot = playerSpriteSlot(p, 0);
            if (p.active) m_turnDoorReady = tickTurnCounters(p);
            // 同盟每日互减敌意 −20×物价指数（07 行为表）
            if (p.active && p.ally > 0) {
                int o = p.ally - 1;
                if (o >= 0 && o < (int)m_players.size() && m_players[(size_t)o].ally == m_current + 1) {
                    updateHostility(m_current, o, -20LL * m_priceIndex);
                    updateHostility(o, m_current, -20LL * m_priceIndex);
                }
            }
        }
        if (m_loanReminderActive) break;
        if (p.hotelDays > 0 || p.hospitalDays > 0 || p.prisonDays > 0 || p.transitDays > 0) {
            if (m_turnDoorReady && (p.hospitalDays == 0x80 || p.prisonDays == 0x80 || p.hotelDays == 0x80)) {
                startDoorExit(p);
                break;
            }
            skipAbsentTurn(p);
            break;
        }
        if (p.sleepDays != 0) {
            // M2.62：原版 fcn_0040c912 对冬眠者仍调用一次 rand()（随机对白云被睡眠状态压制，听不到），
            // 然后 fcn_00440cac 显示 1500ms 讯息框「%s冬眠中\n\n還剩%d天！」
            (void)nextRandom();
            pushPassiveAnnounce(0, std::string(kCharacterNames[p.character]) + "冬眠中\n\n還剩" +
                std::to_string((p.sleepDays & 0x7f) + 1) + "天！", 1500, 0, 0, true);
            m_phase = Phase::EndWait;
            m_phaseLeft = 1.0; // 等待讯息框关闭后立即结束回合
            break;
        }
        if (p.stopDays > 0) {
            if (p.ai) {
                --p.stopDays;
                if (p.stopDays >= 0x7f) p.stopDays = 0; // 0x80：本回合停止，之后清除
                m_phase = Phase::EndWait;
                m_phaseLeft = 0.35 - 0.2;
            }
            // M1.14：人类停留中保持 Idle（GO 红色禁止帧 2/3），按 GO 才结束回合
            break;
        }
        m_timer += dt;
        if (p.ai) {
            if (!m_aiTurnTried) {
                m_aiTurnTried = true;
                aiPreRoll();
            }
            if (m_phase == Phase::Idle && m_timer > 0.45 * (m_tickSeconds / kTickSeconds)) requestRoll();
        }
        break;
    case Phase::Dice: {
        // M2.95：0=角色掷骰动作；1=Panel#4/5/6 翻滚 36 帧（第30帧与结束各播 Effect#10）；
        // 2=Panel#3 点数面停 500ms（08 §2.4 / 12-audio §2.3）。
        if (m_diceAnimStage == 1) {
            m_diceAnimTimer += dt;
            const double frameSec = m_diceFrameMs / 1000.0;
            while (m_diceAnimTimer >= frameSec && m_diceAnimStage == 1) {
                m_diceAnimTimer -= frameSec;
                ++m_diceRollFrame;
                if (m_diceRollFrame == 30) pushSfx(10);
                if (m_diceRollFrame >= 36) {
                    pushSfx(10);
                    m_diceRollFrame = 35;
                    m_diceAnimStage = 2;
                    m_diceAnimTimer = 0;
                }
            }
            break;
        }
        if (m_diceAnimStage == 2) {
            m_diceAnimTimer += dt;
            if (m_diceAnimTimer >= 0.5) {
                m_steps = m_diceTotal;
                m_animTimer = 0;
                m_timer = 0;
                m_diceAnimStage = 0;
                m_phase = Phase::Move;
                beginSegment();
            }
            break;
        }
        m_animTimer += dt;
        int fpd = std::max(1, p.framesPerDir[p.spriteSlot]);
        while (m_animTimer >= m_tickSeconds) {
            m_animTimer -= m_tickSeconds;
            if (++p.animFrame >= fpd) break;
        }
        if (p.animFrame >= fpd) {
            // 角色动作放完后进入翻滚动画。
            m_diceAnimStage = 1;
            m_diceRollFrame = 0;
            m_diceAnimTimer = 0;
        }
        break;
    }
    case Phase::Move: {
        int fpd = std::max(1, p.framesPerDir[p.spriteSlot]);
        m_segTimer += dt;
        while (m_segTimer >= m_tickSeconds) {
            m_segTimer -= m_tickSeconds;
            if (m_segTick >= m_segTicks) break;
            ++m_segTick;
            double t = (double)m_segTick / (double)m_segTicks;
            p.x = m_segX0 + (m_segX1 - m_segX0) * t;
            p.y = m_segY0 + (m_segY1 - m_segY0) * t;
            p.animFrame = (p.animFrame + 1) % fpd;
            if (m_segTick >= m_segTicks) {
                p.x = m_segX1;
                p.y = m_segY1;
                --m_steps;
                bool stopHere = (m_steps == 0);
                // M2.98（用户第 4 项）：只有步数自然走完才算落到此格；被路障/定时炸弹/
                // 地雷强制停下时不再结算脚下的事件格（新闻/命运等）。
                const bool naturalStop = stopHere;
                handleArrival(p, stopHere);
                const bool objectForcedStop = m_objectForcedStop;
                const bool roadblockLand = m_roadblockForcedLand;
                m_objectForcedStop = false;
                m_roadblockForcedLand = false;
                if (!p.active) {
                    // 01 §7.1：乞丐施舍等逐步结算可能使当前玩家破产，破产流程接管本回合。
                    m_steps = 0;
                    m_phase = Phase::Idle;
                    break;
                }
                if (m_doorExit) {
                    // 06 §9.3.1：走出医院/监狱门口格后同一玩家继续行动；若被门口格送回则本回合结束。
                    m_doorExit = false;
                    m_steps = 0;
                    p.spriteSlot = playerSpriteSlot(p, 0);
                    p.animFrame = 0;
                    m_timer = 0;
                    // 0x80 仍是“准备出门”的旧标记；被门口格重新送回时天数会被写成新的正数（如 3）或其它状态。
            const bool sentBack = (p.hospitalDays > 0 && p.hospitalDays != 0x80) ||
                                  (p.prisonDays > 0 && p.prisonDays != 0x80) ||
                                  (p.hotelDays > 0 && p.hotelDays != 0x80) || p.transitDays > 0;
                    if (sentBack) {
                        m_phase = Phase::Settle;
                        m_phaseLeft = 0;
                    } else {
                if (p.hospitalDays == 0x80) p.hospitalDays = 0;
                if (p.prisonDays == 0x80) p.prisonDays = 0;
                if (p.hotelDays == 0x80) p.hotelDays = 0;
                m_phase = Phase::Idle;
                        m_turnStarted = true; // 不再执行回合开始计数，直接照常用卡/道具/掷骰
                        m_aiTurnTried = false;
                        m_aiShopDone = false;
                    }
                    break;
                }
                if (stopHere) m_steps = 0;
                if (m_steps > 0) {
                    // 02 §8.1：路过银行节点（仍有剩余步数、未梦游、无路障）只进入 ATM；
                    // 退出后继续本回合剩余步数，不进入柜台。
                    if (passBankAt(p)) break;
                    beginSegment();
                } else {
                    p.spriteSlot = playerSpriteSlot(p, 0);
                    p.animFrame = 0;
                    m_phase = Phase::Settle;
                    m_phaseLeft = 0;
                    m_timer = 0;
                    if ((naturalStop || roadblockLand) && !objectForcedStop) {
                        if (hasQueuedReaction() || !m_passiveAnnounceEvents.empty())
                            m_landingPending = true; // 先播完对象/拾取宣告与台词，再结算格子事件
                        else
                            resolveLanding();
                    }
                }
                break;
            }
        }
        break;
    }
    case Phase::ToolMove: {
        const int fpd = 5; // Data#522 每方向 5 帧
        m_dollTimer += dt;
        while (m_dollTimer >= m_tickSeconds) {
            m_dollTimer -= m_tickSeconds;
            if (m_dollSegTick >= m_dollSegTicks) break;
            ++m_dollSegTick;
            double t = (double)m_dollSegTick / (double)m_dollSegTicks;
            m_dollX = m_dollX0 + (m_dollX1 - m_dollX0) * t;
            m_dollY = m_dollY0 + (m_dollY1 - m_dollY0) * t;
            m_dollAnim = (m_dollAnim + 1) % fpd;
            if (m_dollSegTick >= m_dollSegTicks) {
                m_dollX = m_dollX1;
                m_dollY = m_dollY1;
                handleDollArrival();
                --m_dollSteps;
                if (m_dollSteps > 0) {
                    beginDollSegment();
                } else {
                    m_phase = Phase::Idle;
                    m_timer = 0;
                }
                break;
            }
        }
        break;
    }
    case Phase::Settle:
        if (m_landingPending) {
            if (!hasQueuedReaction() && m_passiveAnnounceEvents.empty()) {
                m_landingPending = false;
                m_phaseLeft = 0;
                m_timer = 0;
                resolveLanding();
            }
            break;
        }
        m_phaseLeft += dt;
        if (m_phaseLeft > 0.25 && m_msgLeft <= 0 && m_noticeQueue.empty()) {
            m_phase = Phase::EndWait;
            m_phaseLeft = 0;
        }
        break;
    case Phase::Ask:
        // waiting for the human player's YES/NO answer
        break;
    case Phase::PickTarget: {
        // 电脑自动选目标；人类等待鼠标点击（pickAt / cancelPick）。
        if (m_pickCard > 0) {
            // 人类使用需要选目标的卡片时，必须等待玩家点击目标；
            // 不能像电脑一样自动随机选中（否则卡片会在选择前被消耗）。
            if (!m_players[(size_t)m_current].ai) break;
            std::vector<int> cand = pickCandidates();
            if (cand.empty() || !pickAt(cand[(size_t)(nextRandom() % cand.size())], 0, 0)) cancelPick();
            break;
        }
        if (!m_players[(size_t)m_current].ai) break;
        if (m_pickTool == 11 && m_pickStage == 0) {
            pickAt(0x8000 | (1 << m_current), 0, 0); // 电脑傳送機固定以自己为源（05 §3.9）
            break;
        }
        std::vector<int> cand = pickCandidates();
        if (cand.empty()) {
            if (m_pickTool == 11 && m_pickStage == 1) { // 无目的地：中止（不消耗）
                m_phase = Phase::Idle;
                m_pickTool = 0;
                m_pickStage = 0;
                m_pickSrc = 0;
            } else {
                cancelPick();
            }
            break;
        }
        int inst = cand[(size_t)(nextRandom() % cand.size())];
        double tx = 0, ty = 0;
        if (inst >= 2001 && inst < 4000) {
            const Land &l = m_lands[(size_t)(inst - 2000)];
            tx = l.x; ty = l.y;
        } else if (inst >= 4001 && inst < 6000) {
            const Facility &f = m_facilities[(size_t)(inst - 4000)];
            tx = f.x; ty = f.y;
        } else if (inst >= 0x8000 && (inst & 0xff) != 0) {
            int k = 0;
            while (k < 8 && !(inst & (1 << k))) ++k;
            if (k < (int)m_players.size()) { tx = m_players[(size_t)k].x; ty = m_players[(size_t)k].y; }
        } else if (inst >= 0x8000) {
            int oi = ((inst & 0x7fff) >> 8) - 1;
            if (oi >= 0 && oi < (int)m_objects.size()) {
                const MapObject &o = m_objects[(size_t)oi];
                if (o.host >= 0 && o.host < (int)m_players.size()) {
                    tx = m_players[(size_t)o.host].x; ty = m_players[(size_t)o.host].y;
                } else if (o.node >= 1 && o.node < (int)m_map->nodes.size()) {
                    const MapNode &n = m_map->nodes[(size_t)o.node];
                    tx = n.x; ty = n.y;
                }
            }
        } else if (inst >= 1 && inst < (int)m_map->nodes.size()) {
            const MapNode &n = m_map->nodes[(size_t)inst];
            tx = n.x; ty = n.y;
        }
        pickAt(inst, tx, ty);
        break;
    }
    case Phase::EndWait:
        m_phaseLeft += dt;
        if (m_phaseLeft > 0.35) endTurn();
        break;
    }
}

void Game::endTurn() {
    if (m_bankruptPending || m_bankruptAucActive) {
        // M1.08：破产流程（2 秒动画 + 资产释放 + 最多 3 场拍卖）结束前暂缓结束回合
        m_bankruptEndTurn = true;
        return;
    }
    m_cardPanel = false;
    m_toolPanel = false;
    m_pickTool = 0;
    m_pickCard = 0;
    m_shopOpen = false;
    m_shopCards.clear();
    m_shopCardSold.clear();
    m_shopTools.clear();
    m_shopToolSold.clear();
    int n = (int)m_players.size();
    if (n == 0) return;
    int alive = 0;
    for (const auto &p : m_players)
        if (p.active) ++alive;
    if (alive <= 1) {
        m_gameOver = true;
        m_phase = Phase::Idle;
        m_timer = 0;
        int w = -1;
        for (int i = 0; i < n; ++i)
            if (m_players[(size_t)i].active) { w = i; break; }
        m_winner = w;
        if (w >= 0) eventReactionLine(w, 3, 24);
        applyEndCodeForWinner(w);
        return;
    }
    int next = m_current;
    bool wrapped = false;
    do {
        next = (next + 1) % n;
        if (next == 0) wrapped = true;
    } while (!m_players[(size_t)next].active && next != m_current);
    m_current = next;
    m_turnStarted = false;
    m_aiTurnTried = false;
    m_aiShopDone = false;
    if (wrapped) {
        ++m_day;
        advanceDate();
        updateDay();
        holidayEffects();
        if (m_gameOver) {
            m_phase = Phase::Idle;
            m_timer = 0;
            m_phaseLeft = 0;
            return;
        }
    }
    m_phase = Phase::Idle;
    m_timer = 0;
    m_phaseLeft = 0;
    m_steps = 0;
    m_diceTotal = 0;
    m_message.clear();
    m_msgLeft = 0;
    m_noticeQueue.clear();
    if (wrapped && m_dayOfMonth == 15) {
        // 01 §4.2 第 12 步：先显示上市公司分红表，关闭后再开奖。
        if (m_stockDivOpen || m_stockDivDeferred) m_lotteryPending = true;
        else drawLottery();
    }
    PlayerState &np = m_players[(size_t)m_current];
    np.spriteSlot = playerSpriteSlot(np, 0);
    np.animFrame = 0;
    if (np.ai) np.origDice = vehicleDiceMax(np);
    else np.origDice = std::clamp(np.origDice, 1, vehicleDiceMax(np));
    m_diceCount = np.origDice;
}

void Game::cycleDiceCount() {
    if (m_players.empty()) return;
    PlayerState &p = m_players[(size_t)m_current];
    int maxDice = vehicleDiceMax(p);
    if (maxDice <= 1) {
        m_diceCount = 1;
        if (p.vehicle != 3) p.origDice = 1;
        return;
    }
    m_diceCount = (m_diceCount >= maxDice || m_diceCount < 1) ? 1 : m_diceCount + 1;
    p.origDice = m_diceCount;
}

void Game::setDiceCount(int n) {
    if (m_players.empty()) return;
    PlayerState &p = m_players[(size_t)m_current];
    int maxDice = vehicleDiceMax(p);
    if (maxDice <= 1) {
        m_diceCount = 1;
        if (p.vehicle != 3) p.origDice = 1;
        return;
    }
    if (n < 1) n = 1;
    if (n > maxDice) n = maxDice;
    m_diceCount = n;
    p.origDice = n;
}

void Game::postMessage(const std::string &msg, double seconds) {
    std::string body = msg;
    if (body.size() >= 5 && body[0] == '#') {
        bool digits = true;
        for (size_t i = 1; i < 5; ++i)
            if (body[i] < '0' || body[i] > '9') { digits = false; break; }
        if (digits) {
            m_voicePending = std::atoi(body.substr(1, 4).c_str());
            body = body.substr(5);
        }
    }
    m_message = body;
    m_msgLeft = seconds;
    m_log.push_back(body);
}

void Game::say(const std::string &msg, double seconds) {
    std::string body = msg;
    int vid = m_voiceHint;
    if (body.size() >= 5 && body[0] == '#') {
        bool digits = true;
        for (size_t i = 1; i < 5; ++i)
            if (body[i] < '0' || body[i] > '9') { digits = false; break; }
        if (digits) {
            vid = std::atoi(body.substr(1, 4).c_str());
            body = body.substr(5);
        }
    }
    if (vid >= 0) m_voicePending = vid;
    m_message = body;
    m_msgLeft = std::max(m_msgLeft, seconds);
    m_log.push_back(body);
    if (m_log.size() > 200) m_log.erase(m_log.begin());
}

void Game::sayReaction(int pi, int face, int voice, const std::string &text, double ms) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    const PlayerState &p = m_players[(size_t)pi];
    if (!p.active && !p.bankrupt && pi != m_failPlayer) return;
    // 15-reactions.md §0.3 / 11 §0.5：消失、冬眠、梦游中的玩家不说话
    if (p.transitDays != 0 || p.sleepDays != 0 || p.sleepwalkDays != 0) return;
    if (voice >= 0) {
        if (voice == m_lastReactionVoice) return; // 同一句不连说两次
        m_lastReactionVoice = voice;
        m_lastReactionText.clear();
    } else {
        if (!text.empty() && text == m_lastReactionText) return;
        m_lastReactionText = text;
        m_lastReactionVoice = -1; // 原版记住「上一句」指针；无语音句也会打断连续同句
    }
    Reaction r;
    r.player = pi;
    r.face = std::clamp(face, 0, 3);
    r.voice = voice;
    r.text = text;
    r.msLeft = ms / 1000.0;
    m_reactionQueue.push_back(std::move(r));
    if (m_reactionQueue.size() > 64) m_reactionQueue.erase(m_reactionQueue.begin());
    m_log.push_back("[say p" + std::to_string(pi) + " f" + std::to_string(std::clamp(face, 0, 3)) + "] " + text);
    if (m_log.size() > 200) m_log.erase(m_log.begin());
}

int Game::pollReaction(double dt) {
    int started = -1;
    if (!m_reaction.active && !m_reactionQueue.empty()) {
        m_reaction = std::move(m_reactionQueue.front());
        m_reactionQueue.pop_front();
        m_reaction.active = true;
        started = m_reaction.voice;
    }
    if (m_reaction.active) m_reaction.msLeft -= dt;
    return started;
}

bool Game::cardReaction(int speaker, int cardId, int mode, int face) {
    if (speaker < 0 || speaker >= (int)m_players.size()) return false;
    if (cardId < 1 || cardId > 30) return false;
    const PlayerState &p = m_players[(size_t)speaker];
    const int ch = std::clamp(p.character, 0, kLineChars - 1);
    const int idx = mode * 30 + (cardId - 1);
    const char *line = kCardLines[ch][idx];
    if (!line) return false;
    sayReaction(speaker, face, kCardVoice[ch][idx], line, 1000.0);
    return true;
}

void Game::answer(bool yes) {
    if (m_phase != Phase::Ask) return;
    if (m_askKind == AskKind::Shop) return; // shop uses its own input
    if (m_askKind == AskKind::BankAtm || m_askKind == AskKind::BankCounter) return; // bank uses its own input
    if (m_askKind == AskKind::StockAmount) return; // M1.25：认购张数由主程序数量键盘输入
    if (m_askKind == AskKind::DiceSelect) {
        chooseDiceNumber(0); // YES/NO keys / right button cancel the dice dialog
        return;
    }
    if (m_askKind == AskKind::Bail) {
        chooseBail(yes && !m_bailCandidates.empty() ? m_bailCandidates[0] : -1);
        return;
    }
    if (m_askKind == AskKind::Lottery) {
        chooseLotto(-1); // YES/NO keys are not used by the lottery dialog; treat as cancel
        return;
    }
    if (m_askKind == AskKind::PassiveFree) {
        answerPassiveFree(yes);
        return;
    }
    if (m_askKind == AskKind::PassiveJiaHuo) {
        chooseJiaHuoTarget(yes ? 0 : -1);
        return;
    }
    if (m_askKind == AskKind::PassiveJiaHuoPick) {
        if (!yes) chooseJiaHuoTarget(-1); // YES 无意义；右键/Esc/否 = 不使用
        return;
    }
    if (m_askKind == AskKind::BirthdayCard) {
        if (yes) chooseBirthdayCard(0);
        else cancelBirthdayCard(); // M2.47：headless/旧 YES-NO 调用按右键取消（跳过当前给卡者）
        return;
    }
    if (m_askKind == AskKind::StealPick) {
        if (!yes) cancelStealPick(); // YES/Enter 无意义（需点选网格）；Esc/否 = 取消
        return;
    }
    if (m_askKind == AskKind::SurrenderDeathGod) {
        // M2.36：原版死神召唤对话框没有 WM_KEYDOWN / YES-NO 按钮；
        // #0042 → #0043 → 目标选择 → #0041 → 施法 FLC 全部自动推进或鼠标选择。
        return;
    }
    PlayerState &p = m_players[(size_t)m_current];
    if (yes) {
        switch (m_askKind) {
        case AskKind::LandBuy:
            if (m_askIdx >= 0 && m_askIdx < (int)m_lands.size()) {
                Land &l = m_lands[(size_t)m_askIdx];
                int price = (int)(((long long)l.price + (long long)l.level * l.buildCost) * m_priceIndex);
                if (p.cash >= price) {
                    p.cash -= price;
                    l.owner = (uint8_t)(m_current + 1);
                    l.expire = landExpireDate();
                    pushSfx(49);
                    sameStreetReactionLine(m_current, m_askIdx, false);
                    if (p.godId == 3 || p.godId == 4) {
                        scheduleGodExtraUpgrade(m_current); // 先普通购买，0.5 秒后结算福神额外加盖
                    }
                }
            }
            break;
        case AskKind::LandUpgrade:
            if (m_askIdx >= 0 && m_askIdx < (int)m_lands.size()) {
                Land &l = m_lands[(size_t)m_askIdx];
                int cost = (int)((long long)l.buildCost * m_priceIndex);
                if (!l.isChain && l.level < 5 && p.cash >= cost) {
                    p.cash -= cost;
                    ++l.level;
                    pushSfx(50);
                    if (l.level == 5) { eventReactionLine(m_current, 0, 15); queueUpgradeFireworks(); }
                    else sameStreetReactionLine(m_current, m_askIdx, true);
                    if (p.godId == 3 || p.godId == 4) {
                        scheduleGodExtraUpgrade(m_current);
                    }
                }
            }
            break;
        case AskKind::FacilityBuy:
            if (m_askIdx >= 0 && m_askIdx < (int)m_facilities.size()) {
                Facility &f = m_facilities[(size_t)m_askIdx];
                int price = (int)((long long)f.landPrice * m_priceIndex);
                if (p.cash >= price) {
                    p.cash -= price;
                    f.owner = (uint8_t)(m_current + 1);
                    f.level = 0;
                    f.type = 0;
                    f.expire = landExpireDate();
                    pushSfx(49);
                    if (p.godId == 3 || p.godId == 4) {
                        scheduleGodExtraUpgrade(m_current);
                    }
                }
            }
            break;
        case AskKind::FacilityUpgrade:
            if (m_askIdx >= 0 && m_askIdx < (int)m_facilities.size()) {
                Facility &f = m_facilities[(size_t)m_askIdx];
                int maxLevel = (f.type == 0 || f.type == 3) ? 1 : 5;
                int cost = (int)((long long)f.fee[0] * m_priceIndex);
                if (f.level >= 1 && f.level < maxLevel && p.cash >= cost) {
                    p.cash -= cost;
                    ++f.level;
                    pushSfx(50);
                    if (f.level == 5) queueUpgradeFireworks();
                    if (p.godId == 3 || p.godId == 4) {
                        scheduleGodExtraUpgrade(m_current);
                    }
                }
            }
            break;
        case AskKind::StockSubscribe:
            if (m_askIdx >= 0 && m_askIdx < (int)m_commercials.size() && m_stockAmount > 0) {
                // M1.25：原版（fcn_0041d1a9）确认后再弹出数量键盘（fcn_00453544），0..上限；
                // 这里转入 StockAmount 询问，张数由主程序键盘提交 stockSubscribeCommit()。
                m_askKind = AskKind::StockAmount;
                m_askText.clear();
                m_phase = Phase::Ask;
                m_phaseLeft = 0;
                m_timer = 0;
                return;
            }
            break;
        default: break;
        }
    }
    if (m_askKind == AskKind::LandBuy || m_askKind == AskKind::LandUpgrade || m_askKind == AskKind::FacilityBuy ||
        m_askKind == AskKind::FacilityUpgrade) {
        applyLandingGodOnce(p); // 神明效果在土地/设施结算（含人类确认）之后
    }
    if (m_phase == Phase::Ask && m_askKind == AskKind::FacilityType) return; // M0.86：福神/天使延后选设施类型
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
    if (m_researchAfterAsk != 0) { // M2.09：设施升级/建设询问结束后补查研究所研发
        const int ri = m_researchAfterAsk;
        m_researchAfterAsk = 0;
        maybeResearch(ri);
    }
}

static std::string companyFeeMessage(const Commercial &c, const PlayerState &owner, int amount, const char *feeName) {
    const char *role = (c.category == 12) ? "幫主" : "董事長";
    return big5ToUtf8(c.name) + "\n\n" + role + kCharacterNames[owner.character] +
           "\n\n請付" + std::to_string(amount) + "元" + feeName;
}

void Game::finishConstructionPick(int ci, int instance, bool controller, bool built, bool capped) {
    if (controller) {
        if (built && !capped) {
            bool c2 = false;
            freeBuildAt(instance, c2);
        }
    } else {
        int fee = 1000 * m_priceIndex;
        if (instance >= 2001 && instance < 4000)
            fee = (int)((long long)m_lands[(size_t)(instance - 2000)].price * m_priceIndex);
        else if (instance >= 4001 && instance < 6000)
            fee = (int)((long long)m_facilities[(size_t)(instance - 4000)].landPrice * m_priceIndex);
        if (ci >= 1 && ci < (int)m_commercials.size() && m_current >= 0 && m_current < (int)m_players.size()) {
            Commercial &cm = m_commercials[(size_t)ci];
            const PlayerState &ow = m_players[(size_t)std::clamp((int)cm.controller - 1, 0, (int)m_players.size() - 1)];
            pushPassiveAnnounce(0, companyFeeMessage(cm, ow, fee, "工程費"), 1500);
        }
        transfer(m_current, 100 + ci, fee, 0);
        companyFeeReaction(m_current, fee);
    }
    m_phase = Phase::Settle;
    m_timer = 0;
    int slot = stockSlotOfCompany(ci);
    if (slot >= 0) companySubscribe(ci, slot);
    if (m_phase != Phase::Ask && m_current >= 0 && m_current < (int)m_players.size())
        applyLandingGodOnce(m_players[(size_t)m_current]);
}

void Game::chooseFacility(int type) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::FacilityType) return;
    if (type < 0 || type > 4) type = 0; // 经典地图：取消 → 公园
    const bool freeBuild = m_askFreeBuild;
    const bool freeSecond = m_askFreeSecond;
    const int freeCompany = m_askFreeCompany;
    const bool freeTool9 = m_askFreeTool9;
    const bool magicFree = m_magicFreeBuild;
    const int magicPi = m_magicFreePi;
    const int magicGid = m_magicFreeGid;
    const bool magicSay = m_magicFreeSay;
    const int askIdx = m_askIdx;
    m_askFreeBuild = false;
    m_askFreeSecond = false;
    m_askFreeCompany = 0;
    m_askFreeTool9 = false;
    m_magicFreeBuild = false;
    if (askIdx >= 0 && askIdx < (int)m_facilities.size()) {
        Facility &f = m_facilities[(size_t)askIdx];
        PlayerState &p = m_players[(size_t)m_current];
        if (magicFree) {
            // M0.86：天使/福神/魔法屋在空地设施上选型后建立
            f.type = (uint8_t)type;
            f.level = 1;
            if (magicSay) {
                const char *nm = (magicGid == 9) ? "天使" : (magicGid == 4 ? "大福神" : (magicGid == 3 ? "小福神" : ""));
                if (*nm) pushPassiveAnnounce(0, std::string(nm) + "顯靈\n\n加蓋一層房屋！", 1500);
                else pushPassiveAnnounce(0, "加蓋一層房屋！", 1500);
            }
            if (magicSay && (magicGid == 3 || magicGid == 4))
                eventReactionLine(magicPi, 0, nextRandom() & 1);
        } else if (freeBuild) {
            f.type = (uint8_t)type;
            f.level = 1;
            pushSfx(50);
        } else {
            int cost = (int)((long long)f.landPrice * m_priceIndex);
            if (p.cash >= cost) {
                p.cash -= cost;
                f.type = (uint8_t)type;
                f.level = 1;
                pushSfx(50);
                if (p.godId == 3 || p.godId == 4) {
                    scheduleGodExtraUpgrade(m_current);
                }
            }
        }
    }
    if (magicFree) {
        m_askKind = AskKind::None;
        m_askText.clear();
        m_phase = Phase::Settle;
        m_phaseLeft = 0;
        m_timer = 0;
        if (m_magicRestSpell >= 0 && !m_magicRest.empty()) {
            // M0.97：继续把同一魔法施加到剩余目标（若再次弹出选型询问则停在那里）
            const int sp = m_magicRestSpell;
            m_magicRestSpell = -1;
            std::vector<int> rest = std::move(m_magicRest);
            m_magicRest.clear();
            applyMagic(sp, rest);
        }
        return;
    }
    if (freeTool9) {
        queueFxAnim(553, 91, 0, 40); // 机器工人：选完设施类型后播放原版升级动画
        consumeTool(m_current, 9, true);
        m_pickTool = 0;
        m_askKind = AskKind::None;
        m_askText.clear();
        m_phase = Phase::Idle;
        m_timer = 0;
        return;
    }
    if (freeCompany > 0) {
        m_askKind = AskKind::None;
        m_askText.clear();
        // 原版 fcn_0040b110 选完类型后继续：控制者二次免费加盖 / 非控制者工程费 / 认购 / 神明
        finishConstructionPick(freeCompany, 4000 + askIdx, freeSecond, true, false);
        return;
    }
    if (freeBuild) {
        m_askKind = AskKind::None;
        m_askText.clear();
        m_phase = Phase::Settle;
        m_phaseLeft = 0;
        m_timer = 0;
        return;
    }
    if (m_current >= 0 && m_current < (int)m_players.size()) applyLandingGodOnce(m_players[(size_t)m_current]); // 设施建造结算后的神明效果（天使/恶魔/土地公）
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
    if (m_researchAfterAsk != 0) { // M2.09：设施建设询问结束后补查研究所研发
        const int ri = m_researchAfterAsk;
        m_researchAfterAsk = 0;
        maybeResearch(ri);
    }
}

// M2.09 研究所研发（原版 fcn_0044101d，rich4.asm:84579）：玩家停在自己经营的研究所
// （type==4、level>=1、tmpState 低 4 位为 0、未梦游）时：人类弹出研发选单（AskKind::Research）；
// 电脑直接选择当前等级对应的道具并开始 5 回合研发。
void Game::maybeResearch(int idx) {
    if (idx < 1 || idx >= (int)m_facilities.size()) return;
    if (m_current < 0 || m_current >= (int)m_players.size()) return;
    Facility &f = m_facilities[(size_t)idx];
    const PlayerState &p = m_players[(size_t)m_current];
    if (f.owner != (uint8_t)(m_current + 1)) return;
    if (f.type != 4 || f.level == 0) return;
    if ((f.tmpState & 0x0Fu) != 0) return;
    if (p.sleepwalkDays != 0) return;
    if (!p.ai) {
        m_askKind = AskKind::Research;
        m_askIdx = idx;
        m_askText = "\u8ACB\u9078\u64C7\u6B32\u958B\u767C\u9053\u5177";
        m_phase = Phase::Ask;
        m_phaseLeft = 0;
        m_timer = 0;
        return;
    }
    // 电脑：ebx = level-1 → option+1 = level
    f.researchItem = f.level;
    f.researchTurns = 5;
}

// M2.09 研究所研发选单回调（原版 fcn_004402d7）：以 0 为基的选项 index，返回 -1 取消；
// 写成 researchItem=option（1..level）与 researchTurns=5，取消时不改任何字段。
void Game::chooseResearch(int option) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::Research) return;
    if (m_askIdx >= 0 && m_askIdx < (int)m_facilities.size()) {
        Facility &f = m_facilities[(size_t)m_askIdx];
        if (option >= 1 && option <= (int)f.level) {
            f.researchItem = (uint8_t)option;
            f.researchTurns = 5;
        }
    }
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
}

// M2.09 回合开始研发倒计时（原版 fcn_0041c84f，rich4_player_core_actions.asm:4563-4621）：
// 遍历自己 type==4 且 researchTurns!=0 的设施：researchItem>level 则取消（清 0）；
// 否则回合数 -1，到 0 时提示「%s開發完成！」并 receiveTool(玩家, researchItem+8)。
void Game::tickResearchTurns(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    for (size_t i = 1; i < m_facilities.size(); ++i) {
        Facility &f = m_facilities[i];
        if (f.type != 4 || f.owner != (uint8_t)(pi + 1) || f.researchTurns == 0) continue;
        if (f.researchItem > f.level) {
            f.researchTurns = 0;
            continue;
        }
        --f.researchTurns;
        if (f.researchTurns == 0) {
            const int toolId = 8 + (int)f.researchItem;
            const char *rname = (toolId >= 9 && toolId <= 13) ? kResearchToolNames[toolId - 9] : kToolNames[toolId];
            // M2.67：原版 fcn_0041c84f 用 fcn_00440cac 显示 1500ms 普通消息框「%s開發完成！」
            // （ref_00463b68），不是角色气泡。
            pushPassiveAnnounce(0, std::string(rname) + "開發完成！", 1500);
            receiveTool(pi, toolId);
        }
    }
}

void Game::openFacilityMenuForTest(int idx) {
    if (idx < 0 || idx >= (int)m_facilities.size()) return;
    m_askKind = AskKind::FacilityType;
    m_askIdx = idx;
    m_askText = "\u8ACB\u9078\u64C7\u8A2D\u65BD\u985E\u5225";
    m_phase = Phase::Ask;
    m_askFreeBuild = false;
    m_askFreeSecond = false;
    m_askFreeCompany = 0;
    m_askFreeTool9 = false;
    m_magicFreeBuild = false;
}

bool Game::aiWantsBuy(int price) const {
    const PlayerState &p = m_players[(size_t)m_current];
    int reserve = std::min((int)((long long)m_fund * 5 / 100), 7000) * m_priceIndex;
    return p.cash + p.deposit - price > reserve;
}

void Game::resolveCompany(int ci) {
    if (ci < 1 || ci >= (int)m_commercials.size()) return;
    Commercial &c = m_commercials[(size_t)ci];
    PlayerState &p = m_players[(size_t)m_current];
    if (p.sleepwalkDays != 0) return;
    int slot = -1;
    for (int s = 0; s < (int)m_stocks.size(); ++s)
        if (m_stocks[(size_t)s].companyId == ci) { slot = s; break; }
    if (slot < 0) return;

    // 上市企业格停留收费与服务（02 §5）
    if (c.controller != 0) {
        const int cat = (int)c.category;
        if (c.controller == m_current + 1) {
            if (cat == 4) {
                startWheel(3, big5ToUtf8(c.name), 2, ci, 0, slot);
                return;
            } else if (cat == 11) {
                if (!p.ai) {
                    pushPassiveAnnounce(0, big5ToUtf8(c.name) + "\n\n請選擇欲加蓋地點", 1500);
                    m_pickCompany = ci;
                    m_pickTool = 0; m_pickCard = 0; m_pickStage = 0; m_pickSrc = 0;
                    m_phase = Phase::PickTarget; m_phaseLeft = 0; m_timer = 0;
                    return;
                }
                int target = aiBestBuildPlot();
                if (target > 0) {
                    bool capped = false;
                    if (freeBuildAt(target, capped) && !capped) freeBuildAt(target, capped);
                }
            }
        } else {
            const int price = (int)c.baseFee;
            int amount = 0;
            const char *label = "";
            if (cat == 1) {
                startWheel(0, big5ToUtf8(c.name), 1, ci, price, slot);
                return;
            } else if (cat == 3) {
                amount = price * m_dayCount;
                label = "\u96FB\u8166\u8CBB";
            } else if (cat == 4) {
                startWheel(3, big5ToUtf8(c.name), 3, ci, price, slot);
                return;
            } else if (cat == 5 || cat == 6) {
                if (p.vehicle > 0) amount = price * (1 << (p.vehicle - 1)) * m_diceTotal * m_priceIndex;
                label = cat == 5 ? "\u4FEE\u8ECA\u8CBB" : "\u52A0\u6CB9\u8CBB";
            } else if (cat == 11) {
                if (!p.ai) {
                    pushPassiveAnnounce(0, big5ToUtf8(c.name) + "\n\n請選擇欲加蓋地點", 1500);
                    m_pickCompany = ci;
                    m_pickTool = 0; m_pickCard = 0; m_pickStage = 0; m_pickSrc = 0;
                    m_phase = Phase::PickTarget; m_phaseLeft = 0; m_timer = 0;
                    return;
                }
                int target = aiBestBuildPlot();
                int fee = 1000 * m_priceIndex;
                if (target > 0) {
                    bool capped = false;
                    freeBuildAt(target, capped);
                    if (target >= 2001 && target < 4000)
                        fee = (int)((long long)m_lands[(size_t)(target - 2000)].price * m_priceIndex);
                    else
                        fee = (int)((long long)m_facilities[(size_t)(target - 4000)].landPrice * m_priceIndex);
                }
                amount = fee;
                label = "\u5DE5\u7A0B\u8CBB";
            } else if (cat == 12) {
                amount = price * m_diceTotal * m_priceIndex;
                label = "\u904E\u8DEF\u8CBB";
            }
            if (amount > 0) {
                const PlayerState &ow = m_players[(size_t)std::clamp((int)c.controller - 1, 0, (int)m_players.size() - 1)];
                pushPassiveAnnounce(0, companyFeeMessage(c, ow, amount, label), 1500);
                if (cat != 1) transfer(m_current, 100 + ci, amount, 0);
                companyFeeReaction(m_current, amount);
            }
        }
    }
    companySubscribe(ci, slot);
}

void Game::companySubscribe(int ci, int slot) {
    if (ci < 1 || ci >= (int)m_commercials.size()) return;
    if (slot < 0 || slot >= (int)m_stocks.size()) return;
    if (m_current < 0 || m_current >= (int)m_players.size()) return;
    Commercial &c = m_commercials[(size_t)ci];
    PlayerState &p = m_players[(size_t)m_current];
    if (!p.active) return;
    if (c.raw30 == 0) return;
    int unit = (int)((double)c.raw24 / 10000.0);
    if (unit <= 0) return;
    int mx = p.cash / unit;
    if (mx > 1000) mx = 1000;
    if (mx > (int)c.raw30) mx = (int)c.raw30;
    if (mx <= 0) return;
    if (p.ai) {
        int reserve = (int)(150000LL * 30 / 100) * m_priceIndex;
        int n = p.cash - reserve > 0 ? std::min(mx, (p.cash - reserve) / unit) : 0;
        if (n > 0) buyStock(m_current, slot, n, false);
        return;
    }
    m_askKind = AskKind::StockSubscribe;
    m_askIdx = ci;
    m_stockAmount = mx;
    m_askText = big5ToUtf8(c.name) + " \u6BCF\u80A1\u552E\u50F9 " + std::to_string(unit) +
                " \u5143\n\u662F\u5426\u8A8D\u8CFC\u80A1\u4EFD\uFF08\u6700\u591A " + std::to_string(mx) + " \u5F35\uFF09\uFF1F";
    m_phase = Phase::Ask;
    m_phaseLeft = 0;
    m_timer = 0;
}

// M1.25：一级市场认股数量键盘确认（fcn_0041d1a9 → fcn_00453544 返回张数，0 张 = 取消）
void Game::stockSubscribeCommit(int shares) {
    if (m_askKind != AskKind::StockAmount || m_phase != Phase::Ask) return;
    if (shares < 0) shares = 0;
    if (shares > m_stockAmount) shares = m_stockAmount;
    const int ci = m_askIdx;
    if (shares > 0 && ci >= 0 && ci < (int)m_commercials.size()) {
        const int slot = stockSlotOfCompany(ci);
        if (slot >= 0) {
            pushSfx(40);
            buyStock(m_current, slot, shares, false);
        }
    }
    if (m_askKind == AskKind::StockAmount) {
        m_askKind = AskKind::None;
        m_askText.clear();
        m_phase = Phase::Settle;
        m_phaseLeft = 0;
        m_timer = 0;
    }
}

void Game::stockSubscribeCancel() {
    if (m_askKind != AskKind::StockAmount || m_phase != Phase::Ask) return;
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
}

int Game::aiBestBuildPlot() const {
    int best = 0;
    int bestVal = 0;
    for (int i = 1; i < (int)m_lands.size(); ++i) {
        const Land &l = m_lands[(size_t)i];
        if (l.owner != m_current + 1 || l.isChain || l.level >= 5) continue;
        int v = l.toll[(size_t)std::clamp((int)l.level, 0, 5)];
        if (v > bestVal) { bestVal = v; best = 2000 + i; }
    }
    for (int i = 1; i < (int)m_facilities.size(); ++i) {
        const Facility &f = m_facilities[(size_t)i];
        if (f.owner != m_current + 1) continue;
        int mx = (f.type == 0 || f.type == 3) ? 1 : 5;
        if (f.level >= mx) continue;
        int v = f.level == 0 ? (int)f.landPrice : (int)f.fee[(size_t)std::clamp((int)f.level, 0, 5)];
        if (v > bestVal) { bestVal = v; best = 4000 + i; }
    }
    return best;
}

bool Game::freeBuildAt(int instance, bool &capped) {
    capped = false;
    if (instance >= 2001 && instance < 4000) {
        int idx = instance - 2000;
        if (idx < 1 || idx >= (int)m_lands.size()) { capped = true; return false; }
        Land &l = m_lands[(size_t)idx];
        if (l.isChain || l.level >= 5) { capped = true; return false; }
        ++l.level;
        capped = (l.level >= 5);
        if (l.level == 5) queueUpgradeFireworks();
        pushSfx(50);
        return true;
    }
    if (instance >= 4001 && instance < 6000) {
        int idx = instance - 4000;
        if (idx < 1 || idx >= (int)m_facilities.size()) { capped = true; return false; }
        Facility &f = m_facilities[(size_t)idx];
        if (f.level == 0) {
            if (!m_players[(size_t)m_current].ai) {
                // 原版 fcn_0040b110：人类对空地设施弹 fcn_00440aac 选类型（0..4，不可取消）
                m_askKind = AskKind::FacilityType;
                m_askIdx = idx;
                m_askText = "\u8ACB\u9078\u64C7\u8A2D\u65BD\u985E\u5225";
                m_phase = Phase::Ask;
                m_phaseLeft = 0;
                m_timer = 0;
                m_askFreeBuild = true;
                m_askFreeSecond = false;
                m_askFreeCompany = 0;
                m_askFreeTool9 = false;
                capped = false;
                return true;
            }
            f.type = (f.owner == (uint8_t)(m_current + 1)) ? (uint8_t)(nextRandom() % 4 + 1) : 0;
            f.level = 1;
            capped = (f.level >= ((f.type == 0 || f.type == 3) ? 1 : 5));
            pushSfx(50);
            return true;
        }
        int mx = (f.type == 0 || f.type == 3) ? 1 : 5;
        if (f.level >= mx) { capped = true; return false; }
        ++f.level;
        capped = (f.level >= mx);
        if (f.level == 5) queueUpgradeFireworks();
        pushSfx(50);
        return true;
    }
    capped = true;
    return false;
}

void Game::resolveLanding() {
    PlayerState &p = m_players[(size_t)m_current];
    if (!m_map || p.node <= 0 || p.node >= (int)m_map->nodes.size()) return;
    m_researchAfterAsk = 0;
    m_landingGodApplied = false;
    const MapNode &n = m_map->nodes[(size_t)p.node];
    int ev = (int)(n.state & 0xFFu);
    if (ev != 0 && p.sleepwalkDays != 0) return; // 夢遊中：事件格直接跳過
    if (ev != 0) {
        // M2.74 原版 core:322-345：E<2 或 E>16 不播落地音；E2-9/14-16 播 43，E10-13 播 48。
        if (int sfx = landingEventSfx(ev)) pushSfx(sfx);
        resolveEvent(ev);
    } else {
        uint32_t ref = n.typeAndIdx;
        if (ref >= 2001 && ref < 4000) {
            int idx = (int)ref - 2000;
            if (idx >= 1 && idx < (int)m_lands.size()) settleLand(idx);
        } else if (ref >= 4001 && ref < 6000) {
            int idx = (int)ref - 4000;
            if (idx >= 1 && idx < (int)m_facilities.size()) {
                settleFacility(idx);
                // M2.09：原版落点结算返回后立刻检查研究所研发（rich4_player_core_actions.asm:2325-2343），
                // 若结算本身弹出了设施选型/升级询问则延后到询问结束再检查。
                if (m_phase == Phase::Ask) m_researchAfterAsk = idx;
                else maybeResearch(idx);
            }
        } else if (ref >= 6001 && ref < 8000) {
            int idx = (int)ref - 6000;
            if (idx >= 1 && idx < (int)m_commercials.size()) resolveCompany(idx);
        }
    }
    if (m_wheelPending) {
        m_wheelResumeLanding = true; // 转盘挂起：等 finishWheel 后再继续落地神明/工程車
        return;
    }
    if (m_phase != Phase::Ask && m_pickCompany == 0) applyLandingGodOnce(p); // 06 §5.5：停在 land/facility 上完成结算后的神明效果（建设服务选地中推迟）
    engineeringDemolish(p); // 工程車：停下结算后拆除脚下地块上他人的建筑
}

int Game::luckRoll(int kind) {
    // kind: 0 gain, 1 loss, 2 bad luck. Favorable result: gain r=2, loss r=1, bad r=1.
    const PlayerState &p = m_players[(size_t)m_current];
    int v = 0;
    if (p.godId >= 1 && p.godId <= 15) v = (kind == 2 ? kGodLuckFate[p.godId] : kGodLuckMoney[p.godId]);
    int r = 0;
    if (v > 100) r = (kind == 0) ? 2 : 1;
    else if (v > 50) r = (nextRandom() & 1) ? ((kind == 0) ? 2 : 1) : 0;
    else if (v < 0) r = (kind == 0) ? 1 : 2;
    if (r != 0 && p.godId >= 1 && p.godId <= 15) {
        // 原版 fcn_0044b896：神明幸运判定时显示对应消息框（1.5 秒）。
        const char *text = "";
        if (kind == 0) text = (r == 1) ? "作祟\n\n獎金作廢！" : "保佑\n\n獎金加倍！";
        else if (kind == 1) text = (r == 1) ? "保佑\n\n免付罰金！" : "作祟\n\n罰金加倍！";
        else text = (r == 1) ? "保佑\n\n逃過此劫！" : "作祟\n\n倒霉加倍！";
        pushPassiveAnnounce(0, std::string(kGodNames[p.godId]) + text, 1500);
    }
    return r;
}

void Game::gainMoney(int amount, int type) {
    PlayerState &p = m_players[(size_t)m_current];
    if (type) {
        int r = luckRoll(0);
        if (r == 1) return; // voided by a bad god
        if (r == 2) amount *= 2;
    }
    p.cash += amount;
}

// 保险理赔（06 §2.3）：条件 = 保险天数(+62) ≠ 0（0x80 到期日仍算有保险）；
// 由地图上第一个类别 4（保险）企业出钱：企业 +0x28/+0x2c 各减金额（可为负），
// 玩家现金 +金额（transfer flags & 1）。找不到保险企业时原版会数组越界，这里保守跳过。
void Game::insuranceClaim(int pi, int amount) {
    if (pi < 0 || pi >= (int)m_players.size() || amount <= 0) return;
    PlayerState &p = m_players[(size_t)pi];
    if (p.insuranceDays == 0) return;
    int ci = -1;
    for (int i = 1; i < (int)m_commercials.size(); ++i)
        if (m_commercials[(size_t)i].category == 4) { ci = i; break; }
    if (ci < 0) return;
    transfer(100 + ci, pi, amount, 1);
    pushPassiveAnnounce(0, "\u4FDD\u96AA\u671F\u9593\n\n\u5F97\u5230\u7406\u8CE0\u91D1\n\n" +
                               std::to_string(amount) + "\u5143", 2000);
}

void Game::loseMoneyToSystem(int amount, int type) {
    PlayerState &p = m_players[(size_t)m_current];
    if (type) {
        int r = luckRoll(1);
        if (r == 1) return; // exempt
        if (r == 2) amount *= 2;
    }
    transfer(m_current, -1, amount, 0);
    if (p.active) insuranceClaim(m_current, amount); // 付完罚款后按全额理赔（06 §2.3；破产则不赔）
}

void Game::admitToPlace(int pi, int nodeType) {
    if (pi < 0 || pi >= (int)m_players.size() || !m_map) return;
    PlayerState &p = m_players[(size_t)pi];
    int node = 0;
    for (size_t i = 1; i < m_map->nodes.size(); ++i) {
        if (m_map->nodes[i].typeAndIdx == (uint16_t)nodeType) { node = (int)i; break; }
    }
    if (node > 0) {
        const MapNode &n = m_map->nodes[(size_t)node];
        p.node = node;
        p.lastNode = 0;
        p.x = n.x;
        p.y = n.y;
        // 06 §9.3.1：玩家被投入医院/监狱时精灵停留在建筑坐标，释放后才从建筑坐标走到门口格。
        // 原版用地图数据里的医院/监狱建筑坐标；这里取离门口格最近的景观（map1：医院(319,990)、监狱(1817,1960)）。
        double bd = 1e30;
        for (size_t i = 1; i < m_map->landscapes.size(); ++i) {
            const Landscape &l = m_map->landscapes[i];
            double dx = (double)l.x - n.x, dy = (double)l.y - n.y;
            double d = dx * dx + dy * dy;
            if (d < bd) { bd = d; p.x = l.x; p.y = l.y; }
        }
    }
    p.spriteSlot = 0;
    p.animFrame = 0;
}

void Game::addDaysHospital(int pi, int days) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    p.monthBadDays += days;
    if (p.hospitalDays > 0) {
        p.hospitalDays = (p.hospitalDays + days) & 0x7f;
    } else {
        p.prisonDays = 0;
        p.transitDays = 0;
        p.hotelDays = 0;
        p.hospitalDays = days;
        CustodyEvent ev;
        ev.player = pi;
        ev.kind = 0;
        ev.days = days;
        ev.x = p.x;
        ev.y = p.y;
        ev.fxRes = 524;
        ev.fxSfx = 92;
        ev.fxX = 0;
        ev.fxY = 210;
        m_custodyQueue.push_back(ev);
        admitReactionLine(pi, days); // 15-reactions §3.4 / 11 §6.1：入场台词
    }
    insuranceClaim(pi, days * 2000 * m_priceIndex); // 保险理赔（06 §2.3）
}

void Game::addDaysPrison(int pi, int days) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    p.monthBadDays += days;
    if (p.prisonDays > 0) {
        p.prisonDays = (p.prisonDays + days) & 0x7f;
    } else {
        p.hospitalDays = 0;
        p.transitDays = 0;
        p.hotelDays = 0;
        p.prisonDays = days;
        CustodyEvent ev;
        ev.player = pi;
        ev.kind = 1;
        ev.days = days;
        ev.x = p.x;
        ev.y = p.y;
        ev.fxRes = 538;
        ev.fxSfx = 94;
        ev.fxX = 0;
        ev.fxY = 40;
        m_custodyQueue.push_back(ev);
        admitReactionLine(pi, days); // 15-reactions §3.4 / 11 §6.1：入场台词
    }
    insuranceClaim(pi, days * 2000 * m_priceIndex); // 保险理赔（06 §2.3）
}

void Game::advanceCustodyAfterReaction() {
    if (m_custodyQueue.empty() || m_custodyQueue.front().stage != 0) return;
    CustodyEvent &ev = m_custodyQueue.front();
    if (m_animation) {
        queueFxAnim(ev.fxRes, ev.fxSfx, ev.fxX, ev.fxY);
        ev.stage = 1;
        return;
    }
    const int pi = ev.player, kind = ev.kind;
    admitToPlace(pi, kind == 0 ? 8001 : 8002);
    m_custodyQueue.pop_front();
    eventReactionLine(pi, 2, kind == 0 ? 20 : 19);
}

void Game::markCustodyFxStarted() {
    if (!m_custodyQueue.empty() && m_custodyQueue.front().stage == 1) m_custodyQueue.front().stage = 2;
}

void Game::finishCustodyAnimation() {
    if (m_custodyQueue.empty() || m_custodyQueue.front().stage != 2) return;
    const CustodyEvent ev = m_custodyQueue.front();
    m_custodyQueue.pop_front();
    admitToPlace(ev.player, ev.kind == 0 ? 8001 : 8002);
    eventReactionLine(ev.player, 2, ev.kind == 0 ? 20 : 19);
}

void Game::settleCustodyImmediate() {
    // 无头测试：没有画面时序，仍按原版顺序把传送/动画队列/口供一次结算完。
    while (!m_custodyQueue.empty()) {
        const CustodyEvent ev = m_custodyQueue.front();
        m_custodyQueue.pop_front();
        if (ev.stage != 0) continue;
        admitToPlace(ev.player, ev.kind == 0 ? 8001 : 8002);
        queueFxAnim(ev.fxRes, ev.fxSfx, ev.fxX, ev.fxY);
        eventReactionLine(ev.player, 2, ev.kind == 0 ? 20 : 19);
    }
}

void Game::addDaysTransit(int pi, int days, int type) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    p.monthBadDays += days;
    if (p.transitDays > 0) {
        // 06 §2.4 fcn_0040d375：已在消失中时天数叠加；位 6 为外星人标记
        int tbit = (type ? 0x40 : 0) | (p.transitDays & 0x40);
        p.transitDays = (((p.transitDays & 0x3f) + days) & 0x3f) | tbit;
        if (p.transitDays == 0) p.transitDays |= 1; // 防御：至少 1 天
    } else {
        p.hospitalDays = 0;
        p.prisonDays = 0;
        p.hotelDays = 0;
        p.transitDays = (days & 0x3f) | (type ? 0x40 : 0);
        admitReactionLine(pi, days); // 11 §6.2 / 15 §3.4：出国/外星人按天数台词
        // 11 §6.2：离开播 FLC（Data#558 飞机 96 / Data#533 UFO 84），锚点 (0,40)
        queueFxAnim(type ? 533 : 558, type ? 84 : 96, 0, 40);
    }
    p.spriteSlot = 0;
    insuranceClaim(pi, days * 2000 * m_priceIndex); // 保险理赔（06 §2.3）
}

void Game::skipAbsentTurn(PlayerState &p) {
    if (!p.ai) saveSnapshot(); // 原版：跳過回合前也存一次時光機快照（05 §3.10）
    const int pi = (int)(&p - m_players.data());
    auto eventLine = [&](int idx) {
        int ch = p.character;
        const char *txt = (ch >= 0 && ch < kLineChars) ? kEventLines[ch][idx] : nullptr;
        int voice = (ch >= 0 && ch < kLineChars) ? kEventVoice[ch][idx] : -1;
        if (txt) sayReaction(pi, 2, voice, txt, 1000.0); // 15-reactions §3.1 表情 2（流泪）
    };
    // 15-reactions §3.1 / fcn_0040c912：住宿→消失→坐牢→住院依序判断并写入同一缓冲（后者覆盖前者）；
    // 坐牢/住院每回合开头各 50% 概率哀叫（台词在讯息框前；冬眠者不能说）
    std::string msg;
    const char *nm = kCharacterNames[p.character];
    if (p.hotelDays > 0) {
        msg = std::string(nm) + "住宿中\n\n還剩" + std::to_string((p.hotelDays & 0x7f) + 1) + "天！";
    }
    if (p.transitDays > 0) {
        msg = std::string(nm) + "消失中\n\n還剩" + std::to_string((p.transitDays & 0x3f) + 1) + "天！";
    }
    if (p.prisonDays > 0) {
        if (nextRandom() & 1) eventLine(19);
        msg = std::string(nm) + "坐牢中\n\n還剩" + std::to_string((p.prisonDays & 0x7f) + 1) + "天！";
    }
    if (p.hospitalDays > 0) {
        if (nextRandom() & 1) eventLine(20);
        msg = std::string(nm) + "住院中\n\n還剩" + std::to_string((p.hospitalDays & 0x7f) + 1) + "天！";
    }
    if (!msg.empty()) pushPassiveAnnounce(0, msg, 1500, 0, 0, true);
    m_phase = Phase::EndWait;
    m_phaseLeft = 1.0; // 原版 fcn_00440cac 阻塞 1500ms；关闭后立即结束回合
}

void Game::releaseFromPlace(int pi, bool hospital) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &q = m_players[(size_t)pi];
    // 原版把天数置 0x80：只是“准备出门”，下回合先从建筑坐标走到门口格并判定（06 §9.3.1）。
    if (hospital) q.hospitalDays = 0x80;
    else q.prisonDays = 0x80;
    admitToPlace(pi, hospital ? 8001 : 8002);
}

void Game::resolveVisit(bool hospital) {
    std::vector<int> cands;
    for (int i = 0; i < (int)m_players.size(); ++i) {
        if (i == m_current) continue;
        const PlayerState &q = m_players[(size_t)i];
        if (!q.active) continue;
        if (hospital ? q.hospitalDays > 0 : q.prisonDays > 0) cands.push_back(i);
    }
    if (cands.empty()) return; // 没人时什么都不发生
    PlayerState &p = m_players[(size_t)m_current];
    if (p.ai) {
        if ((nextRandom() & 1) == 0) return; // 原版：先 rand()&1 决定是否考虑保释（50%）
        const int pick = cands[(size_t)(nextRandom() % (int)cands.size())];
        if (p.points > 30) { // 保释玩家要求点券大于 30
            p.points -= 30;
            releaseFromPlace(pick, hospital);
            // M2.70：原版 rich4_ui_hospital.asm:1688 / rich4_ui_prison.asm:1076
            // fcn_00440cac("保釋%s", 1500)，目标角色名去掉空格。
            pushPassiveAnnounce(0, std::string("\u4FDD\u91CB") + kCharacterNames[pick], 1500);
        }
        return;
    }
    m_bailCandidates = cands;
    m_bailHospital = hospital;
    m_askKind = AskKind::Bail;
    m_askText = hospital ? "\u91AB\u9662\u63A2\u75C5" : "\u76E3\u7344\u63A2\u76E3";
    if (hospital) enqueueVoice(127); // 您好！請問您要替誰辦理出院手續？
    m_phase = Phase::Ask;
    m_phaseLeft = 0;
}

void Game::finishBailAsk() {
    m_bailCandidates.clear();
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
}

void Game::chooseBail(int pi, bool keepOpen) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::Bail) return;
    PlayerState &p = m_players[(size_t)m_current];
    bool valid = false;
    for (int c : m_bailCandidates)
        if (c == pi) valid = true;
    if (valid) {
        if (p.points < 30) {
            // 原版点数不足：探视画面气泡 #0002“抱歉！\n你的點數不足！”。
            enqueueVoice(2);
            if (keepOpen) return;
        } else {
            p.points -= 30;
            releaseFromPlace(pi, m_bailHospital);
            // M2.70：原版成功台词由探视界面播放（医院 #0129/#0130），不再用自创气泡。
            if (keepOpen) return;
        }
    } else if (m_bailHospital && pi < 0) {
        enqueueVoice(130); // 要保重身體喔！
        if (keepOpen) {
            finishBailAsk();
            return;
        }
    }
    finishBailAsk();
}

void Game::debugCustody(int pi, bool hospital, int days) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &q = m_players[(size_t)pi];
    if (hospital) {
        q.hospitalDays = days;
        q.prisonDays = 0;
        q.transitDays = 0;
        admitToPlace(pi, 8001);
    } else {
        q.prisonDays = days;
        q.hospitalDays = 0;
        q.transitDays = 0;
        admitToPlace(pi, 8002);
    }
}

void Game::debugHotelStay(int pi, int days) {
    if (pi < 0 || pi >= (int)m_players.size() || !m_map || days <= 0) return;
    int fi = -1;
    for (int i = 1; i < (int)m_facilities.size(); ++i) {
        if (m_facilities[(size_t)i].type == 1 && m_facilities[(size_t)i].level >= 1) { fi = i; break; }
    }
    if (fi < 0 && m_facilities.size() > 1) {
        fi = 1; // 测试用：把第一座设施改造成 1 级旅馆
        m_facilities[1].type = 1;
        m_facilities[1].level = 1;
    }
    if (fi < 0) return;
    Facility &f = m_facilities[(size_t)fi];
    for (int n = 1; n < (int)m_map->nodes.size(); ++n) {
        if (m_map->nodes[(size_t)n].typeAndIdx == (uint16_t)(4000 + fi)) {
            PlayerState &p = m_players[(size_t)pi];
            p.node = n;
            p.lastNode = 0;
            p.hotelDays = days - 1;
            if (p.hotelDays == 0) p.hotelDays = 0x80;
            p.hospitalDays = 0;
            p.prisonDays = 0;
            p.transitDays = 0;
            p.x = f.x;
            p.y = f.y;
            p.spriteSlot = p.vehicle * 3;
            p.animFrame = 0;
            break;
        }
    }
}

// ---------------------------------------------------------------- cards
bool Game::tickTurnCounters(PlayerState &p) {
    // 保险 +62（01 §3.2 第 6/10 步）：不论是否在院/狱中，每个自己的回合都处理。
    // 0x80 = 到期标记，本回合清零；否则减 1，减到 0 置 0x80（到期当天仍算有保险）。
    if (p.insuranceDays & 0x80) p.insuranceDays = 0;
    else if (p.insuranceDays > 0) { --p.insuranceDays; if (p.insuranceDays == 0) p.insuranceDays = 0x80; }
    // 消失 +51（01 §3.2 第 2 步 / fcn_0040d4e5）：位 7 到期待重现 → 播重现 FLC 并清零；
    // 否则减 1，低 6 位归零时置位 7（低 6 位 = 天数，位 6 = 外星人标记）。
    if (p.transitDays != 0) {
        if (p.transitDays & 0x80) {
            queueFxAnim((p.transitDays & 0x40) ? 533 : 558, (p.transitDays & 0x40) ? 84 : 96, 0, 40);
            p.transitDays = 0;
        } else {
            int v = p.transitDays - 1;
            if ((v & 0x3f) == 0) v |= 0x80;
            p.transitDays = v;
        }
    }
    // 医院/监狱：0x80 表示本回合出院/出狱（先走门口格，字节保留到走出门口格）；>0 表示本回合跳过。
    if (p.hospitalDays == 0x80 || p.prisonDays == 0x80 || p.hotelDays == 0x80) return true;
    if (p.hospitalDays > 0) { --p.hospitalDays; if (p.hospitalDays == 0) p.hospitalDays = 0x80; }
    if (p.prisonDays > 0) { --p.prisonDays; if (p.prisonDays == 0) p.prisonDays = 0x80; }
    // 旅馆住宿（02 §4.3 后续 / 01 §3.2）：与住院/坐牢一样每回合减 1，减到 0 置 0x80（0x80 下回合走出）；
    // 本回合仍住宿则跳过行动。
    if (p.hotelDays > 0) { --p.hotelDays; if (p.hotelDays == 0) p.hotelDays = 0x80; }
    if (p.hotelDays > 0 || p.hospitalDays > 0 || p.prisonDays > 0 || p.transitDays > 0) return false;
    auto tick = [](int &v) {
        if (v & 0x80) v = 0;
        else if (v > 0) {
            --v;
            if (v == 0) v = 0x80;
        }
    };
    tick(p.sleepDays);
    tick(p.sleepwalkDays);
    tick(p.turtleDays);
    tick(p.allyDays);
    if (p.ally && (p.allyDays == 0x80 || p.allyDays == 0)) {
        int other = p.ally - 1;
        p.ally = 0;
        p.allyDays = 0;
        if (other >= 0 && other < (int)m_players.size()) {
            m_players[(size_t)other].ally = 0;
            m_players[(size_t)other].allyDays = 0;
        }
    }
    return false;
}

void Game::receiveCard(int pi, int id) {
    if (pi < 0 || pi >= (int)m_players.size() || id < 1 || id > 30) return;
    if (m_cardPool[id] <= 0) return; // 原版不检查库存，池空时随机函数也不会选到
    PlayerState &p = m_players[(size_t)pi];
    int slot = -1;
    for (int s = 0; s < 15; ++s)
        if (p.cards[s] == 0) { slot = s; break; }
    if (slot < 0) {
        // 原版 _rich4_receive_card：满 15 张时先丢最便宜的一张（consume 回池），再放入新卡。
        int cheap = -1;
        for (int s = 0; s < 15; ++s)
            if (cheap < 0 || kCardPrices[p.cards[s]] < kCardPrices[p.cards[cheap]]) cheap = s;
        if (cheap < 0) return;
        consumeCard(pi, p.cards[cheap]);
        slot = -1;
        for (int s = 0; s < 15; ++s)
            if (p.cards[s] == 0) { slot = s; break; }
        if (slot < 0) return;
    }
    p.cards[slot] = id;
    --m_cardPool[id];
}

void Game::consumeCard(int pi, int id) {
    if (pi < 0 || pi >= (int)m_players.size() || id < 1 || id > 30) return;
    PlayerState &p = m_players[(size_t)pi];
    for (int s = 0; s < 15; ++s) {
        if (p.cards[s] == id) {
            for (int k = s; k < 14; ++k) p.cards[k] = p.cards[k + 1];
            p.cards[14] = 0;
            ++m_cardPool[id];
            return;
        }
    }
}

long long Game::sellAllCards(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return 0;
    PlayerState &p = m_players[(size_t)pi];
    long long gain = 0;
    for (int s = 0; s < 15; ++s) {
        const int id = p.cards[s];
        if (id < 1 || id > 30) {
            p.cards[s] = 0;
            continue;
        }
        // 原版 _rich4_player_sell_all_the_card：卡片回池并累加 cardPrice，不移动其它槽位。
        ++m_cardPool[id];
        gain += cardPrice(id);
        p.cards[s] = 0;
    }
    return gain;
}

int Game::cardCount(int pi) const {
    if (pi < 0 || pi >= (int)m_players.size()) return 0;
    int c = 0;
    for (int s = 0; s < 15; ++s)
        if (m_players[(size_t)pi].cards[s]) ++c;
    return c;
}

bool Game::hasCard(int pi, int id) const {
    if (pi < 0 || pi >= (int)m_players.size()) return false;
    for (int s = 0; s < 15; ++s)
        if (m_players[(size_t)pi].cards[s] == id) return true;
    return false;
}

// ---- 被动卡（免罪 21 / 嫁祸 19 / 免费 20）：规则依据 docs/rules/04-cards.md §2.6 ----
bool Game::tryUseMianZui(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return false;
    if (!hasCard(pi, 21)) return false;
    consumeCard(pi, 21);
    // M2.50：原版 _rich4_try_use_card_mianzuika：宣告框(21) → 消耗 → 持卡者反应(say 卡21 mode0)
    pushPassiveAnnounce(21, std::string(kCharacterNames[m_players[(size_t)pi].character]) + "\n\n免罪卡生效！");
    cardReaction(pi, 21, 0, 0);
    return true;
}

bool Game::tryMianFei(int pi, int payee, int fee) {
    if (pi < 0 || pi >= (int)m_players.size() || fee <= 0) return false;
    if (!hasCard(pi, 20)) return false;
    const PlayerState &q = m_players[(size_t)pi];
    const bool use = fee > q.cash || (long long)(nextRandom() % 3000 + 3000) * m_priceIndex < fee;
    if (!use) return false;
    consumeCard(pi, 20);
    // M2.50：原版 _rich4_try_use_card_mianfeika：宣告框(20, "使用免費卡") → 消耗
    // → 持卡者 say(卡20 mode0) → 收款者 say(卡20 mode1，face1。payee=-1 跳过)
    pushPassiveAnnounce(20, "使用免費卡");
    cardReaction(pi, 20, 0, 0);
    if (payee >= 0) cardReaction(payee, 20, 2, 1);
    return true;
}

int Game::tryJiaHuo(int pi, int mode, int amount) {
    if (pi < 0 || pi >= (int)m_players.size()) return -1;
    if (!hasCard(pi, 19)) return -1;
    const PlayerState &q = m_players[(size_t)pi];
    bool use = false;
    if (mode == 0) use = true;
    else if (mode == 1) use = amount > q.cash || (long long)(nextRandom() % 4000 + 4000) * m_priceIndex < amount;
    else if (mode == 2) use = (long long)q.cash * 20 / 100 > 4000LL * m_priceIndex;
    if (!use) return -1;
    std::vector<int> cand;
    for (int j = 0; j < (int)m_players.size(); ++j)
        if (j != pi && m_players[(size_t)j].active) cand.push_back(j);
    if (cand.empty()) return -1;
    // 电脑目标：敌意严格最高且 >0（平手取编号小者）；全为 0 时从仍在游戏且不在饭店/牢/院的玩家里随机。
    int nb = -1;
    int best = 0;
    for (int j : cand) {
        int h = (int)q.hostility[(size_t)j];
        if (h > best) { best = h; nb = j; }
    }
    if (nb < 0) {
        std::vector<int> pool;
        for (int j : cand) {
            const PlayerState &o = m_players[(size_t)j];
            if (o.active && o.hotelDays == 0 && o.hospitalDays == 0 && o.prisonDays == 0 && o.transitDays == 0)
                pool.push_back(j);
        }
        if (pool.empty()) return -1;
        nb = pool[(size_t)(nextRandom() % (int)pool.size())];
    }
    consumeCard(pi, 19);
    // M2.50：原版嫁禍卡 AI 分支：宣告框(19,"X\n\n嫁禍卡生效！") → 普通消息「嫁禍給Y！」1.5s
    // → 消耗 → 持卡者 say(卡19 mode0) + 目标 say(卡19 mode2)
    pushPassiveAnnounce(19, std::string(kCharacterNames[q.character]) + "\n\n嫁禍卡生效！");
    pushPassiveAnnounce(0, "嫁禍給" + std::string(kCharacterNames[m_players[(size_t)nb].character]) + "！");
    cardReaction(pi, 19, 0, 0);
    cardReaction(nb, 19, 2, 2);
    return nb;
}

int Game::penaltyBearer(int target, int mode) {
    if (target < 0 || target >= (int)m_players.size()) return -1;
    if (tryUseMianZui(target)) return -1;
    int nb = tryJiaHuo(target, mode, 0);
    return nb >= 0 ? nb : target;
}

// ---------- 人类被动卡询问挂起流程（M0.51；规则 04-cards §2.6） ----------

void Game::beginPassiveFree(int site, int idx, int owner, int fee, int stayDays, const std::string &text) {
    m_pendActive = true;
    m_pendSite = site;
    m_pendIdx = idx;
    m_pendOwner = owner;
    m_pendFee = fee;
    m_pendStayDays = stayDays;
    m_pendMode = 1;
    m_pendCandidates.clear();
    m_askKind = AskKind::PassiveFree;
    m_askText = text;
    m_phase = Phase::Ask;
}

bool Game::beginJiaHuoPrompt(int site, int idx, int owner, int fee, int stayDays, int mode) {
    int payer = m_current;
    std::vector<int> cand;
    for (int j = 0; j < (int)m_players.size(); ++j)
        if (j != payer && m_players[(size_t)j].active) cand.push_back(j);
    if (cand.empty()) return false;
    m_pendActive = true;
    m_pendSite = site;
    m_pendIdx = idx;
    m_pendOwner = owner;
    m_pendFee = fee;
    m_pendStayDays = stayDays;
    m_pendMode = mode;
    m_pendCandidates = cand;
    m_phase = Phase::Ask;
    // M2.50：原版人类嫁禍卡先显示卡片宣告（19, "X\n\n嫁禍卡生效！"），再询问/选择对象
    pushPassiveAnnounce(19, std::string(kCharacterNames[m_players[(size_t)payer].character]) + "\n\n嫁禍卡生效！");
    if (cand.size() == 1) {
        m_askKind = AskKind::PassiveJiaHuo;
        m_askText = "是否嫁禍給" +
                    std::string(kCharacterNames[m_players[(size_t)cand[0]].character]);
        m_askText += "？";
    } else {
        m_askKind = AskKind::PassiveJiaHuoPick;
        m_askText = "請選擇嫁禍對象...";
    }
    return true;
}

void Game::answerPassiveFree(bool yes) {
    int payer = m_current;
    if (yes) {
        consumeCard(payer, 20);
        // M2.50：原版人类免費卡：宣告框(20,"使用免費卡") → 消耗 → 持卡者 say(卡20 mode0)
        // → 收款者 say(卡20 mode1，face1)
        pushPassiveAnnounce(20, "使用免費卡");
        cardReaction(payer, 20, 0, 0);
        if (m_pendOwner >= 0) cardReaction(m_pendOwner, 20, 2, 1);
        if (m_pendSite == 1) {
            Land &l = m_lands[(size_t)m_pendIdx];
            l.lastToll = 0;
        } else {
            Facility &f = m_facilities[(size_t)m_pendIdx];
            f.lastFee = 0;
        }
        finishPassivePrompt();
        return;
    }
    if (hasCard(payer, 19) &&
        beginJiaHuoPrompt(m_pendSite, m_pendIdx, m_pendOwner, m_pendFee, m_pendStayDays, m_pendMode))
        return;
    passivePaySite(payer);
}

bool Game::chooseJiaHuoTarget(int k) {
    if (!m_pendActive) return false;
    if (m_askKind != AskKind::PassiveJiaHuo && m_askKind != AskKind::PassiveJiaHuoPick) return false;
    int payer = m_current;
    int nb = (k >= 0 && k < (int)m_pendCandidates.size()) ? m_pendCandidates[(size_t)k] : -1;
    if (nb < 0) {
        passivePaySite(payer);
        return true;
    }
    consumeCard(payer, 19);
    // M2.50：原版嫁祸人类选目标后：消耗 → 持卡者 say(卡19 mode0) + 目标 say(卡19 mode2)
    // （宣告已在 beginJiaHuoPrompt 显示）
    cardReaction(payer, 19, 0, 0);
    cardReaction(nb, 19, 2, 2);
    passivePaySite(nb);
    return true;
}

void Game::passivePaySite(int payer) {
    int site = m_pendSite, idx = m_pendIdx, owner = m_pendOwner, fee = m_pendFee, days = m_pendStayDays;
    m_pendActive = false;
    if (site == 1) payLandToll(idx, owner, fee, payer);
    else if (site == 2) payFacilityFee(idx, owner, fee, days, payer);
    finishPassivePrompt();
}

void Game::finishPassivePrompt() {
    m_pendActive = false;
    m_pendCandidates.clear();
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
    if (m_current >= 0 && m_current < (int)m_players.size()) {
        PlayerState &p = m_players[(size_t)m_current];
        if (p.active) applyLandingGodOnce(p);
    }
}

void Game::startBirthdayAsk() {
    // 生日卡（06 §3.1 entry 5 / fortune fcn_0044c3b7）：给卡者列表在收第一张前就已固定，
    // 逐个向仍持卡的给卡者收一张；人类弹出选卡列表（不可取消）。
    while (m_birthGiverPos < m_birthGivers.size()) {
        int giver = m_birthGivers[m_birthGiverPos];
        m_birthHand.clear();
        if (giver >= 0 && giver < (int)m_players.size() && m_players[(size_t)giver].active) {
            const PlayerState &q = m_players[(size_t)giver];
            for (int s = 0; s < 15; ++s)
                if (q.cards[s] != 0) m_birthHand.push_back(q.cards[s]);
        }
        if (!m_birthHand.empty()) break;
        ++m_birthGiverPos;
    }
    if (m_birthGiverPos >= m_birthGivers.size()) {
        finishBirthdayAsk();
        return;
    }
    int giver = m_birthGivers[m_birthGiverPos];
    m_askKind = AskKind::BirthdayCard;
    m_askText = "向" + std::string(kCharacterNames[m_players[(size_t)giver].character]) + "收一張卡片";
    m_phase = Phase::Ask;
    m_phaseLeft = 0;
    m_timer = 0;
}

void Game::finishBirthdayAsk() {
    m_birthGivers.clear();
    m_birthHand.clear();
    m_birthGiverPos = 0;
    int got = m_birthGot;
    m_birthGot = 0;
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
    if (got > 0) {
        // M2.60：原版 rich4_fortune.asm fcn_0044c3b7 只播一次 event[0|1] 角色台词（face 0），
        // 没有「生日快樂 收到 N 張卡」消息气泡。
        eventReactionLine(m_current, 0, nextRandom() & 1); // event[0|1] face 0
    }
    if (m_current >= 0 && m_current < (int)m_players.size()) {
        PlayerState &p = m_players[(size_t)m_current];
        if (p.active) applyLandingGodOnce(p);
    }
}

void Game::chooseBirthdayCard(int k) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BirthdayCard) return;
    if (m_birthGiverPos >= m_birthGivers.size()) return;
    int giver = m_birthGivers[m_birthGiverPos];
    if (m_birthHand.empty() || giver < 0 || giver >= (int)m_players.size()) {
        startBirthdayAsk();
        return;
    }
    if (k < 0 || k >= (int)m_birthHand.size()) k = 0;
    int id = m_birthHand[(size_t)k];
    consumeCard(giver, id);
    receiveCard(m_current, id);
    ++m_birthGot;
    ++m_birthGiverPos;
    startBirthdayAsk();
}

void Game::cancelBirthdayCard() {
    // M2.47：原版 rich4_fortune.asm 收卡循环中 fcn_0044192a 返回 0 时跳过当前给卡者继续下一位。
    if (m_phase != Phase::Ask || m_askKind != AskKind::BirthdayCard) return;
    if (m_birthGiverPos >= m_birthGivers.size()) return;
    ++m_birthGiverPos;
    startBirthdayAsk();
}

// M0.87 搶奪卡人类窗口（04-cards.md §3.13 / fcn_0044192a）
void Game::cancelStealPick() {
    if (m_phase != Phase::Ask || m_askKind != AskKind::StealPick) return;
    m_stealTarget = -1;
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Idle;
    m_phaseLeft = 0;
    m_timer = 0;
}

void Game::chooseStealCard(int slot) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::StealPick) return;
    int t = m_stealTarget;
    if (t < 0 || t >= (int)m_players.size() || slot < 0 || slot >= 15) return;
    int id = m_players[(size_t)t].cards[(size_t)slot];
    if (id < 1 || id > 30) return;
    consumeCard(t, id);
    receiveCard(m_current, id); // 满手时按 receiveCard 规则丢弃最便宜卡（04 §2.1）
    updateHostility(t, m_current, (long long)kCardPrices[id] * m_priceIndex);
    consumeCard(m_current, 13); // 原版最后才消耗搶奪卡；若自己满手丢掉了它，则原版静默无事
    cardReaction(t, 13, 2, 1);
    m_stealTarget = -1;
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Idle;
    m_phaseLeft = 0;
    m_timer = 0;
}

void Game::chooseStealTool(int toolId) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::StealPick) return;
    int t = m_stealTarget;
    if (t < 0 || t >= (int)m_players.size() || toolId < 1 || toolId > 13) return;
    if (m_players[(size_t)t].tools[toolId] <= 0) return;
    consumeTool(t, toolId, true); // 对方道具 −1（≤8 回供应池）
    receiveTool(m_current, toolId); // 自己 receive_tool（每种上限 9）
    updateHostility(t, m_current, (long long)kCardPrices[toolId] * m_priceIndex); // 原版：用返回值查卡片价格表
    consumeCard(m_current, 13);
    cardReaction(t, 13, 2, 1);
    m_stealTarget = -1;
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Idle;
    m_phaseLeft = 0;
    m_timer = 0;
}

// 投降（认输）与死神召唤（M2.36，01 §8.2 / 06 §5.3 / 11 §3.5 / rich4_player_surrender）
bool Game::surrenderCurrent() {
    if (m_gameOver) return false;
    if (m_current < 0 || m_current >= (int)m_players.size()) return false;
    if (m_phase == Phase::Ask || m_phase == Phase::PickTarget || m_phase == Phase::ToolMove) return false;
    PlayerState &p = m_players[(size_t)m_current];
    if (!p.active || p.ai) return false;
    int humans = 0;
    for (const auto &q : m_players)
        if (q.active && !q.ai) ++humans;
    std::vector<int> targets;
    for (int i = 0; i < (int)m_players.size(); ++i) {
        if (i == m_current) continue;
        if (m_players[(size_t)i].active) targets.push_back(i);
    }
    if (humans > 1 && targets.size() > 1) {
        m_surrenderPlayer = m_current;
        m_surrenderStage = 1; // M2.36：开场自动台词 #0042
        m_deathTargets = targets;
        m_deathTarget = -1;
        m_askKind = AskKind::SurrenderDeathGod;
        m_phase = Phase::Ask;
        m_askText.clear();
        m_pickTool = 0;
        m_pickCard = 0;
        enqueueVoice(42); // 你想召喚死神，為你復仇嗎？
        return true;
    }
    bankrupt(m_current);
    if (!m_gameOver) endTurn();
    return true;
}

// M2.36：原版 _rich4_call_god_of_death_callback 计时器状态推进
// （rich4_magic_house.asm loc_004331dd / loc_00433206 / loc_0043328b）
void Game::advanceDeathGodDialog() {
    if (m_phase != Phase::Ask || m_askKind != AskKind::SurrenderDeathGod) return;
    if (m_surrenderStage == 1) {
        m_surrenderStage = 2; // #0043「你要死神附身在誰身上？」
        enqueueVoice(43);
    } else if (m_surrenderStage == 2) {
        m_surrenderStage = 3; // 目标头像选择（只接受鼠标）
    } else if (m_surrenderStage == 4) {
        m_surrenderStage = 5; // #0041 结束 → 施法 FLC#20 + Effect#59
    }
}

void Game::chooseDeathTarget(int pi) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::SurrenderDeathGod || m_surrenderStage != 3) return;
    if (pi < 0 || pi >= (int)m_players.size()) return;
    if (std::find(m_deathTargets.begin(), m_deathTargets.end(), pi) == m_deathTargets.end()) return;
    m_deathTarget = pi;
    m_surrenderStage = 4; // M2.36：原版 state5 显示 #0041「天靈靈地靈靈～」并等待语音
    enqueueVoice(41);
}

void Game::surrenderDeathDecline() {
    if (m_askKind != AskKind::SurrenderDeathGod) return;
    int who = m_surrenderPlayer;
    m_surrenderStage = 0;
    m_askKind = AskKind::None;
    m_deathTargets.clear();
    m_deathTarget = -1;
    m_surrenderPlayer = -1;
    m_phase = Phase::Idle;
    if (who >= 0 && who < (int)m_players.size()) bankrupt(who);
    if (!m_gameOver) endTurn();
}

void Game::finishDeathGodCast() {
    if (m_phase != Phase::Ask || m_askKind != AskKind::SurrenderDeathGod || m_surrenderStage != 5) return;
    int target = m_deathTarget;
    int who = m_surrenderPlayer;
    m_surrenderStage = 0;
    m_askKind = AskKind::None;
    m_deathTargets.clear();
    m_deathTarget = -1;
    m_surrenderPlayer = -1;
    m_phase = Phase::Idle;
    if (target >= 0 && target < (int)m_players.size() && m_players[(size_t)target].active)
        attachGod(target, 15); // 死神直接附身（不经过落地/地图轮换）
    if (who >= 0 && who < (int)m_players.size()) bankrupt(who);
    if (!m_gameOver) endTurn();
}

void Game::eventReactionLine(int pi, int face, int idx) {
    if (pi < 0 || pi >= (int)m_players.size() || idx < 0 || idx >= kEventLineCount) return;
    int ch = m_players[(size_t)pi].character;
    if (ch < 0 || ch >= kLineChars) return;
    const char *txt = kEventLines[ch][idx];
    if (txt) sayReaction(pi, face, kEventVoice[ch][idx], txt, 1000.0);
}

void Game::toolReactionLine(int pi, int face, int idx) {
    if (pi < 0 || pi >= (int)m_players.size() || idx < 0 || idx >= kToolLineCount) return;
    int ch = m_players[(size_t)pi].character;
    if (ch < 0 || ch >= kLineChars) return;
    const char *txt = kToolLines[ch][idx];
    if (txt) sayReaction(pi, face, kToolVoice[ch][idx], txt, 1000.0);
}

// 原版 fcn_0044f230（rich4_player_say.asm）：按价格档位选 event[0/1/2]，face 0。
void Game::gainReactionLine(int pi, int price) {
    if (pi < 0 || pi >= (int)m_players.size() || price <= 0) return;
    if (price > 100) eventReactionLine(pi, 0, 0);
    else if (price > 50) eventReactionLine(pi, 0, nextRandom() & 1);
    else eventReactionLine(pi, 0, 2);
}

void Game::payMoneyReactions(int payer, int owner, int amount) {
    // 原版 fcn_0044f4ed / fcn_0044f42d / fcn_0044f354（15-reactions §3.3）
    // 付钱人：若收款人正是 mostHostile(payer) 且金额>=5000*PI 且 rand&1 → event[18] face1；
    //         否则按金额分级 face2：>=9000PI→[9]，>=5000PI→[9]|[10]，>0→[11]
    if (payer >= 0 && payer < (int)m_players.size()) {
        bool said = false;
        if (owner >= 0 && owner < (int)m_players.size() && amount >= 5000 * m_priceIndex &&
            (nextRandom() & 1) && mostHostile(payer) == owner) {
            eventReactionLine(payer, 1, 18);
            said = true;
        }
        if (!said) {
            if (amount >= 9000 * m_priceIndex) eventReactionLine(payer, 2, 9);
            else if (amount >= 5000 * m_priceIndex) eventReactionLine(payer, 2, 9 + (nextRandom() & 1));
            else if (amount > 0) eventReactionLine(payer, 2, 11);
        }
    }
    // 收款人 face3：>=9000PI→[6]，>=5000PI→[6]|[7]，>=2000PI→[8]
    if (owner >= 0 && owner < (int)m_players.size() && owner != payer) {
        if (amount >= 9000 * m_priceIndex) eventReactionLine(owner, 3, 6);
        else if (amount >= 5000 * m_priceIndex) eventReactionLine(owner, 3, 6 + (nextRandom() & 1));
        else if (amount >= 2000 * m_priceIndex) eventReactionLine(owner, 3, 8);
    }
}

void Game::companyFeeReaction(int pi, int amount) {
    // 原版 fcn_0044f42d：企业收费只由付款人播报，金额>=9000PI→[9]，
    // >=5000PI→[9]|[10]，>0→[11]，表情均为 2。
    if (pi < 0 || pi >= (int)m_players.size() || amount <= 0) return;
    if (amount >= 9000 * m_priceIndex) eventReactionLine(pi, 2, 9);
    else if (amount >= 5000 * m_priceIndex) eventReactionLine(pi, 2, 9 + (nextRandom() & 1));
    else eventReactionLine(pi, 2, 11);
}

void Game::admitReactionLine(int pi, int days) {
    // fcn_0044f2c2：天数<=3 → event[5]；4..6 → event[3|4]；>6 → event[3]；表情 2
    if (days <= 0) return;
    if (days <= 3) eventReactionLine(pi, 2, 5);
    else if (days <= 6) eventReactionLine(pi, 2, 3 + (nextRandom() & 1));
    else eventReactionLine(pi, 2, 3);
}

void Game::avoidReactionLine(int pi, int amount) {
    // fcn_0044f567：厄运被化解（幸免）时按金额分级，表情 3：
    // >=9000PI → event[12]；>=5000PI → event[12]|[13]；>0 → event[14]
    if (pi < 0 || pi >= (int)m_players.size() || amount <= 0) return;
    if (amount >= 9000 * m_priceIndex) eventReactionLine(pi, 3, 12);
    else if (amount >= 5000 * m_priceIndex) eventReactionLine(pi, 3, 12 + (nextRandom() & 1));
    else eventReactionLine(pi, 3, 14);
}

void Game::sameStreetReactionLine(int pi, int landIdx, bool upgrading) {
    // 原版 fcn_0044f627（15-reactions §3.1 / 11 §2）：当前玩家在 land.name 这个地段
    // 拥有的地皮数 >= 3 时：买地 → event[16]（表情 0）；加盖（未达 5 级）→
    // 33% 概率 event[17]（表情 0）。满 5 级时原版直接说 event[15] 且不调用本函数。
    if (pi < 0 || pi >= (int)m_players.size()) return;
    if (landIdx < 1 || landIdx >= (int)m_lands.size()) return;
    const Land &land = m_lands[(size_t)landIdx];
    int own = 0;
    for (const auto &l : m_lands)
        if (l.owner == pi + 1 && std::strcmp(l.name, land.name) == 0) ++own;
    if (own < 3) return;
    if (!upgrading) {
        eventReactionLine(pi, 0, 16);
        return;
    }
    if (nextRandom() % 3 == 0) eventReactionLine(pi, 0, 17);
}

void Game::pushNotice(const std::string &msg, double seconds) {
    m_noticeQueue.emplace_back(msg, seconds);
}

bool Game::ownerFeeExempts(int owner, unsigned char tmpState, const std::string &feeName) {
    // 02 §3.4：地主是否免收停车费（原版顺序：查封→与付款人同盟→地主死神→住宿→消失→坐牢→住院→冬眠→梦游）
    if (owner < 0 || owner >= (int)m_players.size()) return true;
    const PlayerState &ow = m_players[(size_t)owner];
    const std::string oname = kCharacterNames[ow.character];
    std::string reason;
    if ((tmpState & 0xF0) && (tmpState & 0x0F)) reason = "房屋查封中\n\n免收" + feeName + "！";
    else if (ow.ally != 0 && ow.ally == m_current + 1) reason = "與" + oname + "同盟中\n\n免收" + feeName + "！";
    else if (ow.godId == 15) reason = "死神顯靈\n\n免收" + feeName + "！";
    else if (ow.hotelDays > 0) reason = oname + "住宿中\n\n免收" + feeName + "！";
    else if (ow.transitDays > 0) reason = oname + "消失中\n\n免收" + feeName + "！";
    else if (ow.prisonDays > 0) reason = oname + "坐牢中\n\n免收" + feeName + "！";
    else if (ow.hospitalDays > 0) reason = oname + "住院中\n\n免收" + feeName + "！";
    else if (ow.sleepDays != 0) reason = oname + "冬眠中\n\n免收" + feeName + "！";
    else if (ow.sleepwalkDays != 0) reason = oname + "夢遊中\n\n免收" + feeName + "！";
    if (reason.empty()) return false;
    pushPassiveAnnounce(0, reason, 1500); // 原版 fcn_00440cac 1500ms 消息框
    eventReactionLine(m_current, 3, 13);
    return true;
}

long long Game::godModifyFee(int payer, long long amount, const std::string &feeName, long long *originalOut) {
    // 06 §3.3 / §5.5：小財神减半（向下取整）、大財神免付、小窮神加付 50%、大窮神加倍；其余神明不影响
    const long long orig = amount;
    if (originalOut) *originalOut = orig;
    if (payer < 0 || payer >= (int)m_players.size()) return amount;
    const int gid = m_players[(size_t)payer].godId;
    std::string msg;
    if (gid == 1) {
        amount = orig >> 1;
        msg = "小財神顯靈\n\n" + feeName + "減免一半！";
    } else if (gid == 2) {
        amount = 0;
        msg = "大財神顯靈\n\n免付" + feeName + "！";
    } else if (gid == 5) {
        amount = orig + (orig >> 1);
        msg = "小窮神顯靈\n\n" + feeName + "加付50％！";
    } else if (gid == 6) {
        amount = orig * 2;
        msg = "大窮神顯靈\n\n加倍付" + feeName + "！";
    }
    if (amount != orig) pushPassiveAnnounce(0, msg, 1500); // fcn_0041d709 → fcn_00440cac 1500ms
    if (amount == 0) {
        avoidReactionLine(payer, (int)orig);
        return 0;
    }
    return amount;
}

int Game::deathPaySubstitute(int exclude, const std::string &feeName) {
    // 06 §5.2 / 02 §3.7：付款人之外第一个附身死神（15）或大財神（14）的存活玩家代付
    for (int j = 0; j < (int)m_players.size(); ++j) {
        if (j == exclude) continue;
        const PlayerState &q = m_players[(size_t)j];
        if (!q.active || q.bankrupt) continue;
        if (q.godId == 14 || q.godId == 15) {
            pushPassiveAnnounce(0, "死神顯靈\n\n由" + std::string(kCharacterNames[q.character]) + "賠償" + feeName, 1500);
            return j;
        }
    }
    return -1;
}

void Game::payLandToll(int idx, int owner, int toll, int payer) {
    Land &l = m_lands[(size_t)idx];
    if (payer < 0 || payer >= (int)m_players.size()) return;
    if (payer == owner) return;
    const PlayerState &ow = m_players[(size_t)owner];
    if (ow.ally != 0 && ow.ally == payer + 1) return;
    int dp = deathPaySubstitute(payer, "過路費");
    if (dp >= 0) payer = dp;
    if (payer == owner) return;
    const PlayerState &nw = m_players[(size_t)owner];
    if (nw.ally != 0 && nw.ally == payer + 1) return;
    // 同盟分成（02 §3.6）：同段/连锁店的同盟地主按 allyPart/total 比例分得过路费
    long long totalPart = 0, allyPart = 0;
    if (l.isChain) {
        int cntOwn = 0, cntAlly = 0;
        for (const auto &o : m_lands) {
            if (!o.isChain) continue;
            if (o.owner == l.owner) ++cntOwn;
            else if (nw.ally != 0 && o.owner == nw.ally) ++cntAlly;
        }
        totalPart = 2000LL * (cntOwn + cntAlly) * m_priceIndex;
        allyPart = 2000LL * cntAlly * m_priceIndex;
    } else {
        for (const auto &o : m_lands) {
            if (o.isChain || std::strcmp(o.name, l.name) != 0) continue;
            long long t = (long long)o.toll[std::clamp((int)o.level, 0, 5)] * m_priceIndex;
            if (o.owner == l.owner) totalPart += t;
            else if (nw.ally != 0 && o.owner == nw.ally) {
                totalPart += t;
                allyPart += t;
            }
        }
    }
    l.lastToll = (uint32_t)toll;
    startSameStreetFlash(idx);
    int allyShare = 0;
    if (allyPart > 0 && totalPart > 0 && nw.ally != 0 && nw.ally - 1 < (int)m_players.size())
        allyShare = (int)((long long)toll * allyPart / totalPart);
    if (m_landFlashActive) {
        // 2026-12-31 用户反馈：同街区联动先完整闪烁，再结算过路费/台词。
        m_tollPending = true;
        m_tollPayer = payer;
        m_tollOwner = owner;
        m_tollAlly = allyShare > 0 ? nw.ally - 1 : -1;
        m_tollAllyShare = allyShare;
        m_tollAmount = toll;
        return;
    }
    if (allyShare > 0) {
        transfer(payer, owner, toll - allyShare, 0);
        transfer(payer, nw.ally - 1, allyShare, 0);
    } else {
        transfer(payer, owner, toll, 0);
    }
    payMoneyReactions(payer, owner, toll);
}

void Game::tickLandFlash(double dt) {
    if (!m_landFlashActive) return;
    m_landFlashTimer -= dt;
    if (m_landFlashTimer > 0.0) return;
    m_landFlashActive = false;
    m_flashLands.clear();
    if (!m_tollPending) return;
    const int payer = m_tollPayer, owner = m_tollOwner, ally = m_tollAlly, allyShare = m_tollAllyShare;
    const int amount = (int)m_tollAmount;
    m_tollPending = false;
    m_godExtraPending = false;
    m_godExtraPi = -1;
    m_godExtraDelay = 0.0;
    m_tollPayer = m_tollOwner = m_tollAlly = -1;
    m_tollAllyShare = 0;
    m_tollAmount = 0;
    if (payer < 0 || owner < 0 || payer == owner) return;
    if (ally >= 0 && allyShare > 0 && ally != owner) {
        transfer(payer, owner, amount - allyShare, 0);
        transfer(payer, ally, allyShare, 0);
    } else {
        transfer(payer, owner, amount, 0);
    }
    payMoneyReactions(payer, owner, amount);
}

void Game::startSameStreetFlash(int idx) {
    if (idx < 1 || idx >= (int)m_lands.size()) return;
    const Land &base = m_lands[(size_t)idx];
    std::vector<int> ids;
    for (int i = 1; i < (int)m_lands.size(); ++i) {
        const Land &l = m_lands[(size_t)i];
        if (l.isChain != base.isChain) continue;
        if (!base.isChain && std::strcmp(l.name, base.name) != 0) continue;
        if (l.owner != base.owner) continue;
        ids.push_back(i);
    }
    if (ids.size() <= 1) return;
    m_flashLands = std::move(ids);
    m_landFlashActive = true;
    m_landFlashTimer = 1.2;
    m_log.push_back("[flash] street lands=" + std::to_string(m_flashLands.size()));
}

void Game::startLandFlashOne(int idx) {
    if (idx < 1 || idx >= (int)m_lands.size()) return;
    m_flashLands.assign(1, idx);
    m_landFlashActive = true;
    m_landFlashTimer = 1.2;
    m_log.push_back("[fate-flash] land=" + std::to_string(idx));
}

void Game::payFacilityFee(int idx, int owner, int fee, int stayDays, int payer) {
    Facility &f = m_facilities[(size_t)idx];
    if (payer < 0 || payer >= (int)m_players.size()) return;
    if (payer == owner) return;
    const PlayerState &ow0 = m_players[(size_t)owner];
    if (ow0.ally != 0 && ow0.ally == payer + 1) return;
    const std::string feeName = f.type == 1 ? "住宿費" : (f.type == 2 ? "購物費" : "加油費");
    int dp = deathPaySubstitute(payer, feeName);
    if (dp >= 0) payer = dp;
    if (payer == owner) return;
    const PlayerState &ow1 = m_players[(size_t)owner];
    if (ow1.ally != 0 && ow1.ally == payer + 1) return;
    transfer(payer, owner, fee, 0);
    f.lastFee = (uint32_t)fee;
    if (f.type == 1) {
        // 02 §4.3 旅馆住宿后续（pays the fee AND moves to the facility)
        PlayerState &pp2 = m_players[(size_t)payer];
        if (pp2.active && !m_gameOver) {
            updateHostility(payer, owner, 20LL * stayDays * m_priceIndex);
            pp2.hotelDays = 0;
            pp2.hospitalDays = 0;
            pp2.prisonDays = 0;
            pp2.transitDays = 0;
            pp2.hotelDays = stayDays - 1;
            if (pp2.hotelDays == 0) pp2.hotelDays = 0x80;
            pp2.monthBadDays += stayDays;
            insuranceClaim(payer, stayDays * 2000 * m_priceIndex);
            pp2.x = f.x;
            pp2.y = f.y;
            pp2.spriteSlot = pp2.vehicle * 3;
            pp2.animFrame = 0;
        }
    }
    payMoneyReactions(payer, owner, fee);
}

void Game::completeFacilityPayment(int idx, int owner, int baseAmount, const std::string &feeName, int stayDays) {
    Facility &f = m_facilities[(size_t)idx];
    std::string fname = big5ToUtf8(f.name);
    long long orig = baseAmount;
    long long amount = godModifyFee(m_current, baseAmount, feeName, &orig);
    if (amount <= 0) return;
    updateHostility(m_current, owner, (int)(amount / 100));
    int payer = m_current;
    const PlayerState &pp = m_players[(size_t)payer];
    const bool bigFee = amount >= 2000LL * m_priceIndex || amount > (long long)pp.cash + pp.deposit;
    // 02 §4.3：旅馆不触发免費卡/嫁禍卡
    if (f.type != 1 && bigFee) {
        if (!pp.ai) {
            if (hasCard(payer, 20)) {
                beginPassiveFree(2, idx, owner, (int)amount, stayDays,
                                 std::string(kCharacterNames[pp.character]) + "\n\n是否使用免費卡？");
                return;
            }
            if (hasCard(payer, 19) && beginJiaHuoPrompt(2, idx, owner, (int)amount, stayDays, 1)) return;
        } else {
            if (tryMianFei(payer, owner, (int)amount)) {
                f.lastFee = 0;
                return;
            }
            int nb = tryJiaHuo(payer, 1, (int)amount);
            if (nb >= 0) payer = nb;
        }
    }
    payFacilityFee(idx, owner, (int)amount, stayDays, payer);
}

int Game::giveRandomCard(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return 0;
    std::vector<int> pool;
    pool.reserve(128);
    for (int id = 1; id <= 30; ++id)
        for (int k = 0; k < m_cardPool[id] && (int)pool.size() < 128; ++k) pool.push_back(id);
    if (pool.empty()) return 0;
    int id = pool[(size_t)(nextRandom() % (int)pool.size())];
    receiveCard(pi, id);
    return id;
}

int Game::giveRandomTool(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return 0;
    int total = 0;
    for (int id = 1; id <= 8; ++id) total += m_toolPool[id];
    if (total <= 0) return 0;
    int r = nextRandom() % total;
    int pick = 0;
    for (int id = 1; id <= 8; ++id) {
        if (r < m_toolPool[id]) { pick = id; break; }
        r -= m_toolPool[id];
    }
    if (pick == 0) return 0;
    receiveTool(pi, pick);
    return pick;
}

void Game::openCardPanel() {
    if (m_gameOver || m_phase != Phase::Idle) return;
    if (m_players.empty() || m_players[(size_t)m_current].ai || !m_players[(size_t)m_current].active) return;
    m_cardPanel = true;
}

void Game::openStockMarket() {
    if (m_gameOver || m_phase != Phase::Idle) return;
    if (m_players.empty()) return;
    const PlayerState &p = m_players[(size_t)m_current];
    if (p.ai || !p.active || m_stocks.empty()) return;
    m_cardPanel = false;
    m_toolPanel = false;
    m_stockOpen = true;
    m_stockTraded = false;
    m_stockSelected = -1;
    m_stockInputMode = 0;
    m_stockInputText.clear();
    m_stockClosedScreen = stockMarketClosed();
    m_stockView = m_stockClosedScreen ? 3 : 0;
}

void Game::closeStockMarket() {
    const bool traded = m_stockTraded;
    m_stockOpen = false;
    m_stockTraded = false;
    m_stockCard = 0;
    m_stockView = 0;
    m_stockSelected = -1;
    m_stockInputMode = 0;
    m_stockInputText.clear();
    m_stockClosedScreen = false;
    if (traded && !m_gameOver) financeRecall();
}

void Game::stockSetView(int v) {
    if (!m_stockOpen || m_stockClosedScreen) return;
    m_stockView = v == 1 ? 1 : 0;
    m_stockSelected = -1;
    m_stockInputMode = 0;
    m_stockInputText.clear();
}

void Game::stockSelectRow(int slot) {
    if (slot >= 0 && slot < 12) m_stockSelected = slot;
    else m_stockSelected = -1;
}

void Game::stockOpenInput(int mode) {
    if (!m_stockOpen || m_stockClosedScreen || m_stockInputMode != 0) return;
    if (m_stockSelected < 0 || m_stockSelected >= 12) return;
    if (mode != 1 && mode != 2) return;
    m_stockInputMode = mode;
    m_stockInputText.clear();
}

void Game::stockInputKey(char k) {
    if (m_stockInputMode == 0) return;
    if (k >= '0' && k <= '9') {
        if (m_stockInputText.size() < 9) m_stockInputText.push_back(k);
    } else if (k == 'b') {
        if (!m_stockInputText.empty()) m_stockInputText.pop_back();
    } else if (k == 'c') {
        m_stockInputText.clear();
    }
}

void Game::stockInputCommit() {
    if (m_stockInputMode == 0 || m_stockSelected < 0 || m_stockSelected >= 12) {
        m_stockInputMode = 0;
        m_stockInputText.clear();
        return;
    }
    int n = m_stockInputText.empty() ? 0 : std::atoi(m_stockInputText.c_str());
    stockCommitQuantity(n);
}

long long Game::stockInputMax() const {
    if (!m_stockOpen || m_stockClosedScreen || m_stockInputMode == 0) return 0;
    if (m_stockSelected < 0 || m_stockSelected >= 12) return 0;
    const Stock &s = m_stocks[(size_t)m_stockSelected];
    if (m_stockInputMode == 1) {
        const int afford = (int)(m_players[(size_t)m_current].deposit / std::max(1.0, s.price));
        long long limit = std::min<long long>(s.turnQuota, std::max(0, afford));
        return std::max(0LL, limit);
    }
    return std::max(0, m_playerStocks[m_current][m_stockSelected].shares);
}

void Game::stockCommitQuantity(int n) {
    if (m_stockInputMode == 0 || m_stockSelected < 0 || m_stockSelected >= 12) {
        m_stockInputMode = 0;
        m_stockInputText.clear();
        return;
    }
    if (n < 0) n = 0;
    int slot = m_stockSelected;
    Stock &s = m_stocks[(size_t)slot];
    if (m_stockInputMode == 1) {
        int limit = std::min(s.turnQuota, (int)(m_players[(size_t)m_current].deposit / s.price));
        if (n > limit) n = limit;
        if (n > 0) {
            buyStock(m_current, slot, n, true);
            pushSfx(40); // 12-audio §2.5：买入数量确定后 Effect#40
        }
    } else {
        int limit = m_playerStocks[m_current][slot].shares;
        if (n > limit) n = limit;
        if (n > 0) {
            sellStock(m_current, slot, n, 1);
            pushSfx(41); // 12-audio §2.5：卖出后 Effect#41
        }
    }
    m_stockInputMode = 0;
    m_stockInputText.clear();
}

void Game::stockInputCancel() {
    m_stockInputMode = 0;
    m_stockInputText.clear();
}

void Game::stockOpenInfo() {
    if (!m_stockOpen || m_stockClosedScreen || m_stockSelected < 0) return;
    m_stockInfoFrom = m_stockView;
    m_stockView = 2;
    m_stockInputMode = 0;
    m_stockInputText.clear();
}

void Game::stockCloseInfo() {
    if (m_stockView != 2) return;
    m_stockView = m_stockInfoFrom;
}

bool Game::openStockForCard(int id) {
    if (id != 24 && id != 25) return false;
    if (m_stocks.empty() || m_players.empty()) return false;
    // M2.68：原版 hongka/heika 的 _rich4_ui_stock_entry 在休市日显示「本日休市」
    // 大盘画面，点击关闭后返回 0，卡片不消耗并回到卡片面板（错误音在关闭后播放）。
    const bool closed = stockMarketClosed();
    m_stockCard = id;
    m_stockOpen = true;
    m_stockTraded = false;
    m_stockView = closed ? 3 : 0;
    m_stockSelected = -1;
    m_stockInputMode = 0;
    m_stockInputText.clear();
    m_stockClosedScreen = closed;
    m_cardPanel = false;
    m_toolPanel = false;
    return true;
}

void Game::stockCardCancel() {
    m_stockCard = 0;
    closeStockMarket();
}

bool Game::stockCardPick(int slot) {
    if (!m_stockOpen || m_stockCard == 0 || slot < 0 || slot >= (int)m_stocks.size()) return false;
    const int id = m_stockCard;
    Stock &s = m_stocks[(size_t)slot];
    if (id == 24) {
        s.forced = (s.forced & 0x0F) | 0x20;
        s.momentum = 10.0;
        s.price = stockAdjustPrice(s.prevClose, 10.0);
    } else {
        const double oldPrice = s.price;
        s.forced = (s.forced & 0xF0) | 0x02;
        s.momentum = -10.0;
        s.price = stockAdjustPrice(s.prevClose, -10.0);
        // 04-cards.md §3.25：对每名持有该股的对手增加敌意 shares×drop/200（跌幅为金额）。
        const double drop = oldPrice - s.price;
        for (int k = 0; k < (int)m_players.size(); ++k) {
            if (k == m_current) continue;
            int sh = m_playerStocks[k][slot].shares;
            if (sh > 0) updateHostility(k, m_current, (long long)(sh * drop / 200.0));
        }
    }
    // 原版 hongka/heika：人类选股成功不另播文字；AI 播 fcn_00440cac("對%s使用%s！", 1500ms)。
    if (m_players[(size_t)m_current].ai)
        pushPassiveAnnounce(0, "對" + s.name + "使用" + kCardNames[id] + "！");
    consumeCard(m_current, id);
    m_stockCard = 0;
    closeStockMarket();
    return true;
}

bool Game::applyCardEffect(int pi, int id) {
    if (pi < 0 || pi >= (int)m_players.size()) return false;
    PlayerState &p = m_players[(size_t)pi];
    const std::string nm = kCharacterNames[p.character];
    switch (id) {
    case 1: { // 均富卡：所有在场玩家现金取平均（只算现金）
        int cnt = 0;
        long long sum = 0;
        for (const auto &q : m_players)
            if (q.active) { sum += q.cash; ++cnt; }
        if (cnt == 0) return false;
        int avg = (int)(sum / cnt);
        for (int i = 0; i < (int)m_players.size(); ++i) {
            PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            if (i != pi && q.cash > avg) updateHostility(i, pi, (long long)(q.cash - avg) / 100);
            q.cash = avg;
        }
        cardReaction(m_current, 1, 0, 3);
        return true;
    }
    case 15: { // 冬眠卡：其他在场且不在饭店/消失/牢/院的玩家冬眠 5 回合
        cardReaction(m_current, 15, 0, 3);
        for (int i = 0; i < (int)m_players.size(); ++i) {
            if (i == pi) continue;
            PlayerState &q = m_players[(size_t)i];
            if (!q.active || q.x == 0) continue;
            if (q.hotelDays > 0 || q.hospitalDays > 0 || q.prisonDays > 0 || q.transitDays > 0) continue;
            q.sleepwalkDays = 0;
            q.sleepDays = 5;
            q.monthBadDays += 5; // 冬眠累计进“本月沉睡类倒楣天数”（09 §7.12）
            updateHostility(i, pi, 150LL * m_priceIndex);
        }
        return true;
    }
    case 3: { // 購地卡：自己脚下的他人地块
        if (!m_map || p.node <= 0 || p.node >= (int)m_map->nodes.size()) return false;
        uint32_t ref = m_map->nodes[(size_t)p.node].typeAndIdx;
        if (ref >= 2001 && ref < 4000) {
            int idx = (int)ref - 2000;
            if (idx < 1 || idx >= (int)m_lands.size()) return false;
            Land &l = m_lands[(size_t)idx];
            if (l.owner == 0 || l.owner == m_current + 1) return false;
            long long price = ((long long)l.price + (long long)l.level * l.buildCost) * m_priceIndex;
            if (p.cash < price) { pushPassiveAnnounce(0, "您的現金不足！"); return false; }
            const int oldOwner = (int)l.owner - 1;
            cardReaction(m_current, 3, 0, 3);
            transfer(m_current, oldOwner, (int)price, 0);
            l.owner = (uint8_t)(m_current + 1);
            cardReaction(oldOwner, 3, 2, 1);
            return true;
        }
        if (ref >= 4001 && ref < 6000) {
            int idx = (int)ref - 4000;
            if (idx < 1 || idx >= (int)m_facilities.size()) return false;
            Facility &f = m_facilities[(size_t)idx];
            if (f.owner == 0 || f.owner == m_current + 1) return false;
            long long price = ((long long)f.landPrice + (long long)f.level * f.fee[0]) * m_priceIndex;
            if (p.cash < price) { pushPassiveAnnounce(0, "您的現金不足！"); return false; }
            const int oldOwner = (int)f.owner - 1;
            cardReaction(m_current, 3, 0, 3);
            transfer(m_current, oldOwner, (int)price, 0);
            f.owner = (uint8_t)(m_current + 1);
            cardReaction(oldOwner, 3, 2, 1);
            return true;
        }
        return false;
    }
    case 7: { // 改建卡：脚下有建筑的地块（不检查地主）
        if (!m_map || p.node <= 0 || p.node >= (int)m_map->nodes.size()) return false;
        uint32_t ref = m_map->nodes[(size_t)p.node].typeAndIdx;
        if (ref >= 2001 && ref < 4000) {
            int idx = (int)ref - 2000;
            if (idx < 1 || idx >= (int)m_lands.size()) return false;
            Land &l = m_lands[(size_t)idx];
            if (l.level == 0 && !l.isChain) return false;
            cardReaction(m_current, 7, 0, 3);
            l.isChain ^= 1;
            if (l.isChain && l.level > 1) l.level = 1;
            return true;
        }
        if (ref >= 4001 && ref < 6000) {
            int idx = (int)ref - 4000;
            if (idx < 1 || idx >= (int)m_facilities.size()) return false;
            Facility &f = m_facilities[(size_t)idx];
            if (f.level == 0) return false;
            cardReaction(m_current, 7, 0, 3);
            int nt = p.ai ? ((int)(nextRandom() % 4) + 1) : (((int)f.type % 4) + 1);
            f.type = (uint8_t)nt;
            if ((nt == 0 || nt == 3) && f.level > 1) f.level = 1;
            return true;
        }
        return false;
    }
    case 22: { // 送神符：先移除自己身上的定時炸彈，否则送走坏神（5,6,7,8,10,15）
        bool acted = false;
        for (int oi = (int)m_objects.size() - 1; oi >= 0; --oi) {
            if (m_objects[(size_t)oi].type == 18 && m_objects[(size_t)oi].host == pi) {
                removeObjectAt(oi, true);
                acted = true;
            }
        }
        if (acted) {
            cardReaction(m_current, 22, 0, 0);
            return true;
        }
        const int gid = p.godId;
        if (gid == 5 || gid == 6 || gid == 7 || gid == 8 || gid == 10 || gid == 15) {
            detachGod(pi, false);
            cardReaction(m_current, 22, 0, 0);
            return true;
        }
        return false;
    }
    case 23: { // 請神符：自动请画面内最近的可附身神明上身（人类不手动选择）
        if (!m_map) return false;
        Projection proj;
        proj.setRotation(m_viewRot);
        int best = -1;
        double bestD = 10000.0;
        for (int oi = 0; oi < (int)m_objects.size(); ++oi) {
            const MapObject &o = m_objects[(size_t)oi];
            if (o.host >= 0) continue;
            const bool attachable = (o.type >= 1 && o.type <= 10) || o.type == 12 || o.type == 15;
            if (!attachable) continue;
            if (o.node <= 0 || o.node >= (int)m_map->nodes.size()) continue;
            const MapNode &nd = m_map->nodes[(size_t)o.node];
            int sx = 0, sy = 0;
            proj.worldToScreen(p.x, p.y, nd.x, nd.y, sx, sy);
            if (sx < 0 || sx >= 440 || sy < 40 || sy >= 480) continue;
            const double dx = (double)sx - Projection::kCenterX;
            const double dy = (double)sy - Projection::kCenterY;
            const double d = std::sqrt(dx * dx + dy * dy);
            if (d < bestD) {
                bestD = d;
                best = oi;
            }
        }
        if (best < 0) return false;
        const int gid = m_objects[(size_t)best].type;
        removeObjectAt(best, false);
        cardReaction(m_current, 23, 0, 0);
        attachGod(pi, gid);
        return true;
    }
    default:
        return false;
    }
}

bool Game::cardNeedsTarget(int id) const {
    switch (id) {
    case 2: case 4: case 5: case 6: case 9: case 10: case 11: case 12: case 13:
    case 14: case 16: case 17: case 26: case 27: case 28: case 29: case 30:
        return true;
    default:
        return false;
    }
}

std::vector<int> Game::cardTargetList(int id) const {
    std::vector<int> out;
    if (m_players.empty()) return out;
    const int cur = m_current;
    auto addPlayers = [&](bool includeSelf) {
        for (int k = 0; k < (int)m_players.size(); ++k) {
            const PlayerState &q = m_players[(size_t)k];
            if (!q.active || q.x == 0) continue;
            if (!includeSelf && k == cur) continue;
            out.push_back(0x8000 | (1 << k));
        }
    };
    uint32_t foot = 0;
    if (m_map && !m_players.empty() && m_players[(size_t)cur].node > 0 &&
        m_players[(size_t)cur].node < (int)m_map->nodes.size())
        foot = m_map->nodes[(size_t)m_players[(size_t)cur].node].typeAndIdx;
    switch (id) {
    case 2: case 13: case 16: case 17: case 26: case 29: addPlayers(false); break;
    case 6: case 14: case 30: addPlayers(true); break;
    case 4: case 5: {
        if (foot >= 2001 && foot < 4000) {
            int fi = (int)foot - 2000;
            for (int i = 1; i < (int)m_lands.size(); ++i)
                if (i != fi) out.push_back(2000 + i);
        } else if (foot >= 4001 && foot < 6000) {
            int fi = (int)foot - 4000;
            for (int i = 1; i < (int)m_facilities.size(); ++i)
                if (i != fi) out.push_back(4000 + i);
        }
        break;
    }
    case 9: case 10: case 27: case 28:
        for (int i = 1; i < (int)m_lands.size(); ++i) out.push_back(2000 + i);
        for (int i = 1; i < (int)m_facilities.size(); ++i) out.push_back(4000 + i);
        break;
    case 11:
        for (int i = 1; i < (int)m_lands.size(); ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner != 0 && l.owner != cur + 1 && (l.level > 0 || l.isChain)) out.push_back(2000 + i);
        }
        for (int i = 1; i < (int)m_facilities.size(); ++i) {
            const Facility &f = m_facilities[(size_t)i];
            if (f.owner != 0 && f.owner != cur + 1 && f.level > 0) out.push_back(4000 + i);
        }
        break;
    case 12:
        for (int i = 1; i < (int)m_lands.size(); ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner != cur + 1 && (l.level > 0 || l.isChain)) out.push_back(2000 + i);
        }
        for (int i = 1; i < (int)m_facilities.size(); ++i) {
            const Facility &f = m_facilities[(size_t)i];
            if (f.owner != cur + 1 && f.level > 0) out.push_back(4000 + i);
        }
        for (int oi = 0; oi < (int)m_objects.size(); ++oi) {
            const MapObject &o = m_objects[(size_t)oi];
            // 拆除卡：地图道具均可拆；玩家身上的定时炸弹（type 18）也可拆，其它附身神明不可拆。
            if (o.host < 0 || o.type == 18) out.push_back(0x8000 | ((oi + 1) << 8));
        }
        break;
    default:
        break;
    }
    return out;
}

bool Game::cardTargetValid(int id, int inst) const {
    if (m_players.empty() || !m_map) return false;
    const int cur = m_current;
    const PlayerState &p = m_players[(size_t)cur];
    auto playerTarget = [&](bool allowSelf) -> bool {
        if (inst < 0x8000 || (inst & 0xff) == 0) return false;
        int k = 0;
        while (k < 8 && !(inst & (1 << k))) ++k;
        if (k >= (int)m_players.size()) return false;
        const PlayerState &q = m_players[(size_t)k];
        if (!q.active || q.x == 0) return false;
        return allowSelf || k != cur;
    };
    auto validLand = [&](int inst2) -> bool {
        return inst2 >= 2001 && inst2 < 4000 && inst2 - 2000 >= 1 && inst2 - 2000 < (int)m_lands.size();
    };
    auto validFac = [&](int inst2) -> bool {
        return inst2 >= 4001 && inst2 < 6000 && inst2 - 4000 >= 1 && inst2 - 4000 < (int)m_facilities.size();
    };
    switch (id) {
    case 2: case 13: case 16: case 17: case 26: case 29: return playerTarget(false);
    case 6: case 14: case 30: return playerTarget(true);
    case 4: case 5: {
        if (p.node <= 0 || p.node >= (int)m_map->nodes.size()) return false;
        uint32_t foot = m_map->nodes[(size_t)p.node].typeAndIdx;
        if (foot >= 2001 && foot < 4000) return validLand(inst) && (inst - 2000) != (int)foot - 2000;
        if (foot >= 4001 && foot < 6000) return validFac(inst) && (inst - 4000) != (int)foot - 4000;
        return false;
    }
    case 9: case 10: case 27: case 28: return validLand(inst) || validFac(inst);
    case 11: {
        if (validLand(inst)) {
            const Land &l = m_lands[(size_t)(inst - 2000)];
            return l.owner != 0 && l.owner != cur + 1 && (l.level > 0 || l.isChain);
        }
        if (validFac(inst)) {
            const Facility &f = m_facilities[(size_t)(inst - 4000)];
            return f.owner != 0 && f.owner != cur + 1 && f.level > 0;
        }
        return false;
    }
    case 12: {
        if (inst >= 0x8000 && (inst & 0xff) == 0) {
            int oi = ((inst & 0x7fff) >> 8) - 1;
            if (oi < 0 || oi >= (int)m_objects.size()) return false;
            const MapObject &o = m_objects[(size_t)oi];
            return o.host < 0 || o.type == 18;
        }
        if (validLand(inst)) {
            const Land &l = m_lands[(size_t)(inst - 2000)];
            return l.owner != cur + 1 && (l.level > 0 || l.isChain);
        }
        if (validFac(inst)) {
            const Facility &f = m_facilities[(size_t)(inst - 4000)];
            return f.owner != cur + 1 && f.level > 0;
        }
        return false;
    }
    default:
        return false;
    }
}

bool Game::applyCardTarget(int id, int inst) {
    if (m_players.empty()) return false;
    PlayerState &p = m_players[(size_t)m_current];
    const std::string nm = kCharacterNames[p.character];
    auto targetPlayer = [&]() -> int {
        if (inst < 0x8000 || (inst & 0xff) == 0) return -1;
        int k = 0;
        while (k < 8 && !(inst & (1 << k))) ++k;
        return k < (int)m_players.size() ? k : -1;
    };
    switch (id) {
    case 2: {
        int t = targetPlayer();
        if (t < 0) return false;
        PlayerState &q = m_players[(size_t)t];
        const int oldQ = q.cash;
        int avg = (int)(((long long)p.cash + q.cash) / 2);
        cardReaction(m_current, 2, 0, 3);
        if (t != m_current && oldQ > avg) updateHostility(t, m_current, (long long)(oldQ - avg) / 100);
        p.cash = avg;
        q.cash = avg;
        cardReaction(t, 2, 2, 1);
        return true;
    }
    case 4: case 5: {
        if (!m_map || p.node <= 0 || p.node >= (int)m_map->nodes.size()) return false;
        uint32_t foot = m_map->nodes[(size_t)p.node].typeAndIdx;
        m_log.push_back("[swap-card] id=" + std::to_string(id) + " target=" + std::to_string(inst));
        // 15-reactions.md §2：只有“我用差的（或一样的）换到别人好的”时说话。
        auto saySwap = [&](int ownerA, int ownerB, int levelA, int levelB) {
            const bool aMine = (ownerA == m_current), bMine = (ownerB == m_current);
            bool sayIt = false;
            int victim = -1;
            if (aMine && !bMine && levelB >= levelA) { sayIt = true; victim = (ownerB >= 0) ? ownerB : -1; }
            else if (!aMine && bMine && levelA >= levelB) { sayIt = true; victim = (ownerA >= 0) ? ownerA : -1; }
            if (sayIt) cardReaction(m_current, id, 0, 3);
            return std::pair<int, int>(sayIt ? 1 : 0, victim);
        };
        if (foot >= 2001 && foot < 4000) {
            int fi = (int)foot - 2000, ti = inst - 2000;
            if (fi < 1 || ti < 1 || ti >= (int)m_lands.size()) return false;
            Land &a = m_lands[(size_t)fi];
            Land &b = m_lands[(size_t)ti];
            auto rr = saySwap((int)a.owner - 1, (int)b.owner - 1, (int)a.level, (int)b.level);
            if (id == 4) std::swap(a.owner, b.owner);
            else { std::swap(a.isChain, b.isChain); std::swap(a.level, b.level); }
            if (rr.first && rr.second >= 0) cardReaction(rr.second, id, 2, 2);
            return true;
        }
        if (foot >= 4001 && foot < 6000) {
            int fi = (int)foot - 4000, ti = inst - 4000;
            if (fi < 1 || ti < 1 || ti >= (int)m_facilities.size()) return false;
            Facility &a = m_facilities[(size_t)fi];
            Facility &b = m_facilities[(size_t)ti];
            auto rr = saySwap((int)a.owner - 1, (int)b.owner - 1, (int)a.level, (int)b.level);
            if (id == 4) std::swap(a.owner, b.owner);
            else { std::swap(a.type, b.type); std::swap(a.level, b.level); }
            if (rr.first && rr.second >= 0) cardReaction(rr.second, id, 2, 2);
            return true;
        }
        return false;
    }
    case 6: {
        int t = targetPlayer();
        if (t < 0) return false;
        PlayerState &q = m_players[(size_t)t];
        if (t == m_current) {
            q.dir = (q.dir + 4 + 8) % 8;
            cardReaction(m_current, 6, 0, 3);
            cardReaction(m_current, 6, 1, 0);
        } else {
            cardReaction(m_current, 6, 0, 3);
            q.dir = (q.dir + 4 + 8) % 8;
            cardReaction(t, 6, 2, 2);
        }
        return true;
    }
    case 9: {
        if (inst >= 2001 && inst < 4000) {
            int ti = inst - 2000;
            if (ti < 1 || ti >= (int)m_lands.size()) return false;
            cardReaction(m_current, 9, 0, 3);
            const char *name = m_lands[(size_t)ti].name;
            for (auto &l : m_lands) {
                if (std::strcmp(l.name, name) != 0) continue;
                if (l.isChain == 0) { if (l.level < 5) ++l.level; }
                else if (l.level == 0) l.level = 1;
                if (l.isChain == 0 && l.level == 5) queueUpgradeFireworks();
            }
            return true;
        }
        if (inst >= 4001 && inst < 6000) {
            int ti = inst - 4000;
            if (ti < 1 || ti >= (int)m_facilities.size()) return false;
            cardReaction(m_current, 9, 0, 3);
            Facility &f = m_facilities[(size_t)ti];
            if (f.level == 0) {
                f.type = (f.owner == m_current + 1) ? (uint8_t)(nextRandom() % 4 + 1) : 0;
                f.level = 1;
        } else {
            static const int cap[5] = {1, 5, 5, 1, 5};
            if (f.level < cap[std::clamp((int)f.type, 0, 4)]) ++f.level;
            if (f.level == 5) queueUpgradeFireworks();
        }
            return true;
        }
        return false;
    }
    case 10: {
        if (inst >= 2001 && inst < 4000) {
            int ti = inst - 2000;
            if (ti < 1 || ti >= (int)m_lands.size()) return false;
            cardReaction(m_current, 10, 0, 0);
            const char *name = m_lands[(size_t)ti].name;
            for (auto &l : m_lands) {
                if (std::strcmp(l.name, name) != 0) continue;
                int owner = (int)l.owner - 1;
                if (owner >= 0 && owner != m_current && l.level > 0)
                    updateHostility(owner, m_current, (long long)l.level * 30 * m_priceIndex);
                l.level = 0;
                l.isChain = 0;
            }
            return true;
        }
        if (inst >= 4001 && inst < 6000) {
            int ti = inst - 4000;
            if (ti < 1 || ti >= (int)m_facilities.size()) return false;
            cardReaction(m_current, 10, 0, 0);
            Facility &f = m_facilities[(size_t)ti];
            int owner = (int)f.owner - 1;
            if (owner >= 0 && owner != m_current && f.level > 0)
                updateHostility(owner, m_current, (long long)f.level * 30 * m_priceIndex);
            f.level = 0;
            f.type = 0;
            return true;
        }
        return false;
    }
    case 11: {
        if (inst >= 2001 && inst < 4000) {
            int ti = inst - 2000;
            if (ti < 1 || ti >= (int)m_lands.size()) return false;
            Land &l = m_lands[(size_t)ti];
            int owner = (int)l.owner - 1;
            cardReaction(m_current, 11, 0, 0);
            if (owner >= 0 && owner != m_current && (l.level > 0 || l.isChain))
                updateHostility(owner, m_current, (long long)std::max(1, (int)l.level) * 30 * m_priceIndex);
            l.level = 0;
            l.isChain = 0;
            if (owner >= 0 && owner != m_current) cardReaction(owner, 11, 2, 1);
            return true;
        }
        if (inst >= 4001 && inst < 6000) {
            int ti = inst - 4000;
            if (ti < 1 || ti >= (int)m_facilities.size()) return false;
            Facility &f = m_facilities[(size_t)ti];
            int owner = (int)f.owner - 1;
            cardReaction(m_current, 11, 0, 0);
            if (owner >= 0 && owner != m_current && f.level > 0)
                updateHostility(owner, m_current, (long long)f.level * 30 * m_priceIndex);
            f.level = 0;
            f.type = 0;
            if (owner >= 0 && owner != m_current) cardReaction(owner, 11, 2, 1);
            return true;
        }
        return false;
    }
    case 12: {
        if (inst >= 0x8000 && (inst & 0xff) == 0) {
            int oi = ((inst & 0x7fff) >> 8) - 1;
            if (oi < 0 || oi >= (int)m_objects.size()) return false;
            cardReaction(m_current, 12, 0, 0);
            removeObjectAt(oi, true);
            return true;
        }
        if (inst >= 2001 && inst < 4000) {
            int ti = inst - 2000;
            if (ti < 1 || ti >= (int)m_lands.size()) return false;
            Land &l = m_lands[(size_t)ti];
            int owner = (int)l.owner - 1;
            cardReaction(m_current, 12, 0, 0);
            if (owner >= 0 && owner != m_current && (l.level > 0 || l.isChain))
                updateHostility(owner, m_current, 30LL * m_priceIndex);
            if (l.isChain) {
                l.level = 0;
                l.isChain = 0;
            } else if (l.level > 0) {
                --l.level;
            }
            if (owner >= 0) cardReaction(owner, 12, 2, 1);
            return true;
        }
        if (inst >= 4001 && inst < 6000) {
            int ti = inst - 4000;
            if (ti < 1 || ti >= (int)m_facilities.size()) return false;
            Facility &f = m_facilities[(size_t)ti];
            int owner = (int)f.owner - 1;
            cardReaction(m_current, 12, 0, 0);
            if (owner >= 0 && owner != m_current && f.level > 0)
                updateHostility(owner, m_current, 30LL * m_priceIndex);
            if (f.level > 0) {
                --f.level;
                if (f.level == 0) f.type = 0;
            }
            if (owner >= 0) cardReaction(owner, 12, 2, 1);
            return true;
        }
        return false;
    }
    case 13: {
        int t = targetPlayer();
        if (t < 0) return false;
        if (p.ai) cardReaction(m_current, 13, 0, 3);
        PlayerState &q = m_players[(size_t)t];
        for (int s = 0; s < 15; ++s) {
            if (q.cards[s] == 0) continue;
            int stolen = q.cards[s];
            consumeCard(t, stolen);
            receiveCard(m_current, stolen);
            updateHostility(t, m_current, (long long)kCardPrices[stolen] * m_priceIndex);
            cardReaction(t, 13, 2, 1);
            return true;
        }
        for (int tid = 1; tid <= 13; ++tid) {
            if (q.tools[tid] <= 0) continue;
            consumeTool(t, tid, true);
            receiveTool(m_current, tid);
            updateHostility(t, m_current, (long long)kCardPrices[tid] * m_priceIndex);
            cardReaction(t, 13, 2, 1);
            return true;
        }
        return false;
    }
    case 14: {
        int t = targetPlayer();
        if (t < 0) return false;
        if (t == m_current) {
            m_players[(size_t)t].stopDays = 0x80;
            cardReaction(m_current, 14, 1, 3);
        } else {
            cardReaction(m_current, 14, 0, 3);
            m_players[(size_t)t].stopDays = 1;
            cardReaction(t, 14, 2, 2);
        }
        return true;
    }
    case 16: {
        int t = targetPlayer();
        if (t < 0) return false;
        cardReaction(m_current, 16, 0, 3);
        // 原版 rich4_card_mengyouka.asm：目标正在冬眠则不进入后续效果（也不说“正在冬眠中”）。
        if (t < 4 && m_players[(size_t)t].sleepDays == 0) {
            updateHostility(t, m_current, 150LL * m_priceIndex);
            if (tryUseMianZui(t)) return true;
            int victim = tryJiaHuo(t, 0, 0);
            if (victim < 0) victim = t;
            PlayerState &q = m_players[(size_t)victim];
            auto sleepwalk = [&](int pi) {
                PlayerState &sp = m_players[(size_t)pi];
                if (sp.vehicle == 1) ++sp.tools[5];
                else if (sp.vehicle == 2) ++sp.tools[6];
                sp.vehicle = 0;
                sp.engTurns = 0;
                sp.sleepwalkDays = 5;
                sp.monthBadDays += 5; // 夢遊卡同样记入本月倒楣天数
            };
            // 原版 player_say(victim, 1, event[21]) 在写入梦游天数之前；被嫁祸/复仇改变承受者也照说。
            const int ch = std::clamp(q.character, 0, kLineChars - 1);
            const char *txt = kEventLines[ch][21];
            sayReaction(victim, 1, kEventVoice[ch][21], txt ? txt : "", 1000.0);
            sleepwalk(victim);
            if (victim == t && hasCard(t, 18)) {
                consumeCard(t, 18);
                pushPassiveAnnounce(18, std::string(kCharacterNames[q.character]) + "\n\n復仇卡生效！");
                cardReaction(t, 18, 0, 0);
                sleepwalk(m_current);
                cardReaction(m_current, 18, 2, 2);
            }
        }
        return true;
    }
    case 17: {
        int t = targetPlayer();
        if (t < 0) return false;
        cardReaction(m_current, 17, 0, 3);
        if (tryUseMianZui(t)) return true;
        int victim = tryJiaHuo(t, 0, 0);
        if (victim < 0) victim = t;
        addDaysPrison(victim, 5);
        updateHostility(victim, m_current, 150LL * m_priceIndex);
        cardReaction(victim, 17, 2, 1);
        if (victim == t && hasCard(t, 18)) {
            consumeCard(t, 18);
            pushPassiveAnnounce(18, std::string(kCharacterNames[m_players[(size_t)t].character]) + "\n\n復仇卡生效！");
            cardReaction(t, 18, 0, 0);
            addDaysPrison(m_current, 5);
            cardReaction(m_current, 18, 2, 2);
        }
        return true;
    }
    case 26: {
        int t = targetPlayer();
        if (t < 0) return false;
        cardReaction(m_current, 26, 0, 0);
        PlayerState &q = m_players[(size_t)t];
        int tax = (int)((long long)q.cash * 20 / 100);
        if (tax > 0 && tryMianFei(t, m_current, tax)) {
            return true;
        }
        int payer = t;
        if (tax > 2000) {
            int nb = tryJiaHuo(t, 2, tax);
            if (nb >= 0) payer = nb;
        }
        int paid = 0;
        if (payer != m_current) {
            paid = (int)((long long)m_players[(size_t)payer].cash * 20 / 100);
            if (paid > 0) {
                transfer(payer, m_current, paid, 0);
                updateHostility(payer, m_current, paid / 100);
            }
        }
        pushPassiveAnnounce(0, "抽取" + std::string(kCharacterNames[m_players[(size_t)payer].character]) +
                                   "\n\n" + std::to_string(paid) + "元稅金！");
        if (payer != m_current) cardReaction(payer, 26, 2, 2);
        return true;
    }
    case 27: case 28: {
        uint8_t v = (id == 27) ? 0x50 : 0x51;
        if (inst >= 2001 && inst < 4000) {
            int ti = inst - 2000;
            if (ti < 1 || ti >= (int)m_lands.size()) return false;
            cardReaction(m_current, id, 0, 0);
            const char *name = m_lands[(size_t)ti].name;
            for (auto &l : m_lands)
                if (std::strcmp(l.name, name) == 0) l.tmpState = v;
            return true;
        }
        if (inst >= 4001 && inst < 6000) {
            int ti = inst - 4000;
            if (ti < 1 || ti >= (int)m_facilities.size()) return false;
            cardReaction(m_current, id, 0, 0);
            Facility &f = m_facilities[(size_t)ti];
            f.tmpState = v;
            if (id == 28 && f.type == 4) f.researchTurns = 0;
            return true;
        }
        return false;
    }
    case 29: {
        int t = targetPlayer();
        if (t < 0) return false;
        PlayerState &q = m_players[(size_t)t];
        auto clearAlly = [&](int k) {
            if (k < 0 || k >= (int)m_players.size()) return;
            PlayerState &x = m_players[(size_t)k];
            if (x.ally) {
                int o = x.ally - 1;
                x.ally = 0;
                x.allyDays = 0;
                if (o >= 0 && o < (int)m_players.size()) {
                    m_players[(size_t)o].ally = 0;
                    m_players[(size_t)o].allyDays = 0;
                }
            }
        };
        clearAlly(m_current);
        clearAlly(t);
        cardReaction(m_current, 29, 0, 3);
        p.ally = t + 1;
        p.allyDays = 7;
        q.ally = m_current + 1;
        q.allyDays = 7;
        cardReaction(t, 29, 2, 0);
        return true;
    }
    case 30: {
        int t = targetPlayer();
        if (t < 0) return false;
        if (t == m_current) {
            m_players[(size_t)t].turtleDays = 2;
            cardReaction(m_current, 30, 1, 3);
        } else {
            cardReaction(m_current, 30, 0, 3);
            m_players[(size_t)t].turtleDays = 3;
            cardReaction(t, 30, 2, 2);
        }
        return true;
    }
    default:
        return false;
    }
}

bool Game::useCardSlot(int slot) {
    if (m_phase != Phase::Idle || m_gameOver || slot < 0 || slot >= 15) return false;
    if (m_players.empty()) return false;
    int pi = m_current;
    int id = m_players[(size_t)pi].cards[slot];
    if (id < 1 || id > 30) return false;
    // M2.19：被动卡 18..21 原版效果函数 fcn_004420d5 恒返回 0（无法主动使用：
    // 不显示提示文字、不消耗、面板由宣告层保持打开并播错误音）。
    if (id >= 18 && id <= 21) return false;
    if (id == 24 || id == 25) { // 紅卡/黑卡：打开股市选股界面（取消不消耗）
        // 原版 rich4_card_hongka/heika.asm：先播放本人使用台词，再进入股市选股。
        cardReaction(pi, id, 0, 0);
        if (!openStockForCard(id)) return false;
        m_cardPanel = false;
        return true;
    }
    if (id == 8) { // 拍賣卡：拍卖脚下土地，成交款归使用者；不是土地则失败不消耗
        int landIdx = 0;
        PlayerState &pp = m_players[(size_t)pi];
        if (m_map && pp.node > 0 && pp.node < (int)m_map->nodes.size()) {
            uint16_t ref = m_map->nodes[(size_t)pp.node].typeAndIdx;
            if (ref >= 2001 && ref < 4000) landIdx = (int)ref - 2000;
        }
        if (landIdx <= 0 || landIdx >= (int)m_lands.size()) {
            // M2.42：原版卡片效果失败时无自创文字，只回传失败由卡片界面播错误音
            return false;
        }
        consumeCard(pi, id);
        m_cardPanel = false;
        cardReaction(pi, 8, 0, 3);
        {
            const int owner = (int)m_lands[(size_t)landIdx].owner - 1;
            if (owner >= 0 && owner != pi) cardReaction(owner, 8, 2, 1);
        }
        startAuction(pi, 2000 + landIdx);
        return true;
    }
    if (cardNeedsTarget(id)) {
        std::vector<int> cand = cardTargetList(id);
        if (cand.empty()) {
            // M2.42：原版卡片效果失败时无自创文字，只回传失败由卡片界面播错误音
            return false;
        }
        m_pickCard = id;
        m_pickTool = 0;
        m_pickStage = 0;
        m_pickSrc = 0;
        m_phase = Phase::PickTarget;
        m_cardPanel = false;
        // M2.42：原版卡片目标选择不显示提示气泡
        return true;
    }
    if (!applyCardEffect(pi, id)) return false; // 失败不消耗，面板保持打开
    consumeCard(pi, id);
    m_cardPanel = false;
    return true;
}

// ---- 道具（05-tools-and-shop.md）----
int Game::toolCount(int pi, int id) const {
    if (pi < 0 || pi >= (int)m_players.size() || id < 1 || id > 13) return 0;
    return m_players[(size_t)pi].tools[id];
}

bool Game::receiveTool(int pi, int id) {
    if (pi < 0 || pi >= (int)m_players.size() || id < 1 || id > 13) return false;
    PlayerState &p = m_players[(size_t)pi];
    if (p.tools[id] >= 9) return false;
    if (id <= 8) {
        if (m_toolPool[id] <= 0) return false;
        --m_toolPool[id];
    }
    ++p.tools[id];
    return true;
}

void Game::consumeTool(int pi, int id, bool toPool) {
    if (pi < 0 || pi >= (int)m_players.size() || id < 1 || id > 13) return;
    PlayerState &p = m_players[(size_t)pi];
    if (p.tools[id] > 0) --p.tools[id];
    if (toPool && id <= 8) ++m_toolPool[id];
}

long long Game::sellAllTools(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return 0;
    PlayerState &p = m_players[(size_t)pi];
    long long gain = 0;
    if (p.vehicle != 0) {
        // 原版 _rich4_player_sell_all_tools：按交通方式放回工具（工程車 → 工具12），再转步行。
        const int v = p.vehicle & 3;
        if (v == 1) p.tools[5] += 1;
        else if (v == 2) p.tools[6] += 1;
        else if (v == 3) p.tools[12] += 1;
        p.vehicle = 0;
        p.origVehicle = 0;
        p.engTurns = 0;
        p.spriteSlot = 0;
        p.origDice = 1;
        if (pi == m_current) m_diceCount = 1;
    }
    for (int id = 1; id <= 13; ++id) {
        const int n = p.tools[id];
        if (n <= 0) continue;
        if (id <= 8) m_toolPool[id] += n;
        gain += (long long)toolPrice(id) * n;
        p.tools[id] = 0;
    }
    return gain;
}

void Game::destroyVehicle(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    if (p.vehicle == 1) ++m_toolPool[5];       // 機車毁坏回供应池
    else if (p.vehicle == 2) ++m_toolPool[6];  // 汽車毁坏回供应池
    p.vehicle = 0;
    p.origVehicle = 0;
    p.engTurns = 0;
    p.spriteSlot = 0;
    p.origDice = 1;
    if (pi == m_current) m_diceCount = 1;
}

void Game::getOffVehicle() {
    if (m_players.empty() || m_gameOver) return;
    PlayerState &p = m_players[(size_t)m_current];
    if (p.vehicle == 1) receiveTool(m_current, 5);
    else if (p.vehicle == 2) receiveTool(m_current, 6);
    p.vehicle = 0;
    p.origVehicle = 0;
    p.engTurns = 0;
    p.spriteSlot = 0;
    p.origDice = 1;
    m_diceCount = 1;
    m_toolPanel = false;
}

void Game::tickEngineering(PlayerState &p) {
    if (p.vehicle != 3 || p.engTurns <= 0) return;
    --p.engTurns;
    if (p.engTurns > 0) return;
    int ov = p.origVehicle;
    if ((ov == 1 || ov == 2) && p.tools[4 + ov] > 0) {
        --p.tools[4 + ov];
        p.vehicle = ov;
    } else {
        p.vehicle = 0;
    }
    p.origVehicle = 0;
    p.engTurns = 0;
    if (p.vehicle != 0) p.origDice = std::clamp(p.origDice, 1, vehicleDiceMax(p));
    else p.origDice = 1;
}

bool Game::useToolId(int id) {
    if (m_phase != Phase::Idle || m_gameOver || m_players.empty()) return false;
    if (id < 1 || id > 13) return false;
    PlayerState &p = m_players[(size_t)m_current];
    if (!p.active || p.tools[id] <= 0) return false;
    if (p.hotelDays > 0 || p.hospitalDays > 0 || p.prisonDays > 0 || p.transitDays > 0 || p.stopDays > 0)
        return false;
    if (p.sleepDays != 0 || p.sleepwalkDays != 0) return false;
    switch (id) {
    case 1: { // 機器娃娃：临时行动者沿道路走 9 步，沿途扫除地图物件（05 §3.1）
        toolReactionLine(m_current, 0, 0);
        consumeTool(m_current, 1, true);
        m_dollX = p.x;
        m_dollY = p.y;
        m_dollNode = p.node;
        m_dollLast = p.lastNode;
        m_dollDir = p.dir;
        m_dollSteps = 9;
        m_toolPanel = false;
        m_cardPanel = false;
        m_phase = Phase::ToolMove;
        beginDollSegment();
        return true;
    }
    case 2:
    case 3:
    case 4: { // 路障 / 地雷 / 定時炸彈：在当前视野内选一个空道路节点放置（05 §3.2-3.4）
        toolReactionLine(m_current, 0, id - 1);
        m_toolPanel = false;
        m_cardPanel = false;
        m_pickTool = id;
        m_phase = Phase::PickTarget;
        m_phaseLeft = 0;
        // M2.41：原版工具脚本只播入口反应台词，不显示选择提示气泡
        return true;
    }
    case 7:
    case 9:
    case 13: { // 飛彈 / 機器工人 / 核子飛彈：选目标实例（05 §3.6 / §3.8 / §3.12）
        toolReactionLine(m_current, 0, id - 1);
        m_toolPanel = false;
        m_cardPanel = false;
        m_pickTool = id;
        m_phase = Phase::PickTarget;
        m_phaseLeft = 0;
        // M2.41：原版工具脚本只播入口反应台词，不显示选择提示气泡
        return true;
    }
    case 5:
    case 6: { // 機車 / 汽車
        int v = id - 4;
        if (p.vehicle == v) return false; // 同类再用返回 0，不消耗
        toolReactionLine(m_current, 0, id - 1);
        if (p.vehicle == 1) receiveTool(m_current, 5);
        else if (p.vehicle == 2) receiveTool(m_current, 6);
        p.vehicle = v;
        p.origVehicle = 0;
        p.engTurns = 0;
        p.origDice = vehicleDiceMax(p);
        m_diceCount = p.origDice;
        p.spriteSlot = playerSpriteSlot(p, 0);
        consumeTool(m_current, id, true);
        m_toolPanel = false;
        return true;
    }
    case 8: { // 遙控骰子：先选择点数
        m_toolPanel = false;
        m_pendingTool = 8;
        m_askKind = AskKind::DiceSelect;
        m_phase = Phase::Ask;
        m_phaseLeft = 0;
        return true;
    }
    case 10: { // 時光機：回到本人上一次掷骰（或跳过回合/传送自己）时的全局状态（05 §3.10）
        if (m_current >= 4 || m_current >= (int)m_snapshots.size() ||
            !m_snapshots[(size_t)m_current].valid) {
            return false; // 没有快照：不消耗
        }
        toolReactionLine(m_current, 0, id - 1);
        restoreSnapshot(m_current);
        PlayerState &q = m_players[(size_t)m_current];
        if (q.tools[10] > 0) --q.tools[10]; // 恢复之后扣（扣的是恢复出的库存）
        m_steps = 0;
        m_diceTotal = 0;
        q.origDice = std::clamp(q.origDice, 1, vehicleDiceMax(q));
        m_diceCount = q.origDice;
        q.spriteSlot = playerSpriteSlot(q, 0);
        q.animFrame = 0;
        m_toolPanel = false;
        m_cardPanel = false;
        m_shopOpen = false;
        m_askKind = AskKind::None;
        m_askText.clear();
        m_phase = Phase::Idle;
        m_phaseLeft = 0;
        m_timer = 0;
        return true;
    }
    case 11: { // 傳送機：先选源，再选目的地（05 §3.9）
        toolReactionLine(m_current, 0, id - 1);
        m_toolPanel = false;
        m_cardPanel = false;
        m_pickTool = 11;
        m_pickStage = 0;
        m_pickSrc = 0;
        m_phase = Phase::PickTarget;
        m_phaseLeft = 0;
        // M2.41：原版工具脚本只播入口反应台词，不显示选择提示气泡
        return true;
    }
    case 12: { // 工程車
        if (p.vehicle == 3) return false;
        toolReactionLine(m_current, 0, id - 1);
        if (p.vehicle == 1) receiveTool(m_current, 5);
        else if (p.vehicle == 2) receiveTool(m_current, 6);
        p.origVehicle = p.vehicle;
        p.origDice = std::clamp(m_diceCount, 1, vehicleDiceMax(p));
        p.vehicle = 3;
        p.engTurns = 7;
        p.spriteSlot = playerSpriteSlot(p, 0);
        m_diceCount = 1;
        consumeTool(m_current, 12, true);
        m_toolPanel = false;
        return true;
    }
    default:
        return false;
    }
}

bool Game::useToolSlot(int slot) {
    if (m_phase != Phase::Idle || m_gameOver || slot < 0 || m_players.empty()) return false;
    const PlayerState &p = m_players[(size_t)m_current];
    int k = 0;
    for (int id = 1; id <= 13; ++id) {
        if (p.tools[id] <= 0) continue;
        if (k == slot) return useToolId(id);
        ++k;
    }
    return false;
}

void Game::chooseDiceNumber(int number) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::DiceSelect) return;
    if (number < 1 || number > 6) { // 取消：不消耗
        m_askKind = AskKind::None;
        m_askText.clear();
        m_pendingTool = 0;
        m_phase = Phase::Idle;
        m_timer = 0;
        return;
    }
    toolReactionLine(m_current, 0, 7);
    consumeTool(m_current, 8, true);
    m_pendingTool = 0;
    m_askKind = AskKind::None;
    m_askText.clear();
    PlayerState &p = m_players[(size_t)m_current];
    m_diceCount = 1;
    m_diceTotal = number;
    m_animTimer = 0;
    m_phase = Phase::Dice;
    p.spriteSlot = playerSpriteSlot(p, 2);
    p.animFrame = 0;
}

void Game::beginDollSegment() {
    if (!m_map || m_dollSteps <= 0) return;
    // M2.94：原版機器娃娃行走只循環播放槽 9（Effect#38，见 rules/12-audio §2.3），
    // 主循环在 Phase::ToolMove 期间已用 setLoopSfx(38) 循环；原先每段再 pushSfx(38)
    // 会与循环声叠加重复，这里不再播一次性音效。
    const MapNode &n = m_map->nodes[(size_t)m_dollNode];
    int cands[4];
    int nc = 0;
    for (int j = 0; j < 4; ++j) {
        int nb = n.adj[j];
        if (nb == 0 || nb == m_dollLast) continue;
        if (n.state & (0x40000000u >> j)) continue;
        cands[nc++] = nb;
    }
    int next = nc > 0 ? cands[nextRandom() % nc] : m_dollLast;
    if (next <= 0 || next >= (int)m_map->nodes.size()) next = m_dollLast;
    const MapNode &from = m_map->nodes[(size_t)m_dollNode];
    const MapNode &to = m_map->nodes[(size_t)next];
    m_dollLast = m_dollNode;
    m_dollNode = next;
    m_dollDir = directionBetween(from.x, from.y, to.x, to.y);
    m_dollX0 = from.x;
    m_dollY0 = from.y;
    m_dollX1 = to.x;
    m_dollY1 = to.y;
    double dist = std::hypot(m_dollX1 - m_dollX0, m_dollY1 - m_dollY0);
    m_dollSegTicks = std::max(1, (int)(dist / kWalkSpeed));
    m_dollSegTick = 0;
    m_dollTimer = 0;
    m_dollX = m_dollX0;
    m_dollY = m_dollY0;
    m_dollAnim = 0;
}

void Game::engineeringDemolish(PlayerState &p) {
    // 05 §3.11：停下结算后拆除脚下地块上他人的建筑；梦游/住宿中不拆
    if (p.vehicle != 3 || !m_map) return;
    if (p.sleepwalkDays != 0 || p.hotelDays != 0) return;
    int node = p.node;
    if (node <= 0 || node >= (int)m_map->nodes.size()) return;
    const MapNode &n = m_map->nodes[(size_t)node];
    uint32_t ref = n.typeAndIdx;
    if (ref >= 2001 && ref < 4000) {
        int idx = (int)ref - 2000;
        if (idx >= 1 && idx < (int)m_lands.size()) {
            Land &l = m_lands[(size_t)idx];
            if (l.level != 0 && l.owner != m_current + 1) {
                const int owner = (int)l.owner - 1;
                l.level = 0;
                l.isChain = 0;
                // 原版：拆房时原地主对拆除者敌意 +30×物价指数
                if (owner >= 0 && owner != m_current && owner < (int)m_players.size())
                    updateHostility(owner, m_current, 30LL * m_priceIndex);
            }
        }
    } else if (ref >= 4001 && ref < 6000) {
        int idx = (int)ref - 4000;
        if (idx >= 1 && idx < (int)m_facilities.size()) {
            Facility &f = m_facilities[(size_t)idx];
            if (f.level != 0 && f.owner != m_current + 1) {
                const int owner = (int)f.owner - 1;
                f.level = 0;
                f.type = 0;
                if (owner >= 0 && owner != m_current && owner < (int)m_players.size())
                    updateHostility(owner, m_current, 30LL * m_priceIndex);
            }
        }
    }
}

int Game::objectAtNode(int node) const {
    for (int i = 0; i < (int)m_objects.size(); ++i)
        if (m_objects[(size_t)i].node == node && m_objects[(size_t)i].host < 0) return i;
    return -1;
}

bool Game::hasBomb(int pi) const {
    for (const auto &o : m_objects)
        if (o.type == 18 && o.host == pi) return true;
    return false;
}

void Game::removeObjectAt(int idx, bool toPool) {
    if (idx < 0 || idx >= (int)m_objects.size()) return;
    int type = m_objects[(size_t)idx].type;
    m_objects.erase(m_objects.begin() + idx);
    if (toPool) {
        int tid = type == 16 ? 2 : (type == 17 ? 3 : (type == 18 ? 4 : 0));
        if (tid >= 1 && tid <= 8) ++m_toolPool[tid];
    }
}

void Game::debugPlaceObject(int type, int node) {
    MapObject o;
    o.type = type;
    o.node = node;
    o.dir = 0;
    o.host = -1;
    o.timer = 0;
    m_objects.push_back(o);
}

// ================= 神明（06-events-gods-places.md §5） =================
int Game::godLuckMoney(int pi) const {
    const int g = godId(pi);
    return (g >= 1 && g <= 15) ? kGodLuckMoney[g] : 0;
}

int Game::godLuckFate(int pi) const {
    const int g = godId(pi);
    return (g >= 1 && g <= 15) ? kGodLuckFate[g] : 0;
}

int Game::randomFreeNode(int originNode, bool distant) const {
    if (!m_map) return 0;
    const int n = (int)m_map->nodes.size();
    const MapNode *orig = (originNode > 0 && originNode < n) ? &m_map->nodes[(size_t)originNode] : nullptr;
    std::vector<int> cand;
    for (int i = 1; i < n; ++i) {
        const MapNode &nd = m_map->nodes[(size_t)i];
        bool hasAdj = false;
        for (int j = 0; j < 4; ++j)
            if (nd.adj[j] != 0) {
                hasAdj = true;
                break;
            }
        if (!hasAdj) continue;
        if (objectAtNode(i) >= 0) continue;
        bool occupied = false;
        for (const auto &q : m_players)
            if (q.active && q.node == i) {
                occupied = true;
                break;
            }
        if (occupied) continue;
        if (orig && distant) {
            if (std::abs(nd.x - orig->x) < 300 && std::abs(nd.y - orig->y) < 300) continue;
        }
        cand.push_back(i);
    }
    if (cand.empty()) return 0;
    return cand[(size_t)(nextRandom() % (int)cand.size())];
}

void Game::spawnGodObject(int type, int originNode) {
    if (!m_map) return;
    const int node = randomFreeNode(originNode, originNode > 0);
    if (node <= 0) return;
    MapObject o;
    o.type = type;
    o.node = node;
    o.dir = nextRandom() & 7;
    o.host = -1;
    o.timer = 0;
    m_objects.push_back(o);
}

void Game::spawnInitialObjects() {
    static const int kStart[8] = {1, 3, 5, 7, 9, 11, 13, 14};
    for (int i = 0; i < 8; ++i) spawnGodObject(kStart[i], 0);
}

void Game::resetMonthlyObjects() {
    // 06 §5.2：只有礼物(13)/宝箱(14)每月 1 日整体重放到随机节点；
    // 神明 1..12 成对轮换（场上或附身恰好一个），不按月重置。
    for (int i = (int)m_objects.size() - 1; i >= 0; --i) {
        const int t = m_objects[(size_t)i].type;
        if (m_objects[(size_t)i].host < 0 && (t == 13 || t == 14))
            m_objects.erase(m_objects.begin() + i);
    }
    spawnGodObject(13, 0);
    spawnGodObject(14, 0);
}

void Game::tickGods() {
    for (int i = 0; i < (int)m_players.size(); ++i) {
        PlayerState &p = m_players[(size_t)i];
        if (!p.active || p.godId <= 0) continue;
        if (p.godDays > 1) --p.godDays;
        else detachGod(i, p.hotelDays > 0 || p.hospitalDays > 0 || p.prisonDays > 0 || p.transitDays > 0);
    }
}

void Game::attachGod(int pi, int gid) {
    if (pi < 0 || pi >= (int)m_players.size() || gid <= 0 || gid > 15) return;
    PlayerState &p = m_players[(size_t)pi];
    if (p.godId != 0) detachGod(pi, true);
    p.godId = (uint8_t)gid;
    p.godDays = (gid == 15) ? 13 : 7;
    bool attached = false;
    for (auto &o : m_objects) {
        if (o.type == gid && o.host < 0) {
            o.host = pi;
            o.timer = p.godDays;
            attached = true;
            break;
        }
    }
    if (!attached) {
        MapObject o;
        o.type = gid;
        o.node = p.node;
        o.dir = p.dir;
        o.host = pi;
        o.timer = p.godDays;
        m_objects.push_back(o);
    }
    if (gid == 5 || gid == 6 || gid == 7 || gid == 8 || gid == 15)
        eventReactionLine(pi, 2, 22); // 15-reactions §3.5 坏神附身
    pushGodFx(pi, gid); // M1.16：神明附身宣告（11-map-effects §3.2 / fcn_0040e2a2）
    // 11-map-effects §3.2：附身 FLC + 2.4 秒文字播完后，才执行各神的一次性效果（拉霸、给卡等）。
    // 无动画/无界面路径立即执行，保证 headless 测试与逻辑调用保持同步。
    if (!m_animation) applyGodEffect(pi, gid);
    else m_godFxEffects.push_back({pi, gid});
}

void Game::finishGodFxEffect() {
    if (m_godFxEffects.empty()) return;
    const auto fx = m_godFxEffects.front();
    m_godFxEffects.erase(m_godFxEffects.begin());
    applyGodEffect(fx.first, fx.second);
}

void Game::applyGodEffect(int pi, int gid) {
    if (pi < 0 || pi >= (int)m_players.size() || gid <= 0 || gid > 15) return;
    PlayerState &p = m_players[(size_t)pi];
    if (p.godId != gid) return; // 宣告期间神明已变化/离身：不再执行旧效果
    auto giftValueReaction = [this, pi](int value) {
        // 原版 fcn_0044f230：>100 → 0；50<v<=100 → 随机 0/1；0<v<=50 → 2。
        gainReactionLine(pi, value);
    };
    switch (gid) {
    case 1:
    case 2:
    case 5:
    case 6: { // 财神/穷神：附身瞬间拉霸一次（06 §5.7），金额不乘物价指数。
        m_slotPending = true;
        m_slotGod = gid;
        m_slotPlayer = pi;
        m_slotHuman = !p.ai && p.sleepwalkDays == 0;
        if (!m_animation) {
            // 无界面（headless/截图）：按电脑的拉杆帧 39 立即重放。
            SlotRun run = runSlotMachine([this]() { return nextRandom(); }, gid == 2 || gid == 6, 39);
            m_slotPending = false;
            applySlotResult(gid, pi, run.amount);
        }
        break;
    }
    case 3: {
        const int cid = giveRandomCard(pi);
        if (cid > 0) {
            pushPassiveAnnounce(0, std::string(kGodNames[3]) + "附身\n\n得到" +
                                       kCardNames[cid] + "！", 1500);
            giftValueReaction(cardPrice(cid));
        }
        break;
    }
    case 4: {
        const int c1 = giveRandomCard(pi);
        const int c2 = giveRandomCard(pi);
        if (c1 > 0 && c2 > 0) {
            pushPassiveAnnounce(0, std::string(kGodNames[4]) + "附身\n\n得到" +
                                       kCardNames[c1] + "及" + kCardNames[c2] + "！", 1500);
            giftValueReaction(cardPrice(c1) + cardPrice(c2));
        } else if (c1 > 0) {
            pushPassiveAnnounce(0, std::string(kGodNames[4]) + "附身\n\n得到" +
                                       kCardNames[c1] + "！", 1500);
            giftValueReaction(cardPrice(c1));
        }
        break;
    }
    case 7: {
        // 原版 _rich4_player_drop_random_card：rand()%card_num 选槽，再 consume 该槽实际卡片
        int total = 0;
        for (int s = 0; s < 15; ++s)
            if (p.cards[s] != 0) ++total;
        if (total > 0) {
            int s = (int)(nextRandom() % total);
            const int cid = p.cards[s];
            if (cid > 0) {
                consumeCard(pi, cid);
                pushPassiveAnnounce(0, std::string(kGodNames[7]) + "附身\n\n遺失" +
                                           kCardNames[cid] + "！", 1500);
            }
        }
        break;
    }
    case 8: {
        // 原版 _rich4_player_drop_half_the_card：卡片数 >1 时，按递增下标直接 consume
        // cards[k]（consume 会把后续卡片前移），共丢弃 card_num/2 张。
        int total = 0;
        for (int s = 0; s < 15; ++s)
            if (p.cards[s] != 0) ++total;
        const int lose = total / 2;
        for (int k = 0; k < lose; ++k) {
            const int cid = p.cards[k];
            if (cid > 0) consumeCard(pi, cid);
        }
        if (lose > 0)
            pushPassiveAnnounce(0, std::string(kGodNames[8]) +
                                       "附身\n\n遺失一半卡片！", 1500);
        break;
    }
    case 15:
        for (int s = 0; s < 15; ++s) p.cards[s] = 0;
        for (int t = 1; t <= 13; ++t) p.tools[t] = 0;
        break;
    default:
        break;
    }
}

void Game::detachGod(int pi, bool quiet) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    const int gid = p.godId;
    if (gid <= 0) return;
    if (!quiet && p.hotelDays == 0 && p.transitDays == 0 && p.prisonDays == 0 && p.hospitalDays == 0) {
        m_godLeaveActive = true;
        m_godLeaveT = 0.0;
        m_godLeaveType = gid;
        m_godLeaveX = p.x;
        m_godLeaveY = p.y;
        m_log.push_back("[god-leave] type=" + std::to_string(gid));
    }
    for (int i = (int)m_objects.size() - 1; i >= 0; --i) {
        if (m_objects[(size_t)i].host == pi && m_objects[(size_t)i].type == gid)
            m_objects.erase(m_objects.begin() + i);
    }
    p.godId = 0;
    p.godDays = 0;
    // M2.40：原版 _rich4_detach_god（rich4_gods.asm:154-240）在玩家不在旅馆/消失/坐牢/住院
    // （原版 +0x32 dword 为 0）时播放神明离开/回收物件动画音效 ref_004823e2=Effect#54。
    if (p.hotelDays == 0 && p.transitDays == 0 && p.prisonDays == 0 && p.hospitalDays == 0)
        pushSfx(54);
    // 原版 _rich4_detach_god 只对 5/6/7/8/15 播坏神离身台词（event_strings+92），无自创提示。
    if (!quiet && (gid == 5 || gid == 6 || gid == 7 || gid == 8 || gid == 15))
        eventReactionLine(pi, 2, 23); // 坏神离身
    if (gid >= 1 && gid <= 12) {
        const int partner = (gid % 2 == 1) ? gid + 1 : gid - 1;
        spawnGodObject(partner, p.node);
    }
}

void Game::handleGodArrival(PlayerState &p, bool stop) {
    // M2.98（用户要求）：地图上的神明/礼物/宝箱/恶犬只在玩家真正停下（到达终点或被
    // 路障拦下）时触发；仅从格子上经过不触发。路障本身仍由 handleArrival 在路过时
    // 拦停。路障/地雷/落地的定时炸弹按各自规则（见 handleArrival）。
    if (!stop) return;
    if (!m_map) return;
    const int pi = (int)(&p - m_players.data());
    if (pi < 0 || pi >= (int)m_players.size() || !p.active) return;
    for (int i = 0; i < (int)m_objects.size(); ++i) {
        MapObject &o = m_objects[(size_t)i];
        if (o.node != p.node || o.host >= 0) continue;
        const int type = o.type;
        if (type < 1 || type > 15) continue;
        if (type == 11) { // 惡犬：步行者被咬（毁车 + 住院 3 天），随后轮换为土地公
            // 06 §5.6：无论步行还是骑车/开车，先移除惡犬并在远处放出土地公；仅步行者会受伤。
            removeObjectAt(i, false);
            spawnGodObject(12, p.node);
            if (p.vehicle == 0) {
                destroyVehicle(pi);
                queueFxAnim(532, 93, 0, 40); // Data#532 白煙打鬥 + Effect#93（11-map-effects §4.2）
                addDaysHospital(pi, 3);
            } else {
                queueFxAnim(552, 85, 0, 40); // Data#552 騎車被狗追 + Effect#85（無損失）
            }
            return;
        }
        if (type == 13) { // 礼物：随机道具
            std::vector<int> pool;
            for (int t = 1; t <= 8; ++t)
                for (int k = 0; k < m_toolPool[t]; ++k) pool.push_back(t);
            // 06 §5.6：道具池为空时不拾取（礼物留在原地）。
            if (pool.empty()) continue;
            int t = pool[(size_t)(nextRandom() % (int)pool.size())];
            if (!receiveTool(pi, t)) continue;
            pushSfx(35); // 礼物（Map slot 6 → Effect#35）
            removeObjectAt(i, false);
            pushPassiveAnnounce(0, std::string("得到") + kToolNames[t] + "！", 1500);
            gainReactionLine(pi, toolPrice(t));
            return;
        }
        if (type == 14) { // 宝箱：+500 点券
            removeObjectAt(i, false);
            p.points += 500;
            pushSfx(36); // 宝箱（Map slot 7 → Effect#36）
            pushPassiveAnnounce(0, "得到５００點券！", 1500);
            eventReactionLine(pi, 0, 0);
            return;
        }
        // 可附身：1..10、12、15
        if ((type >= 1 && type <= 10) || type == 12 || type == 15) {
            removeObjectAt(i, false);
            attachGod(pi, type);
            return;
        }
    }
}

void Game::applyLandingGod(PlayerState &p) {
    if (!m_map) return;
    const int pi = (int)(&p - m_players.data());
    if (pi < 0 || pi >= (int)m_players.size()) return;
    if (!p.active) return;
    const int gid = p.godId;
    if (gid != 9 && gid != 10 && gid != 12) return;
    // 前提（06 §5.5）：玩家不在旅馆等状态中，且未出局。停宿他人旅馆后已在住宿中，原版土地公不收旅馆。
    if (p.hotelDays > 0 || p.hospitalDays > 0 || p.prisonDays > 0 || p.transitDays > 0) return;
    if (p.node <= 0 || p.node >= (int)m_map->nodes.size()) return;
    const uint32_t ref = m_map->nodes[(size_t)p.node].typeAndIdx;
    const bool land = ref >= 2001 && ref < 4000;
    const bool fac = ref >= 4001 && ref < 6000;
    if (!land && !fac) return;
    if (gid == 9) { // 天使：免费加盖一层（含 level 0 设施，fcn_0040b110）
        magicUpgradeAtNode(pi, true);
    } else if (gid == 10) { // 恶魔：拆掉一层
        uint8_t owner = 0;
        if (land) {
            int idx = (int)ref - 2000;
            if (idx < 1 || idx >= (int)m_lands.size()) return;
            const Land &l = m_lands[(size_t)idx];
            if (!(l.level > 0 || l.isChain)) return;
            owner = l.owner;
        } else {
            int idx = (int)ref - 4000;
            if (idx < 1 || idx >= (int)m_facilities.size()) return;
            const Facility &f = m_facilities[(size_t)idx];
            if (!(f.level > 0)) return;
            owner = f.owner;
        }
        if (owner >= 1 && owner <= 4)
            updateHostility((int)owner - 1, pi, 30LL * m_priceIndex);
        damageOneLevelAtNode(ref);
        pushPassiveAnnounce(0, "小惡魔顯靈\n\n拆毀一層房屋！", 1500);
    } else if (gid == 12) { // 土地公：强占土地/房产; 取得后讯息框「土地公顯靈\n\n強佔土地！」+ event[0]
        bool seized = false;
        if (land) {
            int idx = (int)ref - 2000;
            if (idx >= 1 && idx < (int)m_lands.size()) {
                Land &l = m_lands[(size_t)idx];
                if (l.owner != (uint8_t)(pi + 1)) {
                    if (l.owner) {
                        const long long amt = (long long)l.price * m_priceIndex * (l.level + 2) / 5;
                        updateHostility((int)l.owner - 1, pi, amt);
                    }
                    const bool wasUnowned = (l.owner == 0);
                    l.owner = (uint8_t)(pi + 1);
                    if (wasUnowned) l.expire = landExpireDate();
                    seized = true;
                }
            }
        } else {
            int idx = (int)ref - 4000;
            if (idx >= 1 && idx < (int)m_facilities.size()) {
                Facility &f = m_facilities[(size_t)idx];
                if (f.owner != (uint8_t)(pi + 1)) {
                    if (f.owner) {
                        const long long amt = (long long)f.landPrice * m_priceIndex * (f.level + 2) / 5;
                        updateHostility((int)f.owner - 1, pi, amt);
                    }
                    const bool wasUnowned = (f.owner == 0);
                    f.owner = (uint8_t)(pi + 1);
                    if (wasUnowned) f.expire = landExpireDate();
                    seized = true;
                }
            }
        }
        if (seized) {
            pushPassiveAnnounce(0, "土地公顯靈\n\n強佔土地！", 1500);
            eventReactionLine(pi, 0, 0);
        }
    }
}

void Game::applyLandingGodOnce(PlayerState &p) {
    if (m_landingGodApplied) return;
    m_landingGodApplied = true;
    applyLandingGod(p);
}

void Game::debugGiveGod(int gid) {
    if (!m_players.empty()) attachGod(m_current, gid);
}

void Game::debugStand(int node) {
    if (m_players.empty() || !m_map || node <= 0 || node >= (int)m_map->nodes.size()) return;
    PlayerState &p = m_players[(size_t)m_current];
    p.node = node;
    p.lastNode = 0;
    p.x = m_map->nodes[(size_t)node].x;
    p.y = m_map->nodes[(size_t)node].y;
}

void Game::debugStandPlayer(int pi, int node) {
    if (pi < 0 || pi >= (int)m_players.size() || !m_map || node <= 0 || node >= (int)m_map->nodes.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    p.node = node;
    p.lastNode = 0;
    p.x = m_map->nodes[(size_t)node].x;
    p.y = m_map->nodes[(size_t)node].y;
}

void Game::debugSetLandOwner(int idx, int owner, int level) {
    if (!m_map || idx <= 0 || idx >= (int)m_lands.size()) return;
    Land &l = m_lands[(size_t)idx];
    l.owner = (uint8_t)owner;
    l.level = (uint8_t)level;
}

void Game::debugSetFacilityOwner(int idx, int owner, int level, int type) {
    if (!m_map || idx <= 0 || idx >= (int)m_facilities.size()) return;
    Facility &f = m_facilities[(size_t)idx];
    f.owner = (uint8_t)owner;
    f.level = (uint8_t)level;
    f.type = (uint8_t)type;
}

void Game::debugCompany(int ci) { resolveCompany(ci); }
void Game::debugSubscribe(int ci) {
    const int slot = stockSlotOfCompany(ci);
    if (slot >= 0) companySubscribe(ci, slot);
}

void Game::debugSetCompany(int ci, int controller, int category, int baseFee) {
    if (ci <= 0 || ci >= (int)m_commercials.size()) return;
    Commercial &c = m_commercials[(size_t)ci];
    c.controller = (uint8_t)controller;
    c.category = (uint8_t)category;
    c.baseFee = (uint16_t)baseFee;
}

void Game::debugAttachBomb(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    MapObject o;
    o.type = 18;
    o.node = m_players[(size_t)pi].node;
    o.dir = 0;
    o.host = pi;
    o.timer = 38;
    m_objects.push_back(o);
}

void Game::handleArrival(PlayerState &p, bool &stop) {
    if (!m_map) return;
    const int pi = (int)(&p - m_players.data());
    if (pi < 0 || pi >= (int)m_players.size()) return;
    const bool wasStopping = stop;
    const int node = p.node;
    const MapNode &n = (node >= 0 && node < (int)m_map->nodes.size()) ? m_map->nodes[(size_t)node] : m_map->nodes[0];

    // 工程車：经过 / 停留时拆除他人建筑（05 §3.12）。
    if (p.vehicle == 3) engineeringDemolish(p);

    // 01 §7.1 第 2 步：停在乞丐（已破产仍留在原地者）所在节点时施舍 1000×物价指数，
    // 钱付给系统（计入乐透奖池），随后乞丐被移到远处随机空节点。
    if (wasStopping) {
        int beggar = -1;
        for (int k = 0; k < (int)m_players.size(); ++k) {
            if (k == pi) continue;
            const PlayerState &q = m_players[(size_t)k];
            if (q.bankrupt && q.node == node && (q.x != 0 || q.y != 0)) {
                beggar = k;
                break;
            }
        }
        if (beggar >= 0) {
            const int alms = 1000 * std::max(0, m_priceIndex);
            m_log.push_back("alms p" + std::to_string(pi) + " -> beggar p" + std::to_string(beggar) + " " +
                            std::to_string(alms));
            pushPassiveAnnounce(0, "施捨給乞丐\n\n" + std::to_string(alms) + "元", 1500);
            moveBeggar(beggar, node);
            if (alms > 0) transfer(pi, -1, alms, 0);
            if (!p.active) {
                m_steps = 0;
                m_bankruptEndTurn = true;
                stop = true;
                return;
            }
        }
    }

    // 定時炸彈：每经过一格 -1；归零爆炸 → 降级脚下建筑、毁车、住院 5 天；否则转移给同节点尚无炸弹的玩家。
    for (int i = 0; i < (int)m_objects.size(); ++i) {
        MapObject &o = m_objects[(size_t)i];
        if (o.type != 18 || o.host != pi) continue;
        if (o.timer > 0) --o.timer;
        if (o.timer <= 0) {
            m_objectForcedStop = true;
            removeObjectAt(i, true);
            uint32_t ref = n.typeAndIdx;
            if (ref >= 2001 && ref < 4000) {
                int idx = (int)ref - 2000;
                if (idx >= 1 && idx < (int)m_lands.size()) downgradeLand(idx);
            } else if (ref >= 4001 && ref < 6000) {
                int idx = (int)ref - 4000;
                if (idx >= 1 && idx < (int)m_facilities.size()) downgradeFacility(idx);
            }
            destroyVehicle(pi);
            queueFxAnim(525, 82, 0, 40); // Data#525 小爆炸 + Effect#82（定時炸彈爆炸）
            // 原版：爆炸后先以乞丐（倒地）姿态留在原地，救护车抵达后再送医。
            p.spriteSlot = 18;
            addDaysHospital(pi, 5);
            m_steps = 0;
            stop = true;
            return;
        }
        int best = -1;
        for (int k = 0; k < (int)m_players.size(); ++k) {
            if (k == pi) continue;
            const PlayerState &q = m_players[(size_t)k];
            if (!q.active || q.node != node) continue;
            if (q.hotelDays > 0 || q.hospitalDays > 0 || q.prisonDays > 0 || q.transitDays > 0) continue;
            if (hasBomb(k)) continue;
            if (best < 0) best = k;
        }
        if (best >= 0) {
            o.host = best;
            o.node = node;
        }
        break;
    }

    // 路上的放置物（16 路障 / 17 地雷 / 18 落地的定時炸彈）
    int oi = objectAtNode(node);
    if (oi >= 0) {
        int type = m_objects[(size_t)oi].type;
        if (type == 16) {
            // 2026-12-31 用户反馈：路障拦停后仍要结算所在地块（例如命运）。
            m_roadblockForcedLand = true;
            removeObjectAt(oi, true);
            m_steps = 0;
            stop = true;
            toolReactionLine(pi, 1, 14); // 15-reactions §3.5 被路障拦下
        } else if (type == 17 && wasStopping) {
            m_objectForcedStop = true;
            removeObjectAt(oi, true);
            destroyVehicle(pi);
            queueFxAnim(525, 82, 0, 40); // Data#525 小爆炸 + Effect#82（踩地雷）
            toolReactionLine(pi, 1, 15); // 踩地雷
            addDaysHospital(pi, 3);
            m_steps = 0;
            stop = true;
        } else if (type == 18 && wasStopping) {
            // 在地面上的定時炸彈：无人携带时停在其上（05 §3.4）
            m_objects[(size_t)oi].host = pi;
            m_objects[(size_t)oi].node = node;
            m_objects[(size_t)oi].timer = 38;
            toolReactionLine(pi, 2, 16); // 捡到定時炸彈
        }
    }
    handleGodArrival(p, stop);
}

void Game::handleDollArrival() {
    if (!m_map) return;
    for (int i = (int)m_objects.size() - 1; i >= 0; --i) {
        MapObject &o = m_objects[(size_t)i];
        if (o.host >= 0 || o.node != m_dollNode) continue;
        const int type = o.type;
        if (type >= 1 && type <= 18) {
            double vx = m_dollX1 - m_dollX0, vy = m_dollY1 - m_dollY0;
            const double len = std::hypot(vx, vy);
            if (len > 1e-6) { vx /= len; vy /= len; }
            else { vx = 1.0; vy = 0.0; }
            const MapNode &nn = m_map->nodes[(size_t)m_dollNode];
            m_pushActive = true;
            m_pushType = type;
            m_pushDir = m_dollDir;
            m_pushFromX = nn.x;
            m_pushFromY = nn.y;
            m_pushToX = nn.x + vx * 64.0;
            m_pushToY = nn.y + vy * 64.0;
            m_pushT = 0.0;
        }
        removeObjectAt(i, true);
        // 06 §5.2：地图上 1..12 的神明被移除时，在远处放出同一对里的另一半
        if (type >= 1 && type <= 12) {
            const int partner = (type % 2 == 1) ? type + 1 : type - 1;
            spawnGodObject(partner, m_dollNode);
        }
    }
}

void Game::cancelPick() {
    if (m_phase != Phase::PickTarget) return;
    if (m_pickCompany > 0) {
        int ci = m_pickCompany;
        m_pickCompany = 0;
        if (ci >= 1 && ci < (int)m_commercials.size()) {
            Commercial &cm = m_commercials[(size_t)ci];
            if (cm.controller != m_current + 1) {
                int fee = 1000 * m_priceIndex;
                const PlayerState &ow = m_players[(size_t)std::clamp((int)cm.controller - 1, 0, (int)m_players.size() - 1)];
                pushPassiveAnnounce(0, companyFeeMessage(cm, ow, fee, "工程費"), 1500);
                transfer(m_current, 100 + ci, fee, 0);
                companyFeeReaction(m_current, fee);
            }
            m_phase = Phase::Settle;
            m_timer = 0;
            int slot = stockSlotOfCompany(ci);
            if (slot >= 0) companySubscribe(ci, slot);
        } else {
            m_phase = Phase::Settle;
            m_timer = 0;
        }
        if (m_phase != Phase::Ask && m_current >= 0 && m_current < (int)m_players.size())
            applyLandingGodOnce(m_players[(size_t)m_current]);
        return;
    }
    if (m_pickCard > 0) {
        m_pickCard = 0;
        m_phase = Phase::Idle;
        m_timer = 0;
        return;
    }
    if (m_pickTool == 11 && m_pickStage == 1) { // 傳送機：取消目的地，回到选源
        m_pickStage = 0;
        m_pickSrc = 0;
        return;
    }
    m_pickTool = 0;
    m_pickStage = 0;
    m_pickSrc = 0;
    m_phase = Phase::Idle;
    m_timer = 0;
}

std::vector<int> Game::pickCandidates() const {
    std::vector<int> out;
    if (m_phase != Phase::PickTarget || !m_map) return out;
    if (m_pickCompany > 0) { // 类别 11 建设服务：任意住宅用地/商业设施（他人的、无主的也可选）
        for (int i = 1; i < (int)m_lands.size(); ++i) out.push_back(2000 + i);
        for (int i = 1; i < (int)m_facilities.size(); ++i) out.push_back(4000 + i);
        return out;
    }
    if (m_pickCard > 0) return cardTargetList(m_pickCard);
    if (m_pickTool >= 2 && m_pickTool <= 4) {
        for (int ni = 1; ni < (int)m_map->nodes.size(); ++ni) {
            if (objectAtNode(ni) >= 0) continue;
            bool occ = false;
            for (const auto &q : m_players)
                if (q.active && q.node == ni) { occ = true; break; }
            if (!occ) out.push_back(ni);
        }
    } else if (m_pickTool == 9) {
        for (int i = 1; i < (int)m_lands.size(); ++i)
            if (m_lands[(size_t)i].level < 5) out.push_back(2000 + i);
        for (int i = 1; i < (int)m_facilities.size(); ++i) {
            const Facility &f = m_facilities[(size_t)i];
            int mx = (f.type == 0 || f.type == 3) ? 1 : 5;
            if (f.level == 0 || f.level < mx) out.push_back(4000 + i);
        }
    } else if (m_pickTool == 7 || m_pickTool == 13) {
        // 05 §3.6：飞弹/核弹可卷动地图并点选任意实例；空格子也可作为落点。
        for (int ni = 1; ni < (int)m_map->nodes.size(); ++ni) out.push_back(ni);
        for (int i = 1; i < (int)m_lands.size(); ++i) out.push_back(2000 + i);
        for (int i = 1; i < (int)m_facilities.size(); ++i) out.push_back(4000 + i);
        for (int k = 0; k < (int)m_players.size(); ++k)
            if (m_players[(size_t)k].active) out.push_back(0x8000 | (1 << k));
        for (int oi = 0; oi < (int)m_objects.size(); ++oi) out.push_back(0x8000 | ((oi + 1) << 8));
    } else if (m_pickTool == 11) {
        if (m_pickStage == 0) { // 源：用地、设施、人物、对象（附身对象折算为宿主人物）
            for (int i = 1; i < (int)m_lands.size(); ++i) out.push_back(2000 + i);
            for (int i = 1; i < (int)m_facilities.size(); ++i) out.push_back(4000 + i);
            for (int k = 0; k < (int)m_players.size(); ++k) {
                const PlayerState &q = m_players[(size_t)k];
                if (q.active && q.x != 0) out.push_back(0x8000 | (1 << k));
            }
            for (int oi = 0; oi < (int)m_objects.size(); ++oi) {
                const MapObject &o = m_objects[(size_t)oi];
                if (o.host >= 0) continue; // 附身对象由宿主代表
                int node = o.node;
                if (node >= 1 && node < (int)m_map->nodes.size()) {
                    const MapNode &n = m_map->nodes[(size_t)node];
                    // 只能在视口可见范围内（由 main 的投影过滤）
                    (void)n;
                    out.push_back(0x8000 | ((oi + 1) << 8));
                }
            }
        } else {
            int src = m_pickSrc;
            if (src >= 2001 && src < 4000) {
                for (int i = 1; i < (int)m_lands.size(); ++i) {
                    const Land &l = m_lands[(size_t)i];
                    if (l.owner == 0 && l.level == 0) out.push_back(2000 + i);
                }
            } else if (src >= 4001 && src < 6000) {
                for (int i = 1; i < (int)m_facilities.size(); ++i) {
                    const Facility &f = m_facilities[(size_t)i];
                    if (f.owner == 0 && f.level == 0) out.push_back(4000 + i);
                }
            } else {
                for (int ni = 1; ni < (int)m_map->nodes.size(); ++ni) {
                    const MapNode &n = m_map->nodes[(size_t)ni];
                    if (n.typeAndIdx != 0) continue;
                    if (objectAtNode(ni) >= 0) continue;
                    bool occ = false;
                    for (const auto &q : m_players)
                        if (q.active && q.x != 0 && q.node == ni) { occ = true; break; }
                    if (!occ) out.push_back(ni);
                }
            }
        }
    }
    return out;
}

void Game::saveSnapshot() {
    if (m_current < 0 || m_current >= 4) return;
    if ((int)m_snapshots.size() < 4) m_snapshots.resize(4);
    Snapshot &s = m_snapshots[(size_t)m_current];
    s.valid = true;
    s.players = m_players;
    s.lands = m_lands;
    s.facilities = m_facilities;
    s.objects = m_objects;
    std::copy(m_cardPool, m_cardPool + 31, s.cardPool);
    std::copy(m_toolPool, m_toolPool + 9, s.toolPool);
    s.priceIndex = m_priceIndex;
    s.fund = m_fund;
    s.day = m_day;
    s.year = m_year;
    s.month = m_month;
    s.dayOfMonth = m_dayOfMonth;
    s.lotteryPool = m_lotteryPool;
    std::copy(m_lotteryOwner, m_lotteryOwner + 36, s.lotteryOwner);
    s.fateDeck = m_fateDeck;
    s.newsDeck = m_newsDeck;
    s.fatePtr = m_fatePtr;
    s.newsPtr = m_newsPtr;
    s.rng = m_rng;
    s.current = m_current;
    s.stocks = m_stocks;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 12; ++j) s.playerStocks[i][j] = m_playerStocks[i][j];
    s.commercials = m_commercials;
    for (int i = 0; i < 12; ++i)
        for (int j = 0; j < 144; ++j) s.history[i][j] = m_history[i][j];
    s.historyCursor = m_historyCursor;
    s.marketClosedDays = m_marketClosedDays;
    s.marketIndex = m_marketIndex;
    s.monthCount = m_monthCount;
    s.dayCount = m_dayCount;
    // M1.47：原版快照区字段
    s.baseIndex = m_baseIndex;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 7; ++j) s.trade[i][j] = m_trade[i][j];
    s.original = false;
}

void Game::restoreSnapshot(int slot) {
    if (slot < 0 || slot >= (int)m_snapshots.size() || !m_snapshots[(size_t)slot].valid) return;
    const Snapshot &s = m_snapshots[(size_t)slot];
    m_players = s.players;
    m_lands = s.lands;
    m_facilities = s.facilities;
    m_objects = s.objects;
    std::copy(s.cardPool, s.cardPool + 31, m_cardPool);
    std::copy(s.toolPool, s.toolPool + 9, m_toolPool);
    m_priceIndex = s.priceIndex;
    m_day = s.day;
    m_year = s.year;
    m_month = s.month;
    m_dayOfMonth = s.dayOfMonth;
    m_lotteryPool = s.lotteryPool;
    std::copy(s.lotteryOwner, s.lotteryOwner + 36, m_lotteryOwner);
    m_fateDeck = s.fateDeck;
    m_newsDeck = s.newsDeck;
    m_fatePtr = s.fatePtr;
    m_newsPtr = s.newsPtr;
    m_stocks = s.stocks;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 12; ++j) m_playerStocks[i][j] = s.playerStocks[i][j];
    m_commercials = s.commercials;
    for (int i = 0; i < 12; ++i)
        for (int j = 0; j < 144; ++j) m_history[i][j] = s.history[i][j];
    m_historyCursor = s.historyCursor;
    m_marketClosedDays = s.marketClosedDays;
    m_marketIndex = s.marketIndex;
    m_monthCount = s.monthCount;
    m_dayCount = s.dayCount;
    // M1.47：原版快照区字段。原版快照不含 fund/current/rng/趋势，来自原版快照区的槽不改这三项。
    m_baseIndex = s.baseIndex;
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 7; ++j) m_trade[i][j] = s.trade[i][j];
    if (!s.original) {
        m_fund = s.fund;
        m_rng = s.rng;
        m_current = s.current;
    }
    if (!m_players.empty()) {
        PlayerState &cp = m_players[(size_t)m_current];
        cp.origDice = std::clamp(cp.origDice, 1, vehicleDiceMax(cp));
        m_diceCount = cp.origDice;
    }
}

bool Game::applyTeleport(int src, int dst) {
    // returns true when the teleported player is the current player and a landing was triggered.
    if (!m_map) return false;
    if (src >= 2001 && src < 4000 && dst >= 2001 && dst < 4000) {
        int si = src - 2000, di = dst - 2000;
        if (si < 1 || si >= (int)m_lands.size() || di < 1 || di >= (int)m_lands.size()) return false;
        const Land &s = m_lands[(size_t)si];
        Land &d = m_lands[(size_t)di];
        d.owner = s.owner;
        d.level = s.level;
        d.isChain = s.isChain;
        d.expire = s.expire;
        d.tmpState = s.tmpState;
        d.lastToll = s.lastToll;
        Land &sr = m_lands[(size_t)si];
        sr.owner = 0;
        sr.level = 0;
        sr.isChain = 0;
        sr.expire = 0;
        sr.tmpState = 0;
        sr.lastToll = 0;
        return false;
    }
    if (src >= 4001 && src < 6000 && dst >= 4001 && dst < 6000) {
        int si = src - 4000, di = dst - 4000;
        if (si < 1 || si >= (int)m_facilities.size() || di < 1 || di >= (int)m_facilities.size()) return false;
        const Facility &s = m_facilities[(size_t)si];
        Facility &d = m_facilities[(size_t)di];
        d.type = s.type;
        d.owner = s.owner;
        d.level = s.level;
        d.expire = s.expire;
        d.tmpState = s.tmpState;
        d.lastFee = s.lastFee;
        Facility &sr = m_facilities[(size_t)si];
        sr.type = 0;
        sr.owner = 0;
        sr.level = 0;
        sr.expire = 0;
        sr.tmpState = 0;
        sr.lastFee = 0;
        return false;
    }
    if (src >= 0x8000 && (src & 0xff) != 0) {
        int k = 0;
        while (k < 8 && !(src & (1 << k))) ++k;
        if (k >= (int)m_players.size()) return false;
        if (dst < 1 || dst >= (int)m_map->nodes.size()) return false;
        PlayerState &q = m_players[(size_t)k];
        const MapNode &dn = m_map->nodes[(size_t)dst];
        const MapNode &on = m_map->nodes[(size_t)q.node];
        int exits[4], exDir[4], nc = 0;
        for (int j = 0; j < 4; ++j) {
            int nb = dn.adj[j];
            if (nb == 0) continue;
            if (dn.state & (0x40000000u >> j)) continue;
            const MapNode &nn = m_map->nodes[(size_t)nb];
            exits[nc] = nb;
            exDir[nc] = directionBetween(dn.x, dn.y, nn.x, nn.y);
            ++nc;
        }
        int best = -1, bestDiff = 99;
        for (int i = 0; i < nc; ++i) {
            int diff = std::abs(exDir[i] - q.dir);
            if (diff > 4) diff = 8 - diff;
            if (diff < bestDiff) { bestDiff = diff; best = i; }
        }
        int other = best;
        for (int i = 0; i < nc; ++i)
            if (i != best) { other = i; break; }
        if (best >= 0) q.lastNode = exits[other];
        q.node = dst;
        q.x = dn.x;
        q.y = dn.y;
        if (best >= 0) q.dir = exDir[best];
        for (auto &o : m_objects) {
            if (o.host == k && o.host >= 0) o.node = dst; // 身上的对象跟随
        }
        (void)on;
        bool self = (k == m_current);
        if (self) {
            if (!q.ai) saveSnapshot(); // 传送自己前存時光機快照
            m_steps = 0;
            m_phase = Phase::Settle;
            m_phaseLeft = 0;
            m_timer = 0;
            resolveLanding();
            return true;
        }
        return false;
    }
    if (src >= 0x8000) {
        int oi = ((src & 0x7fff) >> 8) - 1;
        if (oi < 0 || oi >= (int)m_objects.size()) return false;
        if (dst < 1 || dst >= (int)m_map->nodes.size()) return false;
        MapObject &o = m_objects[(size_t)oi];
        const MapNode &dn = m_map->nodes[(size_t)dst];
        int dir = 0;
        for (int j = 0; j < 4; ++j) {
            if (dn.adj[j] == 0) continue;
            const MapNode &nn = m_map->nodes[(size_t)dn.adj[j]];
            dir = directionBetween(dn.x, dn.y, nn.x, nn.y);
            break;
        }
        o.node = dst;
        o.dir = dir;
        return false;
    }
    return false;
}

void Game::applyMissile(double tx, double ty, bool nuclear) {
    Projection proj;
    proj.setRotation(m_viewRot);
    proj.zoom = m_viewZoom;
    const int half = nuclear ? 220 : 100;
    auto inside = [&](double wx, double wy) -> bool {
        int sx = 0, sy = 0;
        proj.worldToScreen(tx, ty, wx, wy, sx, sy);
        return std::abs(sx - (int)Projection::kCenterX) <= half && std::abs(sy - (int)Projection::kCenterY) <= half;
    };
    for (int i = 1; i < (int)m_lands.size(); ++i) {
        Land &l = m_lands[(size_t)i];
        if (l.level > 0 && inside(l.x, l.y)) downgradeLand(i);
    }
    for (int i = 1; i < (int)m_facilities.size(); ++i) {
        Facility &f = m_facilities[(size_t)i];
        if (f.level > 0 && inside(f.x, f.y)) downgradeFacility(i);
    }
    for (int k = 0; k < (int)m_players.size(); ++k) {
        PlayerState &q = m_players[(size_t)k];
        if (!q.active) continue;
        if (q.hotelDays > 0 || q.hospitalDays > 0 || q.prisonDays > 0 || q.transitDays > 0) continue;
        if (!inside(q.x, q.y)) continue;
        destroyVehicle(k);
        addDaysHospital(k, 3);
    }
    for (int i = (int)m_objects.size() - 1; i >= 0; --i) {
        if (!m_map || i >= (int)m_objects.size()) continue;
        const int otype = m_objects[(size_t)i].type;
        const int onode = m_objects[(size_t)i].node;
        if (m_objects[(size_t)i].host >= 0) continue;
        if (onode < 1 || onode >= (int)m_map->nodes.size()) continue;
        const MapNode &nd = m_map->nodes[(size_t)onode];
        if (!inside(nd.x, nd.y)) continue;
        removeObjectAt(i, true);
        // 06 §5.2：神明被飛彈/核弹波及移除时，在远处放出同一对里的另一半
        if (otype >= 1 && otype <= 12) {
            const int partner = (otype % 2 == 1) ? otype + 1 : otype - 1;
            spawnGodObject(partner, onode);
        }
    }
}

bool Game::pickAt(int instance, double wx, double wy) {
    if (m_phase != Phase::PickTarget || !m_map || m_players.empty()) return false;
    PlayerState &p = m_players[(size_t)m_current];
    if (m_pickCompany > 0) {
        int ci = m_pickCompany;
        bool isLand = (instance >= 2001 && instance < 4000 &&
                       instance - 2000 >= 1 && instance - 2000 < (int)m_lands.size());
        bool isFac = (instance >= 4001 && instance < 6000 &&
                      instance - 4000 >= 1 && instance - 4000 < (int)m_facilities.size());
        if (!isLand && !isFac) return false;
        if (ci < 1 || ci >= (int)m_commercials.size()) { m_pickCompany = 0; return false; }
        m_pickCompany = 0;
        Commercial &cm = m_commercials[(size_t)ci];
        const bool controller = (cm.controller == m_current + 1);
        bool capped = false;
        bool built = freeBuildAt(instance, capped);
        if (m_phase == Phase::Ask && m_askKind == AskKind::FacilityType) {
            // 人类空地设施类型选单（原版 fcn_0040b110 → fcn_00440aac 同步返回后再继续）
            m_askFreeCompany = ci;
            m_askFreeSecond = controller;
            m_askFreeTool9 = false;
            return true;
        }
        finishConstructionPick(ci, instance, controller, built, capped);
        return true;
    }
    if (m_pickCard > 0) {
        int cid = m_pickCard;
        if (!cardTargetValid(cid, instance)) return false;
        if (cid == 13 && !p.ai && instance >= 0x8000 && (instance & 0xff) != 0) {
            // 原版 fcn_0044192a：人类抢奪卡弹出“对方的卡片与道具”窗口
            int k = 0;
            while (k < 8 && !(instance & (1 << k))) ++k;
            if (k < (int)m_players.size() && k != m_current) {
                // 原版 rich4_card_qiangduoka.asm：选完目标立刻说抢夺台词，再打开对方的卡片/道具窗
                cardReaction(m_current, 13, 0, 3);
                m_stealTarget = k;
                m_pickCard = 0;
                m_askKind = AskKind::StealPick;
                m_askText.clear();
                m_phase = Phase::Ask;
                m_phaseLeft = 0;
                m_timer = 0;
                return true;
            }
        }
        if (!applyCardTarget(cid, instance)) return false;
        if (cid == 12) queueFxAnim(529, 97, 0, 40); // 原版拆除卡 Data#529（68 帧 × 71ms）
        consumeCard(m_current, cid);
        m_pickCard = 0;
        m_phase = Phase::Idle;
        m_timer = 0;
        return true;
    }
    if (m_pickTool >= 2 && m_pickTool <= 4) {
        if (instance < 1 || instance >= (int)m_map->nodes.size()) return false;
        const MapNode &n = m_map->nodes[(size_t)instance];
        // 2026-12-31 用户反馈：路障可放在空地/商店等任意空闲道路节点。
        if (m_pickTool != 2 && n.typeAndIdx != 0) return false;
        if (objectAtNode(instance) >= 0) return false;
        for (const auto &q : m_players)
            if (q.active && q.node == instance) return false;
        MapObject o;
        o.type = m_pickTool == 2 ? 16 : (m_pickTool == 3 ? 17 : 18);
        o.node = instance;
        o.dir = 0;
        o.host = -1;
        o.timer = 0;
        m_objects.push_back(o);
        const int tid = m_pickTool;
        consumeTool(m_current, tid, false);
        // M2.39：原版放置音效（rich4_tool_luzhang/dilei/dingshizhadan.asm）：
        // 路障 ref_0048236a=Effect#33，地雷 ref_00482372=Effect#34，定時炸彈 ref_0048235a=Effect#10
        pushSfx(tid == 2 ? 33 : (tid == 3 ? 34 : 10));
        m_pickTool = 0;
        m_phase = Phase::Idle;
        m_timer = 0;
        // M2.41：原版放置后只播放置音效，不显示自创完成气泡
        return true;
    }
    if (m_pickTool == 9) {
        bool tool9Upgraded = false;
        if (instance >= 2001 && instance < 4000) {
            int idx = instance - 2000;
            if (idx < 1 || idx >= (int)m_lands.size()) return false;
            Land &l = m_lands[(size_t)idx];
                if (l.level < 5) {
                    ++l.level;
                    if (l.level == 5) queueUpgradeFireworks();
                    tool9Upgraded = true;
            } else {
            }
        } else if (instance >= 4001 && instance < 6000) {
            int idx = instance - 4000;
            if (idx < 1 || idx >= (int)m_facilities.size()) return false;
            Facility &f = m_facilities[(size_t)idx];
            int mx = (f.type == 0 || f.type == 3) ? 1 : 5;
            if (f.level == 0) {
                if (!p.ai) {
                    // 原版 fcn_0040b110：人类先弹设施类型选单（fcn_00440aac）
                    m_askKind = AskKind::FacilityType;
                    m_askIdx = idx;
                    m_askText = "\u8ACB\u9078\u64C7\u8A2D\u65BD\u985E\u5225";
                    m_phase = Phase::Ask;
                    m_phaseLeft = 0;
                    m_timer = 0;
                    m_askFreeBuild = true;
                    m_askFreeSecond = false;
                    m_askFreeCompany = 0;
                    m_askFreeTool9 = true;
                    return true;
                }
                f.type = (f.owner == (uint8_t)(m_current + 1)) ? (uint8_t)(nextRandom() % 4 + 1) : 0;
                f.level = 1;
                tool9Upgraded = true;
            } else if (f.level < mx) {
                ++f.level;
                if (f.level == 5) queueUpgradeFireworks();
                tool9Upgraded = true;
            } else {
            }
        } else {
            return false;
        }
        if (tool9Upgraded) queueFxAnim(553, 91, 0, 40); // 原版机器工人 Data#553（68 帧 × 57ms）
        consumeTool(m_current, 9, true);
        m_pickTool = 0;
        m_phase = Phase::Idle;
        m_timer = 0;
        return true;
    }
    if (m_pickTool == 7 || m_pickTool == 13) {
        bool ok = false;
        if (instance >= 2001 && instance < 4000) ok = true;
        else if (instance >= 4001 && instance < 6000) ok = true;
        else if (instance >= 1 && instance < (int)m_map->nodes.size()) ok = true;
        else if (instance >= 0x8000) ok = true;
        if (!ok) return false;
        applyMissile(wx, wy, m_pickTool == 13);
        consumeTool(m_current, m_pickTool, true);
        m_pickTool = 0;
        m_phase = Phase::Idle;
        m_timer = 0;
        return true;
    }
    if (m_pickTool == 11) { // 傳送機（05 §3.9）
        if (m_pickStage == 0) {
            int src = instance;
            bool ok = false;
            if (src >= 2001 && src < 4000) {
                ok = (src - 2000) >= 1 && (src - 2000) < (int)m_lands.size();
            } else if (src >= 4001 && src < 6000) {
                ok = (src - 4000) >= 1 && (src - 4000) < (int)m_facilities.size();
            } else if (src >= 0x8000 && (src & 0xff) != 0) {
                int k = 0;
                while (k < 8 && !(src & (1 << k))) ++k;
                ok = k < (int)m_players.size() && m_players[(size_t)k].active && m_players[(size_t)k].x != 0;
            } else if (src >= 0x8000) {
                int oi = ((src & 0x7fff) >> 8) - 1;
                if (oi >= 0 && oi < (int)m_objects.size()) {
                    const MapObject &o = m_objects[(size_t)oi];
                    if (o.host >= 0 && o.host < (int)m_players.size()) {
                        src = 0x8000 | (1 << o.host); // 附身对象：源改为宿主人物
                        ok = true;
                    } else {
                        ok = true;
                    }
                }
            }
            if (!ok) return false;
            m_pickSrc = src;
            m_pickStage = 1;
            // M2.42：原版傳送機第二阶段不显示提示气泡
            return true;
        }
        // stage 1: validate destination
        int src = m_pickSrc;
        if (src >= 2001 && src < 4000) {
            if (!(instance >= 2001 && instance < 4000)) return false;
            const Land &d = m_lands[(size_t)(instance - 2000)];
            if (d.owner != 0 || d.level != 0) return false;
        } else if (src >= 4001 && src < 6000) {
            if (!(instance >= 4001 && instance < 6000)) return false;
            const Facility &d = m_facilities[(size_t)(instance - 4000)];
            if (d.owner != 0 || d.level != 0) return false;
        } else {
            if (instance < 1 || instance >= (int)m_map->nodes.size()) return false;
            const MapNode &n = m_map->nodes[(size_t)instance];
            if (n.typeAndIdx != 0) return false;
            if (objectAtNode(instance) >= 0) return false;
            for (const auto &q : m_players)
                if (q.active && q.x != 0 && q.node == instance) return false;
        }
        bool landed = applyTeleport(src, instance);
        consumeTool(m_current, 11, false); // 只有成功完成分支才消耗
        m_pickTool = 0;
        m_pickStage = 0;
        m_pickSrc = 0;
        if (!landed) {
            m_phase = Phase::Idle;
            m_timer = 0;
        }
        return true;
    }
    return false;
}

void Game::skipLotteryIntro() {
    if (m_phase != Phase::Ask || m_askKind != AskKind::Lottery) return;
    if (m_lotteryClosing != 0) return;
    if (m_lotteryIntroStage < 2) {
        // 原版 loc_0042fe8c：state<3 時左鍵先 fcn_0044ee18(1) 閉嘴並直接跳到 state3
        m_lotteryIntroStage = 2;
        m_lotteryIntroTime = 0.0;
        clearVoiceQueue();
    }
}

void Game::chooseLotto(int number) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::Lottery) return;
    if (m_lotteryClosing != 0) return; // 收尾中（原版 state>3）忽略左鍵
    PlayerState &p = m_players[(size_t)m_current];
    if (number >= 1 && number <= 36) {
        if (p.cash < 1000) {
            // 原版：现金不足也保留乐透窗，显示 #0015 约2秒后关窗
            m_lotteryClosing = 2;
            m_lotteryClosingTime = 2.0;
            m_lotteryIntroStage = 2;
            m_lotteryIntroTime = 0.0;
            enqueueVoice(15); // #15：太可惜了！您的現金不足～
            return;
        } else if (m_lotteryOwner[number - 1] != 0) {
            // 原版 fcn_0042f7fc：点到已售号码直接忽略（不出声、不关窗）
            return;
        } else {
            p.cash -= 1000;
            m_lotteryPool += 1000;
            m_lotteryOwner[number - 1] = m_current + 1;
            m_lotteryPick = number;
            pushSfx(31); // 12-audio §2.5：乐透购买付钱 Effect#31
            enqueueVoice(14); // #14：拜拜！祝您中獎！
            m_lotteryClosing = 1;
            m_lotteryClosingTime = 2.0;
            m_lotteryIntroStage = 2;
            m_lotteryIntroTime = 0.0;
            return;
        }
    } else {
        pushSfx(4); // 12-audio §2.5：乐透离开 UI[3]（Effect#4）
        enqueueVoice(16); // #16：下次再來吧！
        m_lotteryClosing = 3;
        m_lotteryClosingTime = 2.0;
        m_lotteryIntroStage = 2;
        m_lotteryIntroTime = 0.0;
        return;
    }
}

void Game::drawLottery() {
    if (m_lotteryPool <= 0) return;
    int sold = 0, maxTickets = 0;
    for (int n = 0; n < 36; ++n)
        if (m_lotteryOwner[n]) ++sold;
    if (sold == 0) return;
    for (int i = 0; i < (int)m_players.size(); ++i) {
        int c = 0;
        for (int n = 0; n < 36; ++n)
            if (m_lotteryOwner[n] == i + 1) ++c;
        maxTickets = std::max(maxTickets, c);
    }
    int number = 0;
    if (maxTickets >= 11) {
        // 有人持票 >= 11 张：从已售号码中随机抽，必有人中
        int pick = nextRandom() % sold;
        for (int n = 0; n < 36; ++n) {
            if (!m_lotteryOwner[n]) continue;
            if (pick-- == 0) {
                number = n + 1;
                break;
            }
        }
    } else {
        // 否则在 1..36 中均匀抽，中奖概率 = 已售张数 / 36
        number = nextRandom() % 36 + 1;
    }
    int winnerPlus1 = (number >= 1 && number <= 36) ? m_lotteryOwner[number - 1] : 0;
    LotteryDraw d;
    d.active = true;
    d.stage = 0;
    d.stageFrame = 0;
    d.number = number;
    d.prize = m_lotteryPool;
    d.playerCount = (int)m_players.size();
    d.winner = (winnerPlus1 > 0 && winnerPlus1 <= (int)m_players.size()) ? winnerPlus1 - 1 : -1;
    for (int n = 0; n < 36; ++n) d.owners[n] = m_lotteryOwner[n];
    m_lotteryDraw = d;
    enqueueVoice(17); // #17：嗨！又到了每月十五號樂透開獎時間～
    if (d.winner >= 0) {
        PlayerState &p = m_players[(size_t)d.winner];
        p.cash += d.prize;
        m_lotteryPool = 0;
        for (int n = 0; n < 36; ++n) m_lotteryOwner[n] = 0;
    }
    // 无人中奖：奖池与已售号码保留
}

void Game::advanceLotteryDraw() {
    LotteryDraw &d = m_lotteryDraw;
    if (!d.active) return;
    ++d.stageFrame;
    // M2.02：開獎結束後原版 state 8→9→10 依序顯示 #0035、#0036（rich4.asm 63870-63918）
    const int baseMaxStage = d.winner >= 0 ? 6 : 5;
    const int close35Stage = baseMaxStage + 1;
    const int close36Stage = baseMaxStage + 2;
    auto dur = [&](int stage) -> int {
        // M2.13：原版 fcn_0043010c 每个 50ms tick 都先 fcn_0044ee18(0) 再推进状态，
        // 所有台词状态的最短停留都是 max(2000ms, 语音长)；台词阶段至少 120 拍。
        if (stage == close35Stage || stage == close36Stage) return 120;
        switch (stage) {
        case 0: return 120;                           // #0017 hello（至少 2s）
        case 1: return 120;                           // #0018 now（至少 2s）
        // M2.16：原版 state3 進入後 counter 每 50ms +1，滿 0x14=20 拍（1s）才
        // 逐拍呼叫 fcn_00450f04 播放搖獎 FLC#16（41 幀×50ms=2050ms），
        // 共 20+41=61 拍=3050ms（rich4_ui_letou.asm:1407-1480）。
        case 2: return 183;                           // 3050ms（60Hz 3 拍 = 1 個 50ms 拍）
        case 3: return d.winner >= 0 ? 120 : 30;      // #0019/#0020+ 中奖者（至少 2s）/ 等待 500ms
        // M2.17/M2.18：原版 state5 先 inc counter 再 cmp dl,0x1e; jbe，counter 0→31 才
        // 第一次呼叫 fcn_00450f04（31 拍×50ms=1550ms，60Hz 下 93 帧，rich4_ui_letou.asm:2397-2406）。
        case 4: return d.winner >= 0 ? 93 : 120;      // victory 1550ms / #0033 sorry（至少 2s）
        // M2.18：fcn_00450f04 首次呼叫即绘制 FLC#17 帧 0，共 37 帧（0..36）逐拍播放，
        // 37 拍×50ms=1850ms（60Hz 下 111 帧，rich4.asm:15045-15145）。
        case 5: return d.winner >= 0 ? 111 : 120;     // confetti 1850ms / #0034 carry（至少 2s）
        case 6: return 120;                           // #0032 win text（至少 2s）
        }
        return 1;
    };
    if (d.stageFrame < dur(d.stage)) return;
    d.stageFrame = 0;
    ++d.stage;
    const int maxStage = close36Stage;
    if (d.stage > maxStage) {
        m_lotteryDraw = LotteryDraw();
        return;
    }
    switch (d.stage) {
    case 1:
        enqueueVoice(18); // #18：現在馬上為您開出這一期的號碼……
        break;
    case 2:
        pushSfx(57); // 摇奖机开始（Effect#57）
        break;
    case 3:
        if (d.winner >= 0) {
            enqueueVoice(19); // #19：本月份的得主是……
        }
        break;
    case 4:
        if (d.winner >= 0) {
            // M2.17：原版 state4 结尾 loc_00430485 才以 ref_00475630 得主名（#0020..#0031）
            // 启动语音并播放 Effect#58（rich4_ui_letou.asm:1728-1753），#19 播完后才揭晓。
            enqueueVoice(20 + m_players[(size_t)d.winner].character); // #20..#31：得奖者名字
            pushSfx(58); // 中奖爆炸（Effect#58）
        }
        else enqueueVoice(33);          // #33：SORRY！本月份沒有人得獎～
        break;
    case 5:
        if (d.winner < 0) enqueueVoice(34); // #34：獎金將累積到下個月……
        break;
    case 6:
        // 无人中奖时 baseMaxStage=5，stage 6/7 是收尾 #0035/#0036，不是中奖台词 #0032
        if (d.winner >= 0) enqueueVoice(32); // #32：恭喜您獨得所有獎金！
        break;
    default:
        break;
    }
    if (d.stage == close35Stage) enqueueVoice(35); // #0035：希望下次得獎者就是您！
    else if (d.stage == close36Stage) enqueueVoice(36); // #0036：行動要快喔！
}

void Game::debugGiveTicket(int player, int number) {
    if (player < 0 || player >= (int)m_players.size() || number < 1 || number > 36) return;
    if (m_lotteryOwner[number - 1] != 0) return;
    m_lotteryOwner[number - 1] = player + 1;
    m_lotteryPool += 1000;
}

void Game::debugLottery(int stage) {
    drawLottery();
    if (!m_lotteryDraw.active) return;
    const int target = std::max(0, std::min(stage, m_lotteryDraw.winner >= 0 ? 8 : 7));
    int guard = 0;
    while (m_lotteryDraw.active && m_lotteryDraw.stage < target && guard++ < 4000) advanceLotteryDraw();
    const int extra = target == 2 ? 30 : 12;
    for (int i = 0; i < extra && m_lotteryDraw.active; ++i) advanceLotteryDraw();
}

// ---- Bank (ATM / counter / loans) ----
static long long daysFromCivil(int y, int m, int d) {
    y -= (m <= 2) ? 1 : 0;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (long long)era * 146097 + (long long)doe - 719468;
}

int Game::todaySerial() const { return (int)daysFromCivil(m_year, m_month, m_dayOfMonth); }

void Game::applyBankTurnStart(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    if (!p.active) return;
    auto tick = [](int &v) {
        if (v & 0x80) v = 0;
        else if (v > 0) {
            --v;
            if (v == 0) v = 0x80;
        }
    };
    tick(p.bankRejectDays);
    tick(p.bankStopDays);
    if (p.loanDue != 0) {
        int d = p.loanDue - todaySerial();
        if (d <= 0) {
            int due = p.loan;
            // 原版 fcn_00436a5a：先显示到期强制还款提示框，再执行扣款并清零贷款/到期日。
            pushPassiveAnnounce(0, "\u8CB8\u6B3E\u5230\u671F\u65E5\n\n\u5F37\u5236\u57F7\u884C\uFF01", 1500);
            forceLoanRepay(pi, due);
            p.loan = 0;
            p.loanDue = 0;
        } else if (d == 1) {
            // 原版 fcn_00436a5a：倒计时剩1天/2天使用消息框（全角数字）。
            pushPassiveAnnounce(0, "\u8DDD\u8CB8\u6B3E\u5230\u671F\u65E5\n\n\u9084\u5269\uFF11\u5929\uFF01", 1500);
        } else if (d == 2) {
            pushPassiveAnnounce(0, "\u8DDD\u8CB8\u6B3E\u5230\u671F\u65E5\n\n\u9084\u5269\uFF12\u5929\uFF01", 1500);
        } else if (d == 3 && !p.ai) {
            // M2.89：原版 fcn_0043695e 仅对人类玩家弹出银行大厅「您向銀行借貸的貸款即將到期」提醒。
            m_loanReminderActive = true;
            m_loanReminderPlayer = pi;
            m_loanReminderStage = 0;
            m_loanReminderTimer = 0.0;
        }
    }
}

void Game::advanceLoanReminder() {
    if (!m_loanReminderActive) return;
    m_loanReminderTimer = 0.0;
    if (++m_loanReminderStage > 2) {
        m_loanReminderActive = false;
        m_loanReminderPlayer = -1;
        m_loanReminderStage = 0;
    }
}

void Game::forceLoanRepay(int pi, int amount) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    int x = std::min(amount, p.loan);
    if (x <= 0) return;
    int left = x;
    int t = std::min(p.deposit, left);
    p.deposit -= t;
    left -= t;
    t = std::min(p.cash, left);
    p.cash -= t;
    left -= t;
    p.loan -= x;
    if (left > 0) {
        p.loan = 0;
        p.loanDue = 0;
        m_log.push_back(std::string(kCharacterNames[p.character]) + " \u7121\u6CD5\u511F\u9084\u8CB8\u6B3E\uFF0C\u7834\u7522");
        bankrupt(pi);
    } else {
        if (p.loan == 0) p.loanDue = 0;
        m_log.push_back(std::string(kCharacterNames[p.character]) + " \u511F\u9084\u8CB8\u6B3E " +
                         std::to_string(x) + " \u5143");
    }
}

void Game::resolveBank() {
    PlayerState &p = m_players[(size_t)m_current];
    if (p.bankRejectDays != 0) {
        // 原版 _rich4_ui_bank_atm_entry：拒绝往来时显示1秒提示框后直接退出银行。
        pushPassiveAnnounce(0, "\u9280\u884C\u62D2\u7D55\u5F80\u4F86\n\n\u9084\u5269" +
                                  std::to_string(bankDaysLeft(p.bankRejectDays)) + "\u5929\uFF01",
                            1000);
        return;
    }
    if (p.ai) {
        aiBankAtm(p);
        aiBankCounter(p);
        return;
    }
    m_bankMode = (p.bankStopDays != 0) ? 1 : 0; // 暂停放款时只能存款
    if (p.bankStopDays != 0) {
        // 原版 ATM 打开时（bankStopDays!=0）以消息框提示暂停放款（1500ms，无右移）。
        pushPassiveAnnounce(0, "\u9280\u884C\u66AB\u505C\u653E\u6B3E\n\n\u9084\u5269" +
                                  std::to_string(bankDaysLeft(p.bankStopDays)) + "\u5929\uFF01",
                            1500);
    }
    m_askKind = AskKind::BankAtm;
    m_askText = "\u81EA\u52D5\u6AC3\u54E1\u6A5F";
    m_phase = Phase::Ask;
    m_phaseLeft = 0;
}

bool Game::passBankAt(PlayerState &p) {
    if (m_steps <= 0 || p.sleepwalkDays != 0) return false;
    if (!m_map || p.node <= 0 || p.node >= (int)m_map->nodes.size()) return false;
    if ((int)(m_map->nodes[(size_t)p.node].state & 0xFFu) != 14) return false; // 银行事件格
    int oi = objectAtNode(p.node);
    if (oi >= 0 && oi < (int)m_objects.size() && m_objects[(size_t)oi].type == 16) return false;
    if (p.bankRejectDays != 0) {
        pushPassiveAnnounce(0, "\u9280\u884C\u62D2\u7D55\u5F80\u4F86\n\n\u9084\u5269" +
                                  std::to_string(bankDaysLeft(p.bankRejectDays)) + "\u5929\uFF01",
                            1000);
        return false;
    }
    if (p.ai) {
        aiBankAtm(p);
        return false;
    }
    m_bankMode = (p.bankStopDays != 0) ? 1 : 0;
    if (p.bankStopDays != 0) {
        pushPassiveAnnounce(0, "\u9280\u884C\u66AB\u505C\u653E\u6B3E\n\n\u9084\u5269" +
                                  std::to_string(bankDaysLeft(p.bankStopDays)) + "\u5929\uFF01",
                            1500);
    }
    m_askKind = AskKind::BankAtm;
    m_askText = "\u81EA\u52D5\u6AC3\u54E1\u6A5F";
    m_phase = Phase::Ask;
    m_phaseLeft = 0;
    m_bankPass = true;
    return true;
}

void Game::aiBankAtm(PlayerState &p) {
    long long total = (long long)p.cash + p.deposit;
    if (total <= 0) return;
    double target = p.aiCashPct / 100.0;
    if (m_dayOfMonth <= 7) target *= 1.5;
    else if (m_dayOfMonth >= 26) target *= 0.5;
    if (target >= 1.0) target = 0.9;
    if (target <= 0.0) target = 0.1;
    double current = (double)p.cash / (double)total;
    if (p.cash != 0 && std::fabs(current - target) < 0.25) return; // close enough, do nothing
    int newCash = (int)((double)total * target);
    p.cash = newCash;
    p.deposit = (int)total - newCash;
    m_log.push_back(std::string(kCharacterNames[p.character]) + " \u8C03\u6574\u4E86\u5B58\u6B3E");
    financeReserve(); // 02 §8.7：电脑 ATM 实际调整后做资金准备检查
}

void Game::aiBankCounter(PlayerState &p) {
    int pi = (int)(&p - m_players.data());
    if (p.loan > 0) {
        int d = (p.loanDue - todaySerial());
        bool repay = (2LL * p.loan < p.deposit) ||
                     (d <= 6 && (long long)p.cash + p.deposit >= (long long)(1.1 * p.loan));
        if (repay) {
            int x = p.loan;
            const std::string nm = kCharacterNames[p.character];
            int left = x;
            int t = std::min(p.deposit, left);
            p.deposit -= t;
            left -= t;
            t = std::min(p.cash, left);
            p.cash -= t;
            left -= t;
            p.loan = 0;
            // 原版：电脑还清后不清到期日（保留 loanDue）
            if (left > 0) {
                p.loanDue = 0;
                bankrupt(pi);
            } else {
                m_log.push_back(std::string(kCharacterNames[p.character]) + " \u9084\u6E05\u4E86\u8CB8\u6B3E");
            }
            // 原版 _rich4_ui_bank_entry：电脑还清贷款后以消息框显示偿还金额（1500ms）。
            pushPassiveAnnounce(0, nm + "\n\n\u511F\u9084\u9280\u884C\u8CB8\u6B3E\n\n" +
                                      std::to_string(x) + "\u5143",
                                1500);
        }
        return;
    }
    if (p.bankStopDays != 0) return;
    static const int kTendency[12] = {60, 100, 0, 100, 50, 75, 100, 0, 0, 50, 30, 80};
    int tend = kTendency[std::clamp(p.character, 0, 11)];
    if (tend == 0) return;
    if ((nextRandom() % 10) != 0 && (long long)p.cash + p.deposit >= 30000) return;
    int w = wealth(pi);
    int x = (int)((long long)tend * w / 100);
    x = std::min(x, std::max(0, w - p.loan));
    if (x <= 0) return;
    p.loan += x;
    p.deposit += x;
    if (p.loanDue == 0) p.loanDue = todaySerial() + 90;
    m_log.push_back(std::string(kCharacterNames[p.character]) + " \u8CB8\u6B3E " + std::to_string(x) + " \u5143");
    // 原版 _rich4_ui_bank_entry：电脑贷款后以消息框显示贷款金额（1500ms）。
    pushPassiveAnnounce(0, std::string(kCharacterNames[p.character]) + "\n\n\u5411\u9280\u884C\u8CB8\u6B3E\n\n" +
                              std::to_string(x) + "\u5143",
                        1500);
}

void Game::bankDeposit(int amount) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankAtm) return;
    PlayerState &p = m_players[(size_t)m_current];
    int x = std::clamp(amount, 0, p.cash);
    if (x <= 0) return;
    p.cash -= x;
    p.deposit += x;
    m_log.push_back(std::string(kCharacterNames[p.character]) + " \u5B58\u6B3E " + std::to_string(x) + " \u5143");
}

void Game::bankWithdraw(int amount) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankAtm) return;
    PlayerState &p = m_players[(size_t)m_current];
    if (p.bankStopDays != 0) return; // 暂停放款：人类 ATM 只能存不能提
    int x = std::clamp(amount, 0, p.deposit);
    if (x <= 0) return;
    p.deposit -= x;
    p.cash += x;
    m_log.push_back(std::string(kCharacterNames[p.character]) + " \u63D0\u6B3E " + std::to_string(x) + " \u5143");
    financeReserve(); // 02 §8.7：人类 ATM 提款后做资金准备检查
}

void Game::bankFinishAtm() {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankAtm) return;
    if (m_bankPass) {
        // 路过银行：ATM 只是途中服务，退出后回到移动阶段，继续剩余步数。
        m_bankPass = false;
        m_askKind = AskKind::None;
        m_askText.clear();
        m_phase = Phase::Move;
        m_phaseLeft = 0;
        m_timer = 0;
        beginSegment();
        return;
    }
    PlayerState &p = m_players[(size_t)m_current];

    if (p.bankStopDays != 0) {
        // 原版银行柜台窗口打开时显示暂停放款提示框（1500ms，右移100px）。
        pushPassiveAnnounce(0, "\u9280\u884C\u66AB\u505C\u653E\u6B3E\n\n\u9084\u5269" +
                                  std::to_string(bankDaysLeft(p.bankStopDays)) + "\u5929\uFF01",
                            1500, 100);
    }
    m_askKind = AskKind::BankCounter;
    m_askText = "\u9280\u884C\u6AC3\u53F0";
    enqueueVoice(75); // #75：歡迎光臨大富翁銀行！
    enqueueVoice(76); // #76：需要我為您服務嗎？
}

void Game::bankLeave() {
    if (m_phase != Phase::Ask) return;
    if (m_askKind != AskKind::BankAtm && m_askKind != AskKind::BankCounter) return;
    enqueueVoice(85); // #85：謝謝您的惠顧！
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
}

void Game::bankLoan(int amount) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankCounter) return;
    PlayerState &p = m_players[(size_t)m_current];
    if (p.bankStopDays != 0) return;
    int w = wealth(m_current);
    int maxLoan = std::max(0, w - p.loan);
    int x = std::clamp(amount, 0, maxLoan);
    if (x <= 0) return;
    p.loan += x;
    p.deposit += x;
    if (p.loanDue == 0) p.loanDue = todaySerial() + 90;
    enqueueVoice(79); // #79：您的貸款手續已完成。
    enqueueVoice(80); // #80：請於三個月內還清貸款。
    m_log.push_back(std::string(kCharacterNames[p.character]) + " \u8CB8\u6B3E " + std::to_string(x) + " \u5143");
}

void Game::bankRepay(int amount) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankCounter) return;
    PlayerState &p = m_players[(size_t)m_current];
    int x = std::clamp(amount, 0, p.loan);
    if (x <= 0) return;
    if ((long long)p.cash + p.deposit < x) {
        enqueueVoice(83); // #83：很抱歉！您的現金不足。
        m_log.push_back("\u73FE\u91D1\u4E0D\u8DB3");
        return;
    }
    int left = x;
    int t = std::min(p.deposit, left);
    p.deposit -= t;
    left -= t;
    t = std::min(p.cash, left);
    p.cash -= t;
    left -= t;
    p.loan -= x;
    if (p.loan == 0) p.loanDue = 0;
    enqueueVoice(84); // #84：您的還款手續已完成。
    m_log.push_back(std::string(kCharacterNames[p.character]) + " \u9084\u6B3E " + std::to_string(x) + " \u5143");
}

void Game::bankCounterLeave() {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankCounter) return;
    enqueueVoice(85); // #85：謝謝您的惠顧！
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
}

// ---- 特别融资（02 §8.7）：银行企业控制者的董事长室 ----
bool Game::bankChairmanAvailable() const {
    if (!m_map || m_current < 0 || m_current >= (int)m_players.size()) return false;
    const PlayerState &p = m_players[(size_t)m_current];
    if (p.node <= 0 || p.node >= (int)m_map->nodes.size()) return false;
    const uint32_t ref = m_map->nodes[(size_t)p.node].typeAndIdx;
    if (ref < 6001 || ref >= 8000) return false;
    const int ci = (int)ref - 6000;
    if (ci < 1 || ci >= (int)m_commercials.size()) return false;
    const Commercial &c = m_commercials[(size_t)ci];
    return c.category == 7 && c.controller == (uint8_t)(m_current + 1);
}

int Game::bankOperator() const {
    int op = -1;
    for (int ci = 1; ci < (int)m_commercials.size(); ++ci) {
        const Commercial &c = m_commercials[(size_t)ci];
        if (c.category == 7 && c.controller != 0) op = (int)c.controller - 1;
    }
    if (op < 0 || op >= (int)m_players.size()) return -1;
    return op;
}

void Game::bankFinanceInfo(int &total, int &used, int &left) const {
    total = 0;
    for (int i = 0; i < (int)m_players.size(); ++i) {
        if (i == m_current) continue;
        const PlayerState &q = m_players[(size_t)i];
        if (!q.active) continue;
        total += q.deposit;
    }
    used = (m_current >= 0 && m_current < (int)m_players.size()) ? m_players[(size_t)m_current].specialFinance : 0;
    left = std::max(0, total - used);
}

void Game::bankEnterChairman() {
    if (m_phase != Phase::Ask) return;
    if (m_askKind != AskKind::BankAtm && m_askKind != AskKind::BankCounter) return;
    if (!bankChairmanAvailable()) return;
    m_askKind = AskKind::BankChairman;
    m_askText = "\u8463\u4E8B\u9577\u5BA4"; // 董事長室
    enqueueVoice(86); // #86：董事長親自蒞臨，不知有何指教？
}

void Game::bankChairmanLeave() {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankChairman) return;
    enqueueVoice(77); // #77：需要我為您服務嗎？（回到柜台）
    m_askKind = AskKind::BankCounter;
    m_askText = "\u9280\u884C\u6AC3\u53F0"; // 銀行櫃台
}

void Game::forcedDebit(int pi, int amount) {
    if (pi < 0 || pi >= (int)m_players.size() || amount <= 0) return;
    PlayerState &q = m_players[(size_t)pi];
    if (!q.active) return;
    int left = amount;
    int t = std::min(q.deposit, left);
    q.deposit -= t;
    left -= t;
    if (left > 0) {
        t = std::min(q.cash, left);
        q.cash -= t;
        left -= t;
    }
    if (left > 0) bankrupt(pi);
}

void Game::financeReserve() {
    if (m_gameOver) return;
    const int op = bankOperator();
    if (op < 0 || op == m_current) return;
    PlayerState &o = m_players[(size_t)op];
    if (!o.active || o.specialFinance <= 0) return;
    long long deposits = 0;
    for (int i = 0; i < (int)m_players.size(); ++i) {
        if (i == op) continue;
        const PlayerState &q = m_players[(size_t)i];
        if (!q.active) continue;
        deposits += q.deposit;
    }
    if (deposits >= o.specialFinance) return;
    const int shortfall = (int)(o.specialFinance - deposits);
    // 原版 fcn_00436b0a（资金准备不足分支）：2500ms 消息框。
    pushPassiveAnnounce(0, "\u9280\u884C\u8CC7\u91D1\u6E96\u5099\n\n\u4E0D\u8DB3" +
                              std::to_string(shortfall) + "\u5143\n\n\u7531\u7D93\u71DF\u8005" +
                              std::string(kCharacterNames[o.character]) + "\u588A\u4ED8\uFF01",
                        2500);
    forcedDebit(op, shortfall);
    o.specialFinance = std::max(0, o.specialFinance - shortfall);
}

void Game::financeRecall() {
    if (m_gameOver) return;
    const int op = bankOperator();
    if (op < 0) return;
    for (int i = 0; i < (int)m_players.size(); ++i) {
        if (i == op) continue;
        PlayerState &q = m_players[(size_t)i];
        if (!q.active || q.specialFinance <= 0) continue;
        // 原版 fcn_00436b0a：经营权易主与特别融资追回均为1500ms消息框。
        pushPassiveAnnounce(0, "\u9280\u884C\u7D93\u71DF\u6B0A\u6613\u4E3B\uFF01", 1500);
        pushPassiveAnnounce(0, std::string(kCharacterNames[q.character]) + "\n\n\u5F37\u5236\u507F\u9084" +
                                  std::to_string(q.specialFinance) + "\u5143\n\n\u9280\u884C\u7279\u5225\u878D\u8CC7\uFF01",
                            1500);
        const int s = q.specialFinance;
        forcedDebit(i, s);
        q.specialFinance = 0;
        if (m_gameOver) return;
    }
}

void Game::bankFinanceBorrow(int amount) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankChairman) return;
    PlayerState &p = m_players[(size_t)m_current];
    if (p.bankStopDays != 0) return; // 暂停放款：禁止符号，按下无反应
    int total = 0, used = 0, left = 0;
    bankFinanceInfo(total, used, left);
    const int x = std::clamp(amount, 0, left);
    if (x <= 0) return;
    p.deposit += x;
    p.specialFinance += x;
    m_log.push_back(std::string(kCharacterNames[p.character]) + " \u7279\u5225\u878D\u8CC7\u501F\u51FA " +
                    std::to_string(x) + " \u5143");
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
}

bool Game::bankFinanceRepay(int amount) {
    if (m_phase != Phase::Ask || m_askKind != AskKind::BankChairman) return false;
    PlayerState &p = m_players[(size_t)m_current];
    const int x = std::clamp(amount, 0, p.specialFinance);
    if (x <= 0) return false;
    if ((long long)p.cash + p.deposit < x) {
        enqueueVoice(90); // #90：董事長您別開玩笑了～
        m_log.push_back("\u73FE\u91D1\u4E0D\u8DB3");
        return false;
    }
    int left = x;
    int t = std::min(p.deposit, left);
    p.deposit -= t;
    left -= t;
    if (left > 0) p.cash -= left;
    p.specialFinance -= x;
    m_log.push_back(std::string(kCharacterNames[p.character]) + " \u7279\u5225\u878D\u8CC7\u6B78\u9084 " +
                    std::to_string(x) + " \u5143");
    m_askKind = AskKind::None;
    m_askText.clear();
    m_phase = Phase::Settle;
    m_phaseLeft = 0;
    m_timer = 0;
    return true;
}

// ---- 商店（E=15，05-tools-and-shop.md §8 / 09-ui-layout.md §7.4）----
void Game::resolveShop() {
    PlayerState &p = m_players[(size_t)m_current];
    m_shopOpen = false;
    m_shopCards.clear();
    m_shopCardSold.clear();
    m_shopTools.clear();
    m_shopToolSold.clear();
    m_shopPage = 0;
    // §8.5 店主赠品：地点号 6001..7999 且商店主人（controller）是当前玩家 → rand()&1 道具/卡；人类与电脑都适用。
    m_shopCi = 0;
    if (m_map && p.node > 0 && p.node < (int)m_map->nodes.size()) {
        const uint32_t ref = m_map->nodes[(size_t)p.node].typeAndIdx;
        if (ref >= 6001 && ref < 8000) {
            const int idx = (int)ref - 6000;
            if (idx >= 1 && idx < (int)m_commercials.size()) m_shopCi = idx;
        }
    }
    if (m_shopCi != 0 && m_commercials[(size_t)m_shopCi].controller == m_current + 1) {
        int giftId = 0;
        int giftPrice = 0;
        const char *giftName = "";
        if (nextRandom() & 1) {
            giftId = giveRandomTool(m_current);
            giftPrice = giftId > 0 ? toolPrice(giftId) : 0;
            giftName = giftId > 0 ? kToolNames[giftId] : "";
        } else {
            giftId = giveRandomCard(m_current);
            giftPrice = giftId > 0 ? cardPrice(giftId) : 0;
            giftName = giftId > 0 ? kCardNames[giftId] : "";
        }
        if (giftId > 0) {
            pushPassiveAnnounce(0, std::string("歡迎董事長光臨\n\n送您") + giftName + "！");
            int line = -1;
            if (giftPrice > 100) line = 0;
            else if (giftPrice > 50) line = (int)(nextRandom() & 1);
            else if (giftPrice > 0) line = 1;
            if (line >= 0) eventReactionLine(m_current, 0, line);
        }
    }
    if (p.ai) { aiShop(); m_aiShopDone = true; m_shopCi = 0; return; }
    // 卡片货架：6..15 张，从库存的临时副本按余量加权、不放回抽取（不扣真实库存）
    int N = nextRandom() % 10 + 6;
    int tmp[31];
    for (int id = 1; id <= 30; ++id) tmp[id] = m_cardPool[id];
    for (int k = 0; k < N; ++k) {
        int total = 0;
        for (int id = 1; id <= 30; ++id) total += tmp[id];
        if (total <= 0) break; // 原版会除零；这里安全退出
        int r = nextRandom() % total;
        int pick = 1;
        for (; pick <= 30; ++pick) {
            if (r < tmp[pick]) break;
            r -= tmp[pick];
        }
        if (pick > 30) break;
        m_shopCards.push_back(pick);
        m_shopCardSold.push_back(0);
        --tmp[pick];
    }
    // 道具货架：ID 1..8 中供应池非零者依次列出（9..13 永不出售）
    for (int id = 1; id <= 8; ++id) {
        if (m_toolPool[id] > 0) {
            m_shopTools.push_back(id);
            m_shopToolSold.push_back(0);
        }
    }
    m_shopOpen = true;
    m_askKind = AskKind::Shop;
    m_askText.clear();
    clearVoiceQueue(); // 入店先清掉残留台词，避免入店招呼被拖到离店后才播
    enqueueVoice(0); // #0：有什麼我能為你服務的嗎？（卡片页默认）
    enqueueVoice(1); // #1：請挑選你想要兌換的卡片。
    m_log.push_back("[shop-voice] 0,1");
    m_phase = Phase::Ask;
    m_phaseLeft = 0;
}

bool Game::shopBuyCard(int row) {
    if (!m_shopOpen || row < 0 || row >= (int)m_shopCards.size() || m_shopCardSold[(size_t)row]) return false;
    PlayerState &p = m_players[(size_t)m_current];
    int id = m_shopCards[(size_t)row];
    int price = cardPrice(id);
    if (p.points < price) {
        enqueueVoice(2); // #2：抱歉！你的點數不足！
        return false;
    }
    if (cardCount(m_current) >= 15) {
        enqueueVoice(3); // #3：對不起！您的卡片欄已滿！
        return false;
    }
    if (m_cardPool[id] <= 0) {
        return false;
    }
    p.points -= price;
    receiveCard(m_current, id);
    m_shopCardSold[(size_t)row] = 1;
    if (m_shopCi >= 1 && m_shopCi < (int)m_commercials.size()) {
        m_commercials[(size_t)m_shopCi].raw28 += price * 10; // §8.6 营业额（不进店主现金）
        m_commercials[(size_t)m_shopCi].raw2c += price * 10;
    }
    return true;
}

bool Game::shopBuyTool(int row) {
    if (!m_shopOpen || row < 0 || row >= (int)m_shopTools.size() || m_shopToolSold[(size_t)row]) return false;
    PlayerState &p = m_players[(size_t)m_current];
    int id = m_shopTools[(size_t)row];
    int price = toolPrice(id);
    if (p.points < price) {
        enqueueVoice(7); // #7：對不起，您的點券不夠！
        return false;
    }
    if (p.tools[id] >= 9) {
        enqueueVoice(8); // #8：很抱歉！您的道具欄已滿！
        return false;
    }
    if (!receiveTool(m_current, id)) {
        return false;
    }
    p.points -= price;
    m_shopToolSold[(size_t)row] = 1;
    if (m_shopCi >= 1 && m_shopCi < (int)m_commercials.size()) {
        m_commercials[(size_t)m_shopCi].raw28 += price * 10;
        m_commercials[(size_t)m_shopCi].raw2c += price * 10;
    }
    return true;
}

bool Game::shopSellCard(int handSlot) {
    if (!m_shopOpen || handSlot < 0 || handSlot >= 15) return false;
    PlayerState &p = m_players[(size_t)m_current];
    int id = p.cards[handSlot];
    if (id < 1 || id > 30) return false;
    int gain = (int)std::floor(0.9 * (double)cardPrice(id)); // 双精度 0.9，向零截断
    consumeCard(m_current, id);
    p.points += gain;
    if (m_shopCi >= 1 && m_shopCi < (int)m_commercials.size()) {
        m_commercials[(size_t)m_shopCi].raw28 += cardPrice(id);
        m_commercials[(size_t)m_shopCi].raw2c += cardPrice(id);
    }
    return true;
}

bool Game::shopSellTool(int id) {
    if (!m_shopOpen || id < 1 || id > 13) return false;
    PlayerState &p = m_players[(size_t)m_current];
    if (p.tools[id] <= 0) return false;
    int gain = (int)std::floor(0.9 * (double)toolPrice(id));
    consumeTool(m_current, id, true); // 1..8 回供应池，9..13 消失
    p.points += gain;
    if (m_shopCi >= 1 && m_shopCi < (int)m_commercials.size()) {
        m_commercials[(size_t)m_shopCi].raw28 += toolPrice(id);
        m_commercials[(size_t)m_shopCi].raw2c += toolPrice(id);
    }
    return true;
}

int Game::shopHeldToolId(int nth) const {
    if (nth < 0 || m_players.empty()) return 0;
    const PlayerState &p = m_players[(size_t)m_current];
    int k = 0;
    for (int id = 1; id <= 13; ++id) {
        if (p.tools[id] <= 0) continue;
        if (k == nth) return id;
        ++k;
    }
    return 0;
}

void Game::shopLeave() {
    if (!m_shopOpen) return;
    m_shopOpen = false;
    m_shopCards.clear();
    m_shopCardSold.clear();
    m_shopTools.clear();
    m_shopToolSold.clear();
    m_shopCi = 0;
    if (m_askKind == AskKind::Shop && m_phase == Phase::Ask) {
        clearVoiceQueue(); // 告别台词只保留离店这一句，不把入店/翻页积压台词一起播出
        enqueueVoice(m_shopPage == 0 ? 4 : 10); // #4 歡迎下次再來！/ #10 謝謝惠顧！
        m_askKind = AskKind::None;
        m_askText.clear();
        m_phase = Phase::Settle;
        m_phaseLeft = 0;
        m_timer = 0;
    }
}

void Game::finishMiniGame(int score) {
    if (!m_miniPending) return;
    m_miniPending = false;
    m_miniRequest = 0;
    if (m_current >= 0 && m_current < (int)m_players.size()) {
        PlayerState &p = m_players[(size_t)m_current];
        p.points = (p.points + score) & 0xFFFF; // 原版 16 位加法回绕（13 §1.1）
    }
    // 真游戏结束后原版不再弹讯息框；定居阶段继续走完本次停留。
}

void Game::applySlotResult(int gid, int pi, int amount) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    if (amount < 0) amount = 0;
    PlayerState &p = m_players[(size_t)pi];
    const std::string nm = kCharacterNames[p.character];
    const int n = (int)m_players.size();
    if (gid == 1 || gid == 2) {
        // 每个未出局的对手付给附身者，进附身者现金（flags 1）。
        for (int j = 0; j < n; ++j) {
            if (j == pi || !m_players[(size_t)j].active) continue;
            transfer(j, pi, amount, 1);
        }
        if (gid == 1) {
            if (amount > 700) eventReactionLine(pi, 0, 8); // 小財神：金額 > 700 說 event[8]
        } else {
            // 大財神：金額 ≥ 5000×F 時說 fcn_0044f354（≥9000×F 為 event[6]，否則 event[6/7]）
            const long long threshold = (long long)amount >= (long long)5000 * m_priceIndex ? 1 : 0;
            if (threshold && amount >= 9000 * m_priceIndex)
                eventReactionLine(pi, 0, 6);
            else if (threshold)
                eventReactionLine(pi, 0, 6 + (nextRandom() & 1));
        }
        m_log.push_back(nm + " 拉霸 " + std::to_string(amount) + " → 每家付 " + std::to_string(amount) + " 元");
    } else if (gid == 5) {
        // 附身者付给每个对手，进对手存款（flags 0）。
        for (int j = 0; j < n; ++j) {
            if (j == pi || !m_players[(size_t)j].active) continue;
            transfer(pi, j, amount, 0);
        }
        m_log.push_back(nm + " 拉霸 " + std::to_string(amount) + " → 每家得 " + std::to_string(amount) + " 元");
    } else if (gid == 6) {
        // 大窮神：附身者付给系统，进乐透奖池。
        transfer(pi, -1, amount, 0);
        m_log.push_back(nm + " 拉霸 " + std::to_string(amount) + " → 損失 " + std::to_string(amount) + " 元");
    }
}

void Game::finishSlotMachine(int amount) {
    if (!m_slotPending) return;
    m_slotPending = false;
    const int gid = m_slotGod;
    const int pi = m_slotPlayer;
    m_slotGod = 0;
    m_slotPlayer = 0;
    m_slotHuman = false;
    m_message.clear();
    m_msgLeft = 0;
    m_noticeQueue.clear();
    applySlotResult(gid, pi, amount);
}

void Game::resolveEvent(int ev) {
    PlayerState &p = m_players[(size_t)m_current];
    const std::string nm = kCharacterNames[p.character];
    switch (ev) {
    case 1:
        break;
    case 2:
        resolveNews();
        break;
    case 3:
        resolveFate();
        break;
    case 4:
    case 5:
        resolveVisit(ev == 5); // 4 = 监狱探监 / 保释, 5 = 医院探病 / 保释
        break;
    case 9: { // 乐透
        if (p.ai) {
            if (p.cash > 1000) {
                std::vector<int> empty;
                for (int n = 1; n <= 36; ++n)
                    if (!m_lotteryOwner[n - 1]) empty.push_back(n);
                if (!empty.empty()) {
                    int num = empty[(size_t)(nextRandom() % (int)empty.size())];
                    p.cash -= 1000;
                    m_lotteryPool += 1000;
                    m_lotteryOwner[num - 1] = m_current + 1;
                }
            }
        } else if (p.cash < 1000) {
            // 原版：現金不足仍開樂透窗，播 #0015 收尾約2秒再關
            m_lotteryPick = 0;
            m_askKind = AskKind::Lottery;
            m_askText = "\u8ACB\u9078\u4E00\u500B\u865F\u78BC";
            m_lotteryIntroStage = 2;
            m_lotteryIntroTime = 0.0;
            m_lotteryClosing = 2;
            m_lotteryClosingTime = 2.0;
            enqueueVoice(15);
            m_phase = Phase::Ask;
            m_phaseLeft = 0;
        } else {
            m_askKind = AskKind::Lottery;
            m_askText = "\u8ACB\u9078\u4E00\u500B\u865F\u78BC";
            m_lotteryIntroStage = 0;
            m_lotteryIntroTime = 0.0;
            m_lotteryClosing = 0;
            m_lotteryClosingTime = 0.0;
            m_lotteryPick = 0;
            enqueueVoice(11); // #11：哈囉！一券在手，希望無窮！
            m_phase = Phase::Ask;
            m_phaseLeft = 0;
        }
        break;
    }
    case 6:
    case 7:
    case 8: {
        // 13-mini-games.md §1.1：人类玩家且动画开启时进入真小游戏；否则自动结算 50 + rand()%20 点券。
        if (!p.ai && m_animation) {
            m_miniPending = true;
            m_miniRequest = ev;
            break;
        }
        int pts = nextRandom() % 20 + 50;
        p.points += pts;
        // 原版 rich4_small_games.asm:4402 push 0x7d0（2000ms）
        pushPassiveAnnounce(0, "\u5F97\u9EDE\u5238" + std::to_string(pts) + "\u9EDE", 2000);
        eventReactionLine(m_current, 0, (int)(nextRandom() & 1));
        pushSfx(43);
        break;
    }
    case 10:
    case 11:
    case 12: {
        int pts = ev == 10 ? 50 : (ev == 11 ? 30 : 10);
        p.points += pts;
        queueFxAnim(537, 98, 204, 180); // Data#537 點券翻轉（31×39，14×71ms）+ Effect#98
        if (ev == 10) {
            pushPassiveAnnounce(0, "\u5F97\u9EDE\u5238\uFF15\uFF10\u9EDE", 1000);
            eventReactionLine(m_current, 0, (int)(nextRandom() & 1));
        } else if (ev == 11) {
            pushPassiveAnnounce(0, "\u5F97\u9EDE\u5238\uFF13\uFF10\u9EDE", 1000);
            eventReactionLine(m_current, 0, 2);
        } else {
            pushPassiveAnnounce(0, "\u5F97\u9EDE\u5238\uFF11\uFF10\u9EDE", 1000);
        }
        break;
    }
    case 13: { // 随机卡片
        int id = giveRandomCard(m_current);
        queueFxAnim(536, 99, 208, 180); // Data#536 卡片「?」翻轉（28×40，14×71ms）+ Effect#99
        if (id) {
            pushPassiveAnnounce(id, "\u5F97\u5230" + std::string(kCardNames[id]) + "\uFF01", 1500);
            gainReactionLine(m_current, cardPrice(id));
        }
        break;
    }
    case 14:
        resolveBank();
        break;
    case 15:
        resolveShop();
        break;
    case 16:
        resolveMagicHouse(-1, -1);
        break;
    default:
        break;
    }
}

static bool sameName(const char *a, const char *b) { return std::strcmp(a, b) == 0; }

void Game::downgradeLand(int idx) {
    if (idx < 1 || idx >= (int)m_lands.size()) return;
    Land &l = m_lands[(size_t)idx];
    if (l.level == 0) return;
    if (l.isChain) {
        l.level = 0;
        l.isChain = 0;
    } else {
        --l.level;
    }
}

void Game::downgradeFacility(int idx) {
    if (idx < 1 || idx >= (int)m_facilities.size()) return;
    Facility &f = m_facilities[(size_t)idx];
    if (f.level == 0) return;
    --f.level;
    if (f.level == 0) f.type = 0;
}

void Game::clearLand(int idx) {
    if (idx < 1 || idx >= (int)m_lands.size()) return;
    Land &l = m_lands[(size_t)idx];
    l.owner = 0;
    l.level = 0;
    l.isChain = 0;
    l.expire = 0;
    l.tmpState = 0;
}

void Game::clearFacility(int idx) {
    if (idx < 1 || idx >= (int)m_facilities.size()) return;
    Facility &f = m_facilities[(size_t)idx];
    f.owner = 0;
    f.level = 0;
    f.type = 0;
    f.expire = 0;
    f.tmpState = 0;
}

int Game::propertyCount(int pi) const {
    int c = 0;
    for (const auto &l : m_lands)
        if (l.owner == pi + 1) ++c;
    for (const auto &f : m_facilities)
        if (f.owner == pi + 1) ++c;
    return c;
}

bool Game::newsPrecondition(int t) const {
    auto anyActive = [&](auto fn) {
        for (const auto &p : m_players)
            if (p.active && fn(p)) return true;
        return false;
    };
    auto anyLand = [&](auto fn) {
        for (size_t i = 1; i < m_lands.size(); ++i)
            if (fn(m_lands[i])) return true;
        return false;
    };
    auto anyFacility = [&](auto fn) {
        for (size_t i = 1; i < m_facilities.size(); ++i)
            if (fn(m_facilities[i])) return true;
        return false;
    };
    switch (t) {
    case 0:
    case 1:
        return anyActive([](const PlayerState &p) { return p.prisonDays > 0; });
    case 2:
    case 3:
        return anyActive([](const PlayerState &p) { return p.hospitalDays > 0; });
    case 4:
    case 5:
    case 15:
        return anyLand([](const Land &l) { return l.level != 0; }) ||
               anyFacility([](const Facility &f) { return f.level != 0; });
    case 7:
        return anyLand([](const Land &l) { return l.owner == 0; }) ||
               anyFacility([](const Facility &f) { return f.owner == 0; });
    case 8:
    case 9:
    case 12:
        return anyLand([](const Land &l) { return l.owner != 0; }) ||
               anyFacility([](const Facility &f) { return f.owner != 0; });
    case 10:
    case 13:
        for (int p = 0; p < (int)m_players.size(); ++p) {
            if (!m_players[(size_t)p].active) continue;
            for (int s = 0; s < (int)m_stocks.size(); ++s)
                if (m_playerStocks[p][s].shares > 0) return true;
        }
        return false;
    case 28:
        for (const auto &s : m_stocks)
            if (s.suspendDays != 0) return true;
        return false;
    case 29:
        for (int ci = 1; ci < (int)m_commercials.size(); ++ci) {
            const Commercial &c = m_commercials[(size_t)ci];
            if (c.controller == 0 || c.controller > m_players.size()) continue;
            const PlayerState &op = m_players[(size_t)(c.controller - 1)];
    if (op.active && op.stopDays == 0 && op.transitDays == 0 && op.prisonDays == 0 && op.hospitalDays == 0 &&
        op.hotelDays == 0)
        return true;
        }
        return false;
    case 35:
        for (int ci = 1; ci < (int)m_commercials.size(); ++ci)
            if (m_commercials[(size_t)ci].raw28 > 10000) return true;
        return false;
    case 16:
        return anyActive([](const PlayerState &p) { return p.vehicle == 0; });
    case 17:
        return anyActive([](const PlayerState &p) { return p.vehicle != 0; });
    default:
        return true;
    }
}

int Game::stockSlotOfCompany(int ci) const {
    for (int s = 0; s < (int)m_stocks.size(); ++s)
        if (m_stocks[(size_t)s].companyId == ci) return s;
    return -1;
}

void Game::applyNewsForced(int slot, int forced) {
    if (slot < 0 || slot >= (int)m_stocks.size()) return;
    Stock &s = m_stocks[(size_t)slot];
    s.forced = forced;
    if (forced == 0) return;
    s.momentum = (forced & 0xF0) ? 10.0 : -10.0;
    s.price = stockAdjustPrice(s.prevClose, s.momentum);
    int idx = (m_historyCursor - 1 + 144) % 144;
    m_history[(size_t)slot][(size_t)idx] = (float)s.price;
}

// 原版 Rich4.exe #0149..#0184（cp950）新闻正文模板。%s=地名/公司名/角色名，%d=金额/天数。
static const char *const kNewsBody[36] = {
    "獄中囚犯無罪開釋",
    "獄中囚犯延長刑期%d天",
    "住院中病患提前出院",
    "住院中病患延長住院%d天",
    "外星人攻打地球",
    "外星怪獸襲擊%s\n摧毀建築一棟",
    "%s公告地價調漲３０％",
    "公開拍賣%s\n公有土地一處",
    "公開表揚第一大地主\n%s獲得%d元獎勵",
    "公開補助土地最少者\n%s獲得%d元補助",
    "公開表揚股市第一大戶\n%s獲得%d元獎勵",
    "所有人繳交所得稅５％",
    "所有人繳交地價稅５％",
    "所有人繳交證交稅５％",
    "%s房屋鬧鬼\n地價下跌３０％",
    "%s一處民宅瓦斯爆炸\n房屋失火",
    "豪雨特報\n行人休息一回合",
    "交通阻塞\n汽車停止一回合",
    "%s強烈地震房屋倒塌",
    "%s山洪爆發土地流失",
    "超級颱風侵襲%s\n多處房屋受損",
    "龍捲風侵襲%s\n摧毀房屋一棟",
    "銀行擠兌停止放款１５天",
    "銀行加發１０％儲金紅利",
    "股市低迷不振重挫崩盤",
    "股市氣勢如虹全面上漲",
    "股市暫停交易１０天",
    "%s股票暫停交易１０天",
    "%s股票恢復上市交易",
    "%s違法超貸\n經營者%s坐牢５天",
    "%s工廠排放污水\n罰款10000元",
    "%s海外投資\n獲利20000元",
    "%s海外投資\n虧損20000元",
    "%s違規開發山坡地\n罰款10000元",
    "%s製造噪音公害\n罰款5000元",
    "%s獲利調高一倍"};

static void replaceNewsToken(std::string &s, const char *tok, const std::string &val) {
    const size_t pos = s.find(tok);
    if (pos != std::string::npos) s.replace(pos, std::strlen(tok), val);
}

// M2.90：原版 callback[ev](0) 立即执行，callback[ev](1) 在新闻板等待 2400ms 后才执行。
static bool newsEffectAtStage1(int t) {
    return (t >= 4 && t <= 15) || (t >= 18 && t <= 21) || t == 29;
}

std::string Game::applyNews(int t, NewsDisplay *prep) {
    if (t < 0 || t >= 36) return std::string();
    if (prep) {
        prep->index = t;
        prep->paramA = prep->paramB = -1;
        prep->needsStage1 = newsEffectAtStage1(t);
    }
    // 12-audio.md §3.2：新闻 n → Speaking#(149+n)
    enqueueVoice(149 + t);
    std::string body = kNewsBody[t];
    auto propName = [&](int p) -> std::string {
        if (p > 0 && p < (int)m_lands.size()) return big5ToUtf8(m_lands[(size_t)p].name);
        if (p < 0 && -p < (int)m_facilities.size()) return big5ToUtf8(m_facilities[(size_t)(-p)].name);
        return std::string();
    };
    auto pickName = [&](int p) -> std::string {
        if (p > 0 && p < (int)m_lands.size()) return big5ToUtf8(m_lands[(size_t)p].name);
        if (p > 100000 && p - 100000 < (int)m_facilities.size())
            return big5ToUtf8(m_facilities[(size_t)(p - 100000)].name);
        return std::string();
    };
    auto pickAny = [&]() -> int { // +idx = land, -idx = facility, 0 = none
        int nl = (int)m_lands.size() - 1;
        int nf = (int)m_facilities.size() - 1;
        if (nl + nf <= 0) return 0;
        int k = nextRandom() % (nl + nf);
        if (k < nl) return k + 1;
        return -(k - nl + 1);
    };
    switch (t) {
    case 0:
        for (auto &q : m_players)
            if (q.active && q.prisonDays > 0) q.prisonDays = 0;
        break;
    case 1:
        for (auto &q : m_players)
            if (q.active && q.prisonDays > 0) q.prisonDays = (q.prisonDays + 3) & 0x7f;
        replaceNewsToken(body, "%d", "3");
        break;
    case 2:
        for (auto &q : m_players)
            if (q.active && q.hospitalDays > 0) q.hospitalDays = 0;
        break;
    case 3:
        for (auto &q : m_players)
            if (q.active && q.hospitalDays > 0) q.hospitalDays = (q.hospitalDays + 3) & 0x7f;
        replaceNewsToken(body, "%d", "3");
        break;
    case 4: {
        std::vector<int> cands;
        for (int i = 1; i < (int)m_lands.size(); ++i)
            if (m_lands[(size_t)i].level != 0) cands.push_back(i);
        for (int i = 1; i < (int)m_facilities.size(); ++i)
            if (m_facilities[(size_t)i].level != 0) cands.push_back(100000 + i);
        if (!cands.empty()) {
            int pick = cands[(size_t)(nextRandom() % (int)cands.size())];
            if (prep) { prep->paramA = pick; break; } // 阶段 1：清空周边与住院
            double cx = 0, cy = 0;
            if (pick < 100000) { cx = m_lands[(size_t)pick].x; cy = m_lands[(size_t)pick].y; }
            else { const Facility &f = m_facilities[(size_t)(pick - 100000)]; cx = f.x; cy = f.y; }
            startNewsFocus(cx, cy);
            for (int i = 1; i < (int)m_lands.size(); ++i) {
                const Land &l = m_lands[(size_t)i];
                if (std::fabs(l.x - cx) <= 100 && std::fabs(l.y - cy) <= 100) clearLand(i);
            }
            for (int i = 1; i < (int)m_facilities.size(); ++i) {
                const Facility &f = m_facilities[(size_t)i];
                if (std::fabs(f.x - cx) <= 100 && std::fabs(f.y - cy) <= 100) clearFacility(i);
            }
            for (int i = 0; i < (int)m_players.size(); ++i) {
                PlayerState &q = m_players[(size_t)i];
                if (!q.active) continue;
                if (q.hotelDays > 0 || q.hospitalDays > 0 || q.prisonDays > 0 || q.transitDays > 0) continue;
                if (std::fabs(q.x - cx) <= 100 && std::fabs(q.y - cy) <= 100) {
                    q.vehicle = 0;
                    addDaysHospital(i, 3);
                }
            }
        }
        break;
    }
    case 5: {
        std::vector<int> cands;
        for (int i = 1; i < (int)m_lands.size(); ++i)
            if (m_lands[(size_t)i].level != 0) cands.push_back(i);
        for (int i = 1; i < (int)m_facilities.size(); ++i)
            if (m_facilities[(size_t)i].level != 0) cands.push_back(100000 + i);
        if (!cands.empty()) {
            int p = cands[(size_t)(nextRandom() % (int)cands.size())];
            replaceNewsToken(body, "%s", pickName(p));
            if (prep) { prep->paramA = p; break; } // 阶段 1：清空地产并触发反应
            if (p < 100000) startNewsFocus(m_lands[(size_t)p].x, m_lands[(size_t)p].y);
            else startNewsFocus(m_facilities[(size_t)(p - 100000)].x, m_facilities[(size_t)(p - 100000)].y);
            int owner = (p < 100000) ? (int)m_lands[(size_t)p].owner - 1
                                     : (int)m_facilities[(size_t)(p - 100000)].owner - 1;
            if (p < 100000) clearLand(p); else clearFacility(p - 100000);
            if (owner >= 0) eventReactionLine(owner, 2, 3 + (nextRandom() & 1)); // 15-reactions §3.4 新闻5
        }
        break;
    }
    case 6:
    case 14: {
        int p = pickAny();
        if (p == 0) break;
        replaceNewsToken(body, "%s", propName(p));
        if (prep) { prep->paramA = p; break; } // 阶段 1：调整同区地价
        if (p > 0) {
            Land &base = m_lands[(size_t)p];
            for (int i = 1; i < (int)m_lands.size(); ++i) {
                Land &l = m_lands[(size_t)i];
                if (!sameName(l.name, base.name)) continue;
                int np = t == 6 ? (int)((long long)l.price * 13 / 10) : (int)((long long)l.price * 7 / 10);
                l.price = (uint16_t)std::clamp(np, 0, 65535);
            }
        } else {
            Facility &f = m_facilities[(size_t)(-p)];
            int np = t == 6 ? (int)((long long)f.landPrice * 13 / 10) : (int)((long long)f.landPrice * 7 / 10);
            f.landPrice = (uint16_t)std::clamp(np, 0, 65535);
        }
        break;
    }
    case 7: { // 政府公開拍賣土地：随机一块无主土地公开拍卖，中拍者取得所有权
        std::vector<int> cands;
        for (int i = 1; i < (int)m_lands.size(); ++i)
            if (m_lands[(size_t)i].owner == 0) cands.push_back(i);
        if (!cands.empty()) {
            int landIdx = cands[(size_t)(nextRandom() % (int)cands.size())];
            replaceNewsToken(body, "%s", big5ToUtf8(m_lands[(size_t)landIdx].name));
            if (prep) { prep->paramA = landIdx; break; } // 阶段 1：开始拍卖
            startAuction(-1, 2000 + landIdx);
        }
        break;
    }
    case 8: {
        int best = -1, bestCount = -1;
        for (int i = 0; i < (int)m_players.size(); ++i) {
            if (!m_players[(size_t)i].active) continue;
            int c = propertyCount(i);
            if (c > bestCount) { bestCount = c; best = i; }
        }
        if (best >= 0) {
            m_players[(size_t)best].cash += 10000 * m_priceIndex;
            replaceNewsToken(body, "%s", kCharacterNames[m_players[(size_t)best].character]);
            replaceNewsToken(body, "%d", std::to_string(10000 * m_priceIndex));
            if (prep) { prep->paramA = best; break; } // 阶段 1：发放奖金
        }
        break;
    }
    case 9: {
        int best = -1, bestCount = 1 << 30;
        for (int i = 0; i < (int)m_players.size(); ++i) {
            if (!m_players[(size_t)i].active) continue;
            int c = propertyCount(i);
            if (c < bestCount) { bestCount = c; best = i; }
        }
        if (best >= 0) {
            m_players[(size_t)best].cash += 5000 * m_priceIndex;
            replaceNewsToken(body, "%s", kCharacterNames[m_players[(size_t)best].character]);
            replaceNewsToken(body, "%d", std::to_string(5000 * m_priceIndex));
            if (prep) { prep->paramA = best; break; } // 阶段 1：发放奖金
        }
        break;
    }
    case 10: {
        int best = -1;
        long long bestShares = -1;
        for (int i = 0; i < (int)m_players.size(); ++i) {
            if (!m_players[(size_t)i].active) continue;
            long long total = 0;
            for (int s = 0; s < 12; ++s) total += m_playerStocks[i][s].shares;
            if (total > bestShares) { bestShares = total; best = i; }
        }
        if (best >= 0) {
            m_players[(size_t)best].cash += 10000 * m_priceIndex;
            replaceNewsToken(body, "%s", kCharacterNames[m_players[(size_t)best].character]);
            replaceNewsToken(body, "%d", std::to_string(10000 * m_priceIndex));
            if (prep) { prep->paramA = best; break; } // 阶段 1：发放奖金
        }
        break;
    }
    case 13:
        if (prep) break; // 阶段 1：按股票市值扣款
        for (int i = 0; i < (int)m_players.size(); ++i) {
            PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            long long value = 0;
            for (int s = 0; s < 12; ++s)
                value += (long long)(m_playerStocks[i][s].shares * m_stocks[(size_t)s].price);
            int amount = (int)(value * 5 / 100) * m_priceIndex;
            transfer(i, -1, amount, 0);
        }
        break;
    case 11:
        if (prep) break; // 阶段 1：按现金扣款
        for (int i = 0; i < (int)m_players.size(); ++i) {
            PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            int amount = (int)((long long)q.cash * 5 / 100);
            transfer(i, -1, amount, 0);
        }
        break;
    case 12:
        if (prep) break; // 阶段 1：按地产总价值扣款
        for (int i = 0; i < (int)m_players.size(); ++i) {
            PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            long long total = 0;
            for (const auto &l : m_lands)
                if (l.owner == i + 1) total += l.price + (long long)l.level * l.buildCost;
            for (const auto &f : m_facilities)
                if (f.owner == i + 1) total += f.landPrice + (long long)f.level * f.fee[0];
            int amount = (int)(total / 20) * m_priceIndex;
            transfer(i, -1, amount, 0);
            // 原版新闻 12 会逐人列出应缴地价税；这里按行动者顺序为每位玩家入队一条消息。
            m_log.push_back("[news-tax] player=" + std::to_string(i) + " amount=" + std::to_string(amount));
            pushPassiveAnnounce(0, std::string(kCharacterNames[q.character]) + "\n\n繳交地價稅" +
                                       std::to_string(amount) + "元");
        }
        break;
    case 15: {
        std::vector<int> cands;
        for (int i = 1; i < (int)m_lands.size(); ++i)
            if (m_lands[(size_t)i].level != 0) cands.push_back(i);
        if (!cands.empty()) {
            int p = cands[(size_t)(nextRandom() % (int)cands.size())];
            int owner = (int)m_lands[(size_t)p].owner - 1;
            replaceNewsToken(body, "%s", big5ToUtf8(m_lands[(size_t)p].name));
            if (prep) { prep->paramA = p; break; } // 阶段 1：拆除一层并触发反应
            downgradeLand(p);
            if (owner >= 0) eventReactionLine(owner, 2, 3 + (nextRandom() & 1)); // 新闻15
        }
        break;
    }
    case 16:
        for (auto &q : m_players)
            if (q.active && q.vehicle == 0) q.stopDays = 1;
        break;
    case 17:
        for (auto &q : m_players)
            if (q.active && q.vehicle != 0) q.stopDays = 1;
        break;
    case 18: {
        int p = pickAny();
        replaceNewsToken(body, "%s", propName(p));
        if (prep) { prep->paramA = p; break; } // 阶段 1：相同地名拆除一层/设施降级
        if (p > 0) {
            const char nm[20] = {};
            std::memcpy((void *)nm, m_lands[(size_t)p].name, sizeof(nm));
            for (int i = 1; i < (int)m_lands.size(); ++i) {
                Land &l = m_lands[(size_t)i];
                if (l.level == 0 || !sameName(l.name, nm)) continue;
                if (l.isChain) { l.level = 0; l.isChain = 0; }
                else --l.level;
            }
        } else if (p < 0) {
            downgradeFacility(-p);
        }
        break;
    }
    case 19: {
        int p = pickAny();
        replaceNewsToken(body, "%s", propName(p));
        if (prep) { prep->paramA = p; break; } // 阶段 1：清空并触发反应
        int owner = -1;
        if (p > 0) { owner = (int)m_lands[(size_t)p].owner - 1; clearLand(p); }
        else if (p < 0) { owner = (int)m_facilities[(size_t)(-p)].owner - 1; clearFacility(-p); }
        if (owner >= 0) eventReactionLine(owner, 2, 3 + (nextRandom() & 1)); // 新闻19
        break;
    }
    case 20: {
        int p = pickAny();
        replaceNewsToken(body, "%s", propName(p));
        if (prep) { prep->paramA = p; break; } // 阶段 1：周边降级
        if (p != 0) {
            double cx, cy;
            if (p > 0) { cx = m_lands[(size_t)p].x; cy = m_lands[(size_t)p].y; }
            else { cx = m_facilities[(size_t)(-p)].x; cy = m_facilities[(size_t)(-p)].y; }
            for (int i = 1; i < (int)m_lands.size(); ++i) {
                Land &l = m_lands[(size_t)i];
                if (l.level != 0 && std::fabs(l.x - cx) <= 100 && std::fabs(l.y - cy) <= 100) downgradeLand(i);
            }
            for (int i = 1; i < (int)m_facilities.size(); ++i) {
                Facility &f = m_facilities[(size_t)i];
                if (f.level != 0 && std::fabs(f.x - cx) <= 100 && std::fabs(f.y - cy) <= 100) downgradeFacility(i);
            }
        }
        break;
    }
    case 21: {
        int p = pickAny();
        replaceNewsToken(body, "%s", propName(p));
        if (prep) { prep->paramA = p; break; } // 阶段 1：降级并触发反应
        int owner = -1;
        if (p > 0) { owner = (int)m_lands[(size_t)p].owner - 1; downgradeLand(p); }
        else if (p < 0) { owner = (int)m_facilities[(size_t)(-p)].owner - 1; downgradeFacility(-p); }
        if (owner >= 0) eventReactionLine(owner, 2, 3 + (nextRandom() & 1)); // 新闻21
        break;
    }
    case 22:
        for (auto &q : m_players)
            if (q.active) q.bankStopDays = 15;
        break;
    case 23:
        for (auto &q : m_players)
            if (q.active && q.loan == 0 && q.deposit > 0) q.deposit += (int)((long long)q.deposit * 10 / 100);
        break;
    case 24:
        for (auto &s : m_stocks) s.forced = 1;
        applyForcedStock(0);
        break;
    case 25:
        for (auto &s : m_stocks) s.forced = 0x10;
        applyForcedStock(0);
        break;
    case 26:
        m_marketClosedDays = 10;
        break;
    case 27: {
        int slot = nextRandom() % 12;
        Stock &s = m_stocks[(size_t)slot];
        replaceNewsToken(body, "%s", s.name);
        s.suspendDays = 15;
        s.price = s.prevClose;
        int idx = (m_historyCursor - 1 + 144) % 144;
        m_history[(size_t)slot][(size_t)idx] = (float)s.price;
        break;
    }
    case 28: {
        std::vector<int> cands;
        for (int s = 0; s < (int)m_stocks.size(); ++s)
            if (m_stocks[(size_t)s].suspendDays != 0) cands.push_back(s);
        if (!cands.empty()) {
            int slot = cands[(size_t)(nextRandom() % (int)cands.size())];
            replaceNewsToken(body, "%s", m_stocks[(size_t)slot].name);
            m_stocks[(size_t)slot].suspendDays = 0;
        }
        break;
    }
    case 29: {
        std::vector<int> cands;
        for (int ci = 1; ci < (int)m_commercials.size(); ++ci) {
            const Commercial &c = m_commercials[(size_t)ci];
            if (c.controller == 0 || c.controller > m_players.size()) continue;
            if (m_players[(size_t)(c.controller - 1)].active) cands.push_back(ci);
        }
        if (!cands.empty()) {
            int ci = cands[(size_t)(nextRandom() % (int)cands.size())];
            int op = (int)m_commercials[(size_t)ci].controller - 1;
            replaceNewsToken(body, "%s", big5ToUtf8(m_commercials[(size_t)ci].name));
            if (op >= 0 && op < (int)m_players.size())
                replaceNewsToken(body, "%s", kCharacterNames[m_players[(size_t)op].character]);
            if (prep) { prep->paramA = ci; prep->paramB = op; break; } // 阶段 1：入狱
            int bearer = penaltyBearer(op, 0);
            if (bearer >= 0) addDaysPrison(bearer, 5);
        }
        break;
    }
    case 30:
    case 33: {
        if (m_commercials.size() > 1) {
            int ci = 1 + nextRandom() % ((int)m_commercials.size() - 1);
            Commercial &c = m_commercials[(size_t)ci];
            replaceNewsToken(body, "%s", big5ToUtf8(c.name));
            c.raw28 -= 10000;
            c.raw2c -= 10000;
            applyNewsForced(stockSlotOfCompany(ci), 3);
        }
        break;
    }
    case 31: {
        if (m_commercials.size() > 1) {
            int ci = 1 + nextRandom() % ((int)m_commercials.size() - 1);
            Commercial &c = m_commercials[(size_t)ci];
            replaceNewsToken(body, "%s", big5ToUtf8(c.name));
            c.raw28 += 20000;
            c.raw2c += 20000;
            applyNewsForced(stockSlotOfCompany(ci), 0x30);
        }
        break;
    }
    case 32: {
        if (m_commercials.size() > 1) {
            int ci = 1 + nextRandom() % ((int)m_commercials.size() - 1);
            Commercial &c = m_commercials[(size_t)ci];
            replaceNewsToken(body, "%s", big5ToUtf8(c.name));
            c.raw28 -= 20000;
            c.raw2c -= 20000;
            applyNewsForced(stockSlotOfCompany(ci), 4);
        }
        break;
    }
    case 34: {
        if (m_commercials.size() > 1) {
            int ci = 1 + nextRandom() % ((int)m_commercials.size() - 1);
            Commercial &c = m_commercials[(size_t)ci];
            replaceNewsToken(body, "%s", big5ToUtf8(c.name));
            c.raw28 -= 5000;
            c.raw2c -= 5000;
            applyNewsForced(stockSlotOfCompany(ci), 3);
        }
        break;
    }
    case 35: {
        std::vector<int> cands;
        for (int ci = 1; ci < (int)m_commercials.size(); ++ci)
            if (m_commercials[(size_t)ci].raw28 > 10000) cands.push_back(ci);
        if (!cands.empty()) {
            int ci = cands[(size_t)(nextRandom() % (int)cands.size())];
            Commercial &c = m_commercials[(size_t)ci];
            replaceNewsToken(body, "%s", big5ToUtf8(c.name));
            int p = c.raw28;
            c.raw28 = 2 * p;
            c.raw2c += 2 * p;
            int f = ((p / 10000) << 4) & 0xFF;
            if (f != 0) applyNewsForced(stockSlotOfCompany(ci), f);
        }
        break;
    }
    default:
        break;
    }
    while (body.find("%s") != std::string::npos) replaceNewsToken(body, "%s", "");
    while (body.find("%d") != std::string::npos) replaceNewsToken(body, "%d", "0");
    return body;
}

void Game::applyPendingNewsStage1() {
    if (!m_hasPendingNewsStage1) return;
    const NewsDisplay nd = m_pendingNews;
    m_hasPendingNewsStage1 = false;
    m_pendingNews = NewsDisplay();
    const int t = nd.index;
    switch (t) {
    case 4: {
        int pick = nd.paramA;
        if (pick <= 0) break;
        double cx = 0, cy = 0;
        if (pick < 100000) { cx = m_lands[(size_t)pick].x; cy = m_lands[(size_t)pick].y; }
        else { const Facility &f = m_facilities[(size_t)(pick - 100000)]; cx = f.x; cy = f.y; }
        for (int i = 1; i < (int)m_lands.size(); ++i) {
            const Land &l = m_lands[(size_t)i];
            if (std::fabs(l.x - cx) <= 100 && std::fabs(l.y - cy) <= 100) clearLand(i);
        }
        for (int i = 1; i < (int)m_facilities.size(); ++i) {
            const Facility &f = m_facilities[(size_t)i];
            if (std::fabs(f.x - cx) <= 100 && std::fabs(f.y - cy) <= 100) clearFacility(i);
        }
        for (int i = 0; i < (int)m_players.size(); ++i) {
            PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            if (q.hotelDays > 0 || q.hospitalDays > 0 || q.prisonDays > 0 || q.transitDays > 0) continue;
            if (std::fabs(q.x - cx) <= 100 && std::fabs(q.y - cy) <= 100) {
                q.vehicle = 0;
                addDaysHospital(i, 3);
            }
        }
        break;
    }
    case 5: {
        int p = nd.paramA;
        if (p <= 0) break;
        int owner = (p < 100000) ? (int)m_lands[(size_t)p].owner - 1
                                 : (int)m_facilities[(size_t)(p - 100000)].owner - 1;
        if (p < 100000) clearLand(p); else clearFacility(p - 100000);
        if (owner >= 0) eventReactionLine(owner, 2, 3 + (nextRandom() & 1));
        break;
    }
    case 6:
    case 14: {
        int p = nd.paramA;
        if (p <= 0) break;
        if (p > 0) {
            Land &base = m_lands[(size_t)p];
            for (int i = 1; i < (int)m_lands.size(); ++i) {
                Land &l = m_lands[(size_t)i];
                if (!sameName(l.name, base.name)) continue;
                int np = t == 6 ? (int)((long long)l.price * 13 / 10) : (int)((long long)l.price * 7 / 10);
                l.price = (uint16_t)std::clamp(np, 0, 65535);
            }
        } else {
            Facility &f = m_facilities[(size_t)(-p)];
            int np = t == 6 ? (int)((long long)f.landPrice * 13 / 10) : (int)((long long)f.landPrice * 7 / 10);
            f.landPrice = (uint16_t)std::clamp(np, 0, 65535);
        }
        break;
    }
    case 7:
        if (nd.paramA > 0) startAuction(-1, 2000 + nd.paramA);
        break;
    case 8:
        if (nd.paramA >= 0 && nd.paramA < (int)m_players.size())
            m_players[(size_t)nd.paramA].cash += 10000 * m_priceIndex;
        break;
    case 9:
        if (nd.paramA >= 0 && nd.paramA < (int)m_players.size())
            m_players[(size_t)nd.paramA].cash += 5000 * m_priceIndex;
        break;
    case 10:
        if (nd.paramA >= 0 && nd.paramA < (int)m_players.size())
            m_players[(size_t)nd.paramA].cash += 10000 * m_priceIndex;
        break;
    case 11:
        for (int i = 0; i < (int)m_players.size(); ++i) {
            PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            int amount = (int)((long long)q.cash * 5 / 100);
            transfer(i, -1, amount, 0);
        }
        break;
    case 12:
        for (int i = 0; i < (int)m_players.size(); ++i) {
            PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            long long total = 0;
            for (const auto &l : m_lands)
                if (l.owner == i + 1) total += l.price + (long long)l.level * l.buildCost;
            for (const auto &f : m_facilities)
                if (f.owner == i + 1) total += f.landPrice + (long long)f.level * f.fee[0];
            int amount = (int)(total / 20) * m_priceIndex;
            transfer(i, -1, amount, 0);
        }
        break;
    case 13:
        for (int i = 0; i < (int)m_players.size(); ++i) {
            PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            long long value = 0;
            for (int s = 0; s < 12; ++s)
                value += (long long)(m_playerStocks[i][s].shares * m_stocks[(size_t)s].price);
            int amount = (int)(value * 5 / 100) * m_priceIndex;
            transfer(i, -1, amount, 0);
        }
        break;
    case 15: {
        int p = nd.paramA;
        if (p > 0) {
            int owner = (int)m_lands[(size_t)p].owner - 1;
            downgradeLand(p);
            if (owner >= 0) eventReactionLine(owner, 2, 3 + (nextRandom() & 1));
        }
        break;
    }
    case 18: {
        int p = nd.paramA;
        if (p > 0) {
            const char nm[20] = {};
            std::memcpy((void *)nm, m_lands[(size_t)p].name, sizeof(nm));
            for (int i = 1; i < (int)m_lands.size(); ++i) {
                Land &l = m_lands[(size_t)i];
                if (l.level == 0 || !sameName(l.name, nm)) continue;
                if (l.isChain) { l.level = 0; l.isChain = 0; }
                else --l.level;
            }
        } else if (p < 0) {
            downgradeFacility(-p);
        }
        break;
    }
    case 19: {
        int p = nd.paramA;
        int owner = -1;
        if (p > 0) { owner = (int)m_lands[(size_t)p].owner - 1; clearLand(p); }
        else if (p < 0) { owner = (int)m_facilities[(size_t)(-p)].owner - 1; clearFacility(-p); }
        if (owner >= 0) eventReactionLine(owner, 2, 3 + (nextRandom() & 1));
        break;
    }
    case 20: {
        int p = nd.paramA;
        if (p != 0) {
            double cx, cy;
            if (p > 0) { cx = m_lands[(size_t)p].x; cy = m_lands[(size_t)p].y; }
            else { cx = m_facilities[(size_t)(-p)].x; cy = m_facilities[(size_t)(-p)].y; }
            for (int i = 1; i < (int)m_lands.size(); ++i) {
                Land &l = m_lands[(size_t)i];
                if (l.level != 0 && std::fabs(l.x - cx) <= 100 && std::fabs(l.y - cy) <= 100) downgradeLand(i);
            }
            for (int i = 1; i < (int)m_facilities.size(); ++i) {
                Facility &f = m_facilities[(size_t)i];
                if (f.level != 0 && std::fabs(f.x - cx) <= 100 && std::fabs(f.y - cy) <= 100) downgradeFacility(i);
            }
        }
        break;
    }
    case 21: {
        int p = nd.paramA;
        int owner = -1;
        if (p > 0) { owner = (int)m_lands[(size_t)p].owner - 1; downgradeLand(p); }
        else if (p < 0) { owner = (int)m_facilities[(size_t)(-p)].owner - 1; downgradeFacility(-p); }
        if (owner >= 0) eventReactionLine(owner, 2, 3 + (nextRandom() & 1));
        break;
    }
    case 29: {
        int op = nd.paramB;
        int bearer = penaltyBearer(op, 0);
        if (bearer >= 0) addDaysPrison(bearer, 5);
        break;
    }
    default:
        break;
    }
}

std::string Game::debugNewsBody(int t) const {
    if (t < 0 || t >= 36) return std::string();
    std::string body = kNewsBody[t];
    while (body.find("%s") != std::string::npos) replaceNewsToken(body, "%s", "阿土伯");
    while (body.find("%d") != std::string::npos) replaceNewsToken(body, "%d", "10000");
    return body;
}

std::string Game::debugPrepareNews(int t) {
    NewsDisplay nd;
    nd.text = applyNews(t, &nd);
    if (nd.index >= 0 && nd.index < 36) m_newsDisplayEvents.push_back(nd);
    if (nd.needsStage1) {
        m_pendingNews = nd;
        m_hasPendingNewsStage1 = true;
    }
    return nd.text;
}

void Game::resolveNews() {
    int t = -1;
    for (int guard = 0; guard < 36; ++guard) {
        int cand = m_newsDeck[(size_t)m_newsPtr];
        m_newsPtr = (m_newsPtr + 1) % 36;
        if (newsPrecondition(cand)) { t = cand; break; }
    }
    if (t < 0) return;
    // M2.90：原版回调分两阶段：callback(ev,0) 显示并执行阶段 0 效果；
    // 阶段 1 效果在新闻板停留 2400ms 后才执行（main 通过 applyPendingNewsStage1 触发）。
    NewsDisplay nd;
    nd.text = applyNews(t, &nd);
    if (nd.index >= 0 && nd.index < 36) m_newsDisplayEvents.push_back(nd);
    if (nd.needsStage1) {
        m_pendingNews = nd;
        m_hasPendingNewsStage1 = true;
    }
}

void Game::debugMagicHouse(int group, int magic) { resolveMagicHouse(group, magic); }

// 福神（3/4）与天使（9）共用的免费升级（fcn_0040b110 + fcn_0040f8be）：
// 成功时讯息框「小/大福神/天使顯靈\n\n加蓋一層房屋！」；福神到 5 级骂 event[15]+烟花，否则 event[0|1]。
bool Game::magicUpgradeAtNode(int pi, bool sayMaxLevel) {
    if (!m_map || pi < 0 || pi >= (int)m_players.size()) return false;
    const PlayerState &q = m_players[(size_t)pi];
    if (q.node <= 0 || q.node >= (int)m_map->nodes.size()) return false;
    const uint32_t ref = m_map->nodes[(size_t)q.node].typeAndIdx;
    const int gid = q.godId;
    auto announce = [&]() {
        if (!sayMaxLevel) return;
        const char *nm = (gid == 9) ? "天使" : (gid == 4 ? "大福神" : (gid == 3 ? "小福神" : ""));
        if (*nm) pushPassiveAnnounce(0, std::string(nm) + "顯靈\n\n加蓋一層房屋！", 1500);
        else pushPassiveAnnounce(0, "加蓋一層房屋！", 1500);
    };
    auto react = [&](int level) {
        if (!sayMaxLevel || (gid != 3 && gid != 4)) return; // 天使不说话
        if (level == 5) eventReactionLine(pi, 0, 15);
        else eventReactionLine(pi, 0, nextRandom() & 1);
    };
    if (ref >= 2001 && ref < 4000) {
        int idx = (int)ref - 2000;
        if (idx < 1 || idx >= (int)m_lands.size()) return false;
        Land &l = m_lands[(size_t)idx];
        if (l.isChain) {
            if (l.level == 0) {
                announce();
                l.level = 1;
                pushSfx(50);
                react(1);
                return true;
            }
            return false;
        }
        if (l.level >= 5) return false;
        announce();
        ++l.level;
        pushSfx(50);
        if (l.level == 5) queueUpgradeFireworks();
        react(l.level);
        return true;
    }
    if (ref >= 4001 && ref < 6000) {
        int idx = (int)ref - 4000;
        if (idx < 1 || idx >= (int)m_facilities.size()) return false;
        Facility &f = m_facilities[(size_t)idx];
        static const int cap[5] = {1, 5, 5, 1, 5};
        if (f.level > 0) {
            int t = f.type < 5 ? f.type : 0;
            if (f.level >= cap[t]) return false;
        }
        if (f.level == 0 && !m_players[(size_t)pi].ai) {
            // M0.86：原版 fcn_0040b110 对空地设施的人类先弹 fcn_00440aac 选类型再建立
            m_askKind = AskKind::FacilityType;
            m_askIdx = idx;
            m_askText = "\u8ACB\u9078\u64C7\u8A2D\u65BD\u985E\u5225";
            m_phase = Phase::Ask;
            m_phaseLeft = 0;
            m_timer = 0;
            m_askFreeBuild = false;
            m_askFreeSecond = false;
            m_askFreeCompany = 0;
            m_askFreeTool9 = false;
            m_magicFreeBuild = true;
            m_magicFreePi = pi;
            m_magicFreeGid = gid;
            m_magicFreeSay = sayMaxLevel;
            return true;
        }
        announce();
        if (f.level == 0)
            f.type = (uint8_t)((f.owner == pi + 1) ? (nextRandom() % 4 + 1) : 0);
        ++f.level;
        pushSfx(50);
        if (f.level == 5) queueUpgradeFireworks();
        react(f.level);
        return true;
    }
    return false;
}

bool Game::magicDemolishAtNode(int pi) {
    if (!m_map || pi < 0 || pi >= (int)m_players.size()) return false;
    const PlayerState &q = m_players[(size_t)pi];
    if (q.node <= 0 || q.node >= (int)m_map->nodes.size()) return false;
    const uint32_t ref = m_map->nodes[(size_t)q.node].typeAndIdx;
    if (ref >= 2001 && ref < 4000) {
        int idx = (int)ref - 2000;
        if (idx < 1 || idx >= (int)m_lands.size()) return false;
        Land &l = m_lands[(size_t)idx];
        if (l.isChain) {
            if (l.level == 0) return false;
            l.level = 0;
            l.isChain = 0;
            return true;
        }
        if (l.level == 0) return false;
        --l.level;
        return true;
    }
    if (ref >= 4001 && ref < 6000) {
        int idx = (int)ref - 4000;
        if (idx < 1 || idx >= (int)m_facilities.size()) return false;
        Facility &f = m_facilities[(size_t)idx];
        if (f.level == 0) return false;
        damageOneLevelAtNode(ref);
        return true;
    }
    return false;
}

// 06 §5.5 天使 fcn_0040b110：免费加盖一层（不检查地主；连锁地 level 0→1；设施空地 level 0 不建、只升已有设施）。
bool Game::freeUpgradeAtNode(int pi) {
    if (!m_map || pi < 0 || pi >= (int)m_players.size()) return false;
    const PlayerState &q = m_players[(size_t)pi];
    if (q.node <= 0 || q.node >= (int)m_map->nodes.size()) return false;
    const uint32_t ref = m_map->nodes[(size_t)q.node].typeAndIdx;
    if (ref >= 2001 && ref < 4000) {
        int idx = (int)ref - 2000;
        if (idx < 1 || idx >= (int)m_lands.size()) return false;
        Land &l = m_lands[(size_t)idx];
        if (l.isChain ? l.level >= 1 : l.level >= 5) return false;
        ++l.level;
        if (l.level == 5) queueUpgradeFireworks();
        return true;
    }
    if (ref >= 4001 && ref < 6000) {
        int idx = (int)ref - 4000;
        if (idx < 1 || idx >= (int)m_facilities.size()) return false;
        Facility &f = m_facilities[(size_t)idx];
        static const int cap[5] = {1, 5, 5, 1, 5};
        int t = f.type < 5 ? f.type : 0;
        if (f.level == 0 || f.level >= cap[t]) return false;
        ++f.level;
        if (f.level == 5) queueUpgradeFireworks();
        return true;
    }
    return false;
}

// 06 §5.5 恶魔 fcn_0040ab4a(ref, 0)：拆一层。
// 连锁地清成 level 0 并取消连锁；设施降到 0 时失去类型；受损后不再是旅馆（或 level 0）则该旅馆客人被赶出（hotelDays=0x80）。
void Game::damageOneLevelAtNode(uint32_t ref) {
    if (!m_map) return;
    if (ref >= 2001 && ref < 4000) {
        int idx = (int)ref - 2000;
        if (idx < 1 || idx >= (int)m_lands.size()) return;
        Land &l = m_lands[(size_t)idx];
        if (l.isChain) {
            l.level = 0;
            l.isChain = 0;
        } else if (l.level > 0) {
            --l.level;
        }
        return;
    }
    if (ref >= 4001 && ref < 6000) {
        int idx = (int)ref - 4000;
        if (idx < 1 || idx >= (int)m_facilities.size()) return;
        Facility &f = m_facilities[(size_t)idx];
        if (f.level > 0 && --f.level == 0) f.type = 0;
        if (f.level == 0 || f.type != 1) {
            for (size_t n = 1; n < m_map->nodes.size(); ++n) {
                if (m_map->nodes[n].typeAndIdx != (uint16_t)(4000 + idx)) continue;
                for (size_t k = 0; k < m_players.size(); ++k) {
                    PlayerState &pp = m_players[k];
                    if (pp.hotelDays > 0 && pp.node == (int)n) pp.hotelDays = 0x80;
                }
                break;
            }
        }
    }
}

std::vector<int> Game::magicTargetList(int g) const {
    std::vector<int> out;
    const int n = (int)m_players.size();
    // 0..5: non-negative value, pick the maximum (ties all included).
    if (g >= 0 && g <= 5) {
        long long best = 0;
        for (int i = 0; i < n; ++i) {
            const PlayerState &q = m_players[(size_t)i];
            if (!q.active) continue;
            long long v = 0;
            switch (g) {
            case 0: v = wealth(i); break;
            case 1: v = propertyCount(i); break;
            case 2: {
                for (size_t k = 1; k < m_lands.size(); ++k)
                    if (m_lands[k].owner == i + 1 && m_lands[k].level > 0) ++v;
                for (size_t k = 1; k < m_facilities.size(); ++k)
                    if (m_facilities[k].owner == i + 1 && m_facilities[k].level > 0) ++v;
                break;
            }
            case 3: v = q.cash; break;
            case 4: v = q.deposit; break;
            case 5: v = q.points; break;
            }
            if (v > best) {
                best = v;
                out.clear();
                out.push_back(i);
            } else if (v == best) {
                out.push_back(i);
            }
        }
        return out;
    }
    static const bool kMale[12] = {true, true, true, false, true, false, true, false, false, false, true, false};
    for (int i = 0; i < n; ++i) {
        const PlayerState &q = m_players[(size_t)i];
        if (!q.active) continue;
        bool match = false;
        switch (g) {
        case 6: match = q.vehicle == 0; break;
        case 7: match = q.vehicle == 1; break;
        case 8: match = q.vehicle == 2; break;
        case 9: match = false; break; // no gods in this prototype
        case 10: match = kMale[q.character % 12]; break;
        case 11: match = !kMale[q.character % 12]; break;
        default: match = false; break;
        }
        if (match) out.push_back(i);
    }
    return out;
}

void Game::applyMagic(int e, const std::vector<int> &targets) {
    if (e == 1) {
        // M3.35: fcn_00431caa processes each target sequentially (switch current player,
        // show message, draw three fate cards). Split that loop across frames here so
        // all targets' fate displays/effects no longer pile up out of order.
        std::vector<int> batch;
        batch.reserve(targets.size());
        for (int t : targets)
            if (t >= 0 && t < (int)m_players.size()) batch.push_back(t);
        m_magicFateActive = !batch.empty();
        m_magicFateTargets = std::move(batch);
        m_magicFateNext = 0;
        m_magicFatePlayer = -1;
        m_magicFateRemaining = 0;
        m_magicFateVisitor = m_current;
        return;
    }
    const int visitor = m_current;
    const auto idle = [](const PlayerState &q) {
        return q.hotelDays == 0 && q.hospitalDays == 0 && q.prisonDays == 0 && q.transitDays == 0;
    };
    for (size_t ti = 0; ti < targets.size(); ++ti) {
        const int t = targets[ti];
        if (t < 0 || t >= (int)m_players.size()) continue;
        PlayerState &q = m_players[(size_t)t];
        const std::string nm = kCharacterNames[q.character];
        switch (e) {
        case 0: { // sell all cards at face value
            pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[0]);
            long long gain = sellAllCards(t);
            q.points = (int)(((long long)q.points + gain) & 0xFFFF);
            break;
        }
        case 1: break; // M3.35: handled by the per-target queue above
        case 2: { // prison three days
            pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[2]);
            if (tryUseMianZui(t)) break;
            int bearer = t;
            int nb = tryJiaHuo(t, 0, 0);
            if (nb >= 0) bearer = nb;
            PlayerState &qb = m_players[(size_t)bearer];
            if (qb.ally == visitor + 1) {
                qb.ally = 0;
                qb.allyDays = 0;
                m_players[(size_t)visitor].ally = 0;
                m_players[(size_t)visitor].allyDays = 0;
            }
            addDaysPrison(bearer, 3);
            break;
        }
        case 3:
            pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[3]);
            q.stopDays = (q.stopDays + 1) & 0x7F;
            break;
        case 4:
            pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[4]);
            q.deposit += q.cash;
            q.cash = 0;
            break;
        case 5:
            if (idle(q)) {
                uint32_t ref = 0;
                if (m_map && q.node > 0 && q.node < (int)m_map->nodes.size())
                    ref = m_map->nodes[(size_t)q.node].typeAndIdx;
                if (ref > 2000 && ref < 6000) {
                    pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[5]);
                    magicUpgradeAtNode(t);
                    if (m_phase != Phase::Ask) sayReaction(t, 0, -1, "\uFF1F\uFF1F\uFF1F...", 1000.0);
                }
            }
            if (m_phase == Phase::Ask && m_askKind == AskKind::FacilityType) {
                // M0.97：人类选型后要继续处理剩余目标，先保存起来
                m_magicRest.assign(targets.begin() + (std::ptrdiff_t)(ti + 1), targets.end());
                m_magicRestSpell = e;
                return;
            }
            break;
        case 6: {
            int id = giveRandomCard(t);
            // 原版 fcn_00431caa：名字\n\n得到%s！（「得一張卡片」本身不显示）
            if (id) pushPassiveAnnounce(0, nm + "\n\n\u5F97\u5230" + kCardNames[id] + "\uFF01");
            else pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[6]);
            break;
        }
        case 7:
            if (idle(q)) {
                pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[7]);
                q.dir = (q.dir + 4) & 7;
            }
            break;
        case 8: { // sell all tools at face value
            pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[8]);
            long long gain = sellAllTools(t);
            q.points = (int)(((long long)q.points + gain) & 0xFFFF);
            break;
        }
        case 9: {
            if (idle(q)) {
                uint32_t ref = 0;
                if (m_map && q.node > 0 && q.node < (int)m_map->nodes.size())
                    ref = m_map->nodes[(size_t)q.node].typeAndIdx;
                if (ref > 2000 && ref < 6000) {
                    pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[9]);
                    magicDemolishAtNode(t);
                    sayReaction(t, 0, -1, "\uFF1F\uFF1F\uFF1F...", 1000.0);
                }
            }
            break;
        }
        case 10:
            pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[10]);
            if (tryUseMianZui(t)) break;
            {
                int bearer = t;
                int nb = tryJiaHuo(t, 0, 0);
                if (nb >= 0) bearer = nb;
                addDaysHospital(bearer, 3);
            }
            break;
        case 11:
            if (idle(q)) {
                int ref = 0;
                if (m_map && q.node > 0 && q.node < (int)m_map->nodes.size()) {
                    uint16_t rc = m_map->nodes[(size_t)q.node].typeAndIdx;
                    if ((rc >= 2001 && rc < 4000) || (rc >= 4001 && rc < 6000)) ref = (int)rc;
                }
                if (ref != 0) {
                    pushPassiveAnnounce(0, nm + "\n\n" + kMagicNames[11]);
                    startAuction(t, ref);
                    if (m_aucOpen) m_aucPostSayPlayer = t;
                }
            }
            break;
        default:
            break;
        }
    }
}

void Game::resolveMagicHouse(int forcedGroup, int forcedMagic) {
    if (m_players.empty() || m_gameOver) return;
    m_magicFateActive = false;
    m_magicFateTargets.clear();
    m_magicFateNext = 0;
    m_magicFatePlayer = -1;
    m_magicFateRemaining = 0;
    m_magicFateVisitor = -1;
    m_landingPending = false;
    m_objectForcedStop = false;
    m_roadblockForcedLand = false;
    m_magicRest.clear();
    m_magicRestSpell = -1;
    int g = 0;
    std::vector<int> targets;
    if (forcedGroup >= 0) {
        g = forcedGroup;
        targets = magicTargetList(g);
    } else {
        for (int attempt = 0; attempt < 200; ++attempt) {
            g = nextRandom() % 12;
            targets = magicTargetList(g);
            if (!targets.empty()) break;
        }
    }
    if (targets.empty()) return;
    m_magicGroup = g;
    m_magicTargets = targets;
    if (forcedMagic >= 0) {
        m_magicTargets.clear();
        applyMagic(forcedMagic, targets);
        return;
    }
    const PlayerState &cur = m_players[(size_t)m_current];
    if (cur.ai) {
        bool self = false;
        for (int t : targets)
            if (t == m_current) self = true;
        int e = 6;
        if (!self) {
            e = nextRandom() % 11;
            if (e == 6) e = 7;
        }
        m_magicTargets.clear();
        // M2.12：原版 fcn_0043380a AI 分支只显示「組名\n\n法術名」1.5 秒（fcn_00440cac），
        // 不播放 37/38/46/41 语音；随后 fcn_00431caa 执行法术。
        pushPassiveAnnounce(0, std::string(kMagicGroupNames[std::clamp(g, 0, 11)]) + "\n\n" + kMagicNames[std::clamp(e, 0, 11)]);
        applyMagic(e, targets);
        return;
    }
    // M2.12：人类分支不再在此预排语音；原版由 fcn_004325c2 魔法屋状态机按台词时序播放 37/38/39/46+g/40。
    m_askKind = AskKind::MagicHouse;
    m_askText = "\u9B54\u6CD5\u5C4B\uFF1A\u8ACB\u9078\u64C7\u9B54\u6CD5";
    m_phase = Phase::Ask;
    m_phaseLeft = 0;
    m_timer = 0;
}

void Game::chooseMagic(int e) {
    if (!(m_phase == Phase::Ask && m_askKind == AskKind::MagicHouse)) return;
    if (e < 0 || e > 11) return;
    std::vector<int> targets = m_magicTargets;
    m_magicTargets.clear();
    m_magicRest.clear();
    m_magicRestSpell = -1;
    m_askKind = AskKind::None;
    applyMagic(e, targets);
    if (m_phase == Phase::Ask && m_askKind == AskKind::FacilityType) return; // M0.86：空地设施先选类型再建立
    if (m_phase == Phase::Ask) {
        m_phase = Phase::Settle;
        m_phaseLeft = 0;
        m_timer = 0;
    }
}

bool Game::beginNextMagicFateTarget() {
    if (!m_magicFateActive) return false;
    if (m_magicFatePlayer >= 0) {
        if (m_magicFateRemaining > 0 || hasPendingFate()) return true;
        m_magicFatePlayer = -1;
    }
    if (m_magicFateNext >= m_magicFateTargets.size()) {
        const int visitor = m_magicFateVisitor;
        m_magicFateActive = false;
        m_magicFateTargets.clear();
        m_magicFateNext = 0;
        m_magicFateRemaining = 0;
        m_magicFatePlayer = -1;
        m_magicFateVisitor = -1;
        if (visitor >= 0 && visitor < (int)m_players.size()) m_current = visitor;
        return false;
    }
    const int t = m_magicFateTargets[m_magicFateNext++];
    m_magicFatePlayer = t;
    m_current = t; // original fcn_00431caa switches current_player to each target
    const PlayerState &q = m_players[(size_t)t];
    pushPassiveAnnounce(0, std::string(kCharacterNames[q.character]) + "\n\n" + kMagicNames[1]);
    const size_t before = m_pendingFates.size();
    for (int k = 0; k < 3; ++k) resolveFate(true);
    m_magicFateRemaining = (int)(m_pendingFates.size() - before);
    return true;
}

void Game::flushPendingLanding() {
    if (!m_landingPending) return;
    m_landingPending = false;
    m_phaseLeft = 0;
    m_timer = 0;
    resolveLanding();
}

bool Game::fatePrecondition(int &t) const {
    const PlayerState &p = m_players[(size_t)m_current];
    switch (t) {
    case 0: {
        for (size_t i = 1; i < m_lands.size(); ++i)
            if (m_lands[i].owner == m_current + 1 && m_lands[i].level != 0) return true;
        return false;
    }
    case 1: {
        for (size_t i = 1; i < m_lands.size(); ++i)
            if (m_lands[i].owner == m_current + 1 && m_lands[i].level == 0) return true;
        return false;
    }
    case 5: {
        // Birthday (06-events-gods-places.md §3.1 row 5): any other active player holds a card.
        for (int i = 0; i < (int)m_players.size(); ++i)
            if (i != m_current && m_players[(size_t)i].active && cardCount(i) > 0) return true;
        return false;
    }
    case 8:
    case 9: {
        // Violation / sell all stocks: current player holds at least one stock.
        for (int slot = 0; slot < 12; ++slot)
            if (m_playerStocks[m_current][slot].shares > 0) return true;
        return false;
    }
    case 10:
    case 11:
        if (p.vehicle == 1) t = 10;
        else if (p.vehicle == 2) t = 11;
        else return false;
        return true;
    case 12:
    case 13:
        if (p.vehicle == 0) t = 12;
        else if (p.vehicle == 1) t = 13;
        else return false;
        return true;
    case 14:
    case 15:
    case 16:
        if (p.vehicle == 0) t = 14;
        else if (p.vehicle == 1) t = 15;
        else if (p.vehicle == 2) t = 16;
        else return false;
        return true;
    case 33:
    case 34:
    case 35:
    case 36:
        return m_stage == 0;
    default:
        return true;
    }
}

int Game::fateIllustration(int t) const {
    // 原版表 ref_00475fb4（Rich4.exe DGROUP 0x475fb4）：37 张通用卡 + 4 张地图各 4 张坐牢卡。
    static const short kFateIllus[49] = {
        477, 478, 479, 480, 481, 482, 483, 484, 485, 486, 487, 488, 489, 490, 491, 492, 493,
        494, 495, 496, 497, 497, 497, 498, 498, 499, 500, 501, 501, 501, 502, 503, 504,
        505, 506, 507, 508, 505, 509, 510, 511, 512, 506, 507, 513, 514, 515, 510, 516};
    if (t < 0 || t > 36) return -1;
    int idx = t;
    if (t >= 33) idx = t + 4 * std::clamp(m_mapIndex, 0, 3);
    return kFateIllus[idx];
}

std::string Game::fateCardText(int t) const {
    const long long F = m_priceIndex;
    auto num = [](long long v) { return std::to_string(v); };
    switch (t) {
    case 0: return "強制拆除房屋一棟";
    case 1: return "強制徵收土地一處";
    case 2: return "人頭被盜用冒貸" + num(10000LL * F) + "元";
    case 3: return "支票跳票\n銀行拒絕往來一個月";
    case 4: {
        // 原版回调 mode0 固定输出 ref_0048c5b0=10：由每人存款挪用 10%，卡面写 10％。
        return "侵入銀行電腦\n挪用其他人存款10％";
    }
    case 5: return "今天是你生日\n向每人收取一張卡片";
    case 6: return "強迫出國觀光3天";
    case 7: return "被外星人綁架3天";
    case 8: return "股票違約交割損失股票10％";
    case 9: return "變賣所有股票求現";
    case 10: return "機車被偷遺失";
    case 11: return "汽車撞電線桿全毀";
    case 12: return "掉進水溝就醫3天";
    case 13: return "騎機車摔傷住院3天";
    case 14: return "行人闖越馬路罰款" + num(3000LL * F) + "元";
    case 15: return "騎機車未戴安全帽\n罰款" + num(3000LL * F) + "元";
    case 16: return "汽車超速罰款" + num(3000LL * F) + "元";
    case 17: return "請所有人吃大餐\n花費" + num(6000LL * F) + "元";
    case 18: return "亂丟垃圾罰款" + num(600LL * F) + "元";
    case 19: return "你家小狗亂大小便\n罰款" + num(1500LL * F) + "元";
    case 20: return "在路邊撿到" + num(1000LL * F) + "元";
    case 21: return "在路邊撿到" + num(2000LL * F) + "元";
    case 22: return "在路邊撿到" + num(3000LL * F) + "元";
    case 23: return "遺失錢包損失" + num(1000LL * F) + "元";
    case 24: return "遺失錢包損失" + num(2000LL * F) + "元";
    case 25: return "意外獲得遺產" + num(10000LL * F) + "元";
    case 26: return "被倒會損失" + num(8000LL * F) + "元";
    case 27: return "發票中獎" + num(4000LL * F) + "元";
    case 28: return "發票中獎" + num(6000LL * F) + "元";
    case 29: return "發票中獎" + num(8000LL * F) + "元";
    case 30: return "付保險金" + num(5000LL * F) + "元";
    case 31: return "領取保險金" + num(5000LL * F) + "元";
    case 32: return "變賣所有卡片道具";
    case 33:
    case 34:
    case 35:
    case 36: {
        static const char *const kNames[4][4] = {
            {"酒醉大鬧警局", "防礙風化", "走私毒品", "販賣大補帖"},
            {"酒醉大鬧警局", "違法聚眾示威", "獵捕保育動物", "盜賣國寶"},
            {"誘騙未成年少女", "防礙風化", "走私毒品", "施放毒氣"},
            {"非法持有槍械", "毆打警員", "獵捕保育動物", "盜賣國家機密"}};
        static const int kDays[4] = {3, 5, 7, 9};
        const int map = std::clamp(m_mapIndex, 0, 3);
        const int k = t - 33;
        return std::string(kNames[map][k]) + (map == 2 && k == 0 ? "拘役" : "坐牢") +
               std::to_string(kDays[k]) + "天";
    }
    default: return std::string();
    }
}

void Game::resolveFate(bool fromMagic) {
    int t = -1;
    for (int guard = 0; guard < 37; ++guard) {
        int cand = m_fateDeck[(size_t)m_fatePtr];
        m_fatePtr = (m_fatePtr + 1) % 37;
        if (fatePrecondition(cand)) { t = cand; break; }
    }
    if (t < 0) return;
    // M2.85：原版 fcn_0044db81 先显示 Panel#66.1 全屏命运卡（1.6s），再执行效果，再等 0.8s；
    // 正文/插图在效果执行前由原版回调 mode=0 绘制；语音 Speaking#185+t（坐牢 218+4·地图+t−33）。
    enqueueVoice(t <= 32 ? 185 + t : 218 + 4 * m_mapIndex + (t - 33));
    pushFateDisplay(t);
    m_pendingFates.push_back({m_current, t, fromMagic});
}

void Game::applyPendingFate() {
    if (m_pendingFates.empty()) return;
    PendingFate pf = m_pendingFates.front();
    m_pendingFates.erase(m_pendingFates.begin());
    if (pf.magic && m_magicFateActive && m_magicFateRemaining > 0) --m_magicFateRemaining;
    if (pf.player < 0 || pf.player >= (int)m_players.size() || pf.type < 0 || pf.type > 36) return;
    const int cur = pf.player;
    const int t = pf.type;
    PlayerState &p = m_players[(size_t)cur];
    switch (t) {
    case 0: {
        std::vector<int> cands;
        for (int i = 1; i < (int)m_lands.size(); ++i)
            if (m_lands[(size_t)i].owner == cur + 1 && m_lands[(size_t)i].level != 0) cands.push_back(i);
        if (!cands.empty()) {
            Land &l = m_lands[(size_t)cands[(size_t)(nextRandom() % (int)cands.size())]];
            int comp = (int)l.level * l.buildCost;
            l.level = 0;
            l.isChain = 0;
            p.cash += comp;
            eventReactionLine(cur, 2, 3 + (nextRandom() & 1)); // 15-reactions §3.4 命运0
        }
        break;
    }
    case 1: {
        std::vector<int> cands;
        for (int i = 1; i < (int)m_lands.size(); ++i)
            if (m_lands[(size_t)i].owner == cur + 1 && m_lands[(size_t)i].level == 0) cands.push_back(i);
        if (!cands.empty()) {
            int pick = cands[(size_t)(nextRandom() % (int)cands.size())];
            startLandFlashOne(pick);
            Land &l = m_lands[(size_t)pick];
            int comp = l.price;
            l.owner = 0;
            l.expire = 0;
            p.cash += comp;
        }
        break;
    }
    case 2: {
        int amount = 10000 * m_priceIndex;
        int r = luckRoll(1);
        if (r == 1) { break; }
        if (r == 2) amount *= 2;
        p.loan += amount;
        if (p.loanDue == 0) p.loanDue = todaySerial() + 90;
        insuranceClaim(cur, amount); // 冒贷金额理赔（06 §2.3）
        break;
    }
    case 3: {
        int r = luckRoll(1);
        if (r == 1) { break; }
        p.bankRejectDays = 30;
        break;
    }
    case 4: {
        for (int i = 0; i < (int)m_players.size(); ++i) {
            if (i == cur || !m_players[(size_t)i].active) continue;
            PlayerState &o = m_players[(size_t)i];
            int amt = (int)((long long)o.deposit / 10);
            if (amt > 0) {
                o.deposit -= amt;
                p.deposit += amt;
            }
        }
        break;
    }
    case 5: {
        // Birthday: collect one card from every other active player who holds cards.
        // 06 §3.1 entry 5 / fcn_0044c3b7：给卡者先固定；AI 随机拿一张，人类逐人弹出选卡列表（不可取消）。
        m_birthGivers.clear();
        m_birthGot = 0;
        m_birthGiverPos = 0;
        m_birthHand.clear();
        for (int i = 0; i < (int)m_players.size(); ++i)
            if (i != cur && m_players[(size_t)i].active && cardCount(i) > 0)
                m_birthGivers.push_back(i);
        if (m_birthGivers.empty()) break; // 通常被 fatePrecondition 过滤
        if (!m_players[(size_t)cur].ai) {
            startBirthdayAsk(); // 人类：进入选卡列表；收完在 finishBirthdayAsk 发台词
            break;
        }
        int got = 0;
        for (int i : m_birthGivers) {
            PlayerState &q = m_players[(size_t)i];
            std::vector<int> ids;
            for (int s = 0; s < 15; ++s)
                if (q.cards[s] != 0) ids.push_back(q.cards[s]);
            if (ids.empty()) continue;
            int pick = ids[(size_t)(nextRandom() % (int)ids.size())];
            consumeCard(i, pick);
            receiveCard(cur, pick);
            ++got;
        }
        m_birthGivers.clear();
        if (got > 0) {
            // M2.60：原版只有 event[0|1] 角色台词，无自定义消息气泡。
            eventReactionLine(cur, 0, nextRandom() & 1); // event[0|1] face 0
        }
        break;
    }
    case 8: {
        // Violation of delivery: r=1 exempt; else sell trunc(shares*10%) per stock, proceeds to pool.
        int r = luckRoll(1);
        if (r == 1) { break; }
        for (int slot = 0; slot < 12; ++slot) {
            int shares = m_playerStocks[cur][slot].shares;
            if (shares <= 0) continue;
            int n = (int)((long long)shares * 10 / 100);
            if (n > 0) sellStock(cur, slot, n, 0);
        }
        financeRecall(); // 02 §8.7：命运 8 之后检查银行经营权易主
        break;
    }
    case 9: {
        // Sell all stocks for cash (mode 1 = proceeds to deposit), then event[5] face 2.
        int r = luckRoll(1);
        if (r == 1) { break; }
        for (int slot = 0; slot < 12; ++slot) {
            int shares = m_playerStocks[cur][slot].shares;
            if (shares <= 0) continue;
            sellStock(cur, slot, shares, 1);
        }
        financeRecall(); // 02 §8.7：命运 9 之后检查银行经营权易主
        if (!m_gameOver) eventReactionLine(cur, 2, 5); // event[5] face 2
        break;
    }
    case 6:
    case 7: {
        int r = luckRoll(2);
        if (r == 1) { break; }
        int days = r == 2 ? 6 : 3;
        if (tryUseMianZui(cur)) break; // 06 §2.2：神明判定在前，免罪/嫁祸在后
        int bearer = cur;
        int nb = tryJiaHuo(cur, 0, 0);
        if (nb >= 0) bearer = nb;
        addDaysTransit(bearer, days, t == 7 ? 1 : 0);
        break;
    }
    case 10:
    case 11: {
        int r = luckRoll(2);
        if (r == 1) { break; }
        if (p.vehicle == 1) ++m_toolPool[5];
        else if (p.vehicle == 2) ++m_toolPool[6];
        p.vehicle = 0;
        p.origVehicle = 0;
        p.engTurns = 0;
        p.spriteSlot = 0;
        p.origDice = 1;
        m_diceCount = 1;
        eventReactionLine(cur, 2, t == 10 ? 3 + (nextRandom() & 1) : 3); // 命运 10/11
        break;
    }
    case 12:
    case 13: {
        int r = luckRoll(2);
        if (r == 1) { break; }
        int days = r == 2 ? 6 : 3;
        if (tryUseMianZui(cur)) break;
        int bearer = cur;
        int nb = tryJiaHuo(cur, 0, 0);
        if (nb >= 0) bearer = nb;
        destroyVehicle(bearer); // 原版 fcn_0040cd07：機車/汽車报废还池，工程車结束
        addDaysHospital(bearer, days);
        break;
    }
    case 14:
    case 15:
    case 16: {
        int r = luckRoll(1);
        if (r == 1) { avoidReactionLine(cur, 3000 * m_priceIndex); break; }
        if (r == 2) loseMoneyToSystem(6000 * m_priceIndex, 0);
        else loseMoneyToSystem(3000 * m_priceIndex, 0);
        break;
    }
    case 17:
    case 18:
    case 19: {
        int base = t == 17 ? 6000 : (t == 18 ? 600 : 1500);
        int r = luckRoll(1);
        if (r == 1) { avoidReactionLine(cur, base * m_priceIndex); break; }
        loseMoneyToSystem(base * m_priceIndex * (r == 2 ? 2 : 1), 0);
        break;
    }
    case 20:
    case 21:
    case 22: {
        int base = t == 20 ? 1000 : (t == 21 ? 2000 : 3000);
        int r = luckRoll(0);
        if (r == 1) { break; }
        gainMoney(base * m_priceIndex * (r == 2 ? 2 : 1), 0);
        break;
    }
    case 23:
    case 24: {
        int base = t == 23 ? 1000 : 2000;
        int r = luckRoll(1);
        if (r == 1) { avoidReactionLine(cur, base * m_priceIndex); break; }
        loseMoneyToSystem(base * m_priceIndex * (r == 2 ? 2 : 1), 0);
        break;
    }
    case 25: {
        int r = luckRoll(0);
        if (r == 1) { break; }
        gainMoney(10000 * m_priceIndex * (r == 2 ? 2 : 1), 0);
        break;
    }
    case 26: {
        int r = luckRoll(1);
        if (r == 1) { avoidReactionLine(cur, 8000 * m_priceIndex); break; }
        loseMoneyToSystem(8000 * m_priceIndex * (r == 2 ? 2 : 1), 0);
        break;
    }
    case 27:
    case 28:
    case 29: {
        int base = t == 27 ? 4000 : (t == 28 ? 6000 : 8000);
        int r = luckRoll(0);
        if (r == 1) { break; }
        gainMoney(base * m_priceIndex * (r == 2 ? 2 : 1), 0);
        break;
    }
    case 30: {
        int r = luckRoll(1);
        if (r == 1) { avoidReactionLine(cur, 5000 * m_priceIndex); break; }
        loseMoneyToSystem(5000 * m_priceIndex * (r == 2 ? 2 : 1), 0);
        break;
    }
    case 31: {
        int r = luckRoll(0);
        if (r == 1) { break; }
        gainMoney(5000 * m_priceIndex * (r == 2 ? 2 : 1), 0);
        break;
    }
    case 32: {
        int r = luckRoll(2);
        if (r == 1) break; // luckRoll 已显示「X保佑\n\n逃過此劫！」
        long long gain = sellAllTools(cur) + sellAllCards(cur);
        p.points = (int)(((long long)p.points + gain) & 0xFFFF);
        eventReactionLine(cur, 2, 3); // 命运 32
        break;
    }
    case 33:
    case 34:
    case 35:
    case 36: {
        static const int kDays[4] = {3, 5, 7, 9};
        int days = kDays[t - 33];
        int r = luckRoll(2);
        if (r == 1) {
            eventReactionLine(cur, 0, 0); // 命运 33–36 逃过：event[0] 表情0
            break;
        }
        if (r == 2) days *= 2;
        if (tryUseMianZui(cur)) break;
        int bearer = cur;
        int nb = tryJiaHuo(cur, 0, 0);
        if (nb >= 0) bearer = nb;
        addDaysPrison(bearer, days);
        break;
    }
    default:
        break;
    }
}

int Game::calcLandToll(int ownerPlus1, const char *name) const {
    int total = 0;
    for (const auto &l : m_lands) {
        if (l.owner != ownerPlus1 || l.isChain) continue;
        if (std::strcmp(l.name, name) != 0) continue;
        total += l.toll[std::clamp((int)l.level, 0, 5)];
    }
    return total;
}

int Game::wheelResult(int kind) const {
    // kind 0 = chance, 1 = hotel stay days, 2 = shopping mall multiplier,
    // 3 = parking fee. -1 = empty cell. AI wheels stop at 39 (the "39" slot),
    // which maps to start+3 (mod 12): the first non-empty cell clockwise.
    static const int table[4][12] = {
        {1, -1, 0, -1, 1, -1, 2, -1, 3, -1, 2, -1},
        {-1, -1, 1, -1, -1, 4, -1, 3, -1, -1, 2, -1},
        {1, -1, 6, -1, 5, -1, 4, -1, 3, -1, 2, -1},
        {5, -1, 3, -1, 30, -1, 20, -1, 15, -1, 10, -1},
    };
    int start = nextRandom() % 12;
    for (int k = 0; k < 12; ++k) {
        int v = table[kind][(start + 3 + k) % 12];
        if (v >= 0) return v;
    }
    return 0;
}

void Game::startWheel(int kind, const std::string &name, int cont, int arg, int arg2, int slot) {
    m_wheelPending = true;
    m_wheelKind = kind & 3;
    m_wheelName = name;
    m_wheelStartCell = nextRandom() % 12;
    m_wheelCont = cont;
    m_wheelArg = arg;
    m_wheelArg2 = arg2;
    m_wheelSlot = slot;
    if (!m_animation) {
        // 无界面（headless/截图/关闭动画）：按电脑停止帧 39 直接结算。
        finishWheel((m_wheelStartCell + 39) % 12);
    }
}

void Game::finishWheel(int stopCell) {
    if (!m_wheelPending) return;
    static const int table[4][12] = {
        {1, -1, 0, -1, 1, -1, 2, -1, 3, -1, 2, -1},
        {-1, -1, 1, -1, -1, 4, -1, 3, -1, -1, 2, -1},
        {1, -1, 6, -1, 5, -1, 4, -1, 3, -1, 2, -1},
        {5, -1, 3, -1, 30, -1, 20, -1, 15, -1, 10, -1},
    };
    const int kind = m_wheelKind;
    int k = ((stopCell % 12) + 12) % 12;
    int value = -1;
    for (int i = 0; i < 12; ++i) {
        const int v = table[kind][(k + i) % 12];
        if (v >= 0) { value = v; break; }
    }
    if (value < 0) value = 0;
    const int cont = m_wheelCont, arg = m_wheelArg, arg2 = m_wheelArg2, slot = m_wheelSlot;
    m_wheelPending = false;
    m_wheelCont = 0;
    if (cont == 1 || cont == 2 || cont == 3) {
        if (m_current < 0 || m_current >= (int)m_players.size()) return;
        if (arg <= 0 || arg >= (int)m_commercials.size()) return;
        PlayerState &p = m_players[(size_t)m_current];
        Commercial &c = m_commercials[(size_t)arg];
        if (cont == 1) {
            if (value == 0) {
                pushPassiveAnnounce(0, "不用出國！", 1500);
                eventReactionLine(m_current, 0, 2);
            } else {
                const int amount = arg2 * value * m_priceIndex;
                const PlayerState &ow = m_players[(size_t)std::clamp((int)c.controller - 1, 0, (int)m_players.size() - 1)];
                pushPassiveAnnounce(0, companyFeeMessage(c, ow, amount, "旅遊費"), 1500);
                transfer(m_current, 100 + arg, amount, 0);
                if (p.active && !m_gameOver) addDaysTransit(m_current, value, 0);
                companyFeeReaction(m_current, amount);
            }
        } else if (cont == 2) {
            p.insuranceDays = (p.insuranceDays + value) & 0x7F;
        } else {
            p.insuranceDays = (p.insuranceDays + value) & 0x7F;
            const int amount = arg2 * value * m_priceIndex;
            const PlayerState &ow = m_players[(size_t)std::clamp((int)c.controller - 1, 0, (int)m_players.size() - 1)];
            pushPassiveAnnounce(0, companyFeeMessage(c, ow, amount, "保險費"), 1500);
            transfer(m_current, 100 + arg, amount, 0);
            companyFeeReaction(m_current, amount);
        }
        companySubscribe(arg, slot);
    } else if (cont == 4) {
        settleFacilityAfterWheel(arg, arg2, value);
    }
    if (m_wheelResumeLanding) {
        m_wheelResumeLanding = false;
        if (m_current >= 0 && m_current < (int)m_players.size()) {
            PlayerState &p = m_players[(size_t)m_current];
            applyLandingGodOnce(p);
            engineeringDemolish(p);
        }
    }
}

void Game::settleFacilityAfterWheel(int idx, int owner, int n) {
    Facility &f = m_facilities[(size_t)idx];
    PlayerState &p = m_players[(size_t)m_current];
    std::string fname = big5ToUtf8(f.name);
    (void)p;
    const std::string feeName = f.type == 1 ? "住宿費" : "購物費";
    if (owner < 0 || owner >= (int)m_players.size() || !m_players[(size_t)owner].active) return;
    if (ownerFeeExempts(owner, f.tmpState, feeName)) return;
    long long amount = 0;
    int stayDays = 0;
    if (f.type == 1) {
        stayDays = n;
        long long rate = (long long)f.fee[f.level] * m_priceIndex;
        if (f.tmpState & 0xF0) rate *= 2;
        amount = rate * n;
        pushPassiveAnnounce(0, "休息" + std::to_string(stayDays) + "天\n\n費用" + std::to_string(amount) + "元！", 1500);
    } else if (f.type == 2) {
        long long rate = (long long)f.fee[f.level] * m_priceIndex;
        if (f.tmpState & 0xF0) rate *= 2;
        amount = rate * n;
        stayDays = n; // 购物中心倍数（用于原版讯息文本）
        pushPassiveAnnounce(0, "您的消費金額為\n\n" + std::to_string(rate) + "x" + std::to_string(n) + "倍=" +
                       std::to_string(amount) + "元", 1500);
    } else {
        return;
    }
    if (amount <= 0) return;
    completeFacilityPayment(idx, owner, (int)amount, feeName, stayDays);
}

void Game::settleLand(int idx) {
    Land &l = m_lands[(size_t)idx];
    PlayerState &p = m_players[(size_t)m_current];
    std::string lname = big5ToUtf8(l.name);
    int owner = (int)l.owner - 1;

    if (l.owner == 0) {
        if (p.sleepwalkDays != 0) return;
        if (p.godId == 12) return; // 土地公：无主地由落地效果免费拿走，不出现购买询问（06 §5.5）
        if (p.godId == 7 || p.godId == 8 || p.godId == 15) {
            pushPassiveAnnounce(0, std::string(kGodNames[p.godId]) + "顯靈\n\n投資失敗！", 1500);
            return;
        }
        // M3.38 用户反馈：空地上若附身神明有落地结算（天使加盖等），先结算神明再询问购买。
        // 土地公已在上方直接返回（后续强占），坏神已提前返回。
        applyLandingGodOnce(p);
        int price = (int)(((long long)l.price + (long long)l.level * l.buildCost) * m_priceIndex);
        if (p.cash < price) { pushPassiveAnnounce(0, "\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF01", 1500); return; }
        if (!p.ai) {
            // Original: "<name>\n\n費用:%d元\n\n是否買下此地？" + YES/NO at (220,320)
            m_askKind = AskKind::LandBuy;
            m_askIdx = idx;
            m_askText = lname + "\n\n\u8CBB\u7528:" + std::to_string(price) + "\u5143\n\n\u662F\u5426\u8CB7\u4E0B\u6B64\u5730\uFF1F";
            m_phase = Phase::Ask;
            return;
        }
        if (!aiWantsBuy(price)) return;
        p.cash -= price;
        l.owner = (uint8_t)(m_current + 1);
        l.expire = landExpireDate();
        pushSfx(49);
        sameStreetReactionLine(m_current, idx, false);
        if (p.godId == 3 || p.godId == 4) {
            magicUpgradeAtNode(m_current, true);
        }
    } else if (l.owner == m_current + 1) {
        if (p.sleepwalkDays != 0) return;
        if (p.godId == 7 || p.godId == 8 || p.godId == 15) {
            pushPassiveAnnounce(0, std::string(kGodNames[p.godId]) + "顯靈\n\n投資失敗！", 1500);
            return;
        }
        // M3.38：用户要求神明的结算先于购买/升级询问；天使加盖、恶魔拆屋先完成，
        // 再按结算后的等级决定是否询问升级（土地公无主地仍走上方的免费取得分支）。
        applyLandingGodOnce(p);
        if (l.isChain || l.level >= 5) return;
        int cost = (int)((long long)l.buildCost * m_priceIndex);
        if (p.cash < cost) { pushPassiveAnnounce(0, "\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF01", 1500); return; }
        if (!p.ai) {
            m_askKind = AskKind::LandUpgrade;
            m_askIdx = idx;
            m_askText = lname + "\n\n升級費用:" + std::to_string(cost) + "元\n\n是否升級？";
            m_phase = Phase::Ask;
            return;
        }
        p.cash -= cost;
        ++l.level;
        pushSfx(50);
        if (l.level == 5) { eventReactionLine(m_current, 0, 15); queueUpgradeFireworks(); }
        else sameStreetReactionLine(m_current, idx, true);
        if (p.godId == 3 || p.godId == 4) {
            magicUpgradeAtNode(m_current, true);
        }
    } else if (owner >= 0 && owner < (int)m_players.size() && m_players[(size_t)owner].active) {
        const PlayerState &ow = m_players[(size_t)owner];
        const std::string feeName = "過路費";
        if (ownerFeeExempts(owner, l.tmpState, feeName)) return; // 02 §3.4
        long long amount = 0;
        if (l.isChain) {
            int cnt = 0;
            for (const auto &o : m_lands)
                if (o.owner == l.owner && o.isChain) ++cnt;
            amount = 2000LL * cnt * m_priceIndex;
        } else {
            amount = (long long)calcLandToll(l.owner, l.name) * m_priceIndex;
        }
        if (l.tmpState & 0xF0) amount *= 2; // 涨价
        if (amount <= 0) return;
        // 02 §3.3：先显示地名牌、地主（及同盟）与应缴过路费金额
        std::string ownerStr = kCharacterNames[ow.character];
        const bool allySplit = ow.ally != 0 && ow.ally - 1 < (int)m_players.size() && ow.ally != l.owner;
        if (allySplit) ownerStr += "與" + std::string(kCharacterNames[m_players[(size_t)(ow.ally - 1)].character]);
        pushPassiveAnnounce(0, lname + "\n\n" + (allySplit ? "屬" : "此地屬") + ownerStr + "\n\n請付" +
                       std::to_string(amount) + "元" + feeName, 1500);
        long long origAmount = amount;
        amount = godModifyFee(m_current, amount, feeName, &origAmount);
        if (amount <= 0) return; // 大財神免付：godModifyFee 已播庆幸台词
        updateHostility(m_current, owner, (int)(amount / 100)); // 02 §3.7：神明修正后、卡片前
        int toll = (int)amount;
        int payer = m_current;
        const PlayerState &pp = m_players[(size_t)payer];
        const bool bigFee = amount >= 2000LL * m_priceIndex || amount > (long long)pp.cash + pp.deposit;
        if (bigFee) {
            if (!pp.ai) {
                // 人类：免費卡→是/否询问；再嫁禍卡→单候选是/否或多候选列表。
                if (hasCard(payer, 20)) {
                    beginPassiveFree(1, idx, owner, toll, 0,
                                     std::string(kCharacterNames[pp.character]) + "\n\n是否使用免費卡？");
                    return;
                }
                if (hasCard(payer, 19) && beginJiaHuoPrompt(1, idx, owner, toll, 0, 1)) return;
            } else {
                if (tryMianFei(payer, owner, toll)) {
                    l.lastToll = 0;
                    return;
                }
                int nb = tryJiaHuo(payer, 1, toll);
                if (nb >= 0) payer = nb;
            }
        }
        payLandToll(idx, owner, toll, payer);
    }
}

void Game::settleFacility(int idx) {
    Facility &f = m_facilities[(size_t)idx];
    PlayerState &p = m_players[(size_t)m_current];
    std::string fname = big5ToUtf8(f.name);

    if (f.owner == 0) {
        if (p.sleepwalkDays != 0) return;
        if (p.godId == 12) return; // 土地公：无主地免费拿走，不出现购买询问（06 §5.5）
        if (p.godId == 7 || p.godId == 8 || p.godId == 15) {
            pushPassiveAnnounce(0, std::string(kGodNames[p.godId]) + "顯靈\n\n投資失敗！", 1500);
            return;
        }
        int price = (int)((long long)f.landPrice * m_priceIndex);
        if (p.cash < price) { pushPassiveAnnounce(0, "\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF01", 1500); return; }
        if (!p.ai) {
            m_askKind = AskKind::FacilityBuy;
            m_askIdx = idx;
            m_askText = fname + "\n\n\u8CBB\u7528:" + std::to_string(price) + "\u5143\n\n\u662F\u5426\u8CB7\u4E0B\u6B64\u5730\uFF1F";
            m_phase = Phase::Ask;
            return;
        }
        if (!aiWantsBuy(price)) return;
        p.cash -= price;
        f.owner = (uint8_t)(m_current + 1);
        f.level = 0;
        f.type = 0;
        f.expire = landExpireDate();
        pushSfx(49);
        if (p.godId == 3 || p.godId == 4) {
            magicUpgradeAtNode(m_current, true);
        }
    } else if (f.owner == m_current + 1) {
        if (p.sleepwalkDays != 0) return;
        if (p.godId == 7 || p.godId == 8 || p.godId == 15) {
            pushPassiveAnnounce(0, std::string(kGodNames[p.godId]) + "顯靈\n\n投資失敗！", 1500);
            return;
        }
        applyLandingGodOnce(p); // M3.38：先结算神明，再选择设施类型/升级
        if (f.level == 0) {
            int cost = (int)((long long)f.landPrice * m_priceIndex);
            if (p.cash < cost) { pushPassiveAnnounce(0, "\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF01", 1500); return; }
            if (!p.ai) {
                // original: no "build?" confirmation; human goes straight into the facility type menu
                m_askKind = AskKind::FacilityType;
                m_askIdx = idx;
                m_askText = "\u8ACB\u9078\u64C7\u8A2D\u65BD\u985E\u5225";
                m_phase = Phase::Ask;
                m_askFreeBuild = false;
                m_askFreeSecond = false;
                m_askFreeCompany = 0;
                m_askFreeTool9 = false;
                return;
            }
            p.cash -= cost;
            f.type = (uint8_t)(nextRandom() % 4 + 1); // 1 hotel, 2 mall, 3 gas, 4 lab
            f.level = 1;
            pushSfx(50);
            if (p.godId == 3 || p.godId == 4) {
                magicUpgradeAtNode(m_current, true);
            }
        } else {
            int maxLevel = (f.type == 0 || f.type == 3) ? 1 : 5;
            if (f.level >= maxLevel) return;
            int cost = (int)((long long)f.fee[0] * m_priceIndex);
            if (p.cash < cost) { pushPassiveAnnounce(0, "\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF01", 1500); return; }
            if (!p.ai) {
                m_askKind = AskKind::FacilityUpgrade;
                m_askIdx = idx;
                m_askText = fname + "\n\n升級費用:" + std::to_string(cost) + "元\n\n是否升級？";
                m_phase = Phase::Ask;
                return;
            }
            p.cash -= cost;
            ++f.level;
            pushSfx(50);
            if (f.level == 5) queueUpgradeFireworks();
            if (p.godId == 3 || p.godId == 4) {
                magicUpgradeAtNode(m_current, true);
            }
        }
    } else {
        // 02 §4.4：旅馆/购物中心先播 Effect#55，再做免收判定（免收时不转）
        if (f.type == 1 || f.type == 2) pushSfx(55);
        int owner = (int)f.owner - 1;
        if (owner < 0 || owner >= (int)m_players.size() || !m_players[(size_t)owner].active) return;
        const PlayerState &ow = m_players[(size_t)owner];
        const std::string feeName = f.type == 1 ? "住宿費" : (f.type == 2 ? "購物費" : "加油費");
        if (ownerFeeExempts(owner, f.tmpState, feeName)) return;
        if (f.level < 1) return;
        if (f.type == 1 || f.type == 2) { // 02 §4.4：旅馆/购物中心先转盘再结算
            startWheel(f.type == 1 ? 1 : 2, kCharacterNames[ow.character], 4, idx, owner, 0);
            return;
        }
        if (f.type == 3) {
            // 02 §4.4：加油站按载具与骰子数收费：500 × 2^(vehicle-1) × 骰子合计 × 物价指数
            int v = p.vehicle & 3;
            if (v < 1 || v > 2) return;
            long long amount = 500LL * (1 << (v - 1)) * m_diceTotal * m_priceIndex;
            if (amount <= 0) return;
            pushPassiveAnnounce(0, fname + "\n\n董事長" + std::string(kCharacterNames[ow.character]) + "\n\n請付" +
                           std::to_string(amount) + "元" + feeName, 1500);
            completeFacilityPayment(idx, owner, (int)amount, feeName, 0);
        }
        return;
    }
}

void Game::transfer(int from, int to, int amount, int flags) {
    if (amount <= 0) return;
    if (from > 100 && from - 100 < (int)m_commercials.size()) {
        // 企业付款：+0x28/+0x2c 各减 amount（可变为负，02 §9.1）
        Commercial &c = m_commercials[(size_t)(from - 100)];
        c.raw28 -= amount;
        c.raw2c -= amount;
    }
    int credited = amount;
    if (from >= 0 && from < (int)m_players.size()) {
        PlayerState &pf = m_players[(size_t)from];
        int remaining = amount;
        auto take = [&](int &pool) {
            int t = std::min(pool, remaining);
            pool -= t;
            remaining -= t;
        };
        if (flags & 4) { // deposit first, then cash
            take(pf.deposit);
            take(pf.cash);
        } else { // cash first, then deposit
            take(pf.cash);
            take(pf.deposit);
        }
        // 02 §9.1：只转出实际拿得出的钱，收款方只收到这些
        credited = amount - (remaining > 0 ? remaining : 0);
        if (remaining > 0) bankrupt(from);
        if (credited > 0) pf.monthLoss += credited; // 本月意外損失（02 §8.5）
    }
    if (credited <= 0) return;
    if (to >= 0 && to < (int)m_players.size()) {
        PlayerState &pt = m_players[(size_t)to];
        if (flags & 1) pt.cash += credited;
        else pt.deposit += credited;
        pt.monthGain += credited; // 本月意外之財（02 §8.5）
    } else if (to == -1) {
        m_lotteryPool += credited; // 系统收款进入乐透奖池
    } else if (to > 100 && to - 100 < (int)m_commercials.size()) {
        // 企业收费：钱进企业资金（+0x28 / +0x2c），不进控制者口袋（02 §5）
        Commercial &c = m_commercials[(size_t)(to - 100)];
        c.raw28 += credited;
        c.raw2c += credited;
    }
}

void Game::bankrupt(int pi) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    if (!p.active || p.bankrupt) return;
    // 02 §9.3 / fcn_0040cd87：先让玩家退场并清空个人状态；Data#555 动画、结束判定、资产释放与拍卖延后。
    const bool wasHuman = !p.ai || p.autopilot;
    if (m_map && p.node > 0 && p.node < (int)m_map->nodes.size()) {
        p.x = m_map->nodes[(size_t)p.node].x; // 坐标对齐所在节点
        p.y = m_map->nodes[(size_t)p.node].y;
    }
    p.active = false;
    p.bankrupt = true;
    // 移除附身神明对象（不触发伙伴神明生成；原版 fcn_0040e14d 把神明收回）
    for (int i = (int)m_objects.size() - 1; i >= 0; --i) {
        const MapObject &o = m_objects[(size_t)i];
        if (o.host == pi && o.type >= 1 && o.type <= 15) m_objects.erase(m_objects.begin() + i);
    }
    p.godId = 0;
    p.godDays = 0;
    // 解除同盟（双向）
    if (p.ally > 0) {
        const int o = (int)p.ally - 1;
        if (o >= 0 && o < (int)m_players.size() && o != pi && m_players[(size_t)o].ally == pi + 1) {
            m_players[(size_t)o].ally = 0;
            m_players[(size_t)o].allyDays = 0;
        }
    }
    p.ally = 0;
    p.allyDays = 0;
    // 其他玩家对其敌意清零
    if (pi < 4)
        for (auto &q : m_players) q.hostility[pi] = 0;
    // 原版把玩家结构 +0x1c..+0x68 清零（现金、存款、贷款、状态、敌意、月收支…）
    p.cash = 0;
    p.deposit = 0;
    p.loan = 0;
    p.specialFinance = 0;
    p.points = 0;
    p.vehicle = 0;
    p.origVehicle = 0;
    p.origDice = 0;
    p.engTurns = 0;
    p.hospitalDays = 0;
    p.prisonDays = 0;
    p.transitDays = 0;
    p.hotelDays = 0;
    p.stopDays = 0;
    p.insuranceDays = 0;
    p.loanDue = 0;
    p.bankRejectDays = 0;
    p.bankStopDays = 0;
    p.sleepDays = 0;
    p.sleepwalkDays = 0;
    p.turtleDays = 0;
    p.spriteSlot = 18; // 08 §1.2：破产者在原地成为乞丐，画 B+18 倒地/被击倒静止帧
    p.animFrame = 0;
    for (int a = 0; a < 4; ++a) p.hostility[a] = 0;
    p.monthLoss = 0;
    p.monthGain = 0;
    p.engTurns = 0;
    queueFxAnim(555, 100, 0, 40); // 11 §6.3：Data#555 @(0,40) + Effect#100
    m_bankruptPending = true;
    m_bankruptTimer = 2.0; // FLC 10×71ms ≈ 0.71s，总等待 2000ms
    m_bankruptPlayer = pi;
    m_bankruptWasHuman = wasHuman;
    m_bankruptEndTurn = false;
    m_bankruptAucQueue.clear();
    m_bankruptAucActive = false;
}

void Game::moveBeggar(int pi, int refNode) {
    if (!m_map || pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &q = m_players[(size_t)pi];
    if (!q.bankrupt) return;
    const MapNode &ref =
        (refNode > 0 && refNode < (int)m_map->nodes.size()) ? m_map->nodes[(size_t)refNode] : m_map->nodes[0];
    std::vector<int> farCand, anyCand;
    for (int i = 1; i < (int)m_map->nodes.size(); ++i) {
        const MapNode &n = m_map->nodes[(size_t)i];
        if ((n.state & 0x80ffff00u) != 0) continue;
        bool hasNeighbour = false;
        for (int j = 0; j < 4; ++j)
            if (n.adj[j] != 0) {
                hasNeighbour = true;
                break;
            }
        if (!hasNeighbour) continue;
        bool occupied = false;
        for (int k = 0; k < (int)m_players.size() && !occupied; ++k) {
            if (k == pi) continue;
            const PlayerState &o = m_players[(size_t)k];
            if ((o.active || o.bankrupt) && o.node == i) occupied = true;
        }
        for (size_t k = 0; k < m_objects.size() && !occupied; ++k)
            if (m_objects[k].node == i) occupied = true;
        if (occupied) continue;
        anyCand.push_back(i);
        // 01 §6.6：|x−ref.x|≥300 或 |y−ref.y|≥300（像素），只需一个轴满足。
        if (std::abs(n.x - ref.x) >= 300 || std::abs(n.y - ref.y) >= 300) farCand.push_back(i);
    }
    const std::vector<int> &pool = !farCand.empty() ? farCand : anyCand;
    if (pool.empty()) return;
    const int node = pool[(size_t)(nextRandom() % (int)pool.size())];
    const MapNode &n = m_map->nodes[(size_t)node];
    int neighbours[4];
    int nc = 0;
    for (int j = 0; j < 4; ++j)
        if (n.adj[j] != 0) neighbours[nc++] = n.adj[j];
    const int last = nc > 0 ? neighbours[nextRandom() % nc] : 0;
    q.node = node;
    q.lastNode = last;
    q.x = n.x;
    q.y = n.y;
    if (last > 0) {
        const MapNode &ln = m_map->nodes[(size_t)last];
        q.dir = directionBetween(ln.x, ln.y, n.x, n.y);
    }
    q.spriteSlot = 18;
    q.animFrame = 0;
    m_log.push_back("beggar p" + std::to_string(pi) + " moved " + std::to_string(refNode) + " -> " +
                    std::to_string(node) + " (" + std::to_string(n.x) + "," + std::to_string(n.y) + ")");
}

void Game::finishBankruptcy() {
    m_bankruptPending = false;
    m_bankruptTimer = 0.0;
    const int pi = m_bankruptPlayer;
    if (pi < 0 || pi >= (int)m_players.size()) return;
    auto clearInterrupt = [&]() {
        m_phase = Phase::Idle;
        m_timer = 0;
        m_phaseLeft = 0;
        m_askKind = AskKind::None;
        m_pickTool = 0;
        m_pickCard = 0;
        m_steps = 0;
        m_cardPanel = false;
        m_toolPanel = false;
        m_lotteryDraw = LotteryDraw();
        m_lotteryPending = false;
        m_stockDivOpen = false;
        m_stockDivDeferred = false;
        m_monthReport.open = false;
    };
    // 02 §9.3 / fcn_00407842(0)：本局仅 1 名人类且破产者是人类 → 游戏结束（失败）
    if (m_humanCount == 1 && m_bankruptWasHuman) {
        m_bankruptEndTurn = false;
        m_bankruptAucQueue.clear();
        m_bankruptAucActive = false;
        m_gameOver = true;
        m_winner = -1;
        clearInterrupt();
        queueFxAnim(556, 101, 0, 40); // 11 §6.3：Data#556 14×71ms + Effect#101
        m_failCode = 0;               // 01 §8.2 / fcn_00407842(0)：先播 Data#556，再进入 PLAY AGAIN?
        m_failPlayer = pi;
        return;
    }
    int alive = 0;
    int humans = 0;
    for (const auto &q : m_players) {
        if (!q.active) continue;
        ++alive;
        if (!q.ai || q.autopilot) ++humans;
    }
    if (humans == 0) { // 存活者全是电脑 → 游戏结束
        m_bankruptEndTurn = false;
        m_bankruptAucQueue.clear();
        m_bankruptAucActive = false;
        m_gameOver = true;
        m_winner = -1;
        m_endCode = 1; // 01 §8.2：H == 0 → 结束码 1
        clearInterrupt();
        return;
    }
    if (alive == 1) { // 只剩一名玩家 → 获胜
        int w = -1;
        for (int i = 0; i < (int)m_players.size(); ++i)
            if (m_players[(size_t)i].active) { w = i; break; }
        m_winner = w;
        m_gameOver = true;
        m_bankruptEndTurn = false;
        clearInterrupt();
        if (w >= 0) eventReactionLine(w, 3, 24); // 15-reactions §3.5 获胜
        applyEndCodeForWinner(w);                // 01 §8.2：A == 1
        return;
    }
    releaseBankruptAssets(pi);
    m_bankruptAucActive = true;
    startNextBankruptAuction();
}

void Game::releaseBankruptAssets(int pi) {
    PlayerState &p = m_players[(size_t)pi];
    std::vector<int> refs;
    // 02 §9.3：土地 owner=0、expire=0；设施 owner=0、expire=0
    for (int i = 1; i < (int)m_lands.size(); ++i)
        if (m_lands[(size_t)i].owner == pi + 1) {
            m_lands[(size_t)i].owner = 0;
            m_lands[(size_t)i].expire = 0;
            refs.push_back(2000 + i);
        }
    for (int i = 1; i < (int)m_facilities.size(); ++i)
        if (m_facilities[(size_t)i].owner == pi + 1) {
            m_facilities[(size_t)i].owner = 0;
            m_facilities[(size_t)i].expire = 0;
            refs.push_back(4000 + i);
        }
    for (auto &c : m_commercials)
        if (c.controller == pi + 1) c.controller = 0;
    // 12 支股票全部卖出（flag 0）：所得进乐透奖池，股数回配额与流通池
    for (int slot = 0; slot < 12; ++slot) {
        PlayerStock &ps = m_playerStocks[pi][slot];
        if (ps.shares > 0) {
            Stock &st = m_stocks[(size_t)slot];
            m_lotteryPool += (int)(ps.shares * st.price);
            st.turnQuota += ps.shares;
            st.floatPool += ps.shares;
            ps.shares = 0;
            ps.avgCost = 0;
            updateCommercialOwner(slot);
        }
    }
    // 卡片回库存，道具 1..8 回供应池
    for (int s = 0; s < 15; ++s) {
        if (p.cards[s] >= 1 && p.cards[s] <= 30) ++m_cardPool[p.cards[s]];
        p.cards[s] = 0;
    }
    for (int id = 1; id <= 13; ++id) {
        if (id <= 8) m_toolPool[id] += p.tools[id];
        p.tools[id] = 0;
    }
    // 乐透号码作废
    for (int n = 0; n < 36; ++n)
        if (m_lotteryOwner[n] == pi + 1) m_lotteryOwner[n] = 0;
    m_bankruptAucQueue.clear();
    // 释放地产 > 3 块时随机抽 3 块公开拍卖（rand()%count，重复重抽）；≤3 块全部直接无主
    if ((int)refs.size() > 3) {
        const int cnt = (int)refs.size();
        std::vector<char> used((size_t)cnt, 0);
        int got = 0;
        while (got < 3) {
            const int k = nextRandom() % cnt;
            if (used[(size_t)k]) continue;
            used[(size_t)k] = 1;
            m_bankruptAucQueue.push_back(refs[(size_t)k]);
            ++got;
        }
    }
}

void Game::startNextBankruptAuction() {
    while (!m_bankruptAucQueue.empty()) {
        const int ref = m_bankruptAucQueue.front();
        m_bankruptAucQueue.erase(m_bankruptAucQueue.begin());
        startAuction(-1, ref);
        if (m_aucOpen) return;
    }
    if (!m_bankruptAucActive) return;
    m_bankruptAucActive = false;
    eventReactionLine(m_bankruptPlayer, 2, 25); // 15-reactions §3.5 破产
    if (m_stockDivDeferred) {
        // 15 日分红中发生破产：先走完破产流程再显示分红表（02 §9.3 / 01 §4.2）
        m_stockDivDeferred = false;
        pushSfx(61);
        m_stockDivOpen = true;
        m_stockDivTimer = 3.0;
    }
    if (m_bankruptEndTurn) {
        m_bankruptEndTurn = false;
        if (!m_gameOver) endTurn();
    }
}

uint32_t Game::packDate() const {
    return (uint32_t)((m_dayOfMonth & 0xFF) | ((m_month & 0xFF) << 8) | ((m_year & 0xFFFF) << 16));
}

void Game::advanceDate() {
    static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    ++m_dayOfMonth;
    int dim = mdays[std::clamp(m_month - 1, 0, 11)];
    if (m_month == 2) {
        bool leap = (m_year % 4 == 0) && (m_year % 100 != 0 || m_year % 400 == 0);
        if (leap) dim = 29;
    }
    if (m_dayOfMonth > dim) {
        m_dayOfMonth = 1;
        ++m_month;
        if (m_month > 12) {
            m_month = 1;
            ++m_year;
        }
        m_monthChanged = true;
    }
}

void Game::holidayEffects() {
    rich4holiday::FestivalEntry e{};
    const int gmap = m_stockGroup & 7;
    const int idx = rich4holiday::findFestivalIndex(gmap, m_year, m_month, m_dayOfMonth, e);
    if (idx < 0) return;
    // 节日音乐（01 §4.4 / 12-audio §1.3）：计数为 0 时才开始播；下一表项也带音乐则计数 3 天，否则 1 天。
    if (e.music != 0 && m_festMusicDays == 0) {
        bool chain = false;
        if (idx + 1 < 24) {
            const unsigned char *nxt = &rich4holiday::kFestivalRaw[gmap][idx + 1][0];
            chain = (nxt[10] | (nxt[11] << 8)) != 0;
        }
        m_festMusicTheme = e.music;
        m_festMusicDays = chain ? 3 : 1;
    }
    if ((e.effect & 1) != 0 && e.res != 0) {
        m_festAnimPending = true;
        m_festAnimRes = e.res;
        m_festAnimSfx = e.param;
    }
    if (!(e.effect & 8)) return; // 效果位 8：每名在世玩家獲得 1 張隨機卡
    // 原版 fcn_00452444 的地图分支（rich4.asm:16195-16245）：4=銀河系和平日，
    // 5=恐龍蛋節，6=除夕，其余地图=聖誕節。
    const char *festName = "\u8056\u8A95\u7BC0";
    if (gmap == 4) festName = "\u9280\u6CB3\u7CFB\u548C\u5E73\u65E5";
    else if (gmap == 5) festName = "\u6050\u9F8D\u86CB\u7BC0";
    else if (gmap == 6) festName = "\u9664\u5915";
    for (int pi = 0; pi < (int)m_players.size(); ++pi) {
        PlayerState &p = m_players[(size_t)pi];
        if (!p.active) continue;
        const int id = giveRandomCard(pi);
        if (id <= 0) continue;
        pushPassiveAnnounce(id, std::string(festName) + "\n\n" +
                                    kCharacterNames[p.character] + "\u5F97\u5230" +
                                    kCardNames[id] + "\uFF01", 1500, 0, 0, true, pi, cardPrice(id));
    }
}

// ===================== 每月銀行結算報告（02 §8.5 / 09 §7.12） =====================
void Game::buildMonthReport() {
    MonthReport r;
    r.open = true;
    r.animation = m_animation;
    r.duration = r.animation ? 720 : 180; // 动画开 ≈12 秒，关 3 秒
    r.timer = 0;
    r.count = 0;
    for (int i = 0; i < (int)m_players.size() && r.count < 4; ++i) {
        PlayerState &p = m_players[(size_t)i];
        if (!p.active) continue;
        int k = r.count++;
        r.player[k] = i;
        r.cash[k] = p.cash;
        r.depositBefore[k] = p.deposit;
        r.hasLoan[k] = p.loan != 0;
        if (p.loan == 0) {
            r.interest[k] = (int)((double)p.deposit * 0.1);
            p.deposit = (int)((double)p.deposit * 1.1);
        } else {
            r.interest[k] = 0;
        }
        r.depositAfter[k] = p.deposit;
    }
    // 本月悲情人物（02 §8.5）：分数 = 意外损失 − 意外之财 + 倒楣天数 × 物价指数 × 2500 + 倒楣值 × 10（倒楣值未跟踪，按 0）
    int score[4] = {0, 0, 0, 0};
    for (int k = 0; k < r.count; ++k) {
        const PlayerState &p = m_players[(size_t)r.player[k]];
        long long s = (long long)p.monthLoss - p.monthGain +
                      (long long)(p.monthBadDays & 0xff) * m_priceIndex * 2500;
        score[k] = (int)s;
    }
    int top = 0, at = 0;
    for (int k = 0; k < r.count; ++k) {
        if (score[k] > top) {
            top = score[k];
            at = k;
        }
    }
    int second = 0;
    for (int k = 0; k < r.count; ++k) {
        if (score[k] != top && score[k] > second) second = score[k];
    }
    if (r.count > 0 && top != 0 && second != 0 && (double)(top - second) / (double)top > 0.4)
        r.unlucky = at;
    // 本月冠军：总资产严格最大（并列取编号小者；都 ≤ 0 时为第一名存活玩家）
    int best = 0, champ = 0;
    for (int k = 0; k < r.count; ++k) {
        int w = wealth(r.player[k]);
        if (w > best) {
            best = w;
            champ = k;
        }
    }
    r.champion = r.count > 0 ? champ : -1;
    if (r.unlucky == r.champion) r.unlucky = -1; // 同一人只颁冠军
    if (r.unlucky >= 0) {
        const PlayerState &u = m_players[(size_t)r.player[r.unlucky]];
        r.uLoss = u.monthLoss;
        r.uGain = u.monthGain;
        r.uDays = u.monthBadDays & 0xff;
    }
    if (r.champion >= 0) {
        const PlayerState &c = m_players[(size_t)r.player[r.champion]];
        r.cCash = c.cash;
        r.cBank = c.deposit;
        r.cWealth = wealth(r.player[r.champion]);
    }
    // 报告生成后清零所有玩家的月度计数（02 §8.5）
    for (auto &p : m_players) {
        p.monthLoss = 0;
        p.monthGain = 0;
        p.monthBadDays = 0;
    }
    m_monthReport = r;
}

void Game::closeMonthReport() {
    m_monthReport.open = false;
    m_monthReport.timer = 0;
}

void Game::advanceMonthReport() {
    if (!m_monthReport.open) return;
    if (m_monthReport.animation && m_monthReport.timer < 480) {
        m_monthReport.timer = 480; // 动画中点击：跳到颁奖阶段
        return;
    }
    closeMonthReport();
}

void Game::debugMonthReport() {
    buildMonthReport();
    m_monthReport.timer = 700; // 直接展示颁奖阶段（测试截图用）
}

void Game::updateDay() {
    const bool monthChanged = m_monthChanged;
    // 1'. 节日音乐计数递减（01 §4.1 步 1）：每日减 1，到 0 停止。
    if (m_festMusicDays > 0) {
        --m_festMusicDays;
        if (m_festMusicDays == 0) m_festMusicTheme = 0;
    }
    // 1. Price index: average total wealth / FUND, truncated, never decreases.
    long long sum = 0;
    int alive = 0;
    for (size_t i = 0; i < m_players.size(); ++i) {
        if (!m_players[i].active) continue;
        sum += wealth((int)i);
        ++alive;
    }
    if (alive > 0 && m_fund > 0) {
        int cand = (int)((sum / alive) / m_fund);
        if (cand > m_priceIndex) m_priceIndex = cand;
    }

    uint32_t today = packDate();
    // 2a. 交易公布栏：每名活跃玩家挂牌位的挂牌天数 +1（02 §11）。
    for (size_t ii = 0; ii < m_players.size() && ii < 4; ++ii) {
        if (!m_players[ii].active) continue;
        for (int ss = 0; ss < 7; ++ss)
            if (m_trade[ii][ss].kind != 0) ++m_trade[ii][ss].ageDays;
    }
    // 2. Seal / depression countdown: high nibble counts game days.
    for (auto &l : m_lands) {
        if (l.tmpState & 0xF0) {
            l.tmpState = (uint8_t)(l.tmpState - 0x10);
            if (!(l.tmpState & 0xF0)) l.tmpState = 0;
        }
        if (l.expire && l.expire == today) {
            l.owner = 0;
            l.expire = 0;
        }
    }
    for (auto &f : m_facilities) {
        if (f.tmpState & 0xF0) {
            f.tmpState = (uint8_t)(f.tmpState - 0x10);
            if (!(f.tmpState & 0xF0)) f.tmpState = 0;
        }
        if (f.expire && f.expire == today) {
            f.owner = 0;
            f.expire = 0;
        }
    }

    // 3. 月初（每月 1 日，由 endTurn 置位 m_monthChanged）：生成并显示每月銀行結算報告（02 §8.5 / 09 §7.12）。
    if (m_monthChanged) {
        buildMonthReport();
        m_monthChanged = false;
    }

    // 4. Stock market daily cycle (03-stocks §4.1).
    ++m_dayCount;
    if (m_marketClosedDays != 0) {
        if (m_marketClosedDays >= 0x7f) m_marketClosedDays = 0;
        else --m_marketClosedDays;
    }
    for (auto &s : m_stocks) {
        if (s.suspendDays != 0) --s.suspendDays;
        if (s.forced & 0xF0) s.forced -= 0x10;
        if (s.forced & 0x0F) --s.forced;
    }
    if (!stockMarketClosed()) updateStocksDaily();
    if (m_dayOfMonth == 15) stockDividends();
    if (monthChanged) ++m_monthCount;
    tickGods();
    if (m_dayOfMonth == 1) resetMonthlyObjects();
    checkVictory();
    m_autoSaveFlag = true;
}

int Game::wealth(int pi) const {
    if (pi < 0 || pi >= (int)m_players.size()) return 0;
    const PlayerState &p = m_players[(size_t)pi];
    long long w = (long long)p.cash + p.deposit - p.loan;
    for (const auto &l : m_lands) {
        if (l.owner != pi + 1) continue;
        w += l.price + (l.isChain ? l.buildCost : (long long)l.level * l.buildCost);
    }
    for (const auto &f : m_facilities) {
        if (f.owner != pi + 1) continue;
        w += f.landPrice + (long long)f.level * f.fee[0];
    }
    w += stockValue(pi);
    return (int)w;
}

// ---- 拍卖（02-property-bank-bankruptcy.md §10）----
std::string Game::auctionPropertyName() const {
    if (m_aucKind == 0) {
        int idx = m_aucRef - 2000;
        if (idx >= 1 && idx < (int)m_lands.size()) return big5ToUtf8(m_lands[(size_t)idx].name);
    } else {
        int idx = m_aucRef - 4000;
        if (idx >= 1 && idx < (int)m_facilities.size()) return big5ToUtf8(m_facilities[(size_t)idx].name);
    }
    return std::string();
}

int Game::auctionPropertyLevel() const {
    if (m_aucKind == 0) {
        int idx = m_aucRef - 2000;
        return (idx >= 1 && idx < (int)m_lands.size()) ? m_lands[(size_t)idx].level : 0;
    }
    int idx = m_aucRef - 4000;
    return (idx >= 1 && idx < (int)m_facilities.size()) ? m_facilities[(size_t)idx].level : 0;
}

int Game::auctionPlayerState(int pi) const {
    if (pi < 0 || pi >= (int)m_players.size() || !m_aucOpen || !m_aucIn[pi]) return -1;
    if (m_aucReason[pi] != 0) return m_aucReason[pi];
    if (m_aucFold[pi]) return -1;      // M1.75：放弃——原版从参与列表移除（0x48c434=0）
    if (m_aucPassed[pi]) return 1;     // M1.75：原版 PASS 把状态置 1（住宿中），下一次出价后清除
    return 0;
}

int Game::auctionAiMax(int pi) const {
    // 02 §10.5：心理上限（含原版 start×PI 的二次乘 PI 与 rand/65536 的 [3,3.5) 上限）
    if (pi < 0 || pi >= (int)m_players.size() || !m_aucOpen) return 0;
    const PlayerState &q = m_players[(size_t)pi];
    double r = 0.5 + (nextRandom() / 32767.0) * 0.3;
    long long value = 0, cap = 0;
    if (m_aucKind == 0) {
        int idx = m_aucRef - 2000;
        if (idx < 1 || idx >= (int)m_lands.size()) return 0;
        const Land &L = m_lands[(size_t)idx];
        int same = 0, free = 0, total = 0;
        for (size_t i = 1; i < m_lands.size(); ++i) {
            ++total;
            if (std::strcmp(m_lands[i].name, L.name) == 0 && m_lands[i].owner == pi + 1) ++same;
            if (m_lands[i].owner == 0) ++free;
        }
        double scarcity = total > 0 ? (6.0 - 4.0 * (double)free / (double)total) : 2.0;
        value = (long long)std::trunc(((double)(L.level >> 1) + 1.0 + (double)same) * (double)m_aucStart *
                                      (double)m_priceIndex * scarcity * r);
        cap = (long long)std::trunc((double)L.price * (double)m_priceIndex *
                                    ((double)nextRandom() / 65536.0 + 3.0));
    } else {
        int idx = m_aucRef - 4000;
        if (idx < 1 || idx >= (int)m_facilities.size()) return 0;
        const Facility &F = m_facilities[(size_t)idx];
        int free = 0, total = 0;
        for (size_t i = 1; i < m_facilities.size(); ++i) {
            ++total;
            if (m_facilities[i].owner == 0) ++free;
        }
        double scarcity = total > 0 ? (6.0 - 4.0 * (double)free / (double)total) : 2.0;
        value = (long long)std::trunc(((double)(F.level >> 1) + 1.0) * (double)m_aucStart *
                                      (double)m_priceIndex * scarcity * r);
        cap = (long long)std::trunc((double)F.landPrice * (double)m_priceIndex *
                                    ((double)nextRandom() / 65536.0 + 3.0));
    }
    long long mx = std::min(value, std::min(cap, (long long)q.cash));
    if (mx < 0) mx = 0;
    return (int)mx;
}

void Game::startAuction(int seller, int refInstance) {
    if (m_players.empty() || m_aucOpen) return;
    int kind = -1;
    if (refInstance >= 2001 && refInstance < 4000) {
        int idx = refInstance - 2000;
        if (idx >= 1 && idx < (int)m_lands.size()) kind = 0;
    } else if (refInstance >= 4001 && refInstance < 6000) {
        int idx = refInstance - 4000;
        if (idx >= 1 && idx < (int)m_facilities.size()) kind = 1;
    }
    if (kind < 0) return;
    m_aucKind = kind;
    m_aucRef = refInstance;
    m_aucSeller = seller;
    long long base = 0;
    if (kind == 0) {
        const Land &L = m_lands[(size_t)(refInstance - 2000)];
        base = (long long)std::trunc((double)L.price * (1.0 + 0.5 * (double)L.level));
    } else {
        const Facility &F = m_facilities[(size_t)(refInstance - 4000)];
        base = (long long)std::trunc((double)F.landPrice * (1.0 + 0.5 * (double)F.level));
    }
    m_aucStart = (int)(base * m_priceIndex);
    if (m_aucStart < 1) m_aucStart = 1;
    m_aucPrice = m_aucStart;
    m_aucHigh = -1;
    m_aucResult = 0;
    m_aucWinner = -1;
    m_aucTimer = 0;
    m_aucCeleb = 0;
    m_aucStage = 0;
    m_aucSpeech = 0;
    m_aucSpeechSlot = -1;
    m_aucSpeechPrice = 0;
    m_aucSpeechTimer = 0;
    m_aucPendingTransfer = false;
    m_aucPendingWinner = -1;
    m_aucPendingPrice = 0;
    m_aucOpen = true;
    for (int i = 0; i < 4; ++i) {
        m_aucIn[i] = false;
        m_aucFold[i] = false;
        m_aucPassed[i] = false;
        m_aucMax[i] = 0;
        m_aucReason[i] = 0;
    }
    const int np = (int)m_players.size();
    int participants = 0;
    for (int i = 0; i < np && i < 4; ++i) {
        PlayerState &q = m_players[(size_t)i];
        if (!q.active) continue;
        m_aucIn[i] = true;
        ++participants;
        int reason = 0;
        // M1.75：按原版入口 2700-2790 的状态码顺序赋值（seller 最后覆盖）
        if (q.cash <= m_aucStart) reason = 8;
        if (q.hotelDays != 0) reason = 1;
        if (q.transitDays != 0) reason = 2;
        if (q.prisonDays != 0) reason = 3;
        if (q.hospitalDays != 0) reason = 4;
        if (q.sleepDays != 0) reason = 5;
        if (q.sleepwalkDays != 0) reason = 6;
        if (i == seller) reason = 7;
        m_aucReason[i] = reason;
        if (reason != 0) m_aucFold[i] = true;
        else if (q.ai) m_aucMax[i] = auctionAiMax(i);
    }
    m_log.push_back(std::string("AUCTION start ") + auctionPropertyName() + " base=" + std::to_string(m_aucStart) +
                    " seller=" + std::to_string(seller));
    m_aucTurn = -1;
    int first = -1;
    for (int i = 0; i < np && i < 4; ++i)
        if (m_aucIn[i] && !m_aucFold[i]) { first = i; break; }
    if (participants == 0 || first < 0) {
        m_aucResult = 2;
        m_aucMessage = "\u7121\u4EBA\u51FA\u50F9\uFF0C\u5BA3\u4F48\u6D41\u6A19\u3002";
        m_aucStage = 1;
        enqueueVoice(131);
        enqueueVoice(148);
        return;
    }
        m_aucTurn = first;
        m_aucMessage = "\u5E95\u50F9 " + std::to_string(m_aucStart) + " \u5143 \u8ACB\u610F\u8005\u51FA\u50F9";
        enqueueVoice(131); // 12-audio §3 / voices.ts: 公開拍賣土地一處。
        enqueueVoice(132); // 底價%d元 請意者出價。
    }

void Game::auctionBid(int pi, int add) {
    if (!auctionRunning() || pi != m_aucTurn || pi < 0 || pi >= (int)m_players.size()) return;
    if (!(add == 100 || add == 500 || add == 1000 || add == 5000 || add == 10000)) return;
    PlayerState &q = m_players[(size_t)pi];
    if ((long long)m_aucPrice + add > q.cash) return;
    m_aucPrice += add;
    m_aucHigh = pi;
    for (int i = 0; i < 4; ++i) m_aucPassed[i] = false;
    pushSfx(63); // 12-audio §2.5：拍卖出价 Effect#63
    m_aucSpeech = 1;
    m_aucSpeechSlot = pi;
    m_aucSpeechPrice = m_aucPrice;
    m_aucSpeechTimer = 1.0;
    m_aucMessage = std::string(kCharacterNames[q.character]) + " \u51FA\u50F9 " + std::to_string(m_aucPrice) + " \u5143";
    m_log.push_back(std::string("AUCTION bid ") + kCharacterNames[q.character] + " " + std::to_string(m_aucPrice));
    auctionAdvance();
}

void Game::auctionPass(int pi) {
    if (!auctionRunning() || pi != m_aucTurn || pi < 0 || pi >= (int)m_players.size()) return;
    m_aucPassed[pi] = true;
    m_aucSpeech = 2;
    m_aucSpeechSlot = pi;
    m_aucSpeechPrice = 0;
    m_aucSpeechTimer = 1.0;
    m_aucMessage = std::string(kCharacterNames[m_players[(size_t)pi].character]) + " PASS";
    auctionAdvance();
}

void Game::auctionFold(int pi) {
    if (!auctionRunning() || pi != m_aucTurn || pi < 0 || pi >= (int)m_players.size()) return;
    m_aucFold[pi] = true;
    m_aucSpeech = 3;
    m_aucSpeechSlot = pi;
    m_aucSpeechPrice = 0;
    m_aucSpeechTimer = 1.0;
    m_aucMessage = std::string(kCharacterNames[m_players[(size_t)pi].character]) + " \u653E\u68C4";
    auctionAdvance();
}

void Game::auctionAdvance() {
    const int np = std::min(4, (int)m_players.size());
    for (int guard = 0; guard < 16; ++guard) {
        int active = 0, activeNP = 0;
        for (int i = 0; i < np; ++i)
            if (m_aucIn[i] && !m_aucFold[i]) {
                ++active;
                if (!m_aucPassed[i]) ++activeNP;
            }
        if (active == 0) { auctionFinish(2, -1); return; }
        if (m_aucHigh >= 0 && (active == 1 || activeNP == 1)) { auctionFinish(1, m_aucHigh); return; }
        if (activeNP == 0) { auctionFinish(2, -1); return; }
        int cur = m_aucTurn;
        bool found = false;
        for (int k = 1; k <= np; ++k) {
            int cand = ((cur + k) % np + np) % np;
            if (!m_aucIn[cand] || m_aucFold[cand] || m_aucPassed[cand]) continue;
            if (m_aucPrice > m_players[(size_t)cand].cash) {
                m_aucFold[cand] = true; // 现金不足自动放弃
                continue;
            }
            m_aucTurn = cand;
            m_aucTimer = 0;
            found = true;
            break;
        }
        if (found) return;
    }
    auctionFinish(2, -1);
}

void Game::auctionFinish(int result, int winner) {
    m_aucResult = result;
    m_aucWinner = winner;
    if (result == 1 && winner >= 0) {
        // M1.92：原版所有權/現金在狀態 11（慶祝 60 拍與兩段結果語音之後）才移交（fcn_00401966），
        // 慶祝與語音期間地塊仍顯示原歸屬/原主人現金。
        m_aucPendingTransfer = true;
        m_aucPendingWinner = winner;
        m_aucPendingPrice = m_aucPrice;
        // M1.95：成交落槌 Effect#29、訊息與語音由 update 的狀態機（stage 0→1）產生，與慶祝並行
        m_aucCeleb = 6.0;
        m_aucMessage.clear();
        m_log.push_back(std::string("AUCTION sold ") + auctionPropertyName() + " to " +
                        kCharacterNames[m_players[(size_t)winner].character] + " " + std::to_string(m_aucPrice));
        } else {
            m_aucMessage = "\u7121\u4EBA\u51FA\u50F9\uFF0C\u5BA3\u4F48\u6D41\u6A19\u3002";
            enqueueVoice(148); // 無人出價，宣佈流標。
            m_aucStage = 1;    // M1.95：流拍訊息/提示以 stage>=1 顯示
            m_log.push_back(std::string("AUCTION no sale ") + auctionPropertyName());
        }
    m_aucTimer = 0;
    m_aucSpeech = 0;
    m_aucSpeechSlot = -1;
    m_aucSpeechPrice = 0;
    m_aucSpeechTimer = 0;
}

void Game::updateAuction(double dt) {
    if (!m_aucOpen || m_aucResult != 0) return;
    m_aucTimer += dt;
    int t = m_aucTurn;
    if (t < 0 || t >= (int)m_players.size() || !m_aucIn[t] || m_aucFold[t] || m_aucPassed[t]) return;
    PlayerState &q = m_players[(size_t)t];
    // 电脑出价之间留出更宽裕的读价时间；真人回合仍即时等待输入。
    if (m_aucTimer < (q.ai ? m_aucAiDelay : 0.45)) return;
    m_aucTimer = 0;
    if (m_aucPrice > q.cash) {
        m_aucFold[t] = true;
        m_aucMessage = std::string(kCharacterNames[q.character]) + " \u73FE\u91D1\u4E0D\u8DB3\uFF0C\u653E\u68C4";
        auctionAdvance();
        return;
    }
    if (!q.ai) return; // 人类等待输入
    int maxp = m_aucMax[t];
    const int adds[5] = {10000, 5000, 1000, 500, 100};
    int chosen = 0;
    for (int a : adds) {
        long long np = (long long)m_aucPrice + a;
        if (np <= maxp && np <= q.cash) { chosen = a; break; }
    }
    if (chosen > 0) {
        auctionBid(t, chosen);
    } else {
        m_aucPassed[t] = true;
        m_aucMessage = std::string(kCharacterNames[q.character]) + " PASS";
        auctionAdvance();
    }
}

void Game::applyAuctionTransfer() {
    if (!m_aucPendingTransfer) return;
    m_aucPendingTransfer = false;
    const int winner = m_aucPendingWinner, price = m_aucPendingPrice;
    m_aucPendingWinner = -1;
    m_aucPendingPrice = 0;
    if (winner < 0 || winner >= (int)m_players.size()) return;
    if (m_aucKind == 0) {
        int idx = m_aucRef - 2000;
        if (idx >= 1 && idx < (int)m_lands.size()) {
            Land &l = m_lands[(size_t)idx];
            if (l.owner == 0) l.expire = landExpireDate();
            l.owner = (uint8_t)(winner + 1);
        }
    } else {
        int idx = m_aucRef - 4000;
        if (idx >= 1 && idx < (int)m_facilities.size()) {
            Facility &f = m_facilities[(size_t)idx];
            if (f.owner == 0) f.expire = landExpireDate();
            f.owner = (uint8_t)(winner + 1);
        }
    }
    transfer(winner, m_aucSeller, price, 0);
}

void Game::auctionDismiss() {
    applyAuctionTransfer();
    const int postSay = m_aucPostSayPlayer;
    m_aucPostSayPlayer = -1;
    m_aucOpen = false;
    m_aucResult = 0;
    m_aucTimer = 0;
    m_aucCeleb = 0;
    m_aucStage = 0;
    if (postSay >= 0) sayReaction(postSay, 0, -1, "\uFF1F\uFF1F\uFF1F...", 1000.0);
    // 破产资产连续拍卖：结束一场后自动开始下一场（02 §9.3）
    if (m_bankruptAucActive) startNextBankruptAuction();
}

// M1.93：慶祝 60 拍以引擎模擬時間計（m_aucCeleb 由 6.0 遞減），回傳已過 100ms 拍數。
int Game::auctionCelebTicks() const {
    if (m_aucCeleb <= 0.0) return -1;
    const double elapsed = 6.0 - m_aucCeleb;
    int t = (int)(elapsed / 0.1 + 1e-6);
    if (t < 0) t = 0;
    if (t > 59) t = 59;
    return t;
}

// M1.90：原版 fcn_004544f6 等語音期間左鍵/右鍵/按鍵會停掉語音並結束等待（12-audio §3.1），
// 拍賣結果狀態 9/10 的等待由 fcn_0044ee18(0) 輪詢語音/訊息系統空閒；提前停語音即提前進下一狀態。
bool Game::auctionSkipResultSpeech() {
    // M1.95：原版慶祝與結果訊息並行；結果語音等待期間（含慶祝前 6 秒內）點擊/按鍵可停語音提前進下一狀態。
    if (!m_aucOpen || m_aucResult == 0 || m_aucResult != 1) return false;
    if (m_aucStage == 1) {
        m_aucTimer = 0;
        m_aucStage = 2;
        if (m_aucWinner >= 0 && m_aucWinner < (int)m_players.size()) {
            enqueueVoice(136 + m_players[(size_t)m_aucWinner].character);
            m_aucMessage = "\u606D\u559C" + std::string(kCharacterNames[m_players[(size_t)m_aucWinner].character]) +
                           "\u8CFC\u5F97\u6B64\u5730\uFF01";
        }
        return true;
    }
    if (m_aucStage == 2) {
        auctionDismiss();
        return true;
    }
    return false;
}

// ---- 存档 / 读档（自定义 R4SV0001 格式）----
namespace {
struct SaveWriter {
    std::vector<uint8_t> &out;
    void pod(const void *p, size_t n) {
        const uint8_t *b = (const uint8_t *)p;
        out.insert(out.end(), b, b + n);
    }
    template <class T> void val(const T &v) { pod(&v, sizeof(T)); }
    void str(const std::string &s) {
        uint32_t n = (uint32_t)s.size();
        val(n);
        pod(s.data(), n);
    }
};
struct SaveReader {
    const uint8_t *p = nullptr;
    size_t n = 0, off = 0;
    bool ok = true;
    bool pod(void *dst, size_t k) {
        if (off + k > n) { ok = false; return false; }
        std::memcpy(dst, p + off, k);
        off += k;
        return true;
    }
    template <class T> bool val(T &v) { return pod(&v, sizeof(T)); }
    bool str(std::string &s) {
        uint32_t k = 0;
        if (!val(k) || k > (1u << 20) || off + k > n) { ok = false; return false; }
        s.assign((const char *)p + off, k);
        off += k;
        return true;
    }
};
const char kSaveMagic[8] = {'R', '4', 'S', 'V', '0', '0', '0', '1'};
} // namespace

std::vector<uint8_t> Game::serializeState() const {
    std::vector<uint8_t> out;
    SaveWriter w{out};
    w.pod(kSaveMagic, 8);
    w.val(m_stockGroup);
    w.val(m_stage);
    w.val(m_year);
    w.val(m_month);
    w.val(m_dayOfMonth);
    int32_t np = (int32_t)m_players.size();
    w.val(np);
    for (int i = 0; i < 4; ++i)
        w.val(i < np ? m_players[(size_t)i].character : 0);
    w.val(m_current);
    w.val(m_priceIndex);
    w.val(m_fund);
    w.val(m_day);
    uint8_t mc = m_monthChanged ? 1 : 0, go = m_gameOver ? 1 : 0, ts = m_turnStarted ? 1 : 0;
    w.val(mc);
    w.val(go);
    w.val(ts);
    w.val(m_rng);
    w.val(m_lotteryPool);
    w.pod(m_lotteryOwner, sizeof(m_lotteryOwner));
    w.val(m_fatePtr);
    w.val(m_newsPtr);
    uint32_t fd = (uint32_t)m_fateDeck.size();
    w.val(fd);
    for (int x : m_fateDeck) w.val(x);
    uint32_t nd = (uint32_t)m_newsDeck.size();
    w.val(nd);
    for (int x : m_newsDeck) w.val(x);
    w.pod(m_cardPool, sizeof(m_cardPool));
    w.pod(m_toolPool, sizeof(m_toolPool));
    w.val(m_historyCursor);
    w.val(m_marketClosedDays);
    w.val(m_marketIndex);
    w.val(m_baseIndex);
    w.val(m_monthCount);
    w.val(m_dayCount);
    w.pod(m_history, sizeof(m_history));
    for (const auto &p : m_players) {
        w.val(p.character);
        w.val(p.x);
        w.val(p.y);
        w.val(p.node);
        w.val(p.lastNode);
        w.val(p.dir);
        w.val(p.cash);
        w.val(p.deposit);
        w.val(p.loan);
        uint8_t flags = (uint8_t)((p.ai ? 1 : 0) | (p.active ? 2 : 0) | (p.bankrupt ? 4 : 0));
        w.val(flags);
        w.val(p.points);
        w.val(p.vehicle);
        w.val(p.hospitalDays);
        w.val(p.prisonDays);
        w.val(p.transitDays);
        w.val(p.stopDays);
        w.val(p.insuranceDays);
        w.val(p.loanDue);
        w.val(p.bankRejectDays);
        w.val(p.bankStopDays);
        w.val(p.spriteSlot);
        w.val(p.animFrame);
        w.pod(p.framesPerDir, sizeof(p.framesPerDir));
        w.pod(p.cards, sizeof(p.cards));
        w.val(p.sleepDays);
        w.val(p.sleepwalkDays);
        w.val(p.turtleDays);
        w.val(p.ally);
        w.val(p.allyDays);
        w.pod(p.tools, sizeof(p.tools));
        w.val(p.origVehicle);
        w.val(p.origDice);
        w.val(p.engTurns);
        w.val(p.godId);
        w.val(p.godDays);
    }
    uint32_t sz = (uint32_t)m_lands.size();
    w.val(sz);
    if (sz) w.pod(m_lands.data(), sz * sizeof(Land));
    sz = (uint32_t)m_facilities.size();
    w.val(sz);
    if (sz) w.pod(m_facilities.data(), sz * sizeof(Facility));
    sz = (uint32_t)m_commercials.size();
    w.val(sz);
    if (sz) w.pod(m_commercials.data(), sz * sizeof(Commercial));
    sz = (uint32_t)m_objects.size();
    w.val(sz);
    for (const auto &o : m_objects) {
        w.val(o.type);
        w.val(o.node);
        w.val(o.dir);
        w.val(o.host);
        w.val(o.timer);
    }
    sz = (uint32_t)m_stocks.size();
    w.val(sz);
    for (const auto &s : m_stocks) {
        w.str(s.name);
        w.val(s.companyId);
        w.val(s.suspendDays);
        w.val(s.forced);
        w.val(s.floatPool);
        w.val(s.turnQuota);
        w.val(s.basePrice);
        w.val(s.prevClose);
        w.val(s.price);
        w.val(s.volatility);
        w.val(s.momentum);
        w.val(s.lastImpulse);
    }
    for (int pi = 0; pi < 4; ++pi)
        for (int sl = 0; sl < 12; ++sl) {
            w.val(m_playerStocks[pi][sl].shares);
            w.val(m_playerStocks[pi][sl].avgCost);
        }
    // 设置块（可选，读档时缺省则使用默认值，兼容旧存档）
    w.pod("SET1", 4);
    w.val((int32_t)m_maxDays);
    w.val((int64_t)m_targetAsset);
    w.val((int32_t)m_landDeadline);
    w.val((int32_t)m_traffic);
    w.val((int32_t)m_winner);
    // AI01 扩展块：AI 性格/开关与敌意矩阵（旧存档缺省时回落到默认值）
    w.pod("AI01", 4);
    for (int i = 0; i < 4; ++i) w.val((i < (int)m_players.size()) ? m_players[(size_t)i].aiTemper : kCharTemper[0]);
    for (int i = 0; i < 4; ++i) {
        uint8_t f = 0;
        if (i < (int)m_players.size()) f = (uint8_t)((m_players[(size_t)i].aiUseCard ? 1 : 0) | (m_players[(size_t)i].aiUseTool ? 2 : 0) | 4);
        w.val(f);
    }
    for (int v = 0; v < 4; ++v)
        for (int a = 0; a < 4; ++a)
            w.val((int32_t)((v < (int)m_players.size()) ? m_players[(size_t)v].hostility[a] : 0));
    // AI02 扩展块：托管与资金运用比例（旧存档缺省时回落默认值）
    w.pod("AI02", 4);
    for (int i = 0; i < 4; ++i) {
        bool has = i < (int)m_players.size();
        uint8_t ap = (has && m_players[(size_t)i].autopilot) ? 1 : 0;
        w.val(ap);
        w.val((int32_t)(has ? m_players[(size_t)i].aiCashPct : 50));
        w.val((int32_t)(has ? m_players[(size_t)i].aiStockPct : 30));
    }
// TRD1 扩展块：交易公布栏挂牌位（旧存档缺省时清空）
    w.pod("TRD1", 4);
    for (int pi = 0; pi < 4; ++pi)
        for (int sl = 0; sl < 7; ++sl) {
            const TradeSlot &t = m_trade[pi][sl];
            w.val(t.kind);
            w.val(t.ageDays);
            w.val(t.item);
            w.val(t.price);
            w.val(t.shares);
            w.val(t.chain);
        w.val(t.level);
    }
    // HOT1 扩展块：旅馆住宿天数（旧存档缺省时为 0）
    w.pod("HOT1", 4);
    for (int i = 0; i < 4; ++i) {
        bool has = i < (int)m_players.size();
        w.val((int32_t)(has ? m_players[(size_t)i].hotelDays : 0));
    }
    // FIN1 扩展块：特别融资余额（旧存档缺省时为 0）
    w.pod("FIN1", 4);
    for (int i = 0; i < 4; ++i) {
        bool has = i < (int)m_players.size();
        w.val((int32_t)(has ? m_players[(size_t)i].specialFinance : 0));
    }
    // CLR1 扩展块：M1.45 本阶段 4 图通关标记（0x4990f0）
    w.pod("CLR1", 4);
    for (int m = 0; m < 4; ++m) w.val((uint8_t)(m_mapCleared[m] ? 1 : 0));
    // SNAP1 扩展块：M1.46 時光機快照（4 槽；旧存档缺省为全部无效）
    w.pod("SNAP1", 4);
    for (int k = 0; k < 4; ++k) {
        const bool v = k < (int)m_snapshots.size() && m_snapshots[(size_t)k].valid;
        w.val((uint8_t)(v ? 1 : 0));
        if (!v) continue;
        const Snapshot &s = m_snapshots[(size_t)k];
        uint32_t n = (uint32_t)s.players.size();
        w.val(n);
        if (n) w.pod(s.players.data(), n * sizeof(PlayerState));
        n = (uint32_t)s.lands.size();
        w.val(n);
        if (n) w.pod(s.lands.data(), n * sizeof(Land));
        n = (uint32_t)s.facilities.size();
        w.val(n);
        if (n) w.pod(s.facilities.data(), n * sizeof(Facility));
        n = (uint32_t)s.objects.size();
        w.val(n);
        for (const auto &o : s.objects) {
            w.val(o.type);
            w.val(o.node);
            w.val(o.dir);
            w.val(o.host);
            w.val(o.timer);
        }
        w.pod(s.cardPool, sizeof(s.cardPool));
        w.pod(s.toolPool, sizeof(s.toolPool));
        w.val(s.priceIndex);
        w.val(s.fund);
        w.val(s.day);
        w.val(s.year);
        w.val(s.month);
        w.val(s.dayOfMonth);
        w.val(s.lotteryPool);
        w.pod(s.lotteryOwner, sizeof(s.lotteryOwner));
        n = (uint32_t)s.stocks.size();
        w.val(n);
        for (const auto &st : s.stocks) {
            w.str(st.name);
            w.val(st.companyId);
            w.val(st.suspendDays);
            w.val(st.forced);
            w.val(st.floatPool);
            w.val(st.turnQuota);
            w.val(st.basePrice);
            w.val(st.prevClose);
            w.val(st.price);
            w.val(st.volatility);
            w.val(st.momentum);
            w.val(st.lastImpulse);
        }
        for (int pi = 0; pi < 4; ++pi)
            for (int sl = 0; sl < 12; ++sl) {
                w.val(s.playerStocks[pi][sl].shares);
                w.val(s.playerStocks[pi][sl].avgCost);
            }
        n = (uint32_t)s.commercials.size();
        w.val(n);
        if (n) w.pod(s.commercials.data(), n * sizeof(Commercial));
        w.pod(s.history, sizeof(s.history));
        w.val(s.historyCursor);
        w.val(s.marketClosedDays);
        w.val(s.marketIndex);
        w.val(s.monthCount);
        w.val(s.dayCount);
        n = (uint32_t)s.fateDeck.size();
        w.val(n);
        for (int x : s.fateDeck) w.val(x);
        n = (uint32_t)s.newsDeck.size();
        w.val(n);
        for (int x : s.newsDeck) w.val(x);
        w.val(s.fatePtr);
        w.val(s.newsPtr);
        w.val(s.rng);
        w.val(s.current);
        // M1.47：原版快照区字段（旧 SNAP1 无这些字节）
        w.val(s.baseIndex);
        w.val((uint8_t)(s.original ? 1 : 0));
        for (int pi = 0; pi < 4; ++pi)
            for (int sl = 0; sl < 7; ++sl) {
                const TradeSlot &t = s.trade[pi][sl];
                w.val(t.kind);
                w.val(t.item);
                w.val(t.price);
                w.val(t.shares);
                w.val(t.chain);
                w.val(t.level);
            }
    }
    return out;
}

bool Game::deserializeState(const std::vector<uint8_t> &data) {
    if (data.size() < 8 || std::memcmp(data.data(), kSaveMagic, 8) != 0) return false;
    SaveReader r{data.data() + 8, data.size() - 8};
    int32_t sg = 0, st = 0, year = 0, month = 0, dom = 0, np = 0;
    int32_t chars[4] = {0, 0, 0, 0};
    r.val(sg);
    r.val(st);
    r.val(year);
    r.val(month);
    r.val(dom);
    r.val(np);
    for (int i = 0; i < 4; ++i) r.val(chars[i]);
    int32_t current = 0, pi = 1, fund = 150000, day = 1;
    r.val(current);
    r.val(pi);
    r.val(fund);
    r.val(day);
    uint8_t mc = 0, go = 0, ts = 0;
    r.val(mc);
    r.val(go);
    r.val(ts);
    unsigned rng = 1;
    r.val(rng);
    int32_t lotteryPool = 0;
    int32_t lotteryOwner[36] = {0};
    int32_t fatePtr = 0, newsPtr = 0;
    r.val(lotteryPool);
    r.pod(lotteryOwner, sizeof(lotteryOwner));
    r.val(fatePtr);
    r.val(newsPtr);
    uint32_t fd = 0;
    r.val(fd);
    if (!r.ok || fd > 64) return false;
    std::vector<int> fateDeck(fd);
    for (uint32_t i = 0; i < fd; ++i) { int32_t v = 0; r.val(v); fateDeck[i] = v; }
    uint32_t nd = 0;
    r.val(nd);
    if (!r.ok || nd > 64) return false;
    std::vector<int> newsDeck(nd);
    for (uint32_t i = 0; i < nd; ++i) { int32_t v = 0; r.val(v); newsDeck[i] = v; }
    int cardPool[31] = {0};
    int toolPool[9] = {0};
    r.pod(cardPool, sizeof(cardPool));
    r.pod(toolPool, sizeof(toolPool));
    int32_t histCursor = 0, closedDays = 0, marketIndex = 0, baseIndex = 0, monthCount = 0, dayCount = 0;
    r.val(histCursor);
    r.val(closedDays);
    r.val(marketIndex);
    r.val(baseIndex);
    r.val(monthCount);
    r.val(dayCount);
    float history[12][144] = {};
    r.pod(history, sizeof(history));
    if (!r.ok || np < 1 || np > 8 || current < 0 || current >= np) return false;
    std::vector<PlayerState> players((size_t)np);
    for (int i = 0; i < np; ++i) {
        PlayerState &p = players[(size_t)i];
        p.aiTemper = kCharTemper[std::clamp(p.character, 0, 11)];
        p.aiUseCard = true;
        p.aiUseTool = true;
        r.val(p.character);
        r.val(p.x);
        r.val(p.y);
        r.val(p.node);
        r.val(p.lastNode);
        r.val(p.dir);
        r.val(p.cash);
        r.val(p.deposit);
        r.val(p.loan);
        uint8_t flags = 0;
        r.val(flags);
        p.ai = (flags & 1) != 0;
        p.active = (flags & 2) != 0;
        p.bankrupt = (flags & 4) != 0;
        r.val(p.points);
        r.val(p.vehicle);
        r.val(p.hospitalDays);
        r.val(p.prisonDays);
        r.val(p.transitDays);
        r.val(p.stopDays);
        r.val(p.insuranceDays);
        r.val(p.loanDue);
        r.val(p.bankRejectDays);
        r.val(p.bankStopDays);
        r.val(p.spriteSlot);
        r.val(p.animFrame);
        r.pod(p.framesPerDir, sizeof(p.framesPerDir));
        r.pod(p.cards, sizeof(p.cards));
        r.val(p.sleepDays);
        r.val(p.sleepwalkDays);
        r.val(p.turtleDays);
        r.val(p.ally);
        r.val(p.allyDays);
        r.pod(p.tools, sizeof(p.tools));
        r.val(p.origVehicle);
        r.val(p.origDice);
        r.val(p.engTurns);
        r.val(p.godId);
        r.val(p.godDays);
    }
    uint32_t sz = 0;
    r.val(sz);
    if (!r.ok || sz == 0 || sz > 100000 || r.off + sz * sizeof(Land) > r.n) return false;
    std::vector<Land> lands(sz);
    r.pod(lands.data(), sz * sizeof(Land));
    r.val(sz);
    if (!r.ok || sz > 100000 || r.off + sz * sizeof(Facility) > r.n) return false;
    std::vector<Facility> facilities(sz);
    if (sz) r.pod(facilities.data(), sz * sizeof(Facility));
    r.val(sz);
    if (!r.ok || sz > 100000 || r.off + sz * sizeof(Commercial) > r.n) return false;
    std::vector<Commercial> commercials(sz);
    if (sz) r.pod(commercials.data(), sz * sizeof(Commercial));
    r.val(sz);
    if (!r.ok || sz > 1000) return false;
    std::vector<MapObject> objects(sz);
    for (uint32_t i = 0; i < sz; ++i) {
        r.val(objects[i].type);
        r.val(objects[i].node);
        r.val(objects[i].dir);
        r.val(objects[i].host);
        r.val(objects[i].timer);
    }
    r.val(sz);
    if (!r.ok || sz > 64) return false;
    std::vector<Stock> stocks(sz);
    for (uint32_t i = 0; i < sz; ++i) {
        Stock &s = stocks[i];
        r.str(s.name);
        r.val(s.companyId);
        r.val(s.suspendDays);
        r.val(s.forced);
        r.val(s.floatPool);
        r.val(s.turnQuota);
        r.val(s.basePrice);
        r.val(s.prevClose);
        r.val(s.price);
        r.val(s.volatility);
        r.val(s.momentum);
        r.val(s.lastImpulse);
    }
    PlayerStock ps[4][12];
    for (int a = 0; a < 4; ++a)
        for (int b = 0; b < 12; ++b) {
            r.val(ps[a][b].shares);
            r.val(ps[a][b].avgCost);
        }
    if (!r.ok) return false;
    // map consistency check: require matching map structure
    if (m_map) {
        if (lands.size() != m_map->lands.size() || facilities.size() != m_map->facilities.size() ||
            commercials.size() != m_map->commercials.size())
            return false;
    }
    m_stockGroup = sg;
    m_stage = st;
    m_year = year;
    m_month = month;
    m_dayOfMonth = dom;
    m_current = current;
    m_priceIndex = pi;
    m_fund = fund;
    m_day = day;
    m_monthChanged = mc != 0;
    m_gameOver = go != 0;
    m_turnStarted = ts != 0;
    m_rng = rng;
    m_lotteryPool = lotteryPool;
    std::memcpy(m_lotteryOwner, lotteryOwner, sizeof(m_lotteryOwner));
    m_fatePtr = fatePtr;
    m_newsPtr = newsPtr;
    m_fateDeck = std::move(fateDeck);
    m_newsDeck = std::move(newsDeck);
    std::memcpy(m_cardPool, cardPool, sizeof(m_cardPool));
    std::memcpy(m_toolPool, toolPool, sizeof(m_toolPool));
    m_historyCursor = histCursor;
    m_marketClosedDays = closedDays;
    m_marketIndex = marketIndex;
    m_baseIndex = baseIndex;
    m_monthCount = monthCount;
    m_dayCount = dayCount;
    std::memcpy(m_history, history, sizeof(m_history));
    m_players = std::move(players);
    m_lands = std::move(lands);
    m_facilities = std::move(facilities);
    m_commercials = std::move(commercials);
    m_objects = std::move(objects);
    m_stocks = std::move(stocks);
    std::memcpy(m_playerStocks, ps, sizeof(m_playerStocks));
    for (int m = 0; m < 4; ++m) m_mapCleared[m] = 0; // M1.45：旧存档缺省无通关标记
    // 可选设置块（SET1）
    if (r.off + 4 <= r.n && std::memcmp(r.p + r.off, "SET1", 4) == 0) {
        r.off += 4;
        int32_t md = 0, ld = 0, tr = 0, win = -1;
        int64_t ta = 0;
        r.val(md);
        r.val(ta);
        r.val(ld);
        r.val(tr);
        r.val(win);
        m_maxDays = md;
        m_targetAsset = ta;
        m_landDeadline = ld;
        m_traffic = tr;
        m_winner = win;
        // AI01 扩展块
        if (r.off + 4 <= r.n && std::memcmp(r.p + r.off, "AI01", 4) == 0) {
            r.off += 4;
            int32_t temper[4] = {0, 0, 0, 0};
            uint8_t aif[4] = {7, 7, 7, 7};
            int32_t hos[4][4] = {};
            r.pod(temper, sizeof(temper));
            r.pod(aif, sizeof(aif));
            r.pod(hos, sizeof(hos));
            if (r.ok) {
                for (int i = 0; i < np && i < 4; ++i) {
                    m_players[(size_t)i].aiTemper = temper[i];
                    m_players[(size_t)i].aiUseCard = (aif[i] & 1) != 0;
                    m_players[(size_t)i].aiUseTool = (aif[i] & 2) != 0;
                    m_players[(size_t)i].aiCashPct = kCashPercent[std::clamp(m_players[(size_t)i].character, 0, 11)];
                    m_players[(size_t)i].aiStockPct = kStockAiRatio[std::clamp(m_players[(size_t)i].character, 0, 11)];
                    for (int a = 0; a < 4; ++a) m_players[(size_t)i].hostility[a] = hos[i][a];
                }
                if (r.off + 4 <= r.n && std::memcmp(r.p + r.off, "AI02", 4) == 0) {
                    r.off += 4;
                    for (int i = 0; i < 4; ++i) {
                        uint8_t ap = 0;
                        int32_t cp = 50, sp = 30;
                        r.val(ap);
                        r.val(cp);
                        r.val(sp);
                        if (!r.ok) break;
                        if (i < np && i < (int)m_players.size()) {
                            PlayerState &p = m_players[(size_t)i];
                            p.autopilot = ap != 0;
                            p.aiCashPct = cp;
                            p.aiStockPct = sp;
                            if (p.autopilot) p.ai = true;
                        }
                    }
                }
            }
        }
    } else {
        m_maxDays = 0;
        m_targetAsset = 0;
        m_landDeadline = 0;
        m_traffic = 0;
        m_winner = -1;
    }
    // 可选交易公布栏块（TRD1）
    std::memset(m_trade, 0, sizeof(m_trade));
    if (r.off + 4 <= r.n && std::memcmp(r.p + r.off, "TRD1", 4) == 0) {
        r.off += 4;
        for (int pi = 0; pi < 4 && r.ok; ++pi)
        for (int sl = 0; sl < 7 && r.ok; ++sl) {
                TradeSlot &t = m_trade[pi][sl];
                r.val(t.kind);
                r.val(t.ageDays);
                r.val(t.item);
                r.val(t.price);
                r.val(t.shares);
                r.val(t.chain);
            r.val(t.level);
        }
    }
    // 可选旅馆住宿块（HOT1，旧存档缺省时为 0）
    if (r.off + 4 <= r.n && std::memcmp(r.p + r.off, "HOT1", 4) == 0) {
        r.off += 4;
        for (int i = 0; i < 4 && r.ok; ++i) {
            int32_t hd = 0;
            r.val(hd);
            if (r.ok && i < np && i < (int)m_players.size()) m_players[(size_t)i].hotelDays = hd;
        }
    }
    // 可选特别融资块（FIN1，旧存档缺省时为 0）
    if (r.off + 4 <= r.n && std::memcmp(r.p + r.off, "FIN1", 4) == 0) {
        r.off += 4;
        for (int i = 0; i < 4 && r.ok; ++i) {
            int32_t sf = 0;
            r.val(sf);
            if (r.ok && i < np && i < (int)m_players.size()) m_players[(size_t)i].specialFinance = sf;
        }
    }
    // 可选通关标记块（CLR1，旧存档缺省时全 0）
    if (r.off + 4 <= r.n && std::memcmp(r.p + r.off, "CLR1", 4) == 0) {
        r.off += 4;
        for (int m = 0; m < 4 && r.ok; ++m) {
            uint8_t c = 0;
            r.val(c);
            if (r.ok) m_mapCleared[m] = c ? 1 : 0;
        }
    }
    // Reset transient/UI state.
    m_phase = Phase::Idle;
    m_phaseLeft = 0;
    m_steps = 0;
    m_diceTotal = 0;
    m_diceCount = 1;
    m_pickTool = 0;
    m_pickCard = 0;
    m_pickStage = 0;
    m_pickSrc = 0;
    m_pendingTool = 0;
    m_askKind = AskKind::None;
    m_askIdx = 0;
    m_askText.clear();
    m_bailCandidates.clear();
    m_magicTargets.clear();
    m_magicFateActive = false;
    m_magicFateTargets.clear();
    m_magicFateNext = 0;
    m_magicFatePlayer = -1;
    m_magicFateRemaining = 0;
    m_magicFateVisitor = -1;
    m_landingPending = false;
    m_objectForcedStop = false;
    m_roadblockForcedLand = false;
    m_message.clear();
    m_msgLeft = 0;
    m_noticeQueue.clear();
    m_log.clear();
    m_reactionQueue.clear();
    m_custodyQueue.clear();
    m_landingGodApplied = false;
    m_reaction = Reaction();
    m_lastReactionVoice = -1;
    m_lastReactionText.clear();
    // 原版讀檔（ui_save_load.asm loc_00404104）把節日音樂計數清零並停歌；讀檔不延續存檔前的節日音樂。
    m_festMusicTheme = 0;
    m_festMusicDays = 0;
    m_festAnimPending = false;
    m_festAnimRes = 0;
    m_festAnimSfx = 0;
    m_cardPanel = false;
    m_toolPanel = false;
    m_shopOpen = false;
    m_shopCards.clear();
    m_shopCardSold.clear();
    m_shopTools.clear();
    m_shopToolSold.clear();
    m_stockOpen = false;
    m_stockCard = 0;
    m_stockSelected = -1;
    m_stockInputMode = 0;
    m_stockInputText.clear();
    m_stockClosedScreen = false;
    m_stockInfoFrom = 0;
    m_stockDivOpen = false;
    m_stockDivTimer = 0;
    m_lotteryPending = false;
    m_aiStockDone = false;
    std::memset(m_lastDiv, 0, sizeof(m_lastDiv));
    m_aucOpen = false;
    m_aucResult = 0;
    m_aucTimer = 0;
    m_aucMessage.clear();
    m_snapshots.assign((size_t)np, Snapshot());
    // SNAP1 扩展块：M1.46 時光機快照（旧存档缺省为全部无效）
    if (r.off + 4 <= r.n && std::memcmp(r.p + r.off, "SNAP1", 4) == 0) {
        r.off += 4;
        std::vector<Snapshot> loaded(4);
        bool okS = true;
        for (int k = 0; k < 4 && okS; ++k) {
            uint8_t v = 0;
            r.val(v);
            if (!r.ok || !v) { okS = r.ok; continue; }
            Snapshot &s = loaded[(size_t)k];
            s.valid = true;
            uint32_t n = 0;
            r.val(n);
            if (!r.ok || n > 4) { okS = false; break; }
            s.players.resize(n);
            if (n) r.pod(s.players.data(), n * sizeof(PlayerState));
            r.val(n);
            if (!r.ok || n > 10000 || (m_map && n != m_map->lands.size())) { okS = false; break; }
            s.lands.resize(n);
            if (n) r.pod(s.lands.data(), n * sizeof(Land));
            r.val(n);
            if (!r.ok || n > 10000 || (m_map && n != m_map->facilities.size())) { okS = false; break; }
            s.facilities.resize(n);
            if (n) r.pod(s.facilities.data(), n * sizeof(Facility));
            r.val(n);
            if (!r.ok || n > 10000) { okS = false; break; }
            s.objects.resize(n);
            for (uint32_t i = 0; i < n; ++i) {
                MapObject &o = s.objects[(size_t)i];
                r.val(o.type);
                r.val(o.node);
                r.val(o.dir);
                r.val(o.host);
                r.val(o.timer);
            }
            r.pod(s.cardPool, sizeof(s.cardPool));
            r.pod(s.toolPool, sizeof(s.toolPool));
            r.val(s.priceIndex);
            r.val(s.fund);
            r.val(s.day);
            r.val(s.year);
            r.val(s.month);
            r.val(s.dayOfMonth);
            r.val(s.lotteryPool);
            r.pod(s.lotteryOwner, sizeof(s.lotteryOwner));
            r.val(n);
            if (!r.ok || n > 64) { okS = false; break; }
            s.stocks.resize(n);
            for (uint32_t i = 0; i < n; ++i) {
                Stock &st = s.stocks[(size_t)i];
                if (!r.str(st.name)) { okS = false; break; }
                r.val(st.companyId);
                r.val(st.suspendDays);
                r.val(st.forced);
                r.val(st.floatPool);
                r.val(st.turnQuota);
                r.val(st.basePrice);
                r.val(st.prevClose);
                r.val(st.price);
                r.val(st.volatility);
                r.val(st.momentum);
                r.val(st.lastImpulse);
            }
            for (int pi = 0; pi < 4; ++pi)
                for (int sl = 0; sl < 12; ++sl) {
                    r.val(s.playerStocks[pi][sl].shares);
                    r.val(s.playerStocks[pi][sl].avgCost);
                }
            r.val(n);
            if (!r.ok || n > 10000 || (m_map && n != m_map->commercials.size())) { okS = false; break; }
            s.commercials.resize(n);
            if (n) r.pod(s.commercials.data(), n * sizeof(Commercial));
            r.pod(s.history, sizeof(s.history));
            r.val(s.historyCursor);
            r.val(s.marketClosedDays);
            r.val(s.marketIndex);
            r.val(s.monthCount);
            r.val(s.dayCount);
            r.val(n);
            if (!r.ok || n > 64) { okS = false; break; }
            s.fateDeck.resize(n);
            for (uint32_t i = 0; i < n; ++i) { int32_t x = 0; r.val(x); s.fateDeck[i] = x; }
            r.val(n);
            if (!r.ok || n > 64) { okS = false; break; }
            s.newsDeck.resize(n);
            for (uint32_t i = 0; i < n; ++i) { int32_t x = 0; r.val(x); s.newsDeck[i] = x; }
            r.val(s.fatePtr);
            r.val(s.newsPtr);
            r.val(s.rng);
            r.val(s.current);
            // M1.47：原版快照区字段
            r.val(s.baseIndex);
            uint8_t ob = 0;
            r.val(ob);
            s.original = ob != 0;
            for (int pi = 0; pi < 4; ++pi)
                for (int sl = 0; sl < 7; ++sl) {
                    TradeSlot &t = s.trade[pi][sl];
                    r.val(t.kind);
                    r.val(t.item);
                    r.val(t.price);
                    r.val(t.shares);
                    r.val(t.chain);
                    r.val(t.level);
                }
            if (!r.ok) { okS = false; break; }
        }
        if (okS && r.ok) {
            m_snapshots.resize(4);
            for (int k = 0; k < 4; ++k) m_snapshots[(size_t)k] = std::move(loaded[(size_t)k]);
        }
    }
    m_viewRot = 0;
    m_miniPending = false;
    m_miniRequest = 0;
    m_doorExit = false;
    m_pickCompany = 0;
    m_slotPending = false;
    m_slotGod = 0;
    m_slotPlayer = 0;
    m_slotHuman = false;
    m_monthReport = MonthReport();
    m_lotteryDraw = LotteryDraw();
    m_bankruptPending = false;
    m_bankruptTimer = 0.0;
    m_bankruptPlayer = -1;
    m_bankruptWasHuman = false;
    m_bankruptEndTurn = false;
    m_bankruptAucQueue.clear();
    m_bankruptAucActive = false;
    m_stockDivDeferred = false;
    m_humanCount = 0;
    for (const auto &p : m_players)
        if (!p.ai) ++m_humanCount;
    if (!m_players.empty()) {
        PlayerState &cp = m_players[(size_t)m_current];
        cp.origDice = std::clamp(cp.origDice, 1, vehicleDiceMax(cp));
        m_diceCount = cp.origDice;
    }
    return true;
}

// ===================== AI 行为：主动用卡/道具、敌意、购物（M0.25） =====================
// 规则依据：07 行为表、04-cards.md §5、05-tools-and-shop.md §10。

void Game::setAutopilot(int pi, bool on) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    if (p.ai && !p.autopilot) return; // 电脑玩家不能设为/取消托管（其 AI 固定）
    p.autopilot = on;
    p.ai = on; // 托管时交由 AI 操作（原版 control bit2 → &6 判定）
}

void Game::setAiConfig(int pi, int temper, bool useCard, bool useTool, int cashPct, int stockPct) {
    if (pi < 0 || pi >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)pi];
    p.aiTemper = std::clamp(temper, 0, 2);
    p.aiUseCard = useCard;
    p.aiUseTool = useTool;
    // 原版设置界面每次 ±10，范围 0..100
    p.aiCashPct = std::clamp(cashPct, 0, 100);
    p.aiStockPct = std::clamp(stockPct, 0, 100);
}

int Game::hostility(int victim, int actor) const {
    if (victim < 0 || victim >= (int)m_players.size()) return 0;
    if (actor < 0 || actor >= 4) return 0;
    return m_players[(size_t)victim].hostility[actor];
}

void Game::updateHostility(int victim, int actor, long long amount) {
    if (amount == 0) return;
    if (victim < 0 || victim >= (int)m_players.size() || actor < 0 || actor >= (int)m_players.size()) return;
    PlayerState &v = m_players[(size_t)victim];
    long long nv = (long long)v.hostility[actor] + amount;
    if (nv < 0) nv = 0;
    if (nv > 2000000000LL) nv = 2000000000LL;
    v.hostility[actor] = (int)nv;
    // 07 行为表：对同盟对象产生正敌意时立即解除同盟
    if (amount > 0 && v.ally == actor + 1) {
        v.ally = 0;
        v.allyDays = 0;
        PlayerState &op = m_players[(size_t)actor];
        if (op.ally == victim + 1) { op.ally = 0; op.allyDays = 0; }
    }
}

int Game::mostHostile(int pi) const {
    if (pi < 0 || pi >= (int)m_players.size()) return -1;
    const PlayerState &p = m_players[(size_t)pi];
    int best = -1, bestH = -1;
    for (int k = 0; k < (int)m_players.size(); ++k) {
        if (k == pi) continue;
        if (!m_players[(size_t)k].active || m_players[(size_t)k].x == 0) continue;
        if (p.hostility[k] > bestH) { bestH = p.hostility[k]; best = k; }
    }
    return best;
}

bool Game::aiCardGate(int cardId) const {
    if (cardId < 1 || cardId > 30) return false;
    static const int kF7[31] = {0, 2, 2, 1, 0, 0, 0, 0, 1, 0, 2, 2, 1, 2, 0, 2, 1, 2, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0};
    const PlayerState &p = m_players[(size_t)m_current];
    int d = kF7[cardId] - p.aiTemper;
    if (d >= 2) return false;
    if (d == 1) return (nextRandom() % 3) == 0;
    return true;
}

bool Game::aiToolGate(int toolId) const {
    if (toolId < 1 || toolId > 13) return false;
    static const int kF7[14] = {0, 0, 1, 1, 1, 0, 0, 2, 0, 1, 2, 1, 2, 2};
    const PlayerState &p = m_players[(size_t)m_current];
    int d = kF7[toolId] - p.aiTemper;
    if (d >= 2) return false;
    if (d == 1) return (nextRandom() % 3) == 0;
    return true;
}

bool Game::aiNodeAhead(const PlayerState &p, int steps, std::vector<int> &nodes) const {
    nodes.clear();
    if (!m_map || p.node <= 0 || p.node >= (int)m_map->nodes.size()) return false;
    int cur = p.node, last = p.lastNode;
    for (int s = 0; s < steps; ++s) {
        const MapNode &n = m_map->nodes[(size_t)cur];
        int cands[4];
        int nc = 0;
        for (int j = 0; j < 4; ++j) {
            int nb = n.adj[j];
            if (nb == 0 || nb == last) continue;
            if (n.state & (0x40000000u >> j)) continue;
            cands[nc++] = nb;
        }
        if (nc != 1) return false; // 岔路或死路：不做确定推算
        int next = cands[0];
        if (next <= 0 || next >= (int)m_map->nodes.size()) return false;
        nodes.push_back(next);
        last = cur;
        cur = next;
    }
    return true;
}

bool Game::aiFindCardTarget(int id, int &inst) const {
    inst = 0;
    const int cur = m_current;
    if (cur < 0 || cur >= (int)m_players.size()) return false;
    const PlayerState &p = m_players[(size_t)cur];
    auto otherOk = [&](int k) {
        return k != cur && k < (int)m_players.size() && m_players[(size_t)k].active &&
               m_players[(size_t)k].x != 0;
    };
    auto anyOk = [&](int k) {
        return k >= 0 && k < (int)m_players.size() && m_players[(size_t)k].active &&
               m_players[(size_t)k].x != 0;
    };
    auto richestOther = [&]() -> int {
        int best = -1;
        long long bv = -1;
        for (int k = 0; k < (int)m_players.size(); ++k) {
            if (!otherOk(k)) continue;
            long long v = (long long)m_players[(size_t)k].cash + m_players[(size_t)k].deposit;
            if (v > bv) { bv = v; best = k; }
        }
        return best;
    };
    auto hostileOk = [&]() -> int {
        int h = mostHostile(cur);
        return (h >= 0 && otherOk(h)) ? h : -1;
    };
    auto targetedOther = [&]() -> int {
        int h = hostileOk();
        return h >= 0 ? h : richestOther();
    };
    auto footRef = [&]() -> uint32_t {
        if (!m_map || p.node <= 0 || p.node >= (int)m_map->nodes.size()) return 0;
        return m_map->nodes[(size_t)p.node].typeAndIdx;
    };
    const long long PI = m_priceIndex;
    const int nlands = (int)m_lands.size();
    const int nfac = (int)m_facilities.size();
    switch (id) {
    case 1: { // 均富：平均现金>自己×10 且自己<3000×PI
        int cnt = 0;
        long long sum = 0;
        for (int k = 0; k < (int)m_players.size(); ++k)
            if (anyOk(k)) { sum += m_players[(size_t)k].cash; ++cnt; }
        if (cnt < 2) return false;
        long long avg = sum / cnt;
        if (!(avg > (long long)p.cash * 10 && p.cash < 3000 * PI)) return false;
        return true;
    }
    case 2: { // 均贫：H 现金>30000×PI 且>自己×2；否则倒序第一个现金>50000×PI 且>自己×3
        int h = hostileOk();
        for (int k = (int)m_players.size() - 1; k >= 0; --k) {
            if (!otherOk(k)) continue;
            const PlayerState &o = m_players[(size_t)k];
            if (k == h && o.cash > 30000 * PI && o.cash > p.cash * 2) {
                inst = 0x8000 | (1 << k);
                return true;
            }
        }
        for (int k = (int)m_players.size() - 1; k >= 0; --k) {
            if (!otherOk(k)) continue;
            const PlayerState &o = m_players[(size_t)k];
            if (o.cash > 50000 * PI && o.cash > p.cash * 3) {
                inst = 0x8000 | (1 << k);
                return true;
            }
        }
        return false;
    }
    case 3: { // 购地：脚下他人的地块/设施
        uint32_t ref = footRef();
        if (ref >= 2001 && ref < 4000) {
            int idx = (int)ref - 2000;
            if (idx < 1 || idx >= nlands) return false;
            const Land &l = m_lands[(size_t)idx];
            if (l.owner == 0 || l.owner == cur + 1) return false;
            long long price = ((long long)l.price + (long long)l.level * l.buildCost) * PI;
            if (price >= p.cash) return false;
            return true;
        }
        if (ref >= 4001 && ref < 6000) {
            int idx = (int)ref - 4000;
            if (idx < 1 || idx >= nfac) return false;
            const Facility &f = m_facilities[(size_t)idx];
            if (f.owner == 0 || f.owner == cur + 1) return false;
            long long price = ((long long)f.landPrice + (long long)f.level * f.fee[0]) * PI;
            if (price >= p.cash) return false;
            return true;
        }
        return false;
    }
    case 4: { // 换地：脚下自己的地(等级≤1) 与更值钱的他人地块交换
        uint32_t ref = footRef();
        if (ref >= 4001 && ref < 6000) {
            int fi = (int)ref - 4000;
            if (fi < 1 || fi >= nfac) return false;
            const Facility &foot = m_facilities[(size_t)fi];
            if (foot.owner != cur + 1) return false;
            long long fv = (long long)foot.landPrice + (long long)foot.level * foot.fee[0];
            int h = hostileOk();
            int best = -1;
            long long bscore = 0;
            for (int i = 1; i < nfac; ++i) {
                const Facility &f = m_facilities[(size_t)i];
                if (i == fi || f.owner == 0 || f.owner == cur + 1) continue;
                long long v = (long long)f.landPrice + (long long)f.level * f.fee[0];
                if (v <= fv) continue;
                long long score = v + ((h >= 0 && (int)f.owner == h + 1) ? 1000000LL : 0);
                if (score > bscore) { bscore = score; best = i; }
            }
            if (best < 0) return false;
            inst = 4000 + best;
            return true;
        }
        if (ref < 2001 || ref >= 4000) return false;
        int fi = (int)ref - 2000;
        if (fi < 1 || fi >= nlands) return false;
        const Land &foot = m_lands[(size_t)fi];
        if (foot.owner != cur + 1 || foot.level > 1) return false;
        long long fv = (long long)foot.price + (long long)foot.level * foot.buildCost;
        int h = hostileOk();
        int best = -1;
        long long bscore = 0;
        for (int i = 1; i < nlands; ++i) {
            const Land &l = m_lands[(size_t)i];
            if (i == fi || l.owner == 0 || l.owner == cur + 1) continue;
            long long v = (long long)l.price + (long long)l.level * l.buildCost;
            if (v <= fv) continue;
            long long score = v + ((h >= 0 && (int)l.owner == h + 1) ? 1000000LL : 0);
            if (score > bscore) { bscore = score; best = i; }
        }
        if (best < 0) return false;
        inst = 2000 + best;
        return true;
    }
    case 5: { // 换屋：用自己的有建筑地块换对方更高等级的建筑
        uint32_t ref = footRef();
        if (ref >= 4001 && ref < 6000) {
            int fi = (int)ref - 4000;
            if (fi < 1 || fi >= nfac) return false;
            const Facility &foot = m_facilities[(size_t)fi];
            if (foot.owner != cur + 1 || foot.level == 0) return false;
            int h = hostileOk();
            int best = -1, bscore = 0;
            for (int i = 1; i < nfac; ++i) {
                const Facility &f = m_facilities[(size_t)i];
                if (i == fi || f.owner == 0 || f.owner == cur + 1) continue;
                if (f.level <= foot.level) continue;
                int score = f.level * 10 + ((h >= 0 && (int)f.owner == h + 1) ? 100 : 0);
                if (score > bscore) { bscore = score; best = i; }
            }
            if (best < 0) return false;
            inst = 4000 + best;
            return true;
        }
        if (ref < 2001 || ref >= 4000) return false;
        int fi = (int)ref - 2000;
        if (fi < 1 || fi >= nlands) return false;
        const Land &foot = m_lands[(size_t)fi];
        if (foot.owner != cur + 1 || foot.level == 0) return false;
        int h = hostileOk();
        int best = -1, bscore = 0;
        for (int i = 1; i < nlands; ++i) {
            const Land &l = m_lands[(size_t)i];
            if (i == fi || l.owner == 0 || l.owner == cur + 1) continue;
            if (l.level <= foot.level) continue;
            int score = l.level * 10 + ((h >= 0 && (int)l.owner == h + 1) ? 100 : 0);
            if (score > bscore) { bscore = score; best = i; }
        }
        if (best < 0) return false;
        inst = 2000 + best;
        return true;
    }
    case 6: // 转向：AI 不用
        return false;
    case 7: { // 改建：脚下自己等级 1 的普通住宅 → 连锁店
        uint32_t ref = footRef();
        if (ref < 2001 || ref >= 4000) return false;
        int fi = (int)ref - 2000;
        if (fi < 1 || fi >= nlands) return false;
        const Land &l = m_lands[(size_t)fi];
        if (l.owner != cur + 1 || l.level != 1 || l.isChain) return false;
        return true;
    }
    case 8: { // 拍卖：脚下他人等级 ≥3 的地块
        uint32_t ref = footRef();
        if (ref < 2001 || ref >= 4000) return false;
        int fi = (int)ref - 2000;
        if (fi < 1 || fi >= nlands) return false;
        const Land &l = m_lands[(size_t)fi];
        if (l.owner == 0 || l.owner == cur + 1 || l.level < 3) return false;
        return true;
    }
    case 9: { // 天使：自己同名地 ≥3 块且有可升级的地块
        for (int i = 1; i < nlands; ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner != cur + 1) continue;
            int own = 0, upgradable = 0;
            for (int j = 1; j < nlands; ++j) {
                const Land &o = m_lands[(size_t)j];
                if (std::strcmp(o.name, l.name) != 0) continue;
                if (o.owner == cur + 1) ++own;
                if (o.owner == cur + 1 && ((o.isChain == 0 && o.level < 5) || (o.isChain && o.level == 0)))
                    ++upgradable;
            }
            if (own >= 3 && upgradable > 0) {
                inst = 2000 + i;
                return true;
            }
        }
        return false;
    }
    case 10: { // 恶魔：H 同名地 ≥2 块、等级和 ≥7、自己等级和 ≤1
        int h = hostileOk();
        if (h < 0) return false;
        for (int i = 1; i < nlands; ++i) {
            const Land &t = m_lands[(size_t)i];
            if (t.owner != h + 1) continue;
            int hCount = 0, hLevels = 0, myLevels = 0;
            for (int j = 1; j < nlands; ++j) {
                const Land &o = m_lands[(size_t)j];
                if (std::strcmp(o.name, t.name) != 0) continue;
                if (o.owner == h + 1) { ++hCount; hLevels += o.level; }
                else if (o.owner == cur + 1) myLevels += o.level;
            }
            if (hCount >= 2 && hLevels >= 7 && myLevels <= 1) {
                inst = 2000 + i;
                return true;
            }
        }
        return false;
    }
    case 11: { // 怪兽：他人等级 ≥3 的地块/设施（优先 H 与最高等级）
        int h = hostileOk();
        int best = 0, bscore = 0;
        for (int i = 1; i < nlands; ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner == 0 || l.owner == cur + 1 || l.level < 3) continue;
            int score = l.level * 10 + ((h >= 0 && (int)l.owner == h + 1) ? 100 : 0);
            if (score > bscore) { bscore = score; best = 2000 + i; }
        }
        for (int i = 1; i < nfac; ++i) {
            const Facility &f = m_facilities[(size_t)i];
            if (f.owner == 0 || f.owner == cur + 1 || f.level < 3) continue;
            int score = f.level * 10 + ((h >= 0 && (int)f.owner == h + 1) ? 100 : 0);
            if (score > bscore) { bscore = score; best = 4000 + i; }
        }
        if (best == 0) return false;
        inst = best;
        return true;
    }
    case 12: { // 拆除：他人有建筑的地块/设施（优先 H 与最高等级）
        int h = hostileOk();
        int best = 0, bscore = 0;
        for (int i = 1; i < nlands; ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner == 0 || l.owner == cur + 1) continue;
            if (l.level == 0 && !l.isChain) continue;
            int score = (l.level + (l.isChain ? 1 : 0)) * 10 + ((h >= 0 && (int)l.owner == h + 1) ? 100 : 0);
            if (score > bscore) { bscore = score; best = 2000 + i; }
        }
        for (int i = 1; i < nfac; ++i) {
            const Facility &f = m_facilities[(size_t)i];
            if (f.owner == 0 || f.owner == cur + 1 || f.level == 0) continue;
            int score = f.level * 10 + ((h >= 0 && (int)f.owner == h + 1) ? 100 : 0);
            if (score > bscore) { bscore = score; best = 4000 + i; }
        }
        if (best == 0) return false;
        inst = best;
        return true;
    }
    case 13: { // 抢夺：有卡或道具的对手（优先 H）
        int h = hostileOk();
        for (int pass = 0; pass < 2; ++pass) {
            for (int k = 0; k < (int)m_players.size(); ++k) {
                if (!otherOk(k)) continue;
                if (pass == 0 && k != h) continue;
                const PlayerState &o = m_players[(size_t)k];
                bool has = false;
                for (int s = 0; s < 15; ++s)
                    if (o.cards[s]) has = true;
                for (int t = 1; t <= 13; ++t)
                    if (o.tools[t] > 0) has = true;
                if (has) { inst = 0x8000 | (1 << k); return true; }
            }
        }
        return false;
    }
    case 14: { // 停留：脚下自己的可升级地，且现金足够升级、总资产>10000
        uint32_t ref = footRef();
        if (ref < 2001 || ref >= 4000) return false;
        int fi = (int)ref - 2000;
        if (fi < 1 || fi >= nlands) return false;
        const Land &l = m_lands[(size_t)fi];
        if (l.owner != cur + 1 || l.isChain || l.level < 1 || l.level >= 5) return false;
        if ((long long)l.buildCost * PI >= p.cash) return false;
        if ((long long)p.cash + p.deposit <= 10000) return false;
        inst = 0x8000 | (1 << cur);
        return true;
    }
    case 15: // 冬眠：1/4 概率
        return (nextRandom() % 4) == 0;
    case 16: { // 梦游：对 H / 最富有的对手（不在冬眠）
        int t = targetedOther();
        if (t < 0 || m_players[(size_t)t].sleepDays != 0) return false;
        inst = 0x8000 | (1 << t);
        return true;
    }
    case 17: { // 陷害：对 H / 最富有的对手
        int t = targetedOther();
        if (t < 0) return false;
        inst = 0x8000 | (1 << t);
        return true;
    }
    case 22: { // 送神符：身上有炸弹或坏神
        bool hasBomb = false;
        for (const auto &o : m_objects)
            if (o.type == 18 && o.host == cur) hasBomb = true;
        int g = p.godId;
        bool badGod = (g == 5 || g == 6 || g == 7 || g == 8 || g == 10 || g == 15);
        return hasBomb || badGod;
    }
    case 23: { // 請神符：自己没神/坏神且地图上有可请的好神
        if ((p.godId >= 1 && p.godId <= 4) || p.godId == 12) return false;
        for (const auto &o : m_objects) {
            if (o.host >= 0) continue;
            if (o.type == 1 || o.type == 2 || o.type == 3 || o.type == 4 || o.type == 12) return true;
        }
        return false;
    }
    case 24:
    case 25:
        return false; // 紅卡/黑卡走 aiPlayStockCard
    case 26: { // 查税：H 现金>30000×PI 否则倒序第一个现金>50000×PI 的对手
        int h = hostileOk();
        if (h >= 0 && m_players[(size_t)h].cash > 30000 * PI) {
            inst = 0x8000 | (1 << h);
            return true;
        }
        for (int k = (int)m_players.size() - 1; k >= 0; --k) {
            if (!otherOk(k)) continue;
            if (m_players[(size_t)k].cash > 50000 * PI) {
                inst = 0x8000 | (1 << k);
                return true;
            }
        }
        return false;
    }
    case 27: { // 涨价：自己等级 ≥3 地的地块，或自己等级 ≥3 的旅馆/商场
        for (int i = 1; i < nlands; ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner == cur + 1 && l.level >= 3) { inst = 2000 + i; return true; }
        }
        for (int i = 1; i < nfac; ++i) {
            const Facility &f = m_facilities[(size_t)i];
            if (f.owner == cur + 1 && f.level >= 3 && (f.type == 1 || f.type == 2)) {
                inst = 4000 + i;
                return true;
            }
        }
        return false;
    }
    case 28: { // 查封：他人等级 ≥2 的地块 / 等级 ≥3 的设施（优先 H 与最高等级）
        int h = hostileOk();
        int best = 0, bscore = 0;
        for (int i = 1; i < nlands; ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner == 0 || l.owner == cur + 1 || l.level < 2) continue;
            int score = l.level * 10 + ((h >= 0 && (int)l.owner == h + 1) ? 100 : 0);
            if (score > bscore) { bscore = score; best = 2000 + i; }
        }
        for (int i = 1; i < nfac; ++i) {
            const Facility &f = m_facilities[(size_t)i];
            if (f.owner == 0 || f.owner == cur + 1 || f.level < 3) continue;
            int score = f.level * 10 + ((h >= 0 && (int)f.owner == h + 1) ? 100 : 0);
            if (score > bscore) { bscore = score; best = 4000 + i; }
        }
        if (best == 0) return false;
        inst = best;
        return true;
    }
    case 29: { // 同盟：最富有的未结盟对手
        if (p.ally) return false;
        int best = -1;
        long long bv = -1;
        for (int k = 0; k < (int)m_players.size(); ++k) {
            if (!otherOk(k)) continue;
            if (m_players[(size_t)k].ally) continue;
            long long v = (long long)m_players[(size_t)k].cash + m_players[(size_t)k].deposit;
            if (v > bv) { bv = v; best = k; }
        }
        if (best < 0) return false;
        inst = 0x8000 | (1 << best);
        return true;
    }
    case 30: { // 乌龟：H / 最富有的对手
        int t = targetedOther();
        if (t < 0) return false;
        inst = 0x8000 | (1 << t);
        return true;
    }
    default:
        return false;
    }
}

bool Game::aiPlayStockCard(int cardId) {
    PlayerState &p = m_players[(size_t)m_current];
    if (stockMarketClosed()) return false;
    int slot = -1;
    if (cardId == 24) { // 紅卡：自己持股价值最大且未涨停
        double best = 0;
        for (int s = 0; s < 12; ++s) {
            const PlayerStock &ps = m_playerStocks[m_current][s];
            if (ps.shares <= 0) continue;
            if (m_stocks[(size_t)s].forced & 0xF0) continue;
            double v = ps.shares * m_stocks[(size_t)s].price;
            if (v > best) { best = v; slot = s; }
        }
    } else if (cardId == 25) { // 黑卡：对手持股最多、自己未持有、未跌停
        int bestSh = 0;
        int cand = -1;
        for (int s = 0; s < 12; ++s) {
            if (m_playerStocks[m_current][s].shares > 0) continue;
            if (m_stocks[(size_t)s].forced & 0x0F) continue;
            int sh = 0;
            for (int k = 0; k < (int)m_players.size(); ++k)
                if (k != m_current) sh += m_playerStocks[k][s].shares;
            if (sh > bestSh) { bestSh = sh; cand = s; }
        }
        if (bestSh > 0) slot = cand;
    }
    if (slot < 0) return false;
    for (int s = 0; s < 15; ++s) {
        if (p.cards[s] != cardId) continue;
        // 原版 AI 路径同样先播本人使用台词，再进股市选股。
        cardReaction(m_current, cardId, 0, 0);
        if (!openStockForCard(cardId)) return false;
        return stockCardPick(slot);
    }
    return false;
}

bool Game::aiTryUseCard() {
    PlayerState &p = m_players[(size_t)m_current];
    int slots[15];
    int n = 0;
    for (int s = 0; s < 15; ++s)
        if (p.cards[s] > 0) slots[n++] = s;
    if (n == 0) return false;
    // 04 §5.1：手牌 >8 张时随机起点；最多逐张判定 8 张
    int start = n > 8 ? (nextRandom() % n) : 0;
    const int tries = std::min(n, 8);
    for (int k = 0; k < tries; ++k) {
        int s = slots[(start + k) % n];
        int id = p.cards[s];
        if (id == 24 || id == 25) {
            if (aiCardGate(id) && aiPlayStockCard(id)) {
                pushSfx(62); // M1.11：电脑用卡也播放宣告音 Effect#62（09 §7.2）
                pushAiAnnounce(1, id);
                return true;
            }
            continue;
        }
        if (!aiCardGate(id)) continue;
        int target = 0;
        if (!aiFindCardTarget(id, target)) continue;
        if (cardNeedsTarget(id)) {
            if (!useCardSlot(s)) continue;
            pushSfx(62); // M1.05：卡片使用宣告音（09 §7.2 电脑用卡）
            pushAiAnnounce(1, id); // M1.11：电脑用卡宣告（主程序显示 1500ms）
            if (m_phase == Phase::PickTarget && m_pickCard == id) {
                if (!pickAt(target, 0, 0)) {
                    cancelPick();
                    continue;
                }
            }
            return true;
        }
        if (useCardSlot(s)) {
            pushSfx(62); // M1.05：卡片使用宣告音（09 §7.2 电脑用卡）
            pushAiAnnounce(1, id); // M1.11：电脑用卡宣告（主程序显示 1500ms）
            if (m_phase == Phase::PickTarget) cancelPick(); // 意外进入选目标时取消
            return true;
        }
    }
    return false;
}

bool Game::aiUseToolOnce(int toolId) {
    PlayerState &p = m_players[(size_t)m_current];
    if (p.tools[toolId] <= 0 || !m_map) return false;
    const int cur = m_current;
    const int h = [&]() {
        int hh = mostHostile(cur);
        if (hh < 0 || !m_players[(size_t)hh].active || m_players[(size_t)hh].x == 0) {
            hh = -1;
            long long bv = -1;
            for (int k = 0; k < (int)m_players.size(); ++k) {
                if (k == cur || !m_players[(size_t)k].active || m_players[(size_t)k].x == 0) continue;
                long long v = (long long)m_players[(size_t)k].cash + m_players[(size_t)k].deposit;
                if (v > bv) { bv = v; hh = k; }
            }
        }
        return hh;
    }();
    auto placeable = [&](int node) -> bool {
        if (node <= 0 || node >= (int)m_map->nodes.size()) return false;
        const MapNode &n = m_map->nodes[(size_t)node];
        if (n.typeAndIdx != 0) return false;
        for (const auto &o : m_objects)
            if (o.host < 0 && o.node == node) return false;
        for (const auto &q : m_players)
            if (q.active && q.node == node) return false;
        return true;
    };
    auto nextForward = [&](const PlayerState &q) -> int {
        if (q.node <= 0 || q.node >= (int)m_map->nodes.size()) return 0;
        const MapNode &n = m_map->nodes[(size_t)q.node];
        for (int j = 0; j < 4; ++j) {
            int nb = n.adj[j];
            if (nb == 0 || nb == q.lastNode) continue;
            if (n.state & (0x40000000u >> j)) continue;
            return nb;
        }
        return 0;
    };
    switch (toolId) {
    case 1: { // 機器娃娃：前方 4 格无岔路，第 1 个有（坏神/路障/地雷）对象的格
        std::vector<int> nodes;
        if (!aiNodeAhead(p, 4, nodes)) return false;
        for (int node : nodes) {
            for (const auto &o : m_objects) {
                if (o.host >= 0 || o.node != node) continue;
                if (o.type == 5 || o.type == 6 || o.type == 7 || o.type == 8 || o.type == 11 || o.type == 16 ||
                    o.type == 17 || o.type == 18) {
                    if (useToolId(1)) return true;
                    return false;
                }
            }
        }
        return false;
    }
    case 2: case 3: case 4: { // 路障/地雷/定時炸彈：放在 H 的下一格（或最富对手的下一格）
        if (h < 0) return false;
        const PlayerState &q = m_players[(size_t)h];
            if (q.hotelDays > 0 || q.hospitalDays > 0 || q.prisonDays > 0 || q.transitDays > 0) return false;
        int node = nextForward(q);
        if (!placeable(node)) return false;
        if (!useToolId(toolId)) return false;
        if (m_phase != Phase::PickTarget || m_pickTool != toolId) {
            cancelPick();
            return false;
        }
        if (!pickAt(node, 0, 0)) {
            cancelPick();
            return false;
        }
        return true;
    }
    case 5: { // 機車：步行且 1/4 概率
        if (p.vehicle != 0) return false;
        if ((nextRandom() % 4) != 0) return false;
        return useToolId(5);
    }
    case 6: { // 汽車：步行或機車且 1/4 概率
        if (p.vehicle != 0 && p.vehicle != 1) return false;
        if ((nextRandom() % 4) != 0) return false;
        return useToolId(6);
    }
    case 7: { // 飛彈：目标 = 仇恨最大且 >0 的对手，否则随机可行动对手；目标周围 ±100 有自己地产则放弃
        int tgt = -1;
        int mh = mostHostile(cur);
        if (mh >= 0 && m_players[(size_t)mh].hostility[cur] > 0) {
            tgt = mh;
        } else {
            std::vector<int> cand;
            for (int k = 0; k < (int)m_players.size(); ++k)
                if (k != cur && m_players[(size_t)k].active && m_players[(size_t)k].x != 0) cand.push_back(k);
            if (cand.empty()) return false;
            tgt = cand[(size_t)(nextRandom() % cand.size())];
        }
        // 注意：原版“仇恨值最大”指该对手对当前玩家的敌意（hostility[tgt][cur]）
        double tx = m_players[(size_t)tgt].x, ty = m_players[(size_t)tgt].y;
        for (const auto &l : m_lands) {
            if (l.owner == 0) continue;
            if (std::fabs((double)l.x - tx) <= 100 && std::fabs((double)l.y - ty) <= 100 &&
                (int)l.owner == cur + 1)
                return false;
        }
        for (const auto &f : m_facilities) {
            if (f.owner == 0) continue;
            if (std::fabs((double)f.x - tx) <= 100 && std::fabs((double)f.y - ty) <= 100 &&
                (int)f.owner == cur + 1)
                return false;
        }
        if (!useToolId(7)) return false;
        if (m_phase != Phase::PickTarget || m_pickTool != 7) {
            cancelPick();
            return false;
        }
        if (!pickAt(2001, tx, ty)) {
            cancelPick();
            return false;
        }
        return true;
    }
    case 8: { // 遙控骰子：前方 6 格无岔路，按格判断（详情见 05 §10.1.3）
        if (p.godId == 7 || p.godId == 8 || p.godId == 15) return false;
        if (p.turtleDays != 0) return false;
        if ((long long)p.cash + p.deposit < 10000) return false;
        std::vector<int> nodes;
        if (!aiNodeAhead(p, 6, nodes)) return false;
        int best = -1, bestLevel = -1;
        for (int v = 1; v <= 6; ++v) {
            int node = nodes[(size_t)(v - 1)];
            bool bad = false;
            for (const auto &o : m_objects) {
                if (o.host < 0 && o.node == node &&
                    (o.type == 5 || o.type == 6 || o.type == 7 || o.type == 8 || o.type == 10 || o.type == 11 ||
                     o.type == 16 || o.type == 17 || o.type == 18))
                    bad = true;
            }
            if (bad) continue;
            const MapNode &n = m_map->nodes[(size_t)node];
            uint32_t ref = n.typeAndIdx;
            if (ref >= 2001 && ref < 4000) {
                const Land &l = m_lands[(size_t)(ref - 2000)];
                if (l.owner == 0) {
                    int own = 0;
                    for (const auto &o : m_lands)
                        if (o.owner == cur + 1 && std::strcmp(o.name, l.name) == 0) ++own;
                    if (own >= 2 && p.cash > (int)(l.price * 2.5)) return (useToolId(8), chooseDiceNumber(v), true);
                } else if ((int)l.owner == cur + 1) {
                    if (!l.isChain && l.level < 5) {
                        int own = 0;
                        for (const auto &o : m_lands)
                            if (o.owner == cur + 1 && std::strcmp(o.name, l.name) == 0) ++own;
                        if (own >= 2 && p.cash > (int)(l.buildCost * 2.5) && (int)l.level > bestLevel) {
                            bestLevel = l.level;
                            best = v;
                        }
                    }
                }
            } else if (ref >= 4001 && ref < 6000) {
                const Facility &f = m_facilities[(size_t)(ref - 4000)];
                if (f.owner == 0) {
                    if (p.cash > (int)(f.landPrice * 2.5)) return (useToolId(8), chooseDiceNumber(v), true);
                } else if ((int)f.owner == cur + 1) {
                    int maxL = (f.type == 0 || f.type == 3) ? 1 : 5;
                    if (f.type != 0 && f.type != 3 && f.level < maxL && p.cash > (int)(f.fee[0] * 2.5))
                        return (useToolId(8), chooseDiceNumber(v), true);
                }
            }
        }
        if (best > 0 && useToolId(8)) {
            chooseDiceNumber(best);
            return true;
        }
        return false;
    }
    case 9: { // 機器工人：自己可升级的地块/设施中过路费/费用最大者
        int best = 0, bscore = 0;
        for (int i = 1; i < (int)m_lands.size(); ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner != cur + 1 || l.isChain || l.level >= 5) continue;
            int score = l.toll[std::min((int)l.level + 1, 5)];
            if (score > bscore) { bscore = score; best = 2000 + i; }
        }
        for (int i = 1; i < (int)m_facilities.size(); ++i) {
            const Facility &f = m_facilities[(size_t)i];
            if (f.owner != cur + 1) continue;
            int maxL = (f.type == 0 || f.type == 3) ? 1 : 5;
            if (f.level >= maxL) continue;
            int score = f.fee[std::min((int)f.level + 1, 5)];
            if (score > bscore) { bscore = score; best = 4000 + i; }
        }
        if (best == 0) return false;
        if (!useToolId(9)) return false;
        if (m_phase != Phase::PickTarget || m_pickTool != 9) {
            cancelPick();
            return false;
        }
        if (!pickAt(best, 0, 0)) {
            cancelPick();
            return false;
        }
        return true;
    }
    case 11: { // 傳送機：传自己到前方 6 格内的无主可买地（等级≥3、价×PI<现金）
        if ((long long)p.cash + p.deposit <= 10000) return false;
        std::vector<int> nodes;
        if (!aiNodeAhead(p, 6, nodes)) return false;
        int best = 0, bestLevel = -1;
        for (int v = 1; v <= 6; ++v) {
            int node = nodes[(size_t)(v - 1)];
            if (!placeable(node)) continue;
            const MapNode &n = m_map->nodes[(size_t)node];
            uint32_t ref = n.typeAndIdx;
            if (ref >= 2001 && ref < 4000) {
                const Land &l = m_lands[(size_t)(ref - 2000)];
                if (l.owner == 0 && l.level >= 3 && (long long)l.price * m_priceIndex < p.cash &&
                    (int)l.level > bestLevel) {
                    bestLevel = l.level;
                    best = node;
                }
            }
        }
        if (best == 0) return false;
        if (!useToolId(11)) return false;
        if (m_phase != Phase::PickTarget || m_pickTool != 11 || m_pickStage != 0) {
            cancelPick();
            return false;
        }
        if (!pickAt(0x8000 | (1 << cur), 0, 0)) {
            cancelPick();
            return false;
        }
        if (!pickAt(best, 0, 0)) {
            cancelPick();
            return false;
        }
        return true;
    }
    case 12: { // 工程車：不在工程車上且 rand()%15 ≤ 性格档
        if (p.vehicle == 3) return false;
        if ((int)(nextRandom() % 15) > p.aiTemper) return false;
        return useToolId(12);
    }
    case 13: { // 核子飛彈：全图他人有等级地块中随机 10 次，统计屏内势力比
        std::vector<int> cands;
        for (int i = 1; i < (int)m_lands.size(); ++i) {
            const Land &l = m_lands[(size_t)i];
            if (l.owner != 0 && (int)l.owner != cur + 1 && l.level != 0) cands.push_back(i);
        }
        if (cands.empty()) return false;
        int alive = 0;
        for (const auto &q : m_players)
            if (q.active) ++alive;
        const long long denom = alive + 2;
        for (int k = 0; k < 10; ++k) {
            const Land &t = m_lands[(size_t)cands[(size_t)(nextRandom() % cands.size())]];
            double tx = t.x, ty = t.y;
            bool selfIn = false;
            for (const auto &q : m_players)
                if (q.active && std::fabs(q.x - tx) <= 220 && std::fabs(q.y - ty) <= 220 && (&q - &m_players[0]) == cur)
                    selfIn = true;
            if (selfIn) continue;
            long long myCnt = 0, othCnt = 0, myLv = 0, othLv = 0;
            for (const auto &l : m_lands) {
                if (l.owner == 0) continue;
                if (std::fabs((double)l.x - tx) > 220 || std::fabs((double)l.y - ty) > 220) continue;
                if ((int)l.owner == cur + 1) { ++myCnt; myLv += l.level; }
                else { ++othCnt; othLv += l.level; }
            }
            for (const auto &f : m_facilities) {
                if (f.owner == 0) continue;
                if (std::fabs((double)f.x - tx) > 220 || std::fabs((double)f.y - ty) > 220) continue;
                if ((int)f.owner == cur + 1) { ++myCnt; myLv += f.level; }
                else { ++othCnt; othLv += f.level; }
            }
            if (othCnt == 0 || othLv == 0) continue;
            if ((long long)myCnt * denom < othCnt && (long long)myLv * denom < othLv) {
                if (!useToolId(13)) return false;
                if (m_phase != Phase::PickTarget || m_pickTool != 13) {
                    cancelPick();
                    return false;
                }
                if (!pickAt(2001, tx, ty)) {
                    cancelPick();
                    return false;
                }
                return true;
            }
        }
        return false;
    }
    default:
        return false;
    }
}

bool Game::aiTryUseTool() {
    PlayerState &p = m_players[(size_t)m_current];
    int list[13];
    int n = 0;
    for (int id = 1; id <= 13; ++id) {
        if (id == 10) continue; // 原版 AI 永远不用時光機
        if (p.tools[id] > 0) list[n++] = id;
    }
    if (n == 0) return false;
    int start = n > 4 ? (nextRandom() % n) : 0;
    const int tries = std::min(n, 4);
    for (int k = 0; k < tries; ++k) {
        int id = list[(start + k) % n];
        if (!aiToolGate(id)) continue;
        if (aiUseToolOnce(id)) {
            pushAiAnnounce(2, id); // M1.11：电脑用道具宣告（09 §7.3，主程序显示 1500ms）
            return true;
        }
    }
    return false;
}

void Game::aiPreRoll() {
    if (m_players.empty() || m_gameOver || m_phase != Phase::Idle) return;
    PlayerState &p = m_players[(size_t)m_current];
    if (!p.ai || !p.active) return;
    // 02 §11：电脑每回合开始时执行交易公布栏行为（挂牌 / 改价 / 购买）。
    aiTradeTick();
    if (p.hotelDays > 0 || p.hospitalDays > 0 || p.prisonDays > 0 || p.transitDays > 0) return;
    if (p.sleepDays != 0 || p.sleepwalkDays != 0) return;
    // 05 §10.1.1：掷骰前 rand()&1，奇 = 用卡，偶 = 用道具（AI 每回合最多一次）
    if ((nextRandom() & 1) != 0) {
        if (p.aiUseCard) aiTryUseCard();
    } else {
        if (p.aiUseTool) aiTryUseTool();
    }
}

// 05-tools-and-shop.md §10.2 AI 购物（电脑进商店不生成货架、不用随机数）
void Game::aiShop() {
    if (m_players.empty()) return;
    PlayerState &p = m_players[(size_t)m_current];
    const int A = p.aiTemper;
    static const int kCardF7[31] = {0, 2, 2, 1, 0, 0, 0, 0, 1, 0, 2, 2, 1, 2, 0, 2, 1, 2, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1, 0, 0};
    static const int kToolF7[14] = {0, 0, 1, 1, 1, 0, 0, 2, 0, 1, 2, 1, 2, 2};
    auto cardF7 = [&](int id) { return (id >= 1 && id <= 30) ? kCardF7[id] : 0; };
    auto toolF7 = [&](int id) { return (id >= 1 && id <= 13) ? kToolF7[id] : 0; };
    auto sellCard = [&](int slot) {
        int id = p.cards[slot];
        if (id < 1 || id > 30) return false;
        int gain = (int)std::floor(0.9 * (double)cardPrice(id));
        consumeCard(m_current, id);
        p.points += gain;
        return true;
    };
    auto sellTool = [&](int id) {
        if (id < 1 || id > 13 || p.tools[id] <= 0) return false;
        int gain = (int)std::floor(0.9 * (double)toolPrice(id));
        consumeTool(m_current, id, true);
        p.points += gain;
        return true;
    };
    // 1) 卖卡：按手牌槽位下标查 card_table[槽位].f7（原版缺陷）。槽 0 的 f7=2，
    //    所以 A=0 的电脑会把全部手牌按 90% 卖光；A=1/2 不卖。
    if (A == 0) {
        for (int s = 0; s < 15; ++s) {
            if (p.cards[s] == 0) continue;
            (void)sellCard(s);
        }
    }
    // 2) 卖道具：A=0 时卖光 f7=2 的道具（飛彈、時光機、工程車、核子飛彈）
    if (A == 0) {
        for (int id = 1; id <= 13; ++id) {
            if (toolF7(id) != 2) continue;
            while (p.tools[id] > 0) {
                if (!sellTool(id)) break;
            }
        }
    }
    // 3) P < 100：卖最便宜的一张卡（并列取第一张）；每种道具只留 1 个，多余卖掉；
    //    骑機車时卖掉库存全部機車、开汽車时卖掉全部汽車。
    if (p.points < 100) {
        int bestSlot = -1, bestPrice = 0;
        for (int s = 0; s < 15; ++s) {
            int id = p.cards[s];
            if (id < 1 || id > 30) continue;
            int pr = cardPrice(id);
            if (bestSlot < 0 || pr < bestPrice) { bestSlot = s; bestPrice = pr; }
        }
        if (bestSlot >= 0) (void)sellCard(bestSlot);
        for (int id = 1; id <= 13; ++id) {
            while (p.tools[id] > 1) {
                if (!sellTool(id)) break;
            }
        }
        if (p.vehicle == 1) {
            while (p.tools[5] > 0) {
                if (!sellTool(5)) break;
            }
        }
        if (p.vehicle == 2) {
            while (p.tools[6] > 0) {
                if (!sellTool(6)) break;
            }
        }
    }
    // 4) 预算
    if (p.points <= 0) return;
    long long Bc = p.points / 2;
    long long Bt = p.points - Bc;
    // 5) 买卡：价 ≤ Bc 且不厌恶（f7-A != 2）；按价格降序；每种最多一张（重制改动）
    struct Cand { int id; int price; };
    std::vector<Cand> cands;
    for (int id = 1; id <= 30; ++id) {
        if (m_cardPool[id] <= 0) continue;
        int pr = cardPrice(id);
        if (pr > Bc) continue;
        if (cardF7(id) - A == 2) continue;
        cands.push_back(Cand{id, pr});
    }
    std::stable_sort(cands.begin(), cands.end(), [](const Cand &a, const Cand &b) { return a.price > b.price; });
    for (const Cand &c : cands) {
        if (cardCount(m_current) >= 15) break;
        if (m_cardPool[c.id] <= 0) continue;
        if (c.price > Bc) continue;
        if (m_cardPool[c.id] <= 0) continue;
        receiveCard(m_current, c.id);
        Bc -= c.price;
        p.points -= c.price;
    }
    // 6) 买车：未骑機車/库存无機車、80 < Bt、供应池有機車 → 买機車；汽車同理（150 < Bt）
    if (p.vehicle != 1 && p.tools[5] == 0 && Bt > 80 && m_toolPool[5] > 0) {
        if (receiveTool(m_current, 5)) {
            Bt -= 80;
            p.points -= 80;
        }
    }
    if (p.vehicle != 2 && p.tools[6] == 0 && Bt > 150 && m_toolPool[6] > 0) {
        if (receiveTool(m_current, 6)) {
            Bt -= 150;
            p.points -= 150;
        }
    }
    // 7) 其余道具固定顺序 8,2,7,1,4,3，每种最多 1 个
    static const int kOrder[6] = {8, 2, 7, 1, 4, 3};
    for (int id : kOrder) {
        if (p.tools[id] >= 9) continue;
        if (toolF7(id) - A == 2) continue;
        int pr = toolPrice(id);
        if (pr > Bt) continue;
        if (m_toolPool[id] == 0) continue;
        if (!receiveTool(m_current, id)) continue;
        Bt -= pr;
        p.points -= pr;
    }
}

// ===================== 交易公布栏（M0.34，02 §11） =====================

int Game::tradeMarketPrice(int pi, int slot) const {
    if (pi < 0 || pi >= 4 || slot < 0 || slot >= 7) return 0;
    const TradeSlot &t = m_trade[pi][slot];
    long long v = 0;
    switch (t.kind) {
    case 1:
        if (t.item < 0 || t.item >= (int)m_stocks.size()) return 0;
        v = (long long)t.shares * m_stocks[(size_t)t.item].price; // 向零截断（正数即 floor）
        break;
    case 2:
        if (t.item > 2000 && t.item < 4000) {
            int li = t.item - 2000;
            if (li < 1 || li >= (int)m_lands.size()) return 0;
            const Land &L = m_lands[(size_t)li];
            v = (long long)((int)L.price + (int)t.level * (int)L.buildCost) * m_priceIndex;
        } else if (t.item > 4000 && t.item < 6000) {
            int fi = t.item - 4000;
            if (fi < 1 || fi >= (int)m_facilities.size()) return 0;
            const Facility &F = m_facilities[(size_t)fi];
            v = (long long)((int)F.landPrice + (int)t.level * (int)F.fee[0]) * m_priceIndex;
        } else {
            return 0;
        }
        break;
    case 3:
        v = (long long)toolPrice(t.item) * 100LL * m_priceIndex;
        break;
    case 4:
        v = (long long)cardPrice(t.item) * 100LL * m_priceIndex;
        break;
    default:
        return 0;
    }
    if (v < 0) v = 0;
    if (v > 0x7fffffffLL) v = 0x7fffffffLL;
    return (int)v;
}

int Game::tradeAdd(int pi, int kind, int item, int price, int shares) {
    if (pi < 0 || pi >= 4 || pi >= (int)m_players.size()) return -1;
    if (kind < 1 || kind > 4 || price <= 0) return -1;
    if (kind == 1) {
        if (item < 0 || item >= (int)m_stocks.size() || shares <= 0) return -1;
        if (m_playerStocks[pi][item].shares < shares) return -1;
    } else if (kind == 2) {
        if (!((item > 2000 && item < 4000) || (item > 4000 && item < 6000))) return -1;
        if (item > 2000 && item < 4000) {
            int li = item - 2000;
            if (li < 1 || li >= (int)m_lands.size() || m_lands[(size_t)li].owner != pi + 1) return -1;
        } else {
            int fi = item - 4000;
            if (fi < 1 || fi >= (int)m_facilities.size() || m_facilities[(size_t)fi].owner != pi + 1) return -1;
        }
    } else if (kind == 3) {
        if (item < 1 || item > 13 || m_players[(size_t)pi].tools[item] <= 0) return -1;
    } else if (kind == 4) {
        if (item < 1 || item > 30 || !hasCard(pi, item)) return -1;
    }
    // 原版 fcn_004246c5：优先复用最早的同类同物挂牌位，否则取第一个空位。
    int dst = -1;
    for (int s = 0; s < 7; ++s) {
        const TradeSlot &t = m_trade[pi][s];
        if (t.kind == 0) {
            if (dst < 0) dst = s;
        } else if (t.kind == kind && t.item == item) {
            dst = s;
            break;
        }
    }
    if (dst < 0) return -1;
    TradeSlot &t = m_trade[pi][dst];
    t = TradeSlot();
    t.kind = kind;
    t.item = item;
    t.price = price;
    t.shares = (kind == 1) ? shares : 0;
    if (kind == 2) {
        if (item > 2000 && item < 4000) {
            const Land &L = m_lands[(size_t)(item - 2000)];
            t.chain = (int32_t)L.isChain;
            t.level = (int32_t)L.level;
        } else {
            const Facility &F = m_facilities[(size_t)(item - 4000)];
            t.chain = 0;
            t.level = (int32_t)F.level;
        }
    }
    return dst;
}

void Game::tradeRemove(int pi, int slot) {
    if (pi < 0 || pi >= 4 || slot < 0 || slot >= 7) return;
    m_trade[pi][slot] = TradeSlot();
}

void Game::tradeRefreshBoard() {
    for (int p = 0; p < 4; ++p) {
        for (int s = 0; s < 7; ++s) {
            TradeSlot &t = m_trade[p][s];
            if (t.kind == 0) continue;
            bool ok = true;
            if (p >= (int)m_players.size() || !m_players[(size_t)p].active) ok = false;
            else {
                switch (t.kind) {
                case 1:
                    ok = t.item >= 0 && t.item < (int)m_stocks.size() && t.shares > 0 &&
                         m_playerStocks[p][t.item].shares >= t.shares;
                    break;
                case 2:
                    if (t.item > 2000 && t.item < 4000) {
                        int li = t.item - 2000;
                        ok = li >= 1 && li < (int)m_lands.size() &&
                             m_lands[(size_t)li].owner == p + 1 &&
                             (int32_t)m_lands[(size_t)li].isChain == t.chain &&
                             (int32_t)m_lands[(size_t)li].level == t.level;
                    } else if (t.item > 4000 && t.item < 6000) {
                        int fi = t.item - 4000;
                        ok = fi >= 1 && fi < (int)m_facilities.size() &&
                             m_facilities[(size_t)fi].owner == p + 1 &&
                             (int32_t)m_facilities[(size_t)fi].level == t.level;
                    } else ok = false;
                    break;
                case 3:
                    ok = t.item >= 1 && t.item <= 13 && m_players[(size_t)p].tools[t.item] > 0;
                    break;
                case 4:
                    ok = t.item >= 1 && t.item <= 30 && hasCard(p, t.item);
                    break;
                default: ok = false;
                }
            }
            if (!ok) t = TradeSlot();
        }
    }
}

int Game::tradeBuy(int buyer, int seller, int slot) {
    if (buyer < 0 || buyer >= (int)m_players.size() || seller < 0 || seller >= (int)m_players.size()) return 4;
    if (slot < 0 || slot >= 7 || buyer == seller) return 4;
    TradeSlot &t = m_trade[seller][slot];
    if (t.kind == 0) return 4;
    PlayerState &B = m_players[(size_t)buyer];
    PlayerState &S = m_players[(size_t)seller];
    if (!B.active || B.bankrupt || !S.active) return 4;
    if (t.price <= 0) return 4;
    if (B.cash < t.price) {
        if (!B.ai) pushPassiveAnnounce(0, "\u60A8\u7684\u73FE\u91D1\u4E0D\u8DB3\uFF01", 1500, 0, 1);
        return 1;
    }
    if (t.kind == 1) {
        if (t.item < 0 || t.item >= (int)m_stocks.size() || t.shares <= 0) return 4;
        PlayerStock &ps = m_playerStocks[seller][t.item];
        PlayerStock &pb = m_playerStocks[buyer][t.item];
        if (ps.shares < t.shares) return 4;
        const int newShares = pb.shares + t.shares;
        const double oldCost = (double)pb.shares * pb.avgCost;
        pb.avgCost = newShares > 0 ? (oldCost + (double)t.price) / newShares : 0.0;
        pb.shares = newShares;
        ps.shares -= t.shares;
        if (ps.shares <= 0) { ps.shares = 0; ps.avgCost = 0.0; }
        int ci = m_stocks[(size_t)t.item].companyId;
        uint8_t before = (ci > 0 && ci < (int)m_commercials.size()) ? m_commercials[(size_t)ci].controller : 0;
        updateCommercialOwner(t.item);
        if (ci > 0 && ci < (int)m_commercials.size() &&
            m_commercials[(size_t)ci].controller != before &&
            m_commercials[(size_t)ci].controller == buyer + 1 && !B.ai)
            pushPassiveAnnounce(0, "\u606D\u559C\u60A8\u7372\u5F97\u7D93\u71DF\u6B0A\uFF01", 1500, 0, 1);
    } else if (t.kind == 2) {
        if (t.item > 2000 && t.item < 4000) {
            int li = t.item - 2000;
            if (li < 1 || li >= (int)m_lands.size()) return 4;
            Land &L = m_lands[(size_t)li];
            if (L.owner != seller + 1 || (int32_t)L.isChain != t.chain || (int32_t)L.level != t.level) return 4;
            L.owner = (uint8_t)(buyer + 1);
        } else if (t.item > 4000 && t.item < 6000) {
            int fi = t.item - 4000;
            if (fi < 1 || fi >= (int)m_facilities.size()) return 4;
            Facility &F = m_facilities[(size_t)fi];
            if (F.owner != seller + 1 || (int32_t)F.level != t.level) return 4;
            F.owner = (uint8_t)(buyer + 1);
        } else {
            return 4;
        }
    } else if (t.kind == 3) {
        if (t.item < 1 || t.item > 13) return 4;
        if (B.tools[t.item] >= 9) {
            if (!B.ai) pushPassiveAnnounce(0, "\u9053\u5177\u6B04\u5DF2\u6EFF\n\n\u7121\u6CD5\u8CFC\u8CB7\uFF01", 1500, 0, 1);
            return 2;
        }
        if (S.tools[t.item] <= 0) return 4;
        --S.tools[t.item];
        ++B.tools[t.item];
    } else if (t.kind == 4) {
        if (t.item < 1 || t.item > 30) return 4;
        if (cardCount(buyer) >= 15) {
            if (!B.ai) pushPassiveAnnounce(0, "\u5361\u7247\u6B04\u5DF2\u6EFF\n\n\u7121\u6CD5\u8CFC\u8CB7\uFF01", 1500, 0, 1);
            return 3;
        }
        int fromSlot = -1, toSlot = -1;
        for (int s = 0; s < 15; ++s) {
            if (fromSlot < 0 && S.cards[s] == t.item) fromSlot = s;
            if (toSlot < 0 && B.cards[s] == 0) toSlot = s;
        }
        if (fromSlot < 0 || toSlot < 0) return 4;
        S.cards[fromSlot] = 0;
        B.cards[toSlot] = t.item;
    } else {
        return 4;
    }
    // 原版 fcn_004255da：现金支付给卖家（进存款）。
    transfer(buyer, seller, t.price, 0);
    t = TradeSlot();
    return 0;
}

void Game::aiTradeTick() {
    if (m_players.empty() || m_current < 0 || m_current >= (int)m_players.size()) return;
    PlayerState &p = m_players[(size_t)m_current];
    if (!p.ai || !p.active) return;
    const int n = (int)m_players.size();
    // 1) 挂牌：rand()%15==0（02 §11.4）。
    if ((nextRandom() % 15) == 0) {
        int kind = 0, item = 0;
        if (cardCount(m_current) > 12) {
            int dups[15];
            int nd = 0;
            for (int i = 0; i < 15; ++i) {
                int id = p.cards[i];
                if (id < 1 || id > 30) continue;
                int cnt = 0;
                for (int j = 0; j < 15; ++j)
                    if (p.cards[j] == id) ++cnt;
                if (cnt >= 2) dups[nd++] = id;
            }
            if (nd > 0) {
                kind = 4;
                item = dups[nextRandom() % nd];
            }
        }
        if (kind == 0) {
            // 05 §10.1 工具分类 f7 表
            static const int kToolF7[14] = {0, 0, 1, 1, 1, 0, 0, 2, 0, 1, 2, 1, 2, 2};
            int cand[13];
            int nc = 0;
            for (int t = 1; t <= 13; ++t) {
                int c = p.tools[t];
                if (c <= 0) continue;
                if (c >= 3 || (c > 0 && (kToolF7[t] - p.aiTemper) == 2)) cand[nc++] = t;
            }
            if (nc > 0) {
                kind = 3;
                item = cand[nextRandom() % nc];
            }
        }
        if (kind == 3 || kind == 4) {
            int points = (kind == 3) ? toolPrice(item) : cardPrice(item);
            tradeAdd(m_current, kind, item, points * 100 * m_priceIndex);
        }
    }
    // 2) 刷新自己道具/卡片挂牌价为当前市价：rand()%3==0。
    if ((nextRandom() % 3) == 0) {
        for (int s = 0; s < 7; ++s) {
            TradeSlot &t = m_trade[m_current][s];
            if (t.kind != 3 && t.kind != 4) continue;
            int points = (t.kind == 3) ? toolPrice(t.item) : cardPrice(t.item);
            t.price = points * 100 * m_priceIndex;
        }
    }
    // 3) 购买其他玩家挂牌：rand()%4==0。
    if ((nextRandom() % 4) == 0) {
        bool bought = false;
        for (int seller = 0; seller < n && !bought; ++seller) {
            if (seller == m_current) continue;
            if (!m_players[(size_t)seller].active) continue;
            for (int s = 0; s < 7 && !bought; ++s) {
                const TradeSlot &t = m_trade[seller][s];
                if (t.kind == 1) {
                    if (t.shares <= 0 || t.item < 0 || t.item >= (int)m_stocks.size()) continue;
                    int unit = (int)((double)t.price / (double)t.shares);
                    if (unit < m_stocks[(size_t)t.item].price) {
                        if (tradeBuy(m_current, seller, s) == 0) bought = true;
                    }
                } else if (t.kind == 2) {
                    int market = tradeMarketPrice(seller, s);
                    long long lhs = 3LL * market;
                    long long rhs = 2LL * t.price;
                    if (lhs > t.price && rhs < p.cash) {
                        if (tradeBuy(m_current, seller, s) == 0) bought = true;
                    }
                }
            }
        }
    }
}

bool Game::saveToFile(const std::string &path) const {
    std::vector<uint8_t> data = serializeState();
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write((const char *)data.data(), (std::streamsize)data.size());
    return f.good();
}

bool Game::loadFromFile(const std::string &path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    if (data.empty()) return false;
    const bool ok = deserializeState(data);
    if (ok) m_origTemplate.clear();
    return ok;
}

bool Game::takeAutoSaveFlag() {
    bool f = m_autoSaveFlag;
    m_autoSaveFlag = false;
    return f;
}

// ---- M1.40：原版 SAVE*.DAT 只读导入 ----
static uint32_t origRdU32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static int32_t origRdI32(const uint8_t *p) { return (int32_t)origRdU32(p); }
static uint16_t origRdU16(const uint8_t *p) { return (uint16_t)(p[0] | ((uint16_t)p[1] << 8)); }
static float origRdF32(const uint8_t *p) {
    float v = 0.0f;
    std::memcpy(&v, p, 4);
    return v;
}
// M1.41：原版存档写出助手。
static void origWrU32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
    p[2] = (uint8_t)((v >> 16) & 0xff);
    p[3] = (uint8_t)((v >> 24) & 0xff);
}
static void origWrI32(uint8_t *p, int32_t v) { origWrU32(p, (uint32_t)v); }
static void origWrU16(uint8_t *p, uint16_t v) {
    p[0] = (uint8_t)(v & 0xff);
    p[1] = (uint8_t)((v >> 8) & 0xff);
}
static void origWrF32(uint8_t *p, float v) { std::memcpy(p, &v, 4); }
static uint8_t origClampU8(int v) { return (uint8_t)std::clamp(v, 0, 255); }

bool Game::loadOriginalSave(const std::string &path) {
    std::vector<uint8_t> b;
    if (!origReadWholeFile(path, b)) return false;
    const size_t len = b.size();
    if (len < 0x274b) return false;
    if (origRdU32(b.data()) != 0x26u) return false;
    const uint32_t date = origRdU32(b.data() + 4);
    const int day = (int)(date & 0xff), month = (int)((date >> 8) & 0xff), year = (int)((date >> 16) & 0xffff);
    const int mapIdx = origRdU16(b.data() + 0x08);
    const int stage = origRdU16(b.data() + 0x0a);
    const int numPlayers = (int)origRdU32(b.data() + 0x0c);
    if (mapIdx < 0 || mapIdx > 3 || stage < 0 || stage > 1) return false;
    if (numPlayers < 1 || numPlayers > 4) return false;
    const int gmap = stage * 4 + mapIdx;
    const uint32_t mapSize = origRdU32(b.data() + 0x2747);
    if (mapSize == 0 || mapSize > 256u * 1024u || 0x274bu + mapSize > (size_t)len) return false;
    if (0x274bu + mapSize + (size_t)numPlayers * (0x2718u + mapSize) > (size_t)len) return false;
    if (!m_map) return false;
    if (m_mapIndex != gmap) return false;
    MapData sm;
    if (!sm.parse(b.data() + 0x274b, mapSize)) return false;
    if (sm.nodes.size() != m_map->nodes.size() || sm.lands.size() != m_map->lands.size() ||
        sm.facilities.size() != m_map->facilities.size() || sm.commercials.size() != m_map->commercials.size())
        return false;

    // 地图工作副本 + 股票基础表。
    m_lands = sm.lands;
    m_facilities = sm.facilities;
    m_commercials = sm.commercials;
    const unsigned savedRng = m_rng;
    m_stockGroup = gmap;
    initStocks(gmap);
    m_rng = savedRng;
    m_lands = sm.lands;
    m_facilities = sm.facilities;
    m_commercials = sm.commercials;

    // 玩家（0x10 + i*0x68）。
    m_players.assign((size_t)numPlayers, PlayerState());
    m_humanCount = (int)origRdU32(b.data() + 0x01b0);
    if (m_humanCount < 0 || m_humanCount > 4) m_humanCount = 0;
    struct OrigGodRef { int godObj = 0, bombObj = 0; };
    // M1.47：主存档与快照区共用的解析（玩家 0x68 / 对象表 / 股票动态字段 / 交易栏条目）。
    auto parsePlayer = [](const uint8_t *p, PlayerState &ps, OrigGodRef &rf) {
        ps.character = std::clamp((int)p[0x13], 0, 11);
        ps.aiTemper = std::clamp((int)p[0x17], 0, 2);
        ps.aiUseCard = (p[0x16] & 1) != 0;
        ps.aiUseTool = (p[0x16] & 2) != 0;
        ps.aiCashPct = std::clamp((int)p[0x19], 0, 100);
        ps.aiStockPct = std::clamp((int)p[0x1a], 0, 100);
        ps.x = (double)origRdU16(p + 0x08);
        ps.y = (double)origRdU16(p + 0x0a);
        ps.node = (int)origRdU16(p + 0x0c);
        ps.lastNode = (int)origRdU16(p + 0x0e);
        ps.dir = std::clamp((int)p[0x10], 0, 7);
        ps.vehicle = (int)(p[0x11] & 3);
        ps.engTurns = (int)((p[0x11] >> 2) & 0x3f);
        ps.origDice = std::clamp((int)p[0x12], 1, ps.vehicle == 1 ? 2 : (ps.vehicle == 2 ? 3 : 1));
        ps.spriteSlot = ps.vehicle * 3;
        ps.cash = origRdI32(p + 0x1c);
        ps.deposit = origRdI32(p + 0x20);
        ps.loan = origRdI32(p + 0x24);
        ps.specialFinance = origRdI32(p + 0x28);
        ps.loanDue = origRdI32(p + 0x2c);
        ps.points = (int)origRdU16(p + 0x30);
        ps.hotelDays = (int)p[0x32];
        ps.transitDays = (int)p[0x33];
        ps.prisonDays = (int)p[0x34];
        ps.hospitalDays = (int)p[0x35];
        ps.sleepDays = (int)p[0x36];
        ps.sleepwalkDays = (int)p[0x37];
        ps.stopDays = (int)p[0x38];
        ps.turtleDays = (int)p[0x39];
        ps.bankRejectDays = (int)p[0x3b];
        ps.bankStopDays = (int)p[0x3c];
        ps.allyDays = (int)p[0x3d];
        ps.insuranceDays = (int)p[0x3e];
        rf.godObj = (int)p[0x3f];
        rf.bombObj = (int)p[0x40];
        ps.ally = (int)p[0x41];
        ps.monthBadDays = (int)p[0x42];
        for (int k = 0; k < 4; ++k) ps.hostility[k] = origRdI32(p + 0x4c + 4 * k);
        ps.monthLoss = origRdI32(p + 0x5c);
        ps.monthGain = origRdI32(p + 0x60);
        const int ctrl = (int)p[0x15];
        const int kind = ctrl & 3;
        const int aux0 = (int)p[0x64];
        const bool autopilot = (ctrl & 4) != 0;
        // M1.43：原版 control=0 且 aux0≠0 是「尚未首次落地」（首次落地时 control 取 aux0），
        // 只有 control=0 且 aux0=0 才是破产/空位。
        ps.bankrupt = (kind == 0) && aux0 == 0;
        ps.active = !ps.bankrupt;
        ps.autopilot = autopilot && kind != 2;
        ps.ai = (kind == 2) || autopilot || (kind == 0 && aux0 == 2);
    };
    auto parseTrade = [](const uint8_t *q, TradeSlot &t) {
        t.kind = (int)origRdU16(q + 0);
        t.item = (int)origRdU16(q + 2);
        t.price = origRdI32(q + 4);
        t.shares = (int)origRdU16(q + 8);
        t.chain = (int)q[0x0a];
        t.level = (int)q[0x0b];
        t.ageDays = 0;
        if (t.kind == 0) t.item = 0;
    };
    auto parseStocks = [](const uint8_t *tbl, std::vector<Stock> &stocks) {
        for (int sl = 0; sl < 12 && sl < (int)stocks.size(); ++sl) {
            const uint8_t *q = tbl + (size_t)sl * 0x24;
            Stock &s = stocks[(size_t)sl];
            s.companyId = (int)origRdU16(q + 4);
            s.suspendDays = (int)q[6];
            s.forced = (int)q[7];
            s.floatPool = (int)origRdU16(q + 8);
            s.turnQuota = (int)origRdU16(q + 10);
            s.basePrice = origRdF32(q + 12);
            s.prevClose = origRdF32(q + 16);
            s.price = origRdF32(q + 20);
            s.volatility = origRdF32(q + 24);
            s.momentum = origRdF32(q + 28);
            s.lastImpulse = origRdF32(q + 32);
        }
    };
    auto parseObjects = [](const uint8_t *tbl, int np, const OrigGodRef *rf, std::vector<PlayerState> &players,
                           std::vector<MapObject> &out) {
        out.clear();
        for (int slot = 0; slot < 46; ++slot) {
            const uint8_t *q = tbl + (size_t)slot * 0x18;
            int type = (int)q[0];
            if (type == 0) continue;
            if (type > 18) continue;
            MapObject o;
            o.type = type;
            o.node = (int)origRdU16(q + 2);
            // M1.41 修正：对象记录 +1=朝向、+4=寿命/计时、+5=附着玩家号(1 基)（M1.40 误把 +4 当朝向、丢弃计时）
            o.dir = (int)q[1] & 7;
            o.host = -1;
            o.timer = (int)q[4];
            if (type >= 1 && type <= 15) {
                for (int pi = 0; pi < np; ++pi)
                    if (rf[pi].godObj == slot + 1) { o.host = pi; break; }
                if (o.host < 0 && q[5] > 0 && (int)q[5] - 1 < np) o.host = (int)q[5] - 1;
                if (o.host >= 0) {
                    PlayerState &ps = players[(size_t)o.host];
                    ps.godId = type;
                    if (o.timer <= 0) o.timer = (type == 15) ? 13 : 7;
                    ps.godDays = o.timer;
                }
            } else if (type == 18) {
                for (int pi = 0; pi < np; ++pi)
                    if (rf[pi].bombObj == slot + 1) { o.host = pi; break; }
                if (o.host < 0 && q[5] > 0 && (int)q[5] - 1 < np) o.host = (int)q[5] - 1;
                // 地上的炸弹（无主人）合法计时为 0；只有已附身的炸弹才补 38。
                if (o.host >= 0 && o.timer <= 0) o.timer = 38;
            }
            if (o.node > 0 || o.host >= 0) out.push_back(o);
        }
    };
    OrigGodRef refs[4];
    for (int i = 0; i < numPlayers; ++i) {
        const uint8_t *p = b.data() + 0x10 + (size_t)i * 0x68;
        PlayerState &ps = m_players[(size_t)i];
        parsePlayer(p, ps, refs[i]);
        for (int k = 0; k < 15; ++k) ps.cards[k] = (int)b[0x654 + (size_t)i * 15 + k];
        for (int id = 1; id <= 13; ++id) ps.tools[id] = (int)b[0x690 + (size_t)i * 15 + (size_t)(id - 1)];
    }
    // 卡片/道具全局库存。
    for (int id = 1; id <= 30; ++id) m_cardPool[id] = (int)b[0x6cc + (size_t)(id - 1)];
    for (int id = 1; id <= 8; ++id) m_toolPool[id] = (int)b[0x6ea + (size_t)(id - 1)];
    // 股价历史与游标。
    m_historyCursor = (int)origRdU32(b.data() + 0x6f2);
    std::memcpy(m_history, b.data() + 0x6f6, sizeof(m_history));
    // 玩家持股。
    for (int pl = 0; pl < 4; ++pl)
        for (int sl = 0; sl < 12; ++sl) {
            const uint8_t *q = b.data() + 0x21f6 + ((size_t)pl * 12 + (size_t)sl) * 8;
            m_playerStocks[pl][sl].shares = origRdI32(q);
            m_playerStocks[pl][sl].avgCost = origRdF32(q + 4);
        }
    // 12 支股票动态字段（0x2376，每支 0x24）。
    parseStocks(b.data() + 0x2376, m_stocks);
    // 交易公布栏（0x2526，4×7×12）。
    std::memset(m_trade, 0, sizeof(m_trade));
    for (int pl = 0; pl < 4; ++pl)
        for (int sl = 0; sl < 7; ++sl) {
            const uint8_t *q = b.data() + 0x2526 + ((size_t)pl * 7 + (size_t)sl) * 12;
            parseTrade(q, m_trade[pl][sl]);
        }
    // 地图对象（0x204，46×0x18）：号段→类型（1..15 神明含死神，16 路障 17 地雷 18 定時炸彈）。
    parseObjects(b.data() + 0x204, numPlayers, refs, m_players, m_objects);
    // 乐透。
    m_lotteryPool = origRdI32(b.data() + 0x26ba);
    for (int k = 0; k < 36; ++k) m_lotteryOwner[k] = (int)b[0x26be + (size_t)k];
    // 牌堆。
    m_newsPtr = origRdI32(b.data() + 0x26f2);
    m_fatePtr = origRdI32(b.data() + 0x26f6);
    m_newsDeck.assign(36, 0);
    for (int k = 0; k < 36; ++k) m_newsDeck[(size_t)k] = (int)b[0x26fa + (size_t)k];
    m_fateDeck.assign(37, 0);
    for (int k = 0; k < 37; ++k) m_fateDeck[(size_t)k] = (int)b[0x271e + (size_t)k];
    if (m_newsPtr < 0 || m_newsPtr > 143) m_newsPtr = 0;
    if (m_fatePtr < 0) m_fatePtr = 0;

    // 全局与日期。
    m_year = year;
    m_month = month;
    m_dayOfMonth = day;
    m_current = std::clamp(origRdI32(b.data() + 0x2676), 0, numPlayers - 1);
    m_traffic = origRdI32(b.data() + 0x267a);
    m_landDeadline = std::clamp(origRdI32(b.data() + 0x267e), 0, 5);
    m_maxDays = origRdI32(b.data() + 0x2682);
    m_targetAsset = (long long)origRdI32(b.data() + 0x2686);
    m_fund = origRdI32(b.data() + 0x268a);
    m_priceIndex = origRdI32(b.data() + 0x268e);
    m_dayCount = origRdI32(b.data() + 0x2692);
    m_day = m_dayCount + 1;
    m_monthCount = origRdI32(b.data() + 0x2696);
    m_marketClosedDays = origRdI32(b.data() + 0x269a);
    m_baseIndex = origRdI32(b.data() + 0x269e);
    m_marketIndex = origRdI32(b.data() + 0x26a2);
    m_viewRot = std::clamp((int)origRdU32(b.data() + 0x2743), 0, 7);
    m_stage = stage;
    m_stockGroup = gmap;
    m_mapIndex = gmap;
    for (int m = 0; m < 4; ++m) m_mapCleared[m] = b[0x26aa + (size_t)m] ? 1 : 0; // M1.45 原版通关标记
    if (m_humanCount <= 0) {
        m_humanCount = 0;
        for (const auto &p : m_players)
            if (!p.ai) ++m_humanCount;
    }
    m_diceCount = m_players.empty() ? 1
        : std::clamp(m_players[(size_t)m_current].origDice, 1, vehicleDiceMax(m_players[(size_t)m_current]));
    // M1.47：原版快照区（起于 0x274b+M，每玩家 0x2718+M 字节：0x2718 状态 + M 地图副本；07 §5.5）。
    m_snapshots.assign((size_t)numPlayers, Snapshot());
    {
        const size_t snapBase = 0x274bu + (size_t)mapSize;
        const size_t snapSize = 0x2718u + (size_t)mapSize;
        for (int i = 0; i < numPlayers; ++i) {
            const uint8_t *sp = b.data() + snapBase + (size_t)i * snapSize;
            if (origRdU32(sp) == 0) continue;
            Snapshot &sn = m_snapshots[(size_t)i];
            sn.valid = true;
            sn.original = true;
            const uint32_t sdate = origRdU32(sp + 4);
            sn.dayOfMonth = (int)(sdate & 0xff);
            sn.month = (int)((sdate >> 8) & 0xff);
            sn.year = (int)((sdate >> 16) & 0xffff);
            sn.players.assign((size_t)numPlayers, PlayerState());
            OrigGodRef srefs[4];
            for (int j = 0; j < numPlayers; ++j) {
                const uint8_t *p = sp + 8 + (size_t)j * 0x68;
                PlayerState &ps = sn.players[(size_t)j];
                parsePlayer(p, ps, srefs[j]);
                for (int k = 0; k < 15; ++k) ps.cards[k] = (int)sp[0x648 + (size_t)j * 15 + (size_t)k];
                for (int id = 1; id <= 13; ++id) ps.tools[id] = (int)sp[0x684 + (size_t)j * 15 + (size_t)(id - 1)];
            }
            parseObjects(sp + 0x1f8, numPlayers, srefs, sn.players, sn.objects);
            for (int id = 1; id <= 30; ++id) sn.cardPool[id] = (int)sp[0x6c0 + (size_t)(id - 1)];
            for (int id = 1; id <= 8; ++id) sn.toolPool[id] = (int)sp[0x6de + (size_t)(id - 1)];
            sn.historyCursor = (int)origRdU32(sp + 0x6e8);
            std::memcpy(sn.history, sp + 0x6ec, sizeof(sn.history));
            for (int pl = 0; pl < 4; ++pl)
                for (int sl = 0; sl < 12; ++sl) {
                    const uint8_t *q = sp + 0x21ec + ((size_t)pl * 12 + (size_t)sl) * 8;
                    sn.playerStocks[pl][sl].shares = origRdI32(q);
                    sn.playerStocks[pl][sl].avgCost = origRdF32(q + 4);
                }
            sn.stocks = m_stocks;
            parseStocks(sp + 0x236c, sn.stocks);
            for (int pl = 0; pl < 4; ++pl)
                for (int sl = 0; sl < 7; ++sl)
                    parseTrade(sp + 0x251c + ((size_t)pl * 7 + (size_t)sl) * 12, sn.trade[pl][sl]);
            sn.priceIndex = origRdI32(sp + 0x266c);
            sn.dayCount = origRdI32(sp + 0x2670);
            sn.monthCount = origRdI32(sp + 0x2674);
            sn.marketClosedDays = origRdI32(sp + 0x2678);
            sn.baseIndex = origRdI32(sp + 0x267c);
            sn.marketIndex = origRdI32(sp + 0x2680);
            sn.day = sn.dayCount + 1;
            sn.lotteryPool = origRdI32(sp + 0x2688);
            for (int k = 0; k < 36; ++k) sn.lotteryOwner[k] = (int)sp[0x268c + (size_t)k];
            sn.newsPtr = origRdI32(sp + 0x26c0);
            sn.fatePtr = origRdI32(sp + 0x26c4);
            sn.newsDeck.assign(36, 0);
            for (int k = 0; k < 36; ++k) sn.newsDeck[(size_t)k] = (int)sp[0x26c8 + (size_t)k];
            sn.fateDeck.assign(37, 0);
            for (int k = 0; k < 37; ++k) sn.fateDeck[(size_t)k] = (int)sp[0x26ec + (size_t)k];
            if (sn.newsPtr < 0 || sn.newsPtr > 143) sn.newsPtr = 0;
            if (sn.fatePtr < 0) sn.fatePtr = 0;
            // 原版快照不含 fund/current/rng：仅作占位，还原时按 original 标记跳过。
            sn.fund = m_fund;
            sn.current = m_current;
            sn.rng = m_rng;
            MapData sm2;
            if (!sm2.parse(sp + 0x2718, mapSize) ||
                sm2.nodes.size() != m_map->nodes.size() || sm2.lands.size() != m_map->lands.size() ||
                sm2.facilities.size() != m_map->facilities.size() || sm2.commercials.size() != m_map->commercials.size()) {
                m_snapshots[(size_t)i] = Snapshot();
                continue;
            }
            sn.lands = sm2.lands;
            sn.facilities = sm2.facilities;
            sn.commercials = sm2.commercials;
        }
    }
    // 清理临时状态（不覆盖玩家/地图/股票等规则状态）。
    m_phase = Phase::Idle;
    m_phaseLeft = 0;
    m_steps = 0;
    m_diceTotal = 0;
    m_turnStarted = false;
    m_monthChanged = false;
    m_gameOver = false;
    m_winner = -1;
    m_endCode = 0;
    m_failCode = -1;
    m_failPlayer = -1;
    m_askKind = AskKind::None;
    m_askIdx = 0;
    m_askText.clear();
    m_message.clear();
    m_msgLeft = 0;
    m_noticeQueue.clear();
    m_log.clear();
    m_cardPanel = false;
    m_toolPanel = false;
    m_shopOpen = false;
    m_shopCards.clear();
    m_shopCardSold.clear();
    m_shopTools.clear();
    m_shopToolSold.clear();
    m_pickCard = 0;
    m_pickTool = 0;
    m_pickStage = 0;
    m_pickSrc = 0;
    m_stockOpen = false;
    m_stockSelected = -1;
    m_stockInputMode = 0;
    m_stockDivOpen = false;
    m_lotteryPending = false;
    m_aucOpen = false;
    m_monthReport = MonthReport();
    m_lotteryDraw = LotteryDraw();
    m_bankruptPending = false;
    m_bankruptTimer = 0.0;
    m_bankruptPlayer = -1;
    m_bankruptAucQueue.clear();
    m_bankruptAucActive = false;
    m_autoSaveFlag = false;
    m_doorExit = false;
    m_miniPending = false;
    m_slotPending = false;
    m_wheelPending = false;
    m_reactionQueue.clear();
    m_custodyQueue.clear();
    m_landingGodApplied = false;
    m_fxAnimQueue.clear();
    m_fxFocusActive = false;
    m_godLeaveActive = false;
    m_godLeaveT = 0.0;
    m_newsFocusActive = false;
    m_newsFocusTimer = 0.0;
    m_landFlashActive = false;
    m_landFlashTimer = 0.0;
    m_flashLands.clear();
    m_tollPending = false;
    m_tollPayer = m_tollOwner = m_tollAlly = -1;
    m_tollAllyShare = 0;
    m_tollAmount = 0;
    m_pushActive = false;
    m_voiceQueue.clear();
    m_voicePending = -1;
    m_sfxEvents.clear();
    m_aiAnnounceEvents.clear();
    m_passiveAnnounceEvents.clear();
    m_godFxEvents.clear();
    m_godFxEffects.clear();
    m_fateDisplayEvents.clear();
    m_origTemplate = b; // M1.42：保留原版档案字节作为导出模板
    return true;
}

bool Game::playerUnplaced(int pi) const {
    if (pi < 0 || pi >= (int)m_players.size()) return false;
    const PlayerState &p = m_players[(size_t)pi];
    return p.active && !p.bankrupt && p.node == 0 && p.x == 0.0 && p.y == 0.0;
}

// M1.43：原版 fcn_0040829d + _rich4_find_random_unoccupied_node（rich4.asm:1017 / rich4_node_utils.asm:11）：
// 玩家尚未落地（x=y=0）时在首回合随机空降到空节点：
// - 候选节点 1..N：state & 0x80ffff00 == 0（无 Occupation / 非特殊格）且至少有一个相邻节点；
//   原版占用记在节点 state 的玩家位 0x100<<player 与对象槽位位，我们在引擎里按玩家/物件所在节点排除；
// - 随机取节点 → 随机取一个非 0 邻点作为 lastNode → dir = directionBetween(lastNode, node)；
// - x/y 取节点坐标（原版在这里起跳，落地后由 fcn_00418c55 写入坐标并 control=aux0）。
bool Game::placeUnplacedPlayer(int pi) {
    if (!m_map || !playerUnplaced(pi)) return false;
    PlayerState &p = m_players[(size_t)pi];
    std::vector<int> cand;
    const int nodeCount = (int)m_map->nodes.size();
    for (int i = 1; i < nodeCount; ++i) {
        const MapNode &n = m_map->nodes[(size_t)i];
        if ((n.state & 0x80ffff00u) != 0) continue;
        bool hasNeighbour = false;
        for (int j = 0; j < 4; ++j)
            if (n.adj[j] != 0) { hasNeighbour = true; break; }
        if (!hasNeighbour) continue;
        bool occupied = false;
        for (int k = 0; k < (int)m_players.size() && !occupied; ++k) {
            if (k == pi) continue;
            const PlayerState &q = m_players[(size_t)k];
            if (q.active && !q.bankrupt && q.node == i) occupied = true;
        }
        for (size_t k = 0; k < m_objects.size() && !occupied; ++k)
            if (m_objects[k].node == i) occupied = true;
        if (!occupied) cand.push_back(i);
    }
    if (cand.empty()) return false;
    const int node = cand[(size_t)(nextRandom() % (int)cand.size())];
    const MapNode &n = m_map->nodes[(size_t)node];
    int neighbours[4];
    int nc = 0;
    for (int j = 0; j < 4; ++j)
        if (n.adj[j] != 0) neighbours[nc++] = n.adj[j];
    const int last = nc > 0 ? neighbours[nextRandom() % nc] : 0;
    p.node = node;
    p.lastNode = last;
    p.x = n.x;
    p.y = n.y;
    if (last > 0) {
        const MapNode &ln = m_map->nodes[(size_t)last];
        p.dir = directionBetween(ln.x, ln.y, n.x, n.y);
    }
    p.spriteSlot = p.vehicle * 3;
    p.animFrame = 0;
    return true;
}

// M1.41：把当前局按原版 SAVE*.DAT 布局写出（07-characters-ai-savefile.md §5）。
// M1.42：从原版档案载入的局保留完整原始字节作为模板，导出时只覆盖动态字段，
// 未知字段/特殊角色表/对象动画浮点/名指针/快照区沿用模板；新局仍写默认值。
bool Game::saveOriginalFile(const std::string &path) const {
    if (!m_map || m_map->raw.size() < 40) return false;
    const MapData &map = *m_map;
    const int numPlayers = (int)m_players.size();
    if (numPlayers < 1 || numPlayers > 4) return false;
    const int gmap = (m_mapIndex >= 0 && m_mapIndex <= 7) ? m_mapIndex : (m_stockGroup & 7);
    const int mapIdx = gmap & 3;
    const int stage = (gmap >> 2) & 1;
    const uint32_t mapSize = (uint32_t)map.raw.size();
    const size_t snapSize = 0x2718u + mapSize;
    const size_t need = 0x274bu + (size_t)mapSize + (size_t)numPlayers * snapSize;
    std::vector<uint8_t> b(need, 0);
    const bool hasTmpl = m_origTemplate.size() == need && origRdU32(m_origTemplate.data()) == 0x26u &&
                         (int)origRdU32(m_origTemplate.data() + 0x0c) == numPlayers &&
                         (int)origRdU16(m_origTemplate.data() + 0x08) == mapIdx &&
                         (int)origRdU16(m_origTemplate.data() + 0x0a) == stage;
    if (hasTmpl) b = m_origTemplate;
    uint8_t *d = b.data();

    // ---- 头部 + 玩家 4×0x68 ----
    origWrU32(d + 0, 0x26u);
    origWrU32(d + 4, (uint32_t)((m_dayOfMonth & 0xff) | ((m_month & 0xff) << 8) | ((m_year & 0xffff) << 16)));
    origWrU16(d + 8, (uint16_t)mapIdx);
    origWrU16(d + 0xa, (uint16_t)stage);
    origWrU32(d + 0xc, (uint32_t)numPlayers);
    origWrU32(d + 0x1b0, (uint32_t)std::clamp(m_humanCount, 0, 4));
    static const uint8_t kSex[12] = {1, 1, 1, 0, 1, 0, 1, 0, 0, 0, 1, 0};
    static const uint8_t kLoanPct[12] = {60, 100, 0, 100, 50, 75, 100, 0, 0, 50, 30, 80};

    // M1.47：主存档与快照区共用的写回辅助（对象槽位分配 / 玩家 0x68 / 对象表 / 地图副本）。
    auto allocObjSlots = [](const std::vector<MapObject> &objs) {
        std::vector<int> slots(objs.size(), -1);
        bool used[46] = {false};
        for (int oi = 0; oi < (int)objs.size(); ++oi) {
            const MapObject &o = objs[(size_t)oi];
            int slot = -1;
            auto take = [&](int lo, int hi) {
                for (int s = lo; s <= hi; ++s)
                    if (!used[s]) { used[s] = true; return s; }
                return -1;
            };
            if (o.type >= 1 && o.type <= 14) {
                if (!used[o.type - 1]) { slot = o.type - 1; used[slot] = true; }
            } else if (o.type == 15) {
                slot = take(14, 15);
            } else if (o.type == 16) {
                slot = take(16, 25);
            } else if (o.type == 17) {
                slot = take(26, 35);
            } else if (o.type == 18) {
                slot = take(36, 45);
            }
            slots[(size_t)oi] = slot;
        }
        return slots;
    };
    auto writePlayerFields = [&](uint8_t *p, const PlayerState &ps, bool hasTmplP, uint8_t tmplAuxV) {
        const int ch = std::clamp(ps.character, 0, 11);
        origWrU32(p + 0x04, kCharacterColors[ch]);
        origWrU16(p + 0x08, (uint16_t)std::clamp<long>(std::lround(ps.x), 0, 65535));
        origWrU16(p + 0x0a, (uint16_t)std::clamp<long>(std::lround(ps.y), 0, 65535));
        origWrU16(p + 0x0c, (uint16_t)std::clamp(ps.node, 0, 65535));
        origWrU16(p + 0x0e, (uint16_t)std::clamp(ps.lastNode, 0, 65535));
        p[0x10] = (uint8_t)(ps.dir & 7);
        p[0x11] = (uint8_t)((ps.vehicle & 3) | ((std::clamp(ps.engTurns, 0, 63)) << 2));
        p[0x12] = (uint8_t)std::clamp(ps.origDice, 1, vehicleDiceMax(ps));
        p[0x13] = (uint8_t)ch;
        p[0x14] = kSex[ch];
        const bool bankrupt = ps.bankrupt || !ps.active;
        const bool unplaced = !bankrupt && ps.node == 0 && ps.x == 0.0 && ps.y == 0.0;
        uint8_t ctrl = 0;
        if (!bankrupt && !unplaced) ctrl = (ps.ai && !ps.autopilot) ? 2 : (uint8_t)(1 | (ps.autopilot ? 4 : 0));
        p[0x15] = ctrl;
        p[0x16] = (uint8_t)((ps.aiUseCard ? 1 : 0) | (ps.aiUseTool ? 2 : 0));
        p[0x17] = (uint8_t)std::clamp(ps.aiTemper, 0, 2);
        p[0x18] = kLoanPct[ch];
        p[0x19] = (uint8_t)std::clamp(ps.aiCashPct, 0, 100);
        p[0x1a] = (uint8_t)std::clamp(ps.aiStockPct, 0, 100);
        if (!hasTmplP) p[0x1b] = 0x0F; // savedDir：新局默认 15（模板存在时保留原版值）
        origWrI32(p + 0x1c, ps.cash);
        origWrI32(p + 0x20, ps.deposit);
        origWrI32(p + 0x24, ps.loan);
        origWrI32(p + 0x28, ps.specialFinance);
        origWrI32(p + 0x2c, ps.loanDue);
        origWrU16(p + 0x30, (uint16_t)std::clamp(ps.points, 0, 65535));
        p[0x32] = origClampU8(ps.hotelDays);
        p[0x33] = origClampU8(ps.transitDays);
        p[0x34] = origClampU8(ps.prisonDays);
        p[0x35] = origClampU8(ps.hospitalDays);
        p[0x36] = origClampU8(ps.sleepDays);
        p[0x37] = origClampU8(ps.sleepwalkDays);
        p[0x38] = origClampU8(ps.stopDays);
        p[0x39] = origClampU8(ps.turtleDays);
        p[0x3b] = origClampU8(ps.bankRejectDays);
        p[0x3c] = origClampU8(ps.bankStopDays);
        p[0x3d] = origClampU8(ps.allyDays);
        p[0x3e] = origClampU8(ps.insuranceDays);
        p[0x41] = origClampU8(ps.ally);
        p[0x42] = origClampU8(ps.monthBadDays);
        for (int k = 0; k < 4; ++k) origWrI32(p + 0x4c + 4 * k, ps.hostility[k]);
        origWrI32(p + 0x5c, ps.monthLoss);
        origWrI32(p + 0x60, ps.monthGain);
        // 模板存档里尚未首次落地的玩家：原版 ctrl=0 且 aux0≠0；导入时按出局处理，
        // 导出时保留原版 aux0，不把它改写成“已破产”的 0。
        const bool unstarted = hasTmplP && bankrupt && tmplAuxV != 0;
        p[0x64] = unplaced ? (uint8_t)(ps.ai ? 2 : 1)
                           : (unstarted ? tmplAuxV
                                        : (bankrupt ? 0 : (uint8_t)((ps.ai && !ps.autopilot) ? 2 : 1)));
        p[0x65] = ps.engTurns > 0 ? origClampU8(ps.origDice) : 0;
    };
    auto writeObjects = [&](uint8_t *ot, const std::vector<MapObject> &objs, const std::vector<int> &slots,
                            int np, std::vector<uint8_t> &godS, std::vector<uint8_t> &bombS, bool initTypes) {
        if (initTypes) {
            for (int s = 0; s < 46; ++s) {
                int t;
                if (s < 14) t = s + 1;
                else if (s < 16) t = 15;
                else if (s < 26) t = 16;
                else if (s < 36) t = 17;
                else t = 18;
                ot[(size_t)s * 0x18] = (uint8_t)t;
            }
        }
        for (int oi = 0; oi < (int)objs.size(); ++oi) {
            const int slot = slots[(size_t)oi];
            if (slot < 0) continue;
            const MapObject &o = objs[(size_t)oi];
            uint8_t *q = ot + (size_t)slot * 0x18;
            q[1] = (uint8_t)(o.dir & 7);
            origWrU16(q + 2, (uint16_t)std::clamp(o.node, 0, 65535));
            q[4] = origClampU8(o.timer);
            q[5] = (o.host >= 0 && o.host < np) ? (uint8_t)(o.host + 1) : 0;
            if (o.host >= 0 && o.host < np) {
                if (o.type >= 1 && o.type <= 15) godS[(size_t)o.host] = (uint8_t)(slot + 1);
                else if (o.type == 18) bombS[(size_t)o.host] = (uint8_t)(slot + 1);
            }
        }
    };
    auto writeMapCopy = [&](uint8_t *mp, const std::vector<Land> &lands, const std::vector<Facility> &facs,
                            const std::vector<Commercial> &coms, const std::vector<PlayerState> &pls,
                            const std::vector<MapObject> &objs, const std::vector<int> &slots) {
        auto mh = [&](int idx) { return origRdU32(mp + (size_t)idx * 4); };
        const uint32_t nodeCount = mh(0), nodeOff = mh(1), landCount = mh(2), landOff = mh(3);
        const uint32_t facCount = mh(4), facOff = mh(5), comCount = mh(6), comOff = mh(7);
        // 节点动态位：玩家占位 0x100<<i、对象槽号<<16。
        std::vector<uint32_t> dyn((size_t)nodeCount + 1, 0);
        for (int i = 0; i < (int)pls.size(); ++i) {
            const int n = pls[(size_t)i].node;
            const PlayerState &ps = pls[(size_t)i];
            if (ps.prisonDays == 0 && ps.hospitalDays == 0 &&
                n >= 1 && (uint32_t)n <= nodeCount)
                dyn[(size_t)n] |= (0x100u << i);
        }
        for (int oi = 0; oi < (int)objs.size(); ++oi) {
            const int slot = slots[(size_t)oi];
            if (slot < 0) continue;
            const MapObject &o = objs[(size_t)oi];
            if (o.host < 0 && o.node >= 1 && (uint32_t)o.node <= nodeCount)
                dyn[(size_t)o.node] |= (uint32_t)(slot + 1) << 16;
        }
        for (uint32_t i = 1; i <= nodeCount; ++i) {
            uint8_t *np = mp + nodeOff + (size_t)i * 40;
            // 保留低字节事件与 bit12–15 的 NPC 占位，仅重算玩家 bit8–11 与对象槽 bit16–23。
            uint32_t base = origRdU32(np + 36) & 0xFF00F0FFu;
            origWrU32(np + 36, base | dyn[(size_t)i]);
        }
        for (uint32_t i = 1; i <= landCount && i < lands.size(); ++i) {
            const Land &l = lands[(size_t)i];
            uint8_t *lp = mp + landOff + (size_t)i * 52;
            lp[0x17] = l.tmpState;
            lp[0x18] = l.isChain;
            lp[0x19] = l.owner;
            lp[0x1a] = l.level;
            lp[0x1b] = l.angle;
            origWrU16(lp + 0x1c, l.price);
            origWrU16(lp + 0x1e, l.buildCost);
            for (int k = 0; k < 6; ++k) origWrU16(lp + 0x20 + k * 2, l.toll[k]);
            origWrU32(lp + 0x2c, l.lastToll);
            origWrU32(lp + 0x30, l.expire);
        }
        for (uint32_t i = 1; i <= facCount && i < facs.size(); ++i) {
            const Facility &f = facs[(size_t)i];
            uint8_t *fp = mp + facOff + (size_t)i * 56;
            fp[0x18] = f.type;
            fp[0x19] = f.owner;
            fp[0x1a] = f.level;
            fp[0x1b] = f.angle;
            fp[0x1c] = f.tmpState;
            fp[0x1d] = f.researchItem;
            fp[0x1e] = f.researchTurns;
            origWrU16(fp + 0x22, f.landPrice);
            for (int k = 0; k < 6; ++k) origWrU16(fp + 0x24 + k * 2, f.fee[k]);
            origWrU32(fp + 0x30, f.lastFee);
            origWrU32(fp + 0x34, f.expire);
        }
        for (uint32_t i = 1; i <= comCount && i < coms.size(); ++i) {
            const Commercial &c = coms[(size_t)i];
            uint8_t *cp = mp + comOff + (size_t)i * 52;
            cp[0x18] = c.controller;
            cp[0x19] = c.stockSlot;
            cp[0x1a] = c.category;
            cp[0x1b] = c.angle;
            origWrU16(cp + 0x20, c.key);
            origWrU16(cp + 0x22, c.baseFee);
            origWrU32(cp + 0x24, c.raw24);
            origWrI32(cp + 0x28, c.raw28);
            origWrI32(cp + 0x2c, c.raw2c);
            origWrU32(cp + 0x30, c.raw30);
        }
    };

    // 对象槽位分配（按原版固定号段）。
    std::vector<int> slotOfObj = allocObjSlots(m_objects);

    std::vector<uint8_t> godSlot((size_t)numPlayers, 0), bombSlot((size_t)numPlayers, 0);
    std::vector<uint8_t> tmplAux((size_t)numPlayers, 0);
    if (hasTmpl)
        for (int i = 0; i < numPlayers; ++i)
            tmplAux[(size_t)i] = m_origTemplate[0x10 + (size_t)i * 0x68 + 0x64];
    for (int i = 0; i < numPlayers; ++i) {
        const PlayerState &ps = m_players[(size_t)i];
        uint8_t *p = d + 0x10 + (size_t)i * 0x68;
        writePlayerFields(p, ps, hasTmpl, hasTmpl ? tmplAux[(size_t)i] : 0);
        // 卡片/道具库存（玩家i 的手牌与道具）
        for (int k = 0; k < 15; ++k) d[0x654 + (size_t)i * 15 + (size_t)k] = origClampU8(ps.cards[k]);
        for (int id = 1; id <= 13; ++id) d[0x690 + (size_t)i * 15 + (size_t)(id - 1)] = origClampU8(ps.tools[id]);
    }
    // 卡片/道具全局库存。
    for (int id = 1; id <= 30; ++id) d[0x6cc + (size_t)(id - 1)] = origClampU8(m_cardPool[id]);
    for (int id = 1; id <= 8; ++id) d[0x6ea + (size_t)(id - 1)] = origClampU8(m_toolPool[id]);
    // 对象表（46 槽固定类型 + 当前占用）。
    writeObjects(d + 0x204, m_objects, slotOfObj, numPlayers, godSlot, bombSlot, !hasTmpl);
    for (int i = 0; i < numPlayers; ++i) {
        uint8_t *p = d + 0x10 + (size_t)i * 0x68;
        p[0x3f] = godSlot[(size_t)i];
        p[0x40] = bombSlot[(size_t)i];
    }
    // 股价历史与游标。
    origWrU32(d + 0x6f2, (uint32_t)m_historyCursor);
    std::memcpy(d + 0x6f6, m_history, sizeof(m_history));
    // 玩家持股。
    for (int pl = 0; pl < 4; ++pl)
        for (int sl = 0; sl < 12; ++sl) {
            uint8_t *q = d + 0x21f6 + ((size_t)pl * 12 + (size_t)sl) * 8;
            origWrI32(q, m_playerStocks[pl][sl].shares);
            origWrF32(q + 4, (float)m_playerStocks[pl][sl].avgCost);
        }
    // 12 支股票动态字段（0x2376，每支 0x24）。
    for (int sl = 0; sl < 12 && sl < (int)m_stocks.size(); ++sl) {
        const Stock &s = m_stocks[(size_t)sl];
        uint8_t *q = d + 0x2376 + (size_t)sl * 0x24;
        // M1.42：名字指针沿用模板（新局保持 0，读档重建）。
        origWrU16(q + 4, (uint16_t)std::clamp(s.companyId, 0, 65535));
        q[6] = origClampU8(s.suspendDays);
        q[7] = origClampU8(s.forced);
        origWrU16(q + 8, (uint16_t)std::clamp(s.floatPool, 0, 65535));
        origWrU16(q + 10, (uint16_t)std::clamp(s.turnQuota, 0, 65535));
        origWrF32(q + 12, (float)s.basePrice);
        origWrF32(q + 16, (float)s.prevClose);
        origWrF32(q + 20, (float)s.price);
        origWrF32(q + 24, (float)s.volatility);
        origWrF32(q + 28, (float)s.momentum);
        origWrF32(q + 32, (float)s.lastImpulse);
    }
    // 交易公布栏（0x2526，4×7×12）。
    for (int pl = 0; pl < 4; ++pl)
        for (int sl = 0; sl < 7; ++sl) {
            const TradeSlot &t = m_trade[pl][sl];
            uint8_t *q = d + 0x2526 + ((size_t)pl * 7 + (size_t)sl) * 12;
            origWrU16(q + 0, (uint16_t)std::clamp(t.kind, 0, 65535));
            origWrU16(q + 2, (uint16_t)std::clamp(t.item, 0, 65535));
            origWrI32(q + 4, t.price);
            origWrU16(q + 8, (uint16_t)std::clamp(t.shares, 0, 65535));
            q[0x0a] = origClampU8(t.chain);
            q[0x0b] = origClampU8(t.level);
        }
    // 全局与日期。
    origWrI32(d + 0x2676, m_current);
    origWrI32(d + 0x267a, m_traffic);
    origWrI32(d + 0x267e, m_landDeadline);
    origWrI32(d + 0x2682, m_maxDays);
    origWrI32(d + 0x2686, (int32_t)m_targetAsset);
    origWrI32(d + 0x268a, m_fund);
    origWrI32(d + 0x268e, m_priceIndex);
    origWrI32(d + 0x2692, m_dayCount);
    origWrI32(d + 0x2696, m_monthCount);
    origWrI32(d + 0x269a, m_marketClosedDays);
    origWrI32(d + 0x269e, m_baseIndex);
    origWrI32(d + 0x26a2, m_marketIndex);
    // 0x26a6 大盘趋势 float=0；0x26aa 本阶段 4 图通关标记（M1.45，原版 0x4990f0）。
    for (int m = 0; m < 4; ++m) d[0x26aa + (size_t)m] = m_mapCleared[m] ? 1 : 0;
    for (int c = 0; c < 12; ++c) {
        bool defeated = false;
        bool usedChar = false;
        for (int i = 0; i < numPlayers; ++i)
            if (std::clamp(m_players[(size_t)i].character, 0, 11) == c) {
                usedChar = true;
                const bool unstarted = hasTmpl && tmplAux[(size_t)i] != 0 &&
                                       (m_players[(size_t)i].bankrupt || !m_players[(size_t)i].active);
                if (!unstarted && (m_players[(size_t)i].bankrupt || !m_players[(size_t)i].active)) defeated = true;
            }
        // 本局角色的状态按当前胜负更新；模板存在时其它角色沿用原版字节。
        if (!hasTmpl || usedChar) d[0x26ae + (size_t)c] = defeated ? 2 : 0;
    }
    // 0x26e2 监狱占位 / 0x26ea 医院占位（8 格按行动者编号）。
    // 新游戏初始 NPC 占位为监狱 4/5、医院 6/7；读原版档时沿用模板里的真实占位。
    if (!hasTmpl) {
        d[0x26e2 + 4] = 1;
        d[0x26e2 + 5] = 1;
        d[0x26ea + 6] = 1;
        d[0x26ea + 7] = 1;
    }
    // 乐透。
    origWrI32(d + 0x26ba, m_lotteryPool);
    for (int k = 0; k < 36; ++k) d[0x26be + (size_t)k] = origClampU8(m_lotteryOwner[k]);
    // 牌堆指针与内容。
    origWrI32(d + 0x26f2, m_newsPtr);
    origWrI32(d + 0x26f6, m_fatePtr);
    for (int k = 0; k < 36 && (size_t)k < m_newsDeck.size(); ++k) d[0x26fa + (size_t)k] = origClampU8(m_newsDeck[(size_t)k]);
    for (int k = 0; k < 37 && (size_t)k < m_fateDeck.size(); ++k) d[0x271e + (size_t)k] = origClampU8(m_fateDeck[(size_t)k]);
    origWrU32(d + 0x2743, (uint32_t)(m_viewRot & 7));
    origWrU32(d + 0x2747, mapSize);

    // ---- 地图块：复制资源原始字节后覆盖动态字段 ----
    const size_t moff = 0x274bu;
    if (!hasTmpl) std::memcpy(d + moff, map.raw.data(), mapSize);
    writeMapCopy(d + moff, m_lands, m_facilities, m_commercials, m_players, m_objects, slotOfObj);
    // M1.47：時光機快照区（0x274b+M 起，每玩家 0x2718+M 字节）。有效快照写回当前状态；
    // 模板存在时其余字节沿用原版快照区（包括无效槽）；新局无快照则保持为零。
    {
        const size_t snapBase = 0x274bu + (size_t)mapSize;
        const size_t snapSize = 0x2718u + (size_t)mapSize;
        for (int k = 0; k < numPlayers; ++k) {
            if (k >= (int)m_snapshots.size() || !m_snapshots[(size_t)k].valid) continue;
            const Snapshot &s = m_snapshots[(size_t)k];
            uint8_t *sk = d + snapBase + (size_t)k * snapSize;
            const uint8_t *tmplSk = hasTmpl ? m_origTemplate.data() + snapBase + (size_t)k * snapSize : nullptr;
            const bool hasTmplS = tmplSk && origRdU32(tmplSk) != 0;
            origWrU32(sk + 0, 1u);
            origWrU32(sk + 4, (uint32_t)((s.dayOfMonth & 0xff) | ((s.month & 0xff) << 8) | ((s.year & 0xffff) << 16)));
            const int npS = std::min(numPlayers, (int)s.players.size());
            std::vector<int> slotsS = allocObjSlots(s.objects);
            std::vector<uint8_t> godS((size_t)numPlayers, 0), bombS((size_t)numPlayers, 0);
            for (int i = 0; i < npS; ++i) {
                const PlayerState &ps = s.players[(size_t)i];
                uint8_t *p = sk + 8 + (size_t)i * 0x68;
                const uint8_t tmplAuxV = hasTmplS ? tmplSk[8 + (size_t)i * 0x68 + 0x64] : 0;
                writePlayerFields(p, ps, hasTmplS, tmplAuxV);
                for (int c = 0; c < 15; ++c) sk[0x648 + (size_t)i * 15 + (size_t)c] = origClampU8(ps.cards[c]);
                for (int id = 1; id <= 13; ++id) sk[0x684 + (size_t)i * 15 + (size_t)(id - 1)] = origClampU8(ps.tools[id]);
            }
            writeObjects(sk + 0x1f8, s.objects, slotsS, npS, godS, bombS, !hasTmplS);
            for (int i = 0; i < npS; ++i) {
                uint8_t *p = sk + 8 + (size_t)i * 0x68;
                p[0x3f] = godS[(size_t)i];
                p[0x40] = bombS[(size_t)i];
            }
            for (int id = 1; id <= 30; ++id) sk[0x6c0 + (size_t)(id - 1)] = origClampU8(s.cardPool[id]);
            for (int id = 1; id <= 8; ++id) sk[0x6de + (size_t)(id - 1)] = origClampU8(s.toolPool[id]);
            origWrU32(sk + 0x6e8, (uint32_t)s.historyCursor);
            std::memcpy(sk + 0x6ec, s.history, sizeof(s.history));
            for (int pl = 0; pl < 4; ++pl)
                for (int sl = 0; sl < 12; ++sl) {
                    uint8_t *q = sk + 0x21ec + ((size_t)pl * 12 + (size_t)sl) * 8;
                    origWrI32(q, s.playerStocks[pl][sl].shares);
                    origWrF32(q + 4, (float)s.playerStocks[pl][sl].avgCost);
                }
            for (int sl = 0; sl < 12 && sl < (int)s.stocks.size(); ++sl) {
                const Stock &st = s.stocks[(size_t)sl];
                uint8_t *q = sk + 0x236c + (size_t)sl * 0x24;
                origWrU16(q + 4, (uint16_t)std::clamp(st.companyId, 0, 65535));
                q[6] = origClampU8(st.suspendDays);
                q[7] = origClampU8(st.forced);
                origWrU16(q + 8, (uint16_t)std::clamp(st.floatPool, 0, 65535));
                origWrU16(q + 10, (uint16_t)std::clamp(st.turnQuota, 0, 65535));
                origWrF32(q + 12, (float)st.basePrice);
                origWrF32(q + 16, (float)st.prevClose);
                origWrF32(q + 20, (float)st.price);
                origWrF32(q + 24, (float)st.volatility);
                origWrF32(q + 28, (float)st.momentum);
                origWrF32(q + 32, (float)st.lastImpulse);
            }
            for (int pl = 0; pl < 4; ++pl)
                for (int sl = 0; sl < 7; ++sl) {
                    const TradeSlot &t = s.trade[pl][sl];
                    uint8_t *q = sk + 0x251c + ((size_t)pl * 7 + (size_t)sl) * 12;
                    origWrU16(q + 0, (uint16_t)std::clamp(t.kind, 0, 65535));
                    origWrU16(q + 2, (uint16_t)std::clamp(t.item, 0, 65535));
                    origWrI32(q + 4, t.price);
                    origWrU16(q + 8, (uint16_t)std::clamp(t.shares, 0, 65535));
                    q[0x0a] = origClampU8(t.chain);
                    q[0x0b] = origClampU8(t.level);
                }
            origWrI32(sk + 0x266c, s.priceIndex);
            origWrI32(sk + 0x2670, s.dayCount);
            origWrI32(sk + 0x2674, s.monthCount);
            origWrI32(sk + 0x2678, s.marketClosedDays);
            origWrI32(sk + 0x267c, s.baseIndex);
            origWrI32(sk + 0x2680, s.marketIndex);
            // +0x2684 大盘趋势：模板保留／新快照保持 0
            origWrI32(sk + 0x2688, s.lotteryPool);
            for (int i = 0; i < 36; ++i) sk[0x268c + (size_t)i] = origClampU8(s.lotteryOwner[i]);
            origWrI32(sk + 0x26c0, s.newsPtr);
            origWrI32(sk + 0x26c4, s.fatePtr);
            for (int i = 0; i < 36 && (size_t)i < s.newsDeck.size(); ++i) sk[0x26c8 + (size_t)i] = origClampU8(s.newsDeck[(size_t)i]);
            for (int i = 0; i < 37 && (size_t)i < s.fateDeck.size(); ++i) sk[0x26ec + (size_t)i] = origClampU8(s.fateDeck[(size_t)i]);
            if (!hasTmplS) {
                sk[0x26b0 + 4] = 1;
                sk[0x26b0 + 5] = 1;
                sk[0x26b8 + 6] = 1;
                sk[0x26b8 + 7] = 1;
                std::memcpy(sk + 0x2718, map.raw.data(), mapSize);
            }
            writeMapCopy(sk + 0x2718, s.lands, s.facilities, s.commercials, s.players, s.objects, slotsS);
        }
    }
    FILE *fp = openFileUtf8(path, L"wb");
    if (!fp) return false;
    const size_t wr = std::fwrite(b.data(), 1, b.size(), fp);
    std::fclose(fp);
    return wr == b.size();
}

bool peekSaveInfo(const std::string &path, SavePreview &out) {
    out = SavePreview();
    std::vector<uint8_t> b;
    if (!origReadWholeFile(path, b)) return false;
    if (b.size() < 8) return false;
    if (std::memcmp(b.data(), kSaveMagic, 8) == 0) {
        if (b.size() < 8 + sizeof(int32_t) * 11) return false;
        int32_t h[11] = {0};
        std::memcpy(h, b.data() + 8, sizeof(h));
        out.stockGroup = h[0];
        out.stage = h[1];
        out.gmap = ((h[0] & 7) >= 0) ? (h[0] & 7) : 0;
        out.year = h[2];
        out.month = h[3];
        out.day = h[4];
        out.numPlayers = h[5];
        for (int i = 0; i < 4; ++i) out.characters[i] = h[6 + i];
        out.valid = true;
        return true;
    }
    // M1.40：原版 SAVE*.DAT（0x26 魔数）：0x00 u32 magic、0x04 u32 日期、0x08 u16 阶段内地图号、
    // 0x0a u16 阶段、0x0c u32 玩家数、0x10 玩家 4×0x68（+0x13 角色）。
    const uint8_t *m = b.data();
    if (origRdU32(m) != 0x26u) return false;
    const uint32_t date = origRdU32(m + 4);
    out.day = (int)(date & 0xff);
    out.month = (int)((date >> 8) & 0xff);
    out.year = (int)((date >> 16) & 0xffff);
    if (b.size() < 0x10 + 4 * 0x68) return false;
    const int mapIdx = (int)origRdU16(m + 8);
    const int stage = (int)origRdU16(m + 0x0a);
    const int np = (int)origRdU32(m + 0x0c);
    if (mapIdx > 3 || stage > 1 || np < 1 || np > 4) return false;
    const uint8_t *players = m + 0x10;
    out.original = true;
    out.gmap = stage * 4 + mapIdx;
    out.stockGroup = stage;
    out.stage = mapIdx;
    out.numPlayers = np;
    for (int i = 0; i < 4; ++i) out.characters[i] = (i < np) ? (int)players[i * 0x68 + 0x13] : 0;
    out.valid = true;
    return true;
}

} // namespace r4
