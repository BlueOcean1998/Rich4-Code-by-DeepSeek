#pragma once
// Board map data (map.mkf resources 1, 3, ..., 15): nodes, lands, facilities,
// commercials (listed companies) and landscapes. All tables are 1-based with a
// dummy entry at index 0; vectors keep that dummy so indices match the game.
#include <cstdint>
#include <string>
#include <vector>

namespace r4 {

struct MapNode {
    int16_t x = 0, y = 0;
    char name[20] = {};          // BIG5, NUL padded
    uint16_t adj[4] = {};        // neighbouring node indices, 0 = none
    uint16_t typeAndIdx = 0;     // 2001.. lands, 4001.. facilities, 6001.. companies, 8001 hospital, 8002 prison
    uint16_t typeAux = 0;        // event icon frame + 1 (map.mkf resource 24), 0 = none
    uint32_t state = 0;          // bit0-7 event id, 8-11 player masks, 12-15 npc masks, 16-23 object slot, 27-30 blocked directions, 31 water
};

struct Land {
    int16_t x = 0, y = 0;
    char name[20] = {};          // up to 19 bytes + NUL
    uint8_t tmpState = 0;        // +0x17 price-up/confiscated state
    uint8_t isChain = 0;         // +0x18
    uint8_t owner = 0;           // +0x19 (player id + 1, 0 = none)
    uint8_t level = 0;           // +0x1a 0..5
    uint8_t angle = 0;           // +0x1b facing 0..7
    uint16_t price = 0;          // +0x1c land price
    uint16_t buildCost = 0;      // +0x1e cost per level
    uint16_t toll[6] = {};       // +0x20..+0x2b
    uint32_t lastToll = 0;       // +0x2c
    uint32_t expire = 0;         // +0x30 packed date, 0 = permanent
};

struct Facility {
    int16_t x = 0, y = 0;
    char name[20] = {};
    uint8_t type = 0;            // +0x18 0 park, 1 hotel, 2 mall, 3 gas, 4 research
    uint8_t owner = 0;           // +0x19
    uint8_t level = 0;           // +0x1a
    uint8_t angle = 0;           // +0x1b
    uint8_t tmpState = 0;        // +0x1c
    uint8_t researchItem = 0;    // +0x1d
    uint8_t researchTurns = 0;   // +0x1e
    uint16_t landPrice = 0;      // +0x22
    uint16_t fee[6] = {};        // +0x24..+0x2f
    uint32_t lastFee = 0;        // +0x30
    uint32_t expire = 0;         // +0x34
};

struct Commercial {
    int16_t x = 0, y = 0;
    char name[20] = {};
    uint8_t controller = 0;      // +0x18 largest shareholder id + 1
    uint8_t stockSlot = 0;       // +0x19
    uint8_t category = 0;        // +0x1a
    uint8_t angle = 0;           // +0x1b
    uint16_t key = 0;            // +0x20 sprite resource key (map# key+38)
    uint16_t baseFee = 0;        // +0x22
    uint32_t raw24 = 0;          // +0x24
    int32_t raw28 = 0;           // +0x28
    int32_t raw2c = 0;           // +0x2c
    uint32_t raw30 = 0;          // +0x30
};

struct Landscape {
    int16_t x = 0, y = 0;
    char name[20] = {};
    int8_t angle = 0;            // +0x18
    uint8_t pad = 0;             // +0x19
    uint16_t key = 0;            // +0x1a sprite resource key (map# key+38)
};

struct MapData {
    std::vector<MapNode> nodes;        // index 0 = dummy
    std::vector<Land> lands;           // index 0 = dummy
    std::vector<Facility> facilities;  // index 0 = dummy
    std::vector<Commercial> commercials;
    std::vector<Landscape> landscapes;
    std::vector<uint8_t> raw;          // M1.41: original map block bytes (for SAVE*.DAT export)

    bool parse(const uint8_t *data, size_t size);
    void clear();
};

} // namespace r4
