#include "assets.h"
#include "fsutil.h"

namespace r4 {

static const char *kArchiveNames[(int)Archive::Count] = {
    "Data.mkf", "map.mkf", "Panel.mkf", "Effect.mkf", "jump.mkf", "Speaking.mkf", "help.mkf",
};
static const char *kArchiveDirNames[(int)Archive::Count] = {
    "data", "map", "panel", "effect", "jump", "speaking", "help",
};

static bool fileExistsUtf8(const std::string &path) {
    FILE *f = openFileUtf8(path, L"rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

bool Assets::open(const std::string &gameDir, std::string *error) {
    close();
    m_gameDir = gameDir;
    std::string dir = gameDir;
    if (!dir.empty() && dir.back() != '/' && dir.back() != '\\') dir += '/';

    // Extracted asset tree: <gameDir>/archives/<name>/index.tsv (or
    // <gameDir>/<name>/index.tsv when gameDir already is the archives root).
    std::string archivesDir;
    if (fileExistsUtf8(dir + "archives/data/index.tsv")) {
        archivesDir = dir + "archives/";
    } else if (fileExistsUtf8(dir + "data/index.tsv")) {
        archivesDir = dir;
    }

    // Data/map/Panel are mandatory for the board; the rest are optional for now.
    bool required[(int)Archive::Count] = {true, true, true, false, false, false, false};
    for (int i = 0; i < (int)Archive::Count; ++i) {
        std::string err;
        bool ok;
        if (!archivesDir.empty()) {
            ok = m_archives[i].openDirectory(archivesDir + kArchiveDirNames[i], &err);
        } else {
            ok = m_archives[i].open(dir + kArchiveNames[i], &err);
        }
        if (!ok && required[i]) {
            std::string what = archivesDir.empty() ? std::string(kArchiveNames[i])
                                                   : std::string("archives/") + kArchiveDirNames[i];
            if (error) *error = "failed to open " + what + ": " + err;
            close();
            return false;
        }
        if (!ok) {
            // Optional archive missing: keep going, frame() will report null.
        }
    }
    return true;
}

void Assets::close() {
    for (auto &a : m_archives) a.close();
    clearCache();
    m_gameDir.clear();
}

void Assets::clearCache() {
    m_sprites.clear();
    m_frames.clear();
    m_flcs.clear();
    m_raws.clear();
}

const SpriteResource *Assets::sprite(Archive a, int res) {
    const MkfArchive &ar = m_archives[(int)a];
    if (!ar.isOpen() || res < 0 || res >= ar.resourceCount()) return nullptr;
    uint64_t key = ((uint64_t)(int)a << 32) | (uint32_t)res;
    auto it = m_sprites.find(key);
    if (it == m_sprites.end()) {
        auto sr = std::make_unique<SpriteResource>();
        if (ar.readResource(res, sr->raw)) {
            sr->set = parseSpriteSet(sr->raw.data(), sr->raw.size());
            sr->valid = sr->set.valid;
        }
        it = m_sprites.emplace(key, std::move(sr)).first;
    }
    const SpriteResource *sr = it->second.get();
    return sr->valid ? sr : nullptr;
}

const Image *Assets::frame(Archive a, int res, int frame, int32_t ownerRgb) {
    const SpriteResource *sr = sprite(a, res);
    if (!sr || frame < 0 || frame >= (int)sr->set.frames.size()) return nullptr;
    uint64_t key = ((uint64_t)(int)a << 32) | (uint32_t)res;
    FrameKey fk;
    fk.sprite = key;
    fk.frame = (uint32_t)frame;
    fk.owner = ownerRgb < 0 ? 0u : (uint32_t)ownerRgb + 1u;
    auto it = m_frames.find(fk);
    if (it != m_frames.end()) return &it->second;
    Image img;
    if (!decodeSpriteFrame(sr->raw.data(), sr->raw.size(), sr->set, frame, img, ownerRgb)) return nullptr;
    auto ins = m_frames.emplace(fk, std::move(img));
    return &ins.first->second;
}

const SpriteFrame *Assets::frameInfo(Archive a, int res, int frame) {
    const SpriteResource *sr = sprite(a, res);
    if (!sr || frame < 0 || frame >= (int)sr->set.frames.size()) return nullptr;
    return &sr->set.frames[frame];
}

const FlcAnimation *Assets::flc(Archive a, int res) {
    const MkfArchive &ar = m_archives[(int)a];
    if (!ar.isOpen() || res < 0 || res >= ar.resourceCount()) return nullptr;
    uint64_t key = ((uint64_t)(int)a << 32) | (uint32_t)res;
    auto it = m_flcs.find(key);
    if (it == m_flcs.end()) {
        auto anim = std::make_unique<FlcAnimation>();
        std::vector<uint8_t> buf;
        if (ar.readResource(res, buf)) decodeFlc(buf.data(), buf.size(), *anim);
        it = m_flcs.emplace(key, std::move(anim)).first;
    }
    const FlcAnimation *f = it->second.get();
    return f->frameCount > 0 && !f->frames.empty() ? f : nullptr;
}

const Image *Assets::raw555(Archive a, int res, int w, int h) {
    const MkfArchive &ar = m_archives[(int)a];
    if (!ar.isOpen() || res < 0 || res >= ar.resourceCount() || w <= 0 || h <= 0) return nullptr;
    uint64_t key = ((uint64_t)(int)a << 40) | ((uint64_t)(uint32_t)res << 8) | 0x5u;
    auto it = m_raws.find(key);
    if (it == m_raws.end()) {
        Image img;
        std::vector<uint8_t> buf;
        if (ar.readResource(res, buf) && buf.size() >= (size_t)w * h * 2) {
            img.resize(w, h);
            const uint8_t *p = buf.data();
            for (int i = 0; i < w * h; ++i) {
                uint16_t v = (uint16_t)(p[0] | (p[1] << 8));
                p += 2;
                uint32_t r = (v >> 10) & 31u, g = (v >> 5) & 31u, b = v & 31u;
                r = (r << 3) | (r >> 2);
                g = (g << 3) | (g >> 2);
                b = (b << 3) | (b >> 2);
                img.px[i] = 0xFF000000u | (r << 16) | (g << 8) | b;
            }
        }
        it = m_raws.emplace(key, std::move(img)).first;
    }
    return it->second.empty() ? nullptr : &it->second;
}

} // namespace r4
