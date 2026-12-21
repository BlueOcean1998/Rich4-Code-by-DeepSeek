#include "mapdata.h"

#include <cstring>

namespace r4 {

static inline uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static inline int16_t rd16s(const uint8_t *p) { return (int16_t)rd16(p); }
static inline uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline void copyName(char *dst, size_t dstSize, const uint8_t *src, size_t maxBytes) {
    size_t n = 0;
    while (n < maxBytes && n + 1 < dstSize && src[n]) ++n;
    std::memcpy(dst, src, n);
    dst[n] = 0;
}

void MapData::clear() {
    nodes.clear();
    lands.clear();
    facilities.clear();
    commercials.clear();
    landscapes.clear();
    raw.clear();
}

bool MapData::parse(const uint8_t *data, size_t size) {
    clear();
    if (!data || size < 10 * 4) return false;
    raw.assign(data, data + size); // M1.41: keep original bytes for export
    uint32_t h[10];
    for (int i = 0; i < 10; ++i) h[i] = rd32(data + i * 4);
    // h = {numNodes, nodesOff, numLands, landsOff, numFac|..., numCom|..., numLsc|...}
    struct Table {
        uint32_t count, off, rec;
        size_t need;
    } t[5] = {
        {h[0], h[1], 40, 40},
        {h[2], h[3], 52, 0x34},
        {h[4], h[5], 56, 0x38},
        {h[6], h[7], 52, 0x34},
        {h[8], h[9], 28, 0x1c},
    };
    for (auto &x : t) {
        if (x.count > 100000) return false;
        size_t bytes = (size_t)(x.count + 1) * x.rec;
        if ((size_t)x.off > size || x.off + bytes > size) return false;
        (void)x.need;
    }

    nodes.resize((size_t)h[0] + 1);
    for (size_t i = 0; i < nodes.size(); ++i) {
        const uint8_t *p = data + h[1] + i * 40;
        MapNode &n = nodes[i];
        n.x = rd16s(p + 0);
        n.y = rd16s(p + 2);
        copyName(n.name, sizeof n.name, p + 4, 20);
        for (int k = 0; k < 4; ++k) n.adj[k] = rd16(p + 24 + k * 2);
        n.typeAndIdx = rd16(p + 32);
        n.typeAux = rd16(p + 34);
        n.state = rd32(p + 36);
    }

    lands.resize((size_t)h[2] + 1);
    for (size_t i = 0; i < lands.size(); ++i) {
        const uint8_t *p = data + h[3] + i * 52;
        Land &l = lands[i];
        l.x = rd16s(p + 0);
        l.y = rd16s(p + 2);
        copyName(l.name, sizeof l.name, p + 4, 19);
        l.tmpState = p[0x17];
        l.isChain = p[0x18];
        l.owner = p[0x19];
        l.level = p[0x1a];
        l.angle = p[0x1b];
        l.price = rd16(p + 0x1c);
        l.buildCost = rd16(p + 0x1e);
        for (int k = 0; k < 6; ++k) l.toll[k] = rd16(p + 0x20 + k * 2);
        l.lastToll = rd32(p + 0x2c);
        l.expire = rd32(p + 0x30);
    }

    facilities.resize((size_t)h[4] + 1);
    for (size_t i = 0; i < facilities.size(); ++i) {
        const uint8_t *p = data + h[5] + i * 56;
        Facility &f = facilities[i];
        f.x = rd16s(p + 0);
        f.y = rd16s(p + 2);
        copyName(f.name, sizeof f.name, p + 4, 20);
        f.type = p[0x18];
        f.owner = p[0x19];
        f.level = p[0x1a];
        f.angle = p[0x1b];
        f.tmpState = p[0x1c];
        f.researchItem = p[0x1d];
        f.researchTurns = p[0x1e];
        f.landPrice = rd16(p + 0x22);
        for (int k = 0; k < 6; ++k) f.fee[k] = rd16(p + 0x24 + k * 2);
        f.lastFee = rd32(p + 0x30);
        f.expire = rd32(p + 0x34);
    }

    commercials.resize((size_t)h[6] + 1);
    for (size_t i = 0; i < commercials.size(); ++i) {
        const uint8_t *p = data + h[7] + i * 52;
        Commercial &c = commercials[i];
        c.x = rd16s(p + 0);
        c.y = rd16s(p + 2);
        copyName(c.name, sizeof c.name, p + 4, 20);
        c.controller = p[0x18];
        c.stockSlot = p[0x19];
        c.category = p[0x1a];
        c.angle = p[0x1b];
        c.key = rd16(p + 0x20);
        c.baseFee = rd16(p + 0x22);
        c.raw24 = rd32(p + 0x24);
        c.raw28 = (int32_t)rd32(p + 0x28);
        c.raw2c = (int32_t)rd32(p + 0x2c);
        c.raw30 = rd32(p + 0x30);
    }

    landscapes.resize((size_t)h[8] + 1);
    for (size_t i = 0; i < landscapes.size(); ++i) {
        const uint8_t *p = data + h[9] + i * 28;
        Landscape &l = landscapes[i];
        l.x = rd16s(p + 0);
        l.y = rd16s(p + 2);
        copyName(l.name, sizeof l.name, p + 4, 20);
        l.angle = (int8_t)p[0x18];
        l.pad = p[0x19];
        l.key = rd16(p + 0x1a);
    }
    return true;
}

} // namespace r4
