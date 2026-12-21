#include "core/text.h"
#include <algorithm>
#include <cstring>
#include <map>
#include <tuple>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace r4 {

std::string utf8FromWide(const std::wstring &w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring utf8ToWide(const std::string &s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::string big5ToUtf8(const char *big5) {
    if (!big5 || !*big5) return {};
    int len = (int)std::strlen(big5);
    int n = MultiByteToWideChar(950, 0, big5, len, nullptr, 0);
    if (n <= 0) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(950, 0, big5, len, w.data(), n);
    std::string s = utf8FromWide(w);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.pop_back();
    return s;
}

namespace {

Image renderTextGdi(const std::wstring &text, int px, uint32_t rgb, bool bold, int spacing) {
    Image img;
    if (text.empty() || px <= 0) return img;

    HDC dc = CreateCompatibleDC(nullptr);
    if (!dc) return img;

    const wchar_t *faces[] = {L"MingLiU", L"\u65B0\u7D30\u660E\u9AD4", L"Microsoft JhengHei", L"SimSun", L"Microsoft YaHei"};
    HFONT font = nullptr;
    for (const wchar_t *face : faces) {
        HFONT f = CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                              OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                              DEFAULT_PITCH | FF_DONTCARE, face);
        if (!f) continue;
        HGDIOBJ old = SelectObject(dc, f);
        wchar_t got[64] = {};
        GetTextFaceW(dc, 64, got);
        SelectObject(dc, old);
        if (_wcsicmp(got, face) == 0) { font = f; break; }
        DeleteObject(f);
    }
    if (!font) {
        font = CreateFontW(-px, 0, 0, 0, bold ? FW_BOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                           OUT_TT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY,
                           DEFAULT_PITCH | FF_DONTCARE, L"Microsoft JhengHei");
    }
    if (!font) { DeleteDC(dc); return img; }
    HGDIOBJ oldFont = SelectObject(dc, font);

    TEXTMETRICW tm{};
    GetTextMetricsW(dc, &tm);
    int totalW = 0;
    for (wchar_t ch : text) {
        SIZE cs{};
        GetTextExtentPoint32W(dc, &ch, 1, &cs);
        totalW += cs.cx + spacing;
    }
    totalW -= (spacing > 0 && !text.empty()) ? spacing : 0;
    const int pad = 2;
    int w = totalW + pad * 2;
    int h = tm.tmHeight + pad * 2;
    if (w <= 0 || h <= 0) { SelectObject(dc, oldFont); DeleteObject(font); DeleteDC(dc); return img; }

    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = w;
    bmi.bmiHeader.biHeight = -h;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;
    void *bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!bmp || !bits) {
        if (bmp) DeleteObject(bmp);
        SelectObject(dc, oldFont);
        DeleteObject(font);
        DeleteDC(dc);
        return img;
    }
    HGDIOBJ oldBmp = SelectObject(dc, bmp);
    std::memset(bits, 0, (size_t)w * h * 4);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    int x = pad;
    for (wchar_t ch : text) {
        TextOutW(dc, x, pad, &ch, 1);
        SIZE cs{};
        GetTextExtentPoint32W(dc, &ch, 1, &cs);
        x += cs.cx + spacing;
    }

    img.resize(w, h, 0);
    const uint8_t *p = (const uint8_t *)bits; // BGRA, top-down rows
    for (int i = 0; i < w * h; ++i) {
        uint32_t a = std::max(p[i * 4 + 0], std::max(p[i * 4 + 1], p[i * 4 + 2]));
        if (a < 8) continue;
        if (a > 255) a = 255;
        img.px[i] = (a << 24) | (rgb & 0xFFFFFFu);
    }

    SelectObject(dc, oldBmp);
    DeleteObject(bmp);
    SelectObject(dc, oldFont);
    DeleteObject(font);
    DeleteDC(dc);
    return img;
}

} // namespace

const Image &textImage(const std::string &utf8, int px, uint32_t rgb, bool bold, int letterSpacing) {
    static std::map<std::tuple<std::string, int, uint32_t, bool, int>, Image> cache;
    auto key = std::make_tuple(utf8, px, rgb, bold, letterSpacing);
    auto it = cache.find(key);
    if (it != cache.end()) return it->second;
    Image img = renderTextGdi(utf8ToWide(utf8), px, rgb, bold, letterSpacing);
    return cache.emplace(std::move(key), std::move(img)).first->second;
}

std::string formatNumber(long long v) {
    std::string d = v < 0 ? "-" + std::to_string(-v) : std::to_string(v);
    std::string out;
    for (size_t i = 0; i < d.size(); ++i) {
        if (i > 0 && (d.size() - i) % 3 == 0) out.push_back(',');
        out.push_back(d[i]);
    }
    return out;
}

std::string formatCurrency(long long v) {
    return "$" + formatNumber(v);
}

} // namespace r4
