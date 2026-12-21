#pragma once
// UTF-8 path helpers for Windows (fopen does not understand UTF-8 on Windows).
#include <cstdio>
#include <filesystem>
#include <string>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

namespace r4 {

inline std::string wideToUtf8(const wchar_t *w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string s((size_t)n - 1, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
    return s;
}

} // namespace r4
#endif

namespace r4 {

inline FILE *openFileUtf8(const std::string &utf8Path, const wchar_t *mode) {
    std::filesystem::path p(std::u8string(utf8Path.begin(), utf8Path.end()));
    return _wfopen(p.c_str(), mode);
}

} // namespace r4
