#pragma once
// Rich4 MKF archive reader (64-bit C++ reconstruction).
// File format: see docs/mkf-format.md.
#include <cstdint>
#include <string>
#include <vector>

namespace r4 {

struct MkfResourceInfo {
    uint32_t fileOffset = 0;      // absolute offset of the 16-byte block header
    uint32_t uncompressedSize = 0;
    uint32_t storedSize = 0;
    uint32_t imageDataOffset = 0;
    uint32_t imageDataSize = 0;
};

class MkfArchive {
public:
    MkfArchive() = default;
    ~MkfArchive() = default;

    // Loads the whole archive into memory. Returns false on I/O or format error.
    bool open(const std::string &path, std::string *error = nullptr);
    // Opens an extracted asset directory containing index.tsv (index<TAB>file).
    // Resource payloads are read from disk on demand, so the runtime no longer
    // needs the original MKF archives.
    bool openDirectory(const std::string &dir, std::string *error = nullptr);
    void close();
    bool isOpen() const { return !m_bytes.empty() || m_dirCount > 0; }
    bool isDirectory() const { return m_dirCount > 0; }

    int resourceCount() const { return m_dirCount > 0 ? m_dirCount : (int)m_index.size(); }
    const std::string &path() const { return m_path; }

    MkfResourceInfo resourceInfo(int index) const;

    // Returns the decompressed resource payload (still in the game's native
    // stored pixel format; no pixel-format conversion is applied).
    bool readResource(int index, std::vector<uint8_t> &out) const;

private:
    std::string m_path;
    std::vector<uint8_t> m_bytes;   // whole archive
    std::vector<uint32_t> m_index;  // resource offsets; index i is resource i
    std::vector<std::string> m_files; // extracted mode: resource index -> filename ("" = absent)
    int m_dirCount = 0;
};

// A single frame inside a SPR/SMP resource.
struct SpriteFrame {
    int16_t width = 0;
    int16_t height = 0;
    int16_t anchorX = 0;
    int16_t anchorY = 0;
    uint32_t pixelBytes = 0;
};

struct SpriteSet {
    bool valid = false;
    bool isSmp = false;
    uint32_t startOffset = 0; // SPR: offset of the 512-byte RGB555 palette; SMP: offset of first frame
    std::vector<SpriteFrame> frames;
    // pixel data pointers are offsets into `pixelData` of the resource buffer
    std::vector<uint32_t> frameOffsets;
};

// Parses the SPR/SMP header/chunk table of an already-decompressed resource.
// `data` must stay alive while using frameOffsets. Sizes are bounds-checked.
SpriteSet parseSpriteSet(const uint8_t *data, size_t size);

} // namespace r4
