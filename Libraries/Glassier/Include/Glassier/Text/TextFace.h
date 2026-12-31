#pragma once

#include <cstdint>

namespace Glassier::Text {

// SwiftUI's Font.Weight, the system font's named instances from the thinnest.
enum class FontWeight : std::uint8_t { Ultralight, Thin, Light, Regular, Medium, Semibold, Bold, Heavy, Black };

// A font that is not the system's, by the number of its name (FontNamed in Text/Fonts.h).
enum class CustomFont : std::uint32_t { None = 0 };

// SwiftUI's Font.Design: the system font's own, New York, SF Rounded and SF Mono.
enum class FontDesign : std::uint8_t { Default, Serif, Rounded, Monospaced };

// Which face of the system font a text is in, and how it is set.
struct TextFace {
    FontWeight weight = FontWeight::Regular;
    bool italic = false;       // the upright without the italic's file
    FontDesign design = FontDesign::Default;   // the default without the design's file; the rounded has no italic
    std::uint8_t digits = 0;   // WithDigitVariant
    double kerning = 0.0;      // points after each character
    CustomFont custom = CustomFont::None;   // the system font when there is none of that name
    bool operator==(const TextFace&) const = default;
};

} // namespace Glassier::Text
