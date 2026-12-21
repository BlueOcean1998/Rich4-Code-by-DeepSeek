#pragma once
// Asset cache: owns the game's MKF archives and caches decoded SPR/SMP frames.
#include "gfx.h"
#include "mkf.h"
#include "sprites.h"
#include "flc.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace r4 {

enum class Archive {
    Data = 0,   // Data.mkf: characters, buildings, objects
    Map,        // map.mkf:  ground (even), map data (odd), nodes/land sprites
    Panel,      // Panel.mkf: UI, fonts, dice, events
    Effect,     // Effect.mkf
    Jump,       // jump.mkf
    Speaking,   // Speaking.mkf
    Help,       // help.mkf
    Count
};

class Assets {
public:
    // `gameDir` is the folder containing Data.mkf, map.mkf, Panel.mkf...
    bool open(const std::string &gameDir, std::string *error = nullptr);
    void close();

    MkfArchive &archive(Archive a) { return m_archives[(int)a]; }
    const MkfArchive &archive(Archive a) const { return m_archives[(int)a]; }

    // Returns the parsed sprite resource (cached). nullptr if missing/invalid.
    const SpriteResource *sprite(Archive a, int res);

    // Returns a cached decoded frame. ownerRgb < 0 keeps the palette's entry
    // 255 as-is; otherwise palette entry 255 is replaced by that 0xRRGGBB color
    // (the building owner outline color).
    const Image *frame(Archive a, int res, int frame, int32_t ownerRgb = -1);

    // Returns the decoded frame's anchor (the chunk x,y). nullptr if missing.
    const SpriteFrame *frameInfo(Archive a, int res, int frame);

    // Decoded FLI/FLC animation resource (cached). nullptr if invalid.
    const FlcAnimation *flc(Archive a, int res);

    // Decoded raw 16bpp RGB555 image (Data#571..600 card arts). Cached.
    const Image *raw555(Archive a, int res, int w, int h);

    void clearCache();

private:
    struct FrameKey {
        uint64_t sprite = 0;
        uint32_t frame = 0;
        uint32_t owner = 0; // ownerRgb+1, 0 = keep palette
        bool operator<(const FrameKey &o) const {
            if (sprite != o.sprite) return sprite < o.sprite;
            if (frame != o.frame) return frame < o.frame;
            return owner < o.owner;
        }
    };

    MkfArchive m_archives[(int)Archive::Count];
    std::map<uint64_t, std::unique_ptr<SpriteResource>> m_sprites;
    std::map<FrameKey, Image> m_frames;
    std::map<uint64_t, std::unique_ptr<FlcAnimation>> m_flcs;
    std::map<uint64_t, Image> m_raws;
    std::string m_gameDir;
};

} // namespace r4
