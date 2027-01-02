#pragma once

#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Text/TextFace.h>
#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>

// SwiftUI's Font on macOS 27, and what the views around a text say of how it is written (Notes: SwiftUICore\VisualModifiers26B131.md): Element::Font,
// FontWeight, Bold, Italic, Underline, Kerning, LineSpacing, TextCase, ForegroundStyle. What a text says of itself wins over them.
// The line a style has in CoreText is the font's leading, which SwiftUI measures a Text without (SwiftUICore 0x190c2c2dc).
//
// Open seams: UnderlinePatterns (the dashes' lengths are not read; a line is solid).
namespace Glassier::Components {

using Text::FontDesign;
using Text::FontWeight;

// Font.TextStyle; a font of one is at the size the Mac has it until a text is described with it.
enum class TextStyle : std::uint8_t { LargeTitle, Title, Title2, Title3, Headline, Subheadline, Body, Callout, Footnote, Caption, Caption2 };

struct Font {
    double pointSize = 13.0;
    Text::TextFace face;
    std::optional<TextStyle> style = {};   // the style it is of: a text takes its size from the idiom and the person's size (Idiom.h)
    bool weighted = false;                 // a weight of its own in place of the style's
    bool operator==(const Font&) const = default;

    static Font System(double pointSize, FontWeight weight = FontWeight::Regular, FontDesign design = FontDesign::Default);
    static Font System(TextStyle style, FontDesign design = FontDesign::Default);
    // A font of the machine's or one the program has registered (Text::RegisterFonts), by its family or by a face's name; the system's where there is
    // none. Its first use reads the names of the machine's fonts.
    static Font Custom(const std::string& name, double pointSize);
    static Font LargeTitle() { return System(TextStyle::LargeTitle); }
    static Font Title() { return System(TextStyle::Title); }
    static Font Title2() { return System(TextStyle::Title2); }
    static Font Title3() { return System(TextStyle::Title3); }
    static Font Headline() { return System(TextStyle::Headline); }
    static Font Subheadline() { return System(TextStyle::Subheadline); }
    static Font Body() { return System(TextStyle::Body); }
    static Font Callout() { return System(TextStyle::Callout); }
    static Font Footnote() { return System(TextStyle::Footnote); }
    static Font Caption() { return System(TextStyle::Caption); }
    static Font Caption2() { return System(TextStyle::Caption2); }

    Font Weight(FontWeight weight) const;
    // A style's own bold: semibold for the small ones that are regular, heavier than itself for one that is bold already.
    Font Bold() const;
    Font Italic() const;
    Font Monospaced() const;
    Font Design(FontDesign design) const;
    // Digits all as wide as each other.
    Font MonospacedDigit() const;
};

// font(_:) in the environment; none for the body's.
struct FontKey {
    using Value = std::optional<Font>;
    static Value DefaultValue() { return std::nullopt; }
};
// What fontWeight(_:), fontDesign(_:), bold(_:), italic(_:), monospaced(_:) and monospacedDigit() change of it.
struct FontChanges {
    std::optional<FontWeight> weight = {};
    std::optional<FontDesign> design = {};
    bool bold = false, italic = false, monospaced = false, monospacedDigit = false;
    bool operator==(const FontChanges&) const = default;
};
struct FontChangesKey {
    using Value = FontChanges;
    static Value DefaultValue() { return {}; }
};
// The font of the environment, or the system's at a size of the text's own, with the changes; that of the view whose body runs.
Font EnvironmentFont(std::optional<double> pointSize = {});

// kerning(_:), points after each character.
struct KerningKey {
    using Value = double;
    static Value DefaultValue() { return 0.0; }
};
// lineSpacing(_:), points between two lines past their height.
struct LineSpacingKey {
    using Value = double;
    static Value DefaultValue() { return 0.0; }
};
// textCase(_:): the texts are shown in one case.
enum class TextCase : std::uint8_t { Uppercase, Lowercase };
struct TextCaseKey {
    using Value = std::optional<TextCase>;
    static Value DefaultValue() { return std::nullopt; }
};
// The text in a case, as Unicode maps it with no language's own rules.
std::string CaseConverted(const std::string& utf8, TextCase to);

// underline(_:color:) and strikethrough(_:color:): a line under the texts and one through them, in the text's colour unless one is given.
struct TextRule {
    bool shown = false;
    std::optional<Color> color = {};
    bool operator==(const TextRule&) const = default;
};
struct UnderlineKey {
    using Value = TextRule;
    static Value DefaultValue() { return {}; }
};
struct StrikethroughKey {
    using Value = TextRule;
    static Value DefaultValue() { return {}; }
};

// foregroundStyle(_:): what the hierarchical levels are in place of the label colours. Of one colour the levels below are it at 0.5, 0.25 and 0.18; of two or
// three the last is every level from its own down. `offset`: how many levels lower each is asked for.
struct ForegroundStyles {
    std::array<Color, 3> colors = {};
    std::uint8_t count = 0;
    std::uint8_t offset = 0;
    bool operator==(const ForegroundStyles&) const = default;
};
struct ForegroundStylesKey {
    using Value = ForegroundStyles;
    static Value DefaultValue() { return {}; }
};

// The mutator's scalars of a symbol in a font's weight at an image scale.
enum class ImageScale : std::uint8_t;
Symbol::GlyphScalars SymbolScalars(FontWeight weight, ImageScale scale);

} // namespace Glassier::Components
