#pragma once

#include <Glassier/Literal.h>
#include <Glassier/Symbol/SymbolTable.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <string>
#include <string_view>

// A system symbol's name written in the code: "play.fill"_symbol. The name is looked for in Apple's catalogs while the code is compiled, so one that
// is not there is an error that names the nearest, and an older name warns of the one that took its place. What it gives is the name itself, a
// const char*, for whatever takes one.
//
// Each name used is also kept in a section of the program, kSymbolSection, one after the other with zeros between: what a program must have of the
// catalogs is read from the program itself, and never listed by hand. A name made at run time is in neither.
//
// Glassier/Symbol/Symbols.h has a constant for each name (Symbols::play_fill), for the editor to complete; it takes a second to compile.
namespace Glassier::Symbol {

consteval const KnownName* Known(std::string_view name) {
    const KnownName* const at = std::ranges::lower_bound(kKnownNames, name, {}, &KnownName::name);
    return at != std::end(kKnownNames) && at->name == name ? at : nullptr;
}

// What the compiler says of a name that is not there: of the names that sort around it, the one that shares most of its beginning and its end.
constexpr std::string Unknown(std::string_view name) {
    constexpr std::ptrdiff_t kAround = 24;
    const auto shared = [&](std::string_view other) {
        const std::size_t least = std::min(name.size(), other.size());
        std::size_t head = 0, tail = 0;
        while (head < least && name[head] == other[head]) ++head;
        while (tail < least - head && name[name.size() - 1 - tail] == other[other.size() - 1 - tail]) ++tail;
        return static_cast<std::ptrdiff_t>(2 * (head + tail)) - static_cast<std::ptrdiff_t>(std::max(name.size(), other.size()));
    };
    const KnownName* const at = std::ranges::lower_bound(kKnownNames, name, {}, &KnownName::name);
    const KnownName* const first = at - std::min(kAround, at - std::begin(kKnownNames));
    const KnownName* const last = at + std::min(kAround, std::end(kKnownNames) - at);
    const KnownName* const nearest = std::ranges::max_element(first, last, {}, [&](const KnownName& known) { return shared(known.name); });
    return "no symbol is named '" + std::string(name) + "'; the nearest is '" + std::string(nearest->name) + "'";
}

#if defined(_WIN32)
inline constexpr const char* kSymbolSection = ".glsym";
#define GLASSIER_KEPT_SYMBOL [[gnu::used, gnu::section(".glsym")]]
#else
inline constexpr const char* kSymbolSection = "glsym";
#define GLASSIER_KEPT_SYMBOL [[gnu::used, gnu::retain, gnu::section("glsym")]]
#endif

template <Literal kName>
struct Used {
    static_assert(!kNamesKnown || Known(kName.View()) != nullptr, Unknown(kName.View()));
    GLASSIER_KEPT_SYMBOL static inline constexpr Literal kText = kName;
};

#undef GLASSIER_KEPT_SYMBOL

// Its name in the warning is the older name; Known(name)->now is the one to write.
template <Literal kOlder, Literal kWrite>
[[deprecated("the symbol has a newer name")]] consteval void OlderName() {}

template <Literal kName>
consteval auto NameNow() {
    constexpr std::size_t kSize = Known(kName.View())->now.size();
    char text[kSize + 1] = {};
    std::ranges::copy(Known(kName.View())->now, text);
    return Literal<kSize + 1>(text);
}

template <Literal kName>
consteval const char* Take() {
    // Glassier's own code writes the names Apple's binaries hold, older ones too.
#if !defined(GLASSIER_OLDER_SYMBOL_NAMES)
    if constexpr (kNamesKnown && Known(kName.View()) != nullptr)
        if constexpr (!Known(kName.View())->now.empty()) OlderName<kName, NameNow<kName>()>();
#endif
    return Used<kName>::kText.text;
}

// A name as a constant of its own type: nothing is kept of it until it is used.
template <Literal kName>
struct Named {
    consteval operator const char*() const { return Take<kName>(); }
    constexpr operator std::string() const { return Take<kName>(); }
    constexpr operator std::string_view() const { return Take<kName>(); }
};

} // namespace Glassier::Symbol

namespace Glassier {

inline namespace Literals {

template <Literal kName>
consteval const char* operator""_symbol() {
    return Symbol::Take<kName>();
}

} // namespace Literals

} // namespace Glassier
