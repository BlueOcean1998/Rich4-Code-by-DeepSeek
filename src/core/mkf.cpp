#include "mkf.h"
#include "mkf_decompress.h"
#include "fsutil.h"

#include <cstdio>
#include <cstring>
#include <cstdlib>

namespace r4 {

static inline uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline int16_t rd16s(const uint8_t *p) {
    return (int16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

bool MkfArchive::open(const std::string &path, std::string *error) {
    close();
    FILE *f = openFileUtf8(path, L"rb");
    if (!f) {
        if (error) *error = "cannot open " + path;
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    long sz = std::ftell(f);
    if (sz < 16) {
        std::fclose(f);
        if (error) *error = "file too small: " + path;
        return false;
    }
    std::fseek(f, 0, SEEK_SET);
    m_bytes.resize((size_t)sz);
    size_t got = std::fread(m_bytes.data(), 1, m_bytes.size(), f);
    std::fclose(f);
    if (got != m_bytes.size()) {
        m_bytes.clear();
        if (error) *error = "short read: " + path;
        return false;
    }

    uint32_t idxOff = rd32(m_bytes.data());
    if (idxOff < 4 || idxOff > m_bytes.size() || ((m_bytes.size() - idxOff) % 4) != 0) {
        m_bytes.clear();
        if (error) *error = "bad index offset in " + path;
        return false;
    }
    size_t n = (m_bytes.size() - idxOff) / 4;
    m_index.resize(n);
    for (size_t i = 0; i < n; ++i)
        m_index[i] = rd32(m_bytes.data() + idxOff + i * 4);
    m_path = path;
    return true;
}

bool MkfArchive::openDirectory(const std::string &dir, std::string *error) {
    close();
    const std::string tsv = dir + "/index.tsv";
    FILE *f = openFileUtf8(tsv, L"rb");
    if (!f) {
        if (error) *error = "cannot open " + tsv;
        return false;
    }
    std::vector<std::string> files;
    char line[1024];
    while (std::fgets(line, sizeof line, f)) {
        if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
        char *end = nullptr;
        long idx = std::strtol(line, &end, 10);
        if (idx < 0 || idx > 1000000 || end == line || *end != '\t') continue;
        std::string name(end + 1);
        while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
        if (name.empty() || name.find("..") != std::string::npos || name.find('/') != std::string::npos ||
            name.find('\\') != std::string::npos)
            continue;
        if ((size_t)idx >= files.size()) files.resize((size_t)idx + 1);
        files[(size_t)idx] = name;
    }
    std::fclose(f);
    if (files.empty()) {
        if (error) *error = "empty or invalid " + tsv;
        return false;
    }
    m_path = dir;
    m_files = std::move(files);
    m_dirCount = (int)m_files.size();
    return true;
}

void MkfArchive::close() {
    m_bytes.clear();
    m_index.clear();
    m_files.clear();
    m_dirCount = 0;
    m_path.clear();
}

MkfResourceInfo MkfArchive::resourceInfo(int index) const {
    MkfResourceInfo info;
    if (index < 0 || index >= (int)m_index.size()) return info;
    uint32_t off = m_index[index];
    if ((size_t)off + 16 > m_bytes.size()) return info;
    const uint8_t *h = m_bytes.data() + off;
    info.fileOffset = off;
    info.uncompressedSize = rd32(h + 0);
    info.storedSize = rd32(h + 4);
    info.imageDataOffset = rd32(h + 8);
    info.imageDataSize = rd32(h + 12);
    return info;
}

bool MkfArchive::readResource(int index, std::vector<uint8_t> &out) const {
    if (m_dirCount > 0) {
        if (index < 0 || index >= m_dirCount || m_files[(size_t)index].empty()) return false;
        const std::string path = m_path + "/" + m_files[(size_t)index];
        FILE *f = openFileUtf8(path, L"rb");
        if (!f) return false;
        std::fseek(f, 0, SEEK_END);
        long sz = std::ftell(f);
        if (sz < 0) {
            std::fclose(f);
            return false;
        }
        std::fseek(f, 0, SEEK_SET);
        out.resize((size_t)sz);
        size_t got = sz > 0 ? std::fread(out.data(), 1, out.size(), f) : 0;
        std::fclose(f);
        if (got != out.size()) {
            out.clear();
            return false;
        }
        return true;
    }
    if (index < 0 || index >= (int)m_index.size()) return false;
    uint32_t off = m_index[index];
    if ((size_t)off + 16 > m_bytes.size()) return false;
    const uint8_t *h = m_bytes.data() + off;
    uint32_t uncomp = rd32(h + 0);
    uint32_t stored = rd32(h + 4);
    if (uncomp > (512u << 20) || stored > (512u << 20)) return false;
    if ((size_t)off + 16 + stored > m_bytes.size()) return false;
    const uint8_t *src = h + 16;
    out.resize(uncomp);
    if (stored == uncomp) {
        std::memcpy(out.data(), src, uncomp);
    } else {
        mkf_decompress(out.data(), src, uncomp);
    }
    return true;
}

SpriteSet parseSpriteSet(const uint8_t *data, size_t size) {
    SpriteSet s;
    if (!data || size < 12) return s;
    bool isSpr = (std::memcmp(data, "SPR\0", 4) == 0);
    bool isSmp = (std::memcmp(data, "SMP\0", 4) == 0);
    if (!isSpr && !isSmp) return s;
    uint32_t nchunk = rd32(data + 4);
    uint32_t start = rd32(data + 8);
    if (nchunk == 0 || nchunk > 100000) return s;
    if (12 + (size_t)nchunk * 12 > size) return s;
    uint64_t frameStart = isSpr ? (uint64_t)start + 512 : (uint64_t)start;
    if (frameStart > size) return s;
    s.valid = true;
    s.isSmp = isSmp;
    s.startOffset = start;
    s.frames.resize(nchunk);
    s.frameOffsets.resize(nchunk);
    uint64_t off = frameStart;
    for (uint32_t i = 0; i < nchunk; ++i) {
        const uint8_t *e = data + 12 + (size_t)i * 12;
        SpriteFrame &f = s.frames[i];
        f.width = rd16s(e + 0);
        f.height = rd16s(e + 2);
        f.anchorX = rd16s(e + 4);
        f.anchorY = rd16s(e + 6);
        f.pixelBytes = rd32(e + 8);
        s.frameOffsets[i] = (uint32_t)off;
        off += f.pixelBytes;
        if (off > size) {
            s.valid = false;
            return s;
        }
    }
    return s;
}

} // namespace r4
