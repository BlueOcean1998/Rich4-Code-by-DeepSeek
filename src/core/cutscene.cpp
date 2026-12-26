// R4CUTV1 cutscene reader.  JPEG decoding uses Windows Imaging Component,
// present on every Windows 10/11 installation.
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>
#include <objbase.h>

#include "core/cutscene.h"
#include "core/fsutil.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace r4 {

static constexpr uint32_t kMaxCutsceneFrames = 200000;

static uint32_t readU32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

bool Cutscene::load(const std::string &basePath, std::string *error) {
    unload();
    const std::string path = basePath + ".r4v";
    FILE *f = openFileUtf8(path, L"rb");
    if (!f) {
        if (error) *error = "cannot open " + path;
        return false;
    }
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (size < 32) {
        std::fclose(f);
        if (error) *error = "file too small: " + path;
        return false;
    }
    m_bytes.resize((size_t)size);
    const size_t got = std::fread(m_bytes.data(), 1, m_bytes.size(), f);
    std::fclose(f);
    if (got != m_bytes.size()) {
        unload();
        if (error) *error = "short read: " + path;
        return false;
    }
    if (std::memcmp(m_bytes.data(), "R4CUTV1\0", 8) != 0) {
        unload();
        if (error) *error = "bad magic: " + path;
        return false;
    }
    const uint32_t w = readU32(m_bytes.data() + 8);
    const uint32_t h = readU32(m_bytes.data() + 12);
    const uint32_t n = readU32(m_bytes.data() + 16);
    const uint32_t fpsMilli = readU32(m_bytes.data() + 20);
    const uint32_t durationMs = readU32(m_bytes.data() + 24);
    if (w == 0 || w > 4096 || h == 0 || h > 4096 || n == 0 || n > kMaxCutsceneFrames || fpsMilli == 0) {
        unload();
        if (error) *error = "bad header: " + path;
        return false;
    }
    const size_t tableEnd = 32 + (size_t)n * 4;
    if (tableEnd > m_bytes.size()) {
        unload();
        if (error) *error = "truncated frame table: " + path;
        return false;
    }
    m_sizes.resize(n);
    size_t dataEnd = tableEnd;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t sz = readU32(m_bytes.data() + 32 + (size_t)i * 4);
        if (sz == 0 || sz > m_bytes.size() - dataEnd) {
            unload();
            if (error) *error = "bad frame size: " + path;
            return false;
        }
        m_sizes[i] = sz;
        dataEnd += sz;
    }
    m_basePath = basePath;
    m_audioPath = basePath + ".wav";
    m_dataOffset = (uint32_t)tableEnd;
    m_width = (int)w;
    m_height = (int)h;
    m_frameCount = (int)n;
    m_fpsMilli = fpsMilli;
    m_durationMs = durationMs;
    m_loaded = true;
    return true;
}

void Cutscene::unload() {
    m_loaded = false;
    m_basePath.clear();
    m_audioPath.clear();
    m_bytes.clear();
    m_sizes.clear();
    m_dataOffset = 0;
    m_width = m_height = m_frameCount = 0;
    m_fpsMilli = 10000;
    m_durationMs = 0;
}

int Cutscene::frameAt(double seconds) const {
    if (!m_loaded) return -1;
    if (seconds < 0.0) seconds = 0.0;
    const double f = seconds * (double)m_fpsMilli / 1000.0;
    if (f >= (double)(m_frameCount - 1)) return m_frameCount - 1;
    const int idx = (int)f;
    return std::clamp(idx, 0, m_frameCount - 1);
}

static IWICImagingFactory *wicFactory() {
    static IWICImagingFactory *factory = nullptr;
    static bool tried = false;
    if (tried) return factory;
    tried = true;
    // SDL does not initialize COM.  Ignore RPC_E_CHANGED_MODE when the host
    // already put this thread in a different apartment.
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    IWICImagingFactory *f = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_IWICImagingFactory, (void **)&f))) {
        factory = f;
    }
    return factory;
}

bool Cutscene::decodeFrameIndex(int index, std::vector<uint32_t> &argb, std::string *error) {
    if (!m_loaded || index < 0 || index >= m_frameCount) {
        if (error) *error = "frame out of range";
        return false;
    }
    IWICImagingFactory *factory = wicFactory();
    if (!factory) {
        if (error) *error = "WIC imaging factory unavailable";
        return false;
    }
    size_t offset = m_dataOffset;
    for (int i = 0; i < index; ++i) offset += m_sizes[(size_t)i];
    const uint32_t jpegSize = m_sizes[(size_t)index];

    IWICStream *stream = nullptr;
    IWICBitmapDecoder *decoder = nullptr;
    IWICBitmapFrameDecode *frame = nullptr;
    IWICFormatConverter *converter = nullptr;
    bool ok = false;
    const size_t expected = (size_t)m_width * (size_t)m_height;
    do {
        if (FAILED(factory->CreateStream(&stream)) || !stream) break;
        if (FAILED(stream->InitializeFromMemory(const_cast<BYTE *>(m_bytes.data() + offset), jpegSize))) break;
        if (FAILED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) ||
            !decoder) break;
        if (FAILED(decoder->GetFrame(0, &frame)) || !frame) break;
        if (FAILED(factory->CreateFormatConverter(&converter)) || !converter) break;
        if (FAILED(converter->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                         WICBitmapPaletteTypeCustom))) break;
        UINT dw = 0, dh = 0;
        if (FAILED(converter->GetSize(&dw, &dh)) || dw != (UINT)m_width || dh != (UINT)m_height) break;
        argb.resize(expected);
        if (FAILED(converter->CopyPixels(nullptr, (UINT)m_width * 4, (UINT)(expected * 4),
                                         reinterpret_cast<BYTE *>(argb.data())))) break;
        ok = true;
    } while (false);
    if (converter) converter->Release();
    if (frame) frame->Release();
    if (decoder) decoder->Release();
    if (stream) stream->Release();
    if (!ok && error) *error = "WIC JPEG decode failed";
    return ok;
}

void Cutscene::scaleTo640x480(const std::vector<uint32_t> &src, int sw, int sh, std::vector<uint32_t> &dst) {
    dst.resize(640u * 480u);
    if (sw <= 0 || sh <= 0 || src.empty()) {
        std::fill(dst.begin(), dst.end(), 0xFF000000u);
        return;
    }
    if (sw == 640 && sh == 480) {
        dst = src;
        return;
    }
    for (int y = 0; y < 480; ++y) {
        const int sy = std::min(sh - 1, y * sh / 480);
        for (int x = 0; x < 640; ++x) {
            const int sx = std::min(sw - 1, x * sw / 640);
            dst[(size_t)y * 640u + (size_t)x] = src[(size_t)sy * (size_t)sw + (size_t)sx];
        }
    }
}

} // namespace r4
