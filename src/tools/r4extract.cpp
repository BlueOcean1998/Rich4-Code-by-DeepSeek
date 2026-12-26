// r4extract: turns the original Rich4 MKF archives and loose media into the
// self-contained, human-readable `assets/` tree used by the reconstruction.
//
//   r4extract --game-dir "D:\...\Rich4" [--media-dir "D:\...\dfw4cskzl_136622\Media"]
//             [--out assets]
//
// The original archives are stored as extracted payloads:
//   archives/<archive>/<index>_<role>.<ext>   raw resource bytes
//   archives/<archive>/index.tsv              original resource index -> file
//   readable/<archive>/<index>_<role>.png     contact-sheet preview (sprite/FLC/raw)
//   readable/help/<index>_<role>.txt          Big5 help pages decoded to UTF-8
//   manifest.tsv                              full inventory with metadata/CRC32
#include "../core/mkf.h"
#include "../core/assets.h"
#include "../core/sprites.h"
#include "../core/flc.h"
#include "../core/gfx.h"
#include "../core/fsutil.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <vector>
#include <zlib.h>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

using namespace r4;
namespace fs = std::filesystem;

static std::string lowerAscii(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

static std::wstring utf8ToWideLocal(const std::string &s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

static std::string wideToUtf8Local(const std::wstring &w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

static std::string big5LinesToUtf8(const std::vector<uint8_t> &data) {
    std::string out;
    std::string cur;
    auto flush = [&]() {
        if (!cur.empty()) {
            int wn = MultiByteToWideChar(950, 0, cur.data(), (int)cur.size(), nullptr, 0);
            if (wn > 0) {
                std::wstring w((size_t)wn, L'\0');
                MultiByteToWideChar(950, 0, cur.data(), (int)cur.size(), w.data(), wn);
                while (!w.empty() && (w.back() == L' ' || w.back() == L'\t')) w.pop_back();
                out += wideToUtf8Local(w);
            }
        }
        out.push_back('\n');
        cur.clear();
    };
    for (uint8_t b : data) {
        if (b == 0)
            flush();
        else
            cur.push_back((char)b);
    }
    if (!cur.empty()) flush();
    return out;
}

static uint32_t crc32buf(const uint8_t *d, size_t n) {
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
    v.push_back((uint8_t)(x >> 24)); v.push_back((uint8_t)(x >> 16)); v.push_back((uint8_t)(x >> 8)); v.push_back((uint8_t)x);
}
static void pngChunk(std::vector<uint8_t> &out, const char *type, const std::vector<uint8_t> &data) {
    be32(out, (uint32_t)data.size());
    size_t tstart = out.size();
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), data.begin(), data.end());
    uint32_t c = crc32buf(out.data() + tstart, 4 + data.size());
    be32(out, c);
}
static bool writePng(const std::string &path, const Image &im) {
    if (im.w <= 0 || im.h <= 0) return false;
    const int w = im.w, h = im.h;
    std::vector<uint8_t> raw;
    raw.reserve((size_t)h * (1 + (size_t)w * 4));
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        for (int x = 0; x < w; ++x) {
            uint32_t p = im.at(x, y);
            raw.push_back((uint8_t)((p >> 16) & 255));
            raw.push_back((uint8_t)((p >> 8) & 255));
            raw.push_back((uint8_t)(p & 255));
            raw.push_back((uint8_t)((p >> 24) & 255));
        }
    }
    uLongf zlen = compressBound((uLong)raw.size());
    std::vector<uint8_t> z(zlen);
    if (compress2(z.data(), &zlen, raw.data(), (uLong)raw.size(), 6) != Z_OK) return false;
    z.resize(zlen);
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

static bool writeBytes(const std::string &path, const uint8_t *data, size_t size) {
    FILE *f = openFileUtf8(path, L"wb");
    if (!f) return false;
    if (size && std::fwrite(data, 1, size, f) != size) {
        std::fclose(f);
        return false;
    }
    std::fclose(f);
    return true;
}
static bool writeText(const std::string &path, const std::string &s) {
    return writeBytes(path, (const uint8_t *)s.data(), s.size());
}

static Image downscale(const Image &src, int factor) {
    if (factor <= 1) return src;
    Image out;
    out.resize((src.w + factor - 1) / factor, (src.h + factor - 1) / factor, 0);
    for (int y = 0; y < out.h; ++y)
        for (int x = 0; x < out.w; ++x) out.at(x, y) = src.at(x * factor, y * factor);
    return out;
}
static Image fitPreview(Image img, int maxDim) {
    int factor = 1;
    while ((img.w / factor > maxDim || img.h / factor > maxDim) && factor < 32) factor *= 2;
    return downscale(img, factor);
}
static Image contactSheet(const std::vector<Image> &frames, int cols) {
    if (frames.empty()) return {};
    int cellW = 0, cellH = 0;
    for (const Image &im : frames) { cellW = std::max(cellW, im.w); cellH = std::max(cellH, im.h); }
    int rows = ((int)frames.size() + cols - 1) / cols;
    Image sheet;
    sheet.resize(std::max(1, cols * cellW), std::max(1, rows * cellH), 0);
    for (size_t i = 0; i < frames.size(); ++i) {
        int ox = (int)(i % cols) * cellW, oy = (int)(i / cols) * cellH;
        for (int y = 0; y < frames[i].h; ++y)
            for (int x = 0; x < frames[i].w; ++x) {
                if (ox + x < sheet.w && oy + y < sheet.h) sheet.at(ox + x, oy + y) = frames[i].at(x, y);
            }
    }
    return sheet;
}

static std::string pad4(int i) {
    char b[16];
    std::snprintf(b, sizeof b, "%04d", i);
    return b;
}
static const char *archName(Archive a) {
    static const char *names[] = {"data", "map", "panel", "effect", "jump", "speaking", "help"};
    return names[(int)a];
}

// ---- human-readable semantic roles for the important assets ----
static std::string dataRole(int idx) {
    switch (idx) {
        case 0: return "ui_cursor_pack";
        case 1: return "title_screen";
        case 2: return "character_faces";
        case 3: return "option_buttons";
        case 395: return "god_sprites_base";
        case 440: return "confirm_buttons";
        case 517: return "info_bubble";
        case 518: return "info_panel";
        case 519: return "help_icons";
        case 520: return "save_slot_rows";
        case 522: return "fortune_doll";
        case 601: return "loading_screen";
    default: break;
    }
    if (idx >= 4 && idx <= 199) {
        char b[64]; std::snprintf(b, sizeof b, "holiday_art_%03d", idx); return b;
    }
    if (idx >= 441 && idx <= 476) {
        char b[64]; std::snprintf(b, sizeof b, "news_image_%02d", idx - 441); return b;
    }
    if (idx >= 128 && idx <= 379) {
        int c = (idx - 128) / 21, slot = (idx - 128) % 21;
        char b[64]; std::snprintf(b, sizeof b, "character_%02d_anim_%02d", c, slot); return b;
    }
    if (idx >= 523 && idx <= 558) {
        static const char *roles[] = {
            "fireworks", "ambulance", "mine_explosion", "demon_demolish", "news_gas", "missile",
            "demolish_card", "nuclear_missile", "news_alien_attack", "dog_fight", "ufo", "news_typhoon",
            "news_tornado", "card_flip", "voucher_flip", "police", "news_alien_monster"};
        static const char *tail[] = {
            "dog_bike", "robot_worker", "santa", "bankrupt", "game_over", "monster_card", "abroad_airplane"};
        if (idx <= 539) return std::string("animation_") + roles[idx - 523];
        if (idx <= 551) {
            char b[64]; std::snprintf(b, sizeof b, "god_attach_%02d", idx - 540); return b;
        }
        if (idx <= 558) return std::string("animation_") + tail[idx - 552];
    }
    if (idx >= 559 && idx <= 570) {
        char b[64]; std::snprintf(b, sizeof b, "start_drop_character_%02d", idx - 559); return b;
    }
    if (idx >= 570 && idx <= 600) {
        char b[64]; std::snprintf(b, sizeof b, "card_art_%02d", idx - 570); return b;
    }
    return "";
}
static std::string panelRole(int idx) {
    switch (idx) {
        case 0: return "sidebar_views";
        case 1: return "toolbar_icons";
        case 2: return "calendar_panel";
        case 3: return "dice_animation_1";
        case 4: return "dice_animation_2";
        case 5: return "dice_animation_3";
        case 7: return "go_button";
        case 9: return "query_panel";
        case 10: return "dialog_frames";
        case 11: return "facility_levels";
        case 12: return "lottery_board";
        case 13: return "number_font";
        case 14: return "lottery_flash";
        case 15: return "lottery_slip_1";
        case 16: return "lottery_slip_2";
        case 17: return "lottery_slip_3";
        case 18: return "fortune_teller";
        case 20: return "magic_house_cast";
        case 21: return "number_keypad";
        case 23: return "bank_counter";
        case 24: return "bank_atm";
        case 25: return "month_report";
        case 26: return "auction_room";
        case 27: return "auction_hammer";
        case 63: return "hospital_prison_markers";
        case 65: return "hospital_ui";
        case 66: return "news_window";
        case 67: return "slot_machine";
        case 68: return "wheel_of_fortune";
        case 72: return "remote_dice";
        case 73: return "trade_panel";
        case 74: return "item_icons";
        case 75: return "stock_company_info";
        case 76: return "dividend_table";
        case 77: return "ai_settings";
        case 93: return "stage_clear_gods";
        case 112: return "play_again";
        default: break;
    }
    if (idx >= 100 && idx <= 111) {
        char b[64]; std::snprintf(b, sizeof b, "stage_clear_character_%02d", idx - 100); return b;
    }
    return "";
}
static std::string jumpRole(int idx) {
    switch (idx) {
        case 8: return "stage_complete_banner";
        case 45: return "opening_airplane";
        case 46: return "cargo_door";
        default: break;
    }
    if (idx >= 47 && idx <= 58) {
        char b[64]; std::snprintf(b, sizeof b, "character_jump_%02d", idx - 47); return b;
    }
    if (idx >= 59 && idx <= 70) {
        char b[64]; std::snprintf(b, sizeof b, "character_parachute_%02d", idx - 59); return b;
    }
    return "";
}
static std::string effectRole(int idx) {
    switch (idx) {
        case 0: return "ui_hover"; case 1: return "ui_click"; case 2: return "ui_yes"; case 3: return "ui_error";
        case 4: return "ui_no"; case 5: return "new_game"; case 7: return "number_key"; case 9: return "slider";
        case 10: return "dice"; case 15: return "bulldozer"; case 25: return "opening_1"; case 26: return "opening_2";
        case 27: return "interest_gain"; case 28: return "interest_special"; case 29: return "auction_hammer";
        case 31: return "lottery_pay"; case 32: return "time_bomb_tick"; case 33: return "roadblock";
        case 34: return "mine"; case 35: return "gift"; case 36: return "treasure_chest"; case 39: return "magic_house";
        case 40: return "stock_buy"; case 41: return "stock_sell"; case 43: return "special_stop";
        case 44: return "walk"; case 45: return "scooter"; case 46: return "car"; case 47: return "boat";
        case 48: return "special_stop_2"; case 49: return "buy_land"; case 50: return "build_house";
        case 51: return "slot_loop"; case 52: return "wheel_loop"; case 53: return "truck"; case 54: return "god_leave";
        case 55: return "toll"; case 56: return "turn"; case 57: return "lottery_draw_1"; case 58: return "lottery_draw_2";
        case 59: return "magic_cast"; case 60: return "interest_other"; case 61: return "dividend";
        case 62: return "card_announce"; case 63: return "auction_bid"; case 80: return "monster_card";
        case 81: return "missile"; case 82: return "explosion"; case 83: return "nuclear_missile";
        case 84: return "alien"; case 85: return "dog_bike"; case 86: return "alien_attack";
        case 87: return "gas_explosion"; case 88: return "tornado"; case 89: return "typhoon";
        case 90: return "fireworks"; case 91: return "robot_action"; case 92: return "ambulance";
        case 93: return "dog_fight"; case 94: return "police"; case 95: return "demon_demolish";
        case 96: return "airplane"; case 97: return "demolish_card"; case 98: return "voucher_flip";
        case 99: return "card_flip"; case 100: return "bankrupt"; case 101: return "game_over";
        case 102: return "god_small_wealth"; case 103: return "god_small_poverty"; case 104: return "god_fortune";
        case 105: return "god_poverty"; case 106: return "god_land"; case 107: return "god_angel";
        case 108: return "god_demon"; case 109: return "god_death"; case 110: return "god_extra";
        case 111: return "god_extra2"; case 112: return "god_extra3"; case 113: return "god_extra4";
        case 114: return "santa"; default: break;
    }
    return "";
}
static std::string speakingRole(int idx) {
    char b[96];
    if (idx >= 234 && idx <= 425) {
        int c = (idx - 234) / 26, tool = (idx - 234) % 26;
        std::snprintf(b, sizeof b, "char_%02d_tool_%02d", c, tool); return b;
    }
    if (idx >= 426 && idx <= 1049) {
        int c = (idx - 426) / 52, card = (idx - 426) % 52;
        std::snprintf(b, sizeof b, "char_%02d_card_%02d", c, card); return b;
    }
    if (idx >= 1050 && idx <= 1373) {
        int ev = (idx - 1050) / 27, line = (idx - 1050) % 27;
        std::snprintf(b, sizeof b, "event_%02d_line_%02d", ev, line); return b;
    }
    if (idx >= 0 && idx <= 233) {
        std::snprintf(b, sizeof b, "special_%03d", idx); return b;
    }
    return "";
}
static std::string roleFor(Archive a, int idx) {
    switch (a) {
        case Archive::Data: return dataRole(idx);
        case Archive::Panel: return panelRole(idx);
        case Archive::Jump: return jumpRole(idx);
        case Archive::Effect: return effectRole(idx);
        case Archive::Speaking: return speakingRole(idx);
        case Archive::Help: return idx == 0 ? "help_window_frames" : "help_page";
        default: return "";
    }
}

struct ResourceMeta {
    std::string type;
    std::string ext;
    std::string role;
    std::string previewExt;
    int frames = 0, width = 0, height = 0, delayMs = 0;
    Image preview;
    bool hasPreview = false;
    std::string previewText;
};

static bool rawDims(const std::string &ar, int idx, size_t size, int &w, int &h) {
    if (size == 640u * 480u * 2u) { w = 640; h = 480; return true; }
    if (size == 165u * 256u * 2u) { w = 165; h = 256; return true; }
    if (size == 388u * 251u * 2u) { w = 388; h = 251; return true; }
    if (ar == "data" && size == 200u * 200u * 2u) { w = 200; h = 200; return true; }
    (void)idx;
    return false;
}

static Image raw555Image(const std::vector<uint8_t> &buf, int w, int h) {
    Image im;
    im.resize(w, h);
    size_t n = std::min(buf.size() / 2, (size_t)w * h);
    for (size_t i = 0; i < n; ++i) {
        uint16_t v = (uint16_t)(buf[i * 2] | (buf[i * 2 + 1] << 8));
        uint32_t c = rgb555ToArgb(v);
        if (v == 0) c = 0;
        im.px[i] = c;
    }
    return im;
}

static bool gndPreview(const std::vector<uint8_t> &buf, Image &out, int &gw, int &gh) {
    if (buf.size() < 16 + 512 || std::memcmp(buf.data(), "GND\0", 4)) return false;
    int tw = buf[4] | (buf[5] << 8), th = buf[6] | (buf[7] << 8);
    if (tw <= 0 || th <= 0 || tw > 1024 || th > 1024) return false;
    gw = tw * 32; gh = th * 32;
    size_t palOff = 16, idxOff = palOff + 512, pixOff = idxOff + (size_t)tw * th * 2;
    if (pixOff + (size_t)tw * th * 32 * 32 > buf.size()) return false;
    int scale = 1;
    while (gw / scale > 800 || gh / scale > 800) ++scale;
    out.resize(std::max(1, gw / scale), std::max(1, gh / scale));
    for (int ty = 0; ty < th; ++ty)
        for (int tx = 0; tx < tw; ++tx) {
            uint16_t tile = (uint16_t)(buf[idxOff + ((size_t)ty * tw + tx) * 2] | (buf[idxOff + ((size_t)ty * tw + tx) * 2 + 1] << 8));
            if ((size_t)tile >= (size_t)tw * th) continue;
            const uint8_t *tp = buf.data() + pixOff + (size_t)tile * 1024;
            for (int y = 0; y < 32; ++y) for (int x = 0; x < 32; ++x) {
                int px = tx * 32 + x, py = ty * 32 + y;
                if ((px % scale) || (py % scale)) continue;
                int ox = px / scale, oy = py / scale;
                if (ox >= out.w || oy >= out.h) continue;
                uint16_t c = (uint16_t)(buf[palOff + tp[y * 32 + x] * 2] | (buf[palOff + tp[y * 32 + x] * 2 + 1] << 8));
                out.at(ox, oy) = rgb555ToArgb(c);
            }
        }
    return true;
}

static ResourceMeta classifyAndPreview(Archive a, int idx, const std::vector<uint8_t> &buf, bool makePreview) {
    ResourceMeta m;
    const char *arn = archName(a);
    auto baseRole = roleFor(a, idx);
    m.role = baseRole;
    if (buf.size() >= 4 && (std::memcmp(buf.data(), "SPR\0", 4) == 0 || std::memcmp(buf.data(), "SMP\0", 4) == 0)) {
        bool isSpr = std::memcmp(buf.data(), "SPR\0", 4) == 0;
        m.type = isSpr ? "sprite_pack" : "sprite_sheet";
        m.ext = isSpr ? "spr" : "smp";
        SpriteSet set = parseSpriteSet(buf.data(), buf.size());
        m.frames = (int)set.frames.size();
        for (const SpriteFrame &f : set.frames) {
            m.width = std::max(m.width, (int)f.width);
            m.height = std::max(m.height, (int)f.height);
        }
        if (makePreview && set.valid && !set.frames.empty()) {
            int k = std::min((int)set.frames.size(), 12);
            std::vector<Image> imgs;
            for (int j = 0; j < k; ++j) {
                int fi = k == (int)set.frames.size() ? j : (int)((long long)j * ((int)set.frames.size() - 1) / std::max(1, k - 1));
                Image im;
                if (decodeSpriteFrame(buf.data(), buf.size(), set, fi, im)) imgs.push_back(std::move(im));
            }
            if (!imgs.empty()) {
                int cols = k <= 4 ? k : 4;
                m.preview = fitPreview(contactSheet(imgs, cols), 1400);
                m.hasPreview = m.preview.w > 0;
            }
        }
        if (!m.role.empty() && m.role.rfind("animation_", 0) == 0) m.role.clear();
        return m;
    }
    if (buf.size() >= 6 && buf[4] == 0xAF && buf[5] == 0x12) {
        m.type = "animation";
        m.ext = "flc";
        FlcAnimation flc;
        bool ok = decodeFlc(buf.data(), buf.size(), flc);
        m.frames = flc.frameCount;
        m.width = flc.width;
        m.height = flc.height;
        m.delayMs = (int)flc.delayMs;
        if (makePreview && ok && !flc.frames.empty()) {
            int k = std::min((int)flc.frames.size(), 6);
            std::vector<Image> imgs;
            for (int j = 0; j < k; ++j) {
                int fi = k == (int)flc.frames.size() ? j : (int)((long long)j * ((int)flc.frames.size() - 1) / std::max(1, k - 1));
                imgs.push_back(flc.frames[(size_t)fi]);
            }
            m.preview = fitPreview(contactSheet(imgs, k <= 3 ? k : 3), 1400);
            m.hasPreview = m.preview.w > 0;
        }
        return m;
    }
    if (buf.size() >= 4 && std::memcmp(buf.data(), "GND\0", 4) == 0) {
        m.type = "ground";
        m.ext = "gnd";
        if (buf.size() >= 8) {
            m.width = (buf[4] | (buf[5] << 8)) * 32;
            m.height = (buf[6] | (buf[7] << 8)) * 32;
        }
        if (makePreview) m.hasPreview = gndPreview(buf, m.preview, m.width, m.height);
        return m;
    }
    if (buf.size() >= 12 && std::memcmp(buf.data(), "RIFF", 4) == 0 && std::memcmp(buf.data() + 8, "WAVE", 4) == 0) {
        m.type = "audio";
        m.ext = "wav";
        return m;
    }
    if (a == Archive::Help) {
        m.type = "text_big5";
        m.ext = "big5";
        m.previewExt = "txt";
        if (makePreview) m.previewText = big5LinesToUtf8(buf);
        m.hasPreview = makePreview && !m.previewText.empty();
        return m;
    }
    int w = 0, h = 0;
    if (rawDims(arn, idx, buf.size(), w, h)) {
        m.type = "image_raw555";
        m.ext = "raw555";
        m.width = w;
        m.height = h;
        if (makePreview) {
            m.preview = raw555Image(buf, w, h);
            m.hasPreview = m.preview.w > 0;
        }
        return m;
    }
    m.type = "binary";
    m.ext = "bin";
    return m;
}

struct ArchiveJob {
    Archive id;
    std::string mkf;
    std::string name;   // non-empty overrides the canonical archive name
    bool known = true;  // false: opaque archive, extract as generic binary resources
};

struct BaselineEntry {
    std::string type;
    std::string crc;
};

static std::vector<std::string> splitTabs(const std::string &line) {
    std::vector<std::string> out;
    size_t start = 0;
    while (true) {
        size_t t = line.find('\t', start);
        if (t == std::string::npos) { out.push_back(line.substr(start)); break; }
        out.push_back(line.substr(start, t - start));
        start = t + 1;
    }
    return out;
}

static bool loadBaseline(const std::string &path, std::map<std::string, BaselineEntry> &entries) {
    FILE *f = openFileUtf8(path, L"rb");
    if (!f) return false;
    char line[4096];
    bool header = true;
    while (std::fgets(line, sizeof line, f)) {
        std::string s(line);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        if (s.empty()) continue;
        if (header) { header = false; continue; }
        std::vector<std::string> cols = splitTabs(s);
        // archive index type base frames width height delay_ms bytes crc32 preview role
        if (cols.size() < 12) continue;
        entries[cols[0] + "\t" + cols[1]] = {cols[2], cols[9]};
    }
    std::fclose(f);
    return true;
}

static bool processArchive(const ArchiveJob &job, const std::string &outRoot, FILE *manifest,
                           const std::map<std::string, BaselineEntry> *baseline, int *identicalOut) {
    const std::string arn = job.name.empty() ? archName(job.id) : job.name;
    MkfArchive ar;
    std::string err;
    if (!ar.open(job.mkf, &err)) {
        std::printf("ERROR: %s\n", err.c_str());
        return false;
    }
    fs::create_directories(utf8ToWideLocal(outRoot + "/archives/" + arn));
    fs::create_directories(utf8ToWideLocal(outRoot + "/readable/" + arn));
    std::string indexText = "# original resource index -> extracted file\n";
    int extracted = 0, previews = 0;
    for (int i = 0; i < ar.resourceCount(); ++i) {
        std::vector<uint8_t> buf;
        if (!ar.readResource(i, buf)) {
            std::printf("  [%s] resource %d read failed\n", arn.c_str(), i);
            continue;
        }
        ResourceMeta meta;
        if (job.known) {
            meta = classifyAndPreview(job.id, i, buf, true);
        } else {
            meta.type = "binary";
            meta.ext = "bin";
        }
        const uint32_t crc = crc32buf(buf.data(), buf.size());
        if (baseline) {
            auto it = baseline->find(arn + "\t" + std::to_string(i));
            if (it != baseline->end() && it->second.crc == [&]() {
                    char b[16];
                    std::snprintf(b, sizeof b, "%08X", crc);
                    return std::string(b);
                }() && it->second.type == meta.type) {
                ++*identicalOut;
                continue;
            }
        }
        std::string base = pad4(i);
        if (!meta.role.empty()) base += "_" + meta.role;
        else base += "_" + meta.type;
        std::string relRaw = "archives/" + arn + "/" + base + "." + meta.ext;
        if (!writeBytes(outRoot + "/" + relRaw, buf.data(), buf.size())) {
            std::printf("  [%s] cannot write %s\n", arn.c_str(), relRaw.c_str());
            continue;
        }
        std::string relPreview;
        if (meta.hasPreview) {
            if (meta.previewText.size()) {
                relPreview = "readable/" + arn + "/" + base + ".txt";
                if (writeText(outRoot + "/" + relPreview, meta.previewText)) ++previews;
            } else {
                relPreview = "readable/" + arn + "/" + base + ".png";
                if (writePng(outRoot + "/" + relPreview, meta.preview)) ++previews;
            }
        }
        std::string role = meta.role.empty() ? "-" : meta.role;
        std::fprintf(manifest, "%s\t%d\t%s\t%s\t%d\t%d\t%d\t%d\t%zu\t%08X\t%s\t%s\n",
                     arn.c_str(), i, meta.type.c_str(), base.c_str() + 0, meta.frames, meta.width, meta.height,
                     meta.delayMs, buf.size(), crc,
                     relPreview.empty() ? "-" : relPreview.c_str(), role.c_str());
        indexText += std::to_string(i) + "\t" + base + "." + meta.ext + "\n";
        ++extracted;
    }
    writeText(outRoot + "/archives/" + arn + "/index.tsv", indexText);
    std::printf("%-8s resources=%d extracted=%d previews=%d identical=%d\n", arn.c_str(), ar.resourceCount(),
                extracted, previews, identicalOut ? *identicalOut : 0);
    return extracted > 0;
}

static bool copyFile(const std::string &src, const std::string &dst) {
    std::error_code ec;
    fs::create_directories(fs::path(utf8ToWideLocal(dst)).parent_path(), ec);
    fs::copy_file(fs::path(utf8ToWideLocal(src)), fs::path(utf8ToWideLocal(dst)), fs::copy_options::overwrite_existing, ec);
    return !ec;
}
static const char *midiRole(const std::string &lowerName) {
    static const std::pair<const char *, const char *> map[] = {
        {"rich08.mid", "bg_01_rich08.mid"}, {"rich16.mid", "bg_02_rich16.mid"},
        {"rich17.mid", "bg_03_rich17.mid"}, {"rich18.mid", "bg_04_rich18.mid"},
        {"rich19.mid", "bg_05_rich19.mid"}, {"rich20.mid", "bg_06_rich20.mid"},
        {"rich21.mid", "bg_07_rich21.mid"}, {"rich22.mid", "bg_08_rich22.mid"},
        {"midi01.mid", "theme_01_title.mid"}, {"midi02.mid", "theme_02_new_game_setup.mid"},
        {"midi03.mid", "theme_03_bankrupt.mid"}, {"midi04.mid", "theme_04_unused.mid"},
        {"midi05.mid", "theme_05_bank.mid"}, {"midi06.mid", "theme_06_auction.mid"},
        {"midi07.mid", "theme_07_shop_lottery_end.mid"}, {"midi08.mid", "theme_08_magic_house.mid"},
        {"midi09.mid", "theme_09_lottery_draw.mid"}, {"midi10.mid", "theme_10_monthly_interest.mid"},
        {"midi11.mid", "theme_11_minigame_gift.mid"}, {"midi12.mid", "theme_12_minigame_balloon.mid"},
        {"midi13.mid", "theme_13_minigame_penguin.mid"}, {"midi14-1.mid", "theme_14_christmas.mid"},
        {"midi14-2.mid", "theme_15_new_year.mid"}, {"midi15.mid", "theme_16_prison_visit.mid"},
        {"midi16.mid", "theme_17_hospital_visit.mid"},
    };
    for (const auto &p : map)
        if (lowerName == p.first) return p.second;
    return nullptr;
}

static bool extractProjectionTables(const std::string &exePath, const std::string &outDir) {
    FILE *f = openFileUtf8(exePath, L"rb");
    if (!f) return false;
    std::vector<unsigned char> buf;
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    if (sz <= 0) { std::fclose(f); return false; }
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
    uint32_t nsec = u16(pe + 6), optSize = u16(pe + 20);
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
    const uint32_t kGSize = 8u * 0xd24u, kMSize = 32u, kOSize = 8u * 0x260u;
    if (!rvaToOff(0x6ccf0u, kGSize, gOff) || !rvaToOff(0x74910u, kMSize, mOff) || !rvaToOff(0x73610u, kOSize, oOff)) return false;
    std::vector<uint8_t> out;
    out.insert(out.end(), buf.begin() + gOff, buf.begin() + gOff + kGSize);
    out.insert(out.end(), buf.begin() + mOff, buf.begin() + mOff + kMSize);
    out.insert(out.end(), buf.begin() + oOff, buf.begin() + oOff + kOSize);
    fs::create_directories(utf8ToWideLocal(outDir));
    if (!writeBytes(outDir + "/projection_tables.bin", out.data(), out.size())) return false;
    char notes[512];
    std::snprintf(notes, sizeof notes,
                  "# Projection/ground-order tables extracted from Rich4.exe v3.11\n"
                  "# Layout in this file (little-endian):\n"
                  "#   offset 0      projection grid g[8][29][29][2] int16 = %u bytes\n"
                  "#   offset %u     fractional matrix m[8][4] int8 = %u bytes\n"
                  "#   offset %u     ground draw order order[8][304][2] int8 = %u bytes\n",
                  kGSize, kGSize, kMSize, kGSize + kMSize, kOSize);
    writeText(outDir + "/projection_tables.txt", notes);
    return true;
}

static void usage() {
    std::printf("r4extract --game-dir <Rich4 dir> [--loose-dir <dir with MIDI/icon>] [--media-dir <Media dir>]\n"
                "          [--classic-jump <2001 CD jump.mkf>] [--out assets]\n"
                "r4extract --variant <name> --game-dir <Rich4 dir> [--archives all|data,map,...] [--baseline <manifest.tsv>]\n"
                "          [--extra <name>=<mkf path>] [--out assets]\n");
}

int wmain(int argc, wchar_t **wargv) {
    std::string gameDir, looseDir, mediaDir, classicJump, outRoot = "assets", variant, archivesCsv, baselinePath;
    std::vector<std::pair<std::string, std::string>> extraArchives;
    for (int i = 1; i < argc; ++i) {
        std::string a = wideToUtf8Local(wargv[i]);
        if (a == "--game-dir" && i + 1 < argc) gameDir = wideToUtf8Local(wargv[++i]);
        else if (a == "--loose-dir" && i + 1 < argc) looseDir = wideToUtf8Local(wargv[++i]);
        else if (a == "--media-dir" && i + 1 < argc) mediaDir = wideToUtf8Local(wargv[++i]);
        else if (a == "--classic-jump" && i + 1 < argc) classicJump = wideToUtf8Local(wargv[++i]);
        else if (a == "--out" && i + 1 < argc) outRoot = wideToUtf8Local(wargv[++i]);
        else if (a == "--variant" && i + 1 < argc) variant = wideToUtf8Local(wargv[++i]);
        else if (a == "--archives" && i + 1 < argc) archivesCsv = wideToUtf8Local(wargv[++i]);
        else if (a == "--baseline" && i + 1 < argc) baselinePath = wideToUtf8Local(wargv[++i]);
        else if (a == "--extra" && i + 1 < argc) {
            std::string spec = wideToUtf8Local(wargv[++i]);
            size_t eq = spec.find('=');
            if (eq == std::string::npos) { usage(); return 1; }
            extraArchives.push_back({spec.substr(0, eq), spec.substr(eq + 1)});
        }
        else if (a == "--help" || a == "-h") { usage(); return 0; }
    }
    if (gameDir.empty()) { usage(); return 1; }

    const bool variantMode = !variant.empty();
    const std::string targetRoot = variantMode ? outRoot + "/variants/" + variant : outRoot;
    fs::create_directories(utf8ToWideLocal(targetRoot + "/archives"));
    fs::create_directories(utf8ToWideLocal(targetRoot + "/readable"));
    if (!variantMode) {
        fs::create_directories(utf8ToWideLocal(outRoot + "/audio/midi"));
        fs::create_directories(utf8ToWideLocal(outRoot + "/audio/ogg"));
        fs::create_directories(utf8ToWideLocal(outRoot + "/audio/ui"));
        fs::create_directories(utf8ToWideLocal(outRoot + "/video/high_quality"));
        fs::create_directories(utf8ToWideLocal(outRoot + "/video/stubs"));
        fs::create_directories(utf8ToWideLocal(outRoot + "/icons"));
        fs::create_directories(utf8ToWideLocal(outRoot + "/tables"));
    }

    std::map<std::string, BaselineEntry> baseline;
    bool useBaseline = false;
    if (variantMode && !baselinePath.empty()) {
        if (!loadBaseline(baselinePath, baseline)) {
            std::printf("cannot read baseline %s\n", baselinePath.c_str());
            return 1;
        }
        useBaseline = true;
    }

    const std::string manifestPath = targetRoot + "/manifest.tsv";
    FILE *manifest = openFileUtf8(manifestPath, L"wb");
    if (!manifest) { std::printf("cannot write %s\n", manifestPath.c_str()); return 1; }
    std::fprintf(manifest, "archive\tindex\ttype\tbase\tframes\twidth\theight\tdelay_ms\tbytes\tcrc32\tpreview\trole\n");

    struct ArchiveDef { Archive id; const char *name; const char *file; };
    static const ArchiveDef kArchives[] = {
        {Archive::Data, "data", "Data.mkf"}, {Archive::Map, "map", "map.mkf"},
        {Archive::Panel, "panel", "Panel.mkf"}, {Archive::Effect, "effect", "Effect.mkf"},
        {Archive::Jump, "jump", "jump.mkf"}, {Archive::Speaking, "speaking", "Speaking.mkf"},
        {Archive::Help, "help", "help.mkf"},
    };
    std::vector<ArchiveJob> jobs;
    if (!variantMode) {
        // 2023 Steam 版的 Jump#8 把四张经典地图名改成了「關卡一..四」。游戏内
        // 规则仍以 2001 原版的 TAIWAN/CHINA/JAPAN/U.S.A. 为准，因此 Jump 资源
        // 优先使用经典版（显式 --classic-jump，或同级的 Rich4 CD 目录）。
        if (classicJump.empty()) {
            const std::string candidate = gameDir + "/../Rich4/jump.mkf";
            FILE *probe = openFileUtf8(candidate, L"rb");
            if (probe) {
                std::fclose(probe);
                classicJump = candidate;
            }
        }
        for (const ArchiveDef &d : kArchives) {
            std::string mkf = gameDir + "/" + d.file;
            if (d.id == Archive::Jump && !classicJump.empty()) mkf = classicJump;
            jobs.push_back({d.id, mkf, "", true});
        }
    } else {
        std::string want = archivesCsv.empty() ? "all" : lowerAscii(archivesCsv);
        for (const ArchiveDef &d : kArchives) {
            bool selected = want == "all" || ("," + want + ",").find(std::string(",") + d.name + ",") != std::string::npos;
            if (selected) jobs.push_back({d.id, gameDir + "/" + d.file, "", true});
        }
        for (const auto &e : extraArchives) jobs.push_back({Archive::Data, e.second, lowerAscii(e.first), false});
    }
    bool ok = true;
    int identicalTotal = 0;
    for (const ArchiveJob &j : jobs) {
        int identical = 0;
        ok = processArchive(j, targetRoot, manifest, useBaseline ? &baseline : nullptr, &identical) && ok;
        identicalTotal += identical;
    }
    std::fclose(manifest);
    if (variantMode) {
        std::printf("variant %s: identical=%d\n", variant.c_str(), identicalTotal);
        return ok ? 0 : 1;
    }

    // Loose game files: icon, MIDI, UI WAVs.
    std::error_code ec;
    std::vector<std::string> looseDirs = {gameDir};
    if (!looseDir.empty()) looseDirs.push_back(looseDir);
    std::set<std::string> copiedTargets;
    for (const std::string &dir : looseDirs) {
        for (auto &e : fs::directory_iterator(fs::path(utf8ToWideLocal(dir)), ec)) {
            if (!e.is_regular_file()) continue;
            std::string name = wideToUtf8Local(e.path().filename().wstring());
            std::string low = lowerAscii(name);
            std::string src = dir + "/" + name;
            std::string dst;
            if (low == "rich4.ico" || low == "earth.ico") {
                dst = outRoot + "/icons/" + low;
            } else if (low.size() >= 4 && low.substr(low.size() - 4) == ".mid") {
                const char *role = midiRole(low);
                dst = outRoot + "/audio/midi/" + (role ? role : low);
            } else if (low == "instok.wav" || low == "instsel.wav") {
                dst = outRoot + "/audio/ui/" + low;
            } else if (low == "midi.txt") {
                dst = outRoot + "/audio/midi/original_order.txt";
            } else if (low.size() >= 4 && low.substr(low.size() - 4) == ".avi") {
                dst = outRoot + "/video/stubs/" + low;
            }
            if (!dst.empty() && copiedTargets.insert(dst).second) copyFile(src, dst);
        }
    }
    extractProjectionTables(gameDir + "/Rich4.exe", outRoot + "/tables");

    // Optional companion media (high-quality AVI + OGG music).
    if (!mediaDir.empty()) {
        for (auto &e : fs::directory_iterator(fs::path(utf8ToWideLocal(mediaDir)), ec)) {
            if (!e.is_regular_file()) continue;
            std::string name = wideToUtf8Local(e.path().filename().wstring());
            if (lowerAscii(name).size() >= 4 && lowerAscii(name).substr(lowerAscii(name).size() - 4) == ".avi")
                copyFile(mediaDir + "/" + name, outRoot + "/video/high_quality/" + lowerAscii(name));
        }
        const std::string music = mediaDir + "/Music";
        for (auto &e : fs::directory_iterator(fs::path(utf8ToWideLocal(music)), ec)) {
            if (!e.is_regular_file()) continue;
            std::string name = wideToUtf8Local(e.path().filename().wstring());
            if (lowerAscii(name).size() >= 4 && lowerAscii(name).substr(lowerAscii(name).size() - 4) == ".ogg")
                copyFile(music + "/" + name, outRoot + "/audio/ogg/" + name);
            else if (lowerAscii(name) == "tracklen.nfo")
                copyFile(music + "/" + name, outRoot + "/audio/ogg/" + name);
        }
    }
    std::printf("done: %s\n", ok ? "ok" : "partial");
    return ok ? 0 : 1;
}
