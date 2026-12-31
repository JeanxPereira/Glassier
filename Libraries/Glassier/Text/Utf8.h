#pragma once

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace Glassier::Text {

// The character of UTF-8 at `at`, which goes on to the next one's.
//@own: no Apple counterpart: CFString holds UTF-16
inline char32_t NextCharacter(std::string_view utf8, std::size_t& at) {
    const auto lead = static_cast<unsigned char>(utf8[at]);
    const std::size_t length = std::min<std::size_t>(lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4, utf8.size() - at);
    char32_t c = length == 1 ? lead : lead & (0x7Fu >> length);
    for (std::size_t k = 1; k < length; ++k) c = c << 6 | (static_cast<unsigned char>(utf8[at + k]) & 0x3Fu);
    at += length;
    return c;
}

} // namespace Glassier::Text
