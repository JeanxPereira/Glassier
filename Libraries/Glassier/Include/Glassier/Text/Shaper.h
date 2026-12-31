#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

#include <Glassier/Text/FontFace.h>

namespace Glassier::Text {

// An OpenType feature applied to the whole string: value 0 off, 1 on.
struct Feature {
    std::uint32_t tag{};
    std::uint32_t value{};
};

// Every feature HarfBuzz would turn on by itself for horizontal text, set to 0.
std::vector<Feature> AllFeaturesOff();

// The feature set a caller gets when it has no reading to choose another one.
std::vector<Feature> DefaultFeatures();

// The window title's features: every feature HarfBuzz turns on for horizontal text set to 1 (the same
// 17 tags as AllFeaturesOff, which are CoreText's default-on list plus its fixed GSUB lists), then the
// features TextLayoutDefaults.md reads as off set to 0.
std::vector<Feature> TitleFeatures();

// A font's digit variant: 0 the system font; 1 monospacedDigitSystemFont (type 6 selector 0, kMonospacedNumbers: tnum on); 2 that and
// the date picker's draw feature on a system font (type 35 selector 6, kStylisticAltThreeOnSelector: ss03 on).
std::vector<Feature> WithDigitVariant(std::vector<Feature> features, std::uint8_t variant);

struct ShapeOptions {
    // Passed to HarfBuzz as is; HarfBuzz's own defaults still apply to any feature not listed,
    // which is why DefaultFeatures lists them all.
    std::span<const Feature> features;
    // Font units added to the advance of each glyph whose advance is not zero.
    double trackingUnits{};
    // Whether the last glyph takes the tracking too (the final advance of the line).
    bool trackLastGlyph{true};
    // The text's size in points: the cascade takes its fonts' optical size and tracking by it (0: the face's own optical size), and over 0 what is
    // an emoji comes from the font of Text::UseEmoji (Emoji.h), whose advances are of a size and not only of the font.
    double pointSize{};
};

// Font units of the line's face (HarfBuzz at units-per-em scale), positions relative to the pen.
struct ShapedGlyph {
    std::uint32_t glyphId{};
    std::uint32_t cluster{};   // byte index in the UTF-8 string
    double advance{};          // includes tracking
    double xOffset{}, yOffset{};
    std::shared_ptr<FontFace> face{};  // the font of the cascade the glyph is of; null: the line's
    bool emoji{};              // a glyph of the emoji font, its numbers still in the face's units
    bool rightToLeft{};        // of what is written from right to left
};

struct ShapedLine {
    std::vector<ShapedGlyph> glyphs;
    bool rightToLeft{};        // the direction of the line's first letter that has one

    double TotalAdvance() const;  // font units
};

// Shapes a UTF-8 string into glyphs from left to right, each run in the direction of its letters. With a cascade on the face (FontFace::SetCascade), what the face does not have is drawn with the fonts that
// do, and what is written from right to left is laid so: the glyphs are always in the order they are drawn, from the left. Empty line for an empty
// string.
ShapedLine Shape(const FontFace& face, std::string_view utf8, const ShapeOptions& options);

// How a line of `utf8` gives way to a width (Notes: CoreText\MenuBarSqueeze26B131.md); a left-to-right line of one glyph a character.
// CTLineCreateJustifiedLineWithOptions with no width and compression limited: every glyph but the last closes up by the font's tightest
// tracking, `floorUnits` (font units, negative) past what it has; a letter gives all of its share before itself when a space follows it.
void SquishLine(ShapedLine& line, std::string_view utf8, double floorUnits);
// CTLineCreateTruncatedLine at the end: the glyphs that leave room for `token` in `width` (font units), the spaces that would then end them
// dropped, and the token. The line itself when it fits or the token does not. `slack`: how far past the width still fits.
ShapedLine TruncateLine(const ShapedLine& line, std::string_view utf8, const ShapedLine& token, double width, double slack);

} // namespace Glassier::Text
