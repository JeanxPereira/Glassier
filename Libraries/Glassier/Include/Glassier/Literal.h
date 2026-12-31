#pragma once

#include <algorithm>
#include <cstddef>
#include <string_view>

namespace Glassier {

// A string literal as a template's argument.
template <std::size_t kSize>
struct Literal {
    char text[kSize];
    consteval Literal(const char (&from)[kSize]) { std::copy_n(from, kSize, text); }
    constexpr std::string_view View() const { return {text, kSize - 1}; }
};

} // namespace Glassier
