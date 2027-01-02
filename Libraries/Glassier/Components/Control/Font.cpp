#include <Glassier/Components/Font.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Text/Fonts.h>

#include "../../Platform/Icu.h"
#include "../../Text/Utf8.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace Glassier::Components {

namespace {

struct StyleFont {
    double pointSize;
    FontWeight weight, bold;
};
//@re D CoreText kTypeHierarchySpecMac
constexpr std::array<StyleFont, 11> kStyles{{
    {26.0, FontWeight::Regular, FontWeight::Bold},
    {22.0, FontWeight::Regular, FontWeight::Bold},
    {17.0, FontWeight::Regular, FontWeight::Bold},
    {15.0, FontWeight::Regular, FontWeight::Semibold},
    {13.0, FontWeight::Bold, FontWeight::Heavy},
    {11.0, FontWeight::Regular, FontWeight::Semibold},
    {13.0, FontWeight::Regular, FontWeight::Semibold},
    {12.0, FontWeight::Regular, FontWeight::Semibold},
    {10.0, FontWeight::Regular, FontWeight::Semibold},
    {10.0, FontWeight::Regular, FontWeight::Semibold},
    {10.0, FontWeight::Medium, FontWeight::Bold},
}};

// By style, then from the smallest size of the person's to the largest.
using StyleSizes = std::array<std::array<std::uint8_t, 12>, 11>;
//@re D CoreText kTypeHierarchySpecMac
constexpr StyleSizes kMacSizes{{
    {23, 24, 25, 26, 27, 28, 30, 34, 36, 38, 40, 42},
    {19, 20, 21, 22, 23, 25, 27, 33, 38, 43, 48, 53},
    {14, 15, 16, 17, 18, 19, 20, 23, 28, 33, 40, 47},
    {12, 13, 14, 15, 16, 17, 18, 21, 23, 28, 33, 40},
    {10, 11, 12, 13, 14, 15, 16, 20, 24, 29, 35, 42},
    {8, 9, 10, 11, 12, 13, 14, 18, 21, 25, 30, 36},
    {10, 11, 12, 13, 14, 15, 16, 20, 24, 29, 35, 42},
    {9, 10, 11, 12, 13, 14, 16, 20, 24, 28, 32, 36},
    {7, 8, 9, 10, 11, 12, 13, 16, 18, 20, 24, 28},
    {7, 8, 9, 10, 11, 12, 13, 16, 18, 20, 24, 28},
    {7, 8, 9, 10, 11, 12, 13, 16, 18, 20, 24, 28},
}};
// The iPhone's (CoreText 24B156, FindTextStyle's table for the platform -1).
//@re D CoreText FindTextStyle
constexpr StyleSizes kPhoneSizes{{
    {31, 32, 33, 34, 36, 38, 40, 44, 48, 52, 56, 60},
    {25, 26, 27, 28, 30, 32, 34, 38, 43, 48, 53, 58},
    {19, 20, 21, 22, 24, 26, 28, 34, 39, 44, 50, 56},
    {17, 18, 19, 20, 22, 24, 26, 31, 37, 43, 49, 55},
    {14, 15, 16, 17, 19, 21, 23, 28, 33, 40, 47, 53},
    {12, 13, 14, 15, 17, 19, 21, 25, 30, 36, 42, 49},
    {14, 15, 16, 17, 19, 21, 23, 28, 33, 40, 47, 53},
    {13, 14, 15, 16, 18, 20, 22, 26, 32, 38, 44, 51},
    {12, 12, 12, 13, 15, 17, 19, 23, 27, 33, 38, 44},
    {11, 11, 11, 12, 14, 16, 18, 22, 26, 32, 37, 43},
    {11, 11, 11, 11, 13, 15, 17, 20, 24, 29, 34, 40},
}};

//@re D CoreText FindTextStyle
FontWeight StyleWeight(TextStyle style, InterfaceIdiom idiom) {
    if (idiom == InterfaceIdiom::Mac) return kStyles.at(static_cast<std::size_t>(style)).weight;
    return style == TextStyle::Headline ? FontWeight::Semibold : FontWeight::Regular;
}

} // namespace

//@re D CoreText FindTextStyle
double TextStyleSize(TextStyle style, InterfaceIdiom idiom, DynamicTypeSize size) {
    return (idiom == InterfaceIdiom::Phone ? kPhoneSizes : kMacSizes).at(static_cast<std::size_t>(style)).at(static_cast<std::size_t>(size));
}

//@re D SwiftUICore Font.system(size:weight:design:)
Font Font::System(double pointSize, FontWeight weight, FontDesign design) { return {pointSize, {.weight = weight, .design = design}}; }

//@re D SwiftUICore Font.system(_:design:weight:)
Font Font::System(TextStyle style, FontDesign design) {
    const StyleFont& known = kStyles.at(static_cast<std::size_t>(style));
    return {known.pointSize, {.weight = known.weight, .design = design}, style};
}

//@re D SwiftUICore Font.custom(_:size:)
Font Font::Custom(const std::string& name, double pointSize) { return {pointSize, {.custom = Text::FontNamed(name)}}; }

//@re D SwiftUICore Font.weight(_:)
Font Font::Weight(FontWeight weight) const {
    Font font = *this;
    font.face.weight = weight, font.weighted = true;
    return font;
}

//@re D CoreText FindTextStyle
Font Font::Bold() const {
    Font font = *this;
    font.face.weight = style && !weighted ? kStyles.at(static_cast<std::size_t>(*style)).bold : std::max(face.weight, FontWeight::Bold);
    font.weighted = true;
    return font;
}

//@re D SwiftUICore Font.italic()
Font Font::Italic() const {
    Font font = *this;
    font.face.italic = true;
    return font;
}

//@re D SwiftUICore Font.monospaced()
Font Font::Monospaced() const { return Design(FontDesign::Monospaced); }

//@own: the font in another of the system's designs
Font Font::Design(FontDesign design) const {
    Font font = *this;
    font.face.design = design;
    return font;
}

//@re D SwiftUICore Font.monospacedDigit()
Font Font::MonospacedDigit() const {
    Font font = *this;
    font.face.digits = 1;
    return font;
}

//@re D SwiftUICore Font.platformFont(in:modifiers:overrideContextModifiers:)
Font EnvironmentFont(std::optional<double> pointSize) {
    Font font = pointSize ? Font::System(*pointSize) : Runtime::Env<FontKey>().value_or(Font::Body());
    if (font.style) {
        const InterfaceIdiom idiom = Runtime::Env<InterfaceIdiomKey>();
        font.pointSize = TextStyleSize(*font.style, idiom, Runtime::Env<DynamicTypeSizeKey>());
        if (!font.weighted) font.face.weight = StyleWeight(*font.style, idiom);
    }
    const FontChanges changes = Runtime::Env<FontChangesKey>();
    if (changes.weight) font = font.Weight(*changes.weight);
    if (changes.design) font = font.Design(*changes.design);
    if (changes.bold) font = font.Bold();
    if (changes.italic) font = font.Italic();
    if (changes.monospaced) font = font.Monospaced();
    if (changes.monospacedDigit) font = font.MonospacedDigit();
    font.face.kerning = Runtime::Env<KerningKey>();
    return font;
}

//@re D SwiftUICore String.caseConvertedIfNeeded(_:)
std::string CaseConverted(const std::string& utf8, TextCase to) {
    std::vector<UChar> wide;
    for (std::size_t i = 0; i < utf8.size();) {
        const char32_t c = Text::NextCharacter(utf8, i);
        if (c >= 0x10000) wide.push_back(static_cast<UChar>(0xD7C0 + (c >> 10))), wide.push_back(static_cast<UChar>(0xDC00 + (c & 0x3FF)));
        else wide.push_back(static_cast<UChar>(c));
    }
    // One letter becomes three at the most.
    std::vector<UChar> converted(wide.size() * 3 + 1);
    UErrorCode status = U_ZERO_ERROR;
    const auto convert = to == TextCase::Uppercase ? u_strToUpper : u_strToLower;
    const int32_t size = convert(converted.data(), static_cast<int32_t>(converted.size()), wide.data(), static_cast<int32_t>(wide.size()), "", &status);
    if (U_FAILURE(status)) return utf8;
    std::string out(static_cast<std::size_t>(size) * 3 + 1, '\0');
    int32_t length = 0;
    status = U_ZERO_ERROR;
    u_strToUTF8(out.data(), static_cast<int32_t>(out.size()), &length, converted.data(), size, &status);
    if (U_FAILURE(status)) return utf8;
    out.resize(static_cast<std::size_t>(length));
    return out;
}

//@re D CoreUI +[CUIVectorGlyphMutator _interpolationData]
Symbol::GlyphScalars SymbolScalars(FontWeight weight, ImageScale scale) {
    using Row = std::array<std::array<double, 2>, 9>;
    static constexpr Row kSmall{{{1.0, 0.0}, {0.7741935483870966, 0.0}, {0.3333333333333333, 0.0}, {0.0, 0.0}, {0.0, 0.18}, {0.0, 0.318}, {0.0, 0.5}, {0.0, 0.7639789473684211}, {0.0, 1.0}}};
    static constexpr Row kMedium{{{1.0680143742402992, 0.0}, {0.8679677704534828, 0.0}, {0.47740059163160353, 0.0}, {0.18209370032725572, 0.0}, {0.14843750853532175, 0.1649529780564263},
                                  {0.12263442816150573, 0.2914169278996865}, {0.08860427868299477, 0.45820271682340646}, {0.039241864054824986, 0.7001337513061651}, {-0.004885142961266188, 0.9164054336468129}}};
    static constexpr Row kLarge{{{1.1353465978260868, 0.0}, {0.9624792734922861, 0.0}, {0.624976402173913, 0.0}, {0.3697913043478261, 0.0}, {0.30034952162225337, 0.13072859799999997},
                                 {0.24711082153264766, 0.2309538564666666}, {0.1768974634434575, 0.36313499444444436}, {0.07504951544595084, 0.5548702715111109}, {0.01599637746091113, 0.7262699888888887}}};
    const auto& mix = (scale == ImageScale::Large ? kLarge : scale == ImageScale::Small ? kSmall : kMedium).at(static_cast<std::size_t>(weight));
    return {scale == ImageScale::Large ? 1.647 : scale == ImageScale::Small ? 1.0 : 1.276, mix[0], mix[1]};
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

namespace {

// What changes the environment it is described in.
template <class K>
struct ChangedView {
    Element content;
    std::function<void(typename K::Value&)> change;
    //@own: the key's value here, changed for the content
    Element body() const {
        typename K::Value value = Env<K>();
        change(value);
        return Element(content).Environment<K>(std::move(value));
    }
};

//@own: a change of the fonts below
Element Changed(Element content, std::function<void(Components::FontChanges&)> change) { return ChangedView<Components::FontChangesKey>{std::move(content), std::move(change)}; }

//@own: the colours in the place of the levels'
Element Styled(Element content, std::array<Color, 3> colors, std::uint8_t count) {
    return std::move(content).Environment<Components::ForegroundStylesKey>(Components::ForegroundStyles{colors, count, 0});
}

} // namespace

//@re D SwiftUICore View.font(_:)
Element Element::Font(const Components::Font& font) && { return std::move(*this).Environment<Components::FontKey>(font); }

//@re D SwiftUICore View.dynamicTypeSize(_:)
Element Element::DynamicTypeSize(Components::DynamicTypeSize size) && { return std::move(*this).Environment<Components::DynamicTypeSizeKey>(size); }

// The bold around it is no longer the last word.
//@re D SwiftUICore View.fontWeight(_:)
Element Element::FontWeight(Text::FontWeight weight) && {
    return Changed(std::move(*this), [weight](Components::FontChanges& changes) { changes.weight = weight, changes.bold = false; });
}

// The monospaced around it is no longer the last word.
//@re D SwiftUICore View.fontDesign(_:)
Element Element::FontDesign(Text::FontDesign design) && {
    return Changed(std::move(*this), [design](Components::FontChanges& changes) { changes.design = design, changes.monospaced = false; });
}

//@re D SwiftUICore View.bold(_:)
Element Element::Bold(bool on) && { return Changed(std::move(*this), [on](Components::FontChanges& changes) { changes.bold = on; }); }

//@re D SwiftUICore View.italic(_:)
Element Element::Italic(bool on) && { return Changed(std::move(*this), [on](Components::FontChanges& changes) { changes.italic = on; }); }

//@re D SwiftUICore View.monospaced(_:)
Element Element::Monospaced(bool on) && { return Changed(std::move(*this), [on](Components::FontChanges& changes) { changes.monospaced = on; }); }

//@re D SwiftUICore View.monospacedDigit()
Element Element::MonospacedDigit() && { return Changed(std::move(*this), [](Components::FontChanges& changes) { changes.monospacedDigit = true; }); }

//@re D SwiftUICore View.underline(_:pattern:color:)
Element Element::Underline(bool on, std::optional<Color> color) && { return std::move(*this).Environment<Components::UnderlineKey>({on, color}); }

//@re D SwiftUICore View.strikethrough(_:pattern:color:)
Element Element::Strikethrough(bool on, std::optional<Color> color) && { return std::move(*this).Environment<Components::StrikethroughKey>({on, color}); }

//@re D SwiftUICore View.kerning(_:)
Element Element::Kerning(double points) && { return std::move(*this).Environment<Components::KerningKey>(points); }

//@re D SwiftUICore View.lineSpacing(_:)
Element Element::LineSpacing(double points) && { return std::move(*this).Environment<Components::LineSpacingKey>(points); }

//@re D SwiftUICore View.textCase(_:)
Element Element::TextCase(std::optional<Components::TextCase> to) && { return std::move(*this).Environment<Components::TextCaseKey>(to); }

//@re D SwiftUICore View.foregroundStyle(_:)
Element Element::ForegroundStyle(const Color& primary) && { return Styled(std::move(*this), {primary}, 1); }

//@re D SwiftUICore View.foregroundStyle(_:_:)
Element Element::ForegroundStyle(const Color& primary, const Color& secondary) && { return Styled(std::move(*this), {primary, secondary}, 2); }

//@re D SwiftUICore View.foregroundStyle(_:_:_:)
Element Element::ForegroundStyle(const Color& primary, const Color& secondary, const Color& tertiary) && { return Styled(std::move(*this), {primary, secondary, tertiary}, 3); }

//@re D SwiftUICore HierarchicalShapeStyle._apply(to:)
Element Element::ForegroundStyle(Components::HierarchicalLevel level) && {
    return ChangedView<Components::ForegroundStylesKey>{std::move(*this), [level](Components::ForegroundStyles& styles) { styles.offset = static_cast<std::uint8_t>(styles.offset + static_cast<std::uint8_t>(level)); }};
}

} // namespace Glassier::Runtime
