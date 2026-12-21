#pragma once
// Text rendering helpers: GDI based text rasterisation into RGBA mask images
// (the original game draws its UI text with the Windows GDI "MingLiU" face),
// Big5 -> UTF-8 conversion for map names and number formatting.
#include "core/gfx.h"
#include <string>

namespace r4 {

std::string utf8FromWide(const std::wstring &w);
std::wstring utf8ToWide(const std::string &s);
// Converts a Big5 (CP950) NUL terminated string to UTF-8. Trailing spaces are trimmed.
std::string big5ToUtf8(const char *big5);

// Renders one line of text with GDI and returns a cached image whose pixels
// hold coverage in the alpha channel and `rgb` in the colour channel. Use
// Framebuffer::blitBlend to draw it.
const Image &textImage(const std::string &utf8, int px, uint32_t rgb, bool bold = false, int letterSpacing = 0);

// "$" + thousands-separated integer (negative numbers follow the original
// "-,123,456" quirk because the sign is counted when inserting commas).
std::string formatCurrency(long long v);
std::string formatNumber(long long v);

} // namespace r4
