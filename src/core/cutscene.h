#pragma once
// Ending cutscenes decoded at development time from the original Indeo 5
// movies into MJPEG frames (.r4v) + PCM WAV.  Windows has no IV50 decoder on
// 10/11, so the rebuild plays the pre-decoded frames with WIC (always part of
// Windows 10/11) and WinMM audio.
#include <cstdint>
#include <string>
#include <vector>

namespace r4 {

class Cutscene {
public:
    Cutscene() = default;
    ~Cutscene() = default;
    Cutscene(const Cutscene &) = delete;
    Cutscene &operator=(const Cutscene &) = delete;

    // `basePath` has no extension: reads basePath + ".r4v" and reports
    // basePath + ".wav" as the soundtrack path.
    bool load(const std::string &basePath, std::string *error = nullptr);
    void unload();
    bool loaded() const { return m_loaded; }

    int width() const { return m_width; }
    int height() const { return m_height; }
    int frameCount() const { return m_frameCount; }
    double fps() const { return m_fpsMilli / 1000.0; }
    double durationSeconds() const { return m_durationMs / 1000.0; }
    const std::string &audioPath() const { return m_audioPath; }

    int frameAt(double seconds) const;
    bool decodeFrameIndex(int index, std::vector<uint32_t> &argb, std::string *error = nullptr);
    static void scaleTo640x480(const std::vector<uint32_t> &src, int sw, int sh, std::vector<uint32_t> &dst);

private:
    bool m_loaded = false;
    std::string m_basePath;
    std::string m_audioPath;
    std::vector<uint8_t> m_bytes;
    std::vector<uint32_t> m_sizes;
    uint32_t m_dataOffset = 0;
    int m_width = 0;
    int m_height = 0;
    int m_frameCount = 0;
    uint32_t m_fpsMilli = 10000;
    uint32_t m_durationMs = 0;
};

} // namespace r4
