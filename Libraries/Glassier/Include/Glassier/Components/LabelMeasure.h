#pragma once

#include <Glassier/Components/SymbolReplace.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/SymbolCatalog.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/SystemFont.h>
#include <Glassier/Text/TextFace.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Content.h>

#include <array>
#include <cstddef>
#include <filesystem>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The size of a button's text label, for the Runtime's sizing. The Runtime is headless and holds no font: a measure is handed to
// it through the environment (Components\Button.h, LabelMeasureKey).
namespace Glassier::Components {

// Where a line's characters are drawn, from left to right. Empty for a line all read from left to right, whose places its caret offsets are.
struct LinePlaces {
    struct Character {
        std::size_t from = 0, to = 0;   // bytes
        double left = 0.0, right = 0.0;
        bool rightToLeft = false;
    };
    std::vector<Character> characters;
    double width = 0.0;
    bool rightToLeft = false;   // the line's own direction
};
// The caret's x before a byte of such a line: at the edge its character begins on, and past the last where the line's direction ends.
double CaretPlace(const LinePlaces& line, std::size_t at);
// The byte the caret goes before for a press at x: the nearer edge of the character there.
std::size_t IndexAtPlace(const LinePlaces& line, double x);
// What the bytes from `from` to `to` cover, as lefts and rights: more than one stretch where the direction changes among them.
std::vector<std::pair<double, double>> PlacesOf(const LinePlaces& line, std::size_t from, std::size_t to);

class LabelMeasure {
public:
    virtual ~LabelMeasure() = default;
    // The label's size in points for the system font at `pointSize`, regular weight, at the display scale `scale`; the seams the
    // answer rests on are appended to `seams`.
    virtual Size Measure(const std::string& utf8, double pointSize, double scale, std::vector<std::string>& seams) const = 0;
    // The same with a digit variant (Text::WithDigitVariant); without a font of its own a measure answers Measure's.
    virtual Size MeasureDigits(const std::string& utf8, double pointSize, double scale, std::uint8_t, std::vector<std::string>& seams) const {
        return Measure(utf8, pointSize, scale, seams);
    }
    // The caret's x in points at every byte index of a line, 0 to its size, unrounded; within a glyph's bytes the glyph's start: how
    // wide what is before it is, in the order it is read, which for what is written from right to left is not where its caret is. Without a
    // font of its own a measure answers the widths of the line's beginnings.
    virtual std::vector<double> CaretOffsets(const std::string& utf8, double pointSize, double scale) const;
    // Where a face's characters are drawn; empty without a font of its own.
    virtual LinePlaces Places(const std::string& /*utf8*/, double /*pointSize*/, const Text::TextFace& /*face*/ = {}) const { return {}; }
    // The carets of a line in a face, as CaretOffsets gives the regular's. Without a font of its own a measure answers the regular's, each character
    // with the face's kerning after it.
    virtual std::vector<double> Offsets(const std::string& utf8, double pointSize, const Text::TextFace& face, double scale) const;
    // How high a line in a face is, and the ascent of its cell: the system font's in every face of it but the serif design's, a font's own in another.
    virtual double LineHeightIn(double pointSize, const Text::TextFace& face, double scale) const;
    virtual std::optional<double> AscentIn(double pointSize, const Text::TextFace& /*face*/) const { return Ascent(pointSize, false); }
    // Of the lines under a text and through it, in points from the baseline down: the middle of each and how thick they are. Without a font of its own
    // a measure answers SFNS.ttf's.
    struct RuleMetrics {
        double underline = 0.0, through = 0.0, thickness = 0.0;
    };
    virtual RuleMetrics RulesIn(double pointSize, const Text::TextFace& face) const;
    // Where the letters of a line go through a band under its baseline, as lefts and rights (Text::LineCrossings).
    virtual std::vector<std::pair<double, double>> Crossings(const std::string& /*utf8*/, double /*pointSize*/, const Text::TextFace& /*face*/, double /*high*/, double /*low*/) const { return {}; }
    // The size of a line in a face.
    Size MeasureIn(const std::string& utf8, double pointSize, const Text::TextFace& face, double scale) const;
    // Offsets of the faces asked for most.
    std::vector<double> SemiboldOffsets(const std::string& utf8, double pointSize, double scale) const { return Offsets(utf8, pointSize, {.weight = Text::FontWeight::Semibold}, scale); }
    std::vector<double> BoldOffsets(const std::string& utf8, double pointSize, double scale) const { return Offsets(utf8, pointSize, {.weight = Text::FontWeight::Bold}, scale); }
    std::vector<double> MediumOffsets(const std::string& utf8, double pointSize, double scale) const { return Offsets(utf8, pointSize, {.weight = Text::FontWeight::Medium}, scale); }
    std::vector<double> MonospacedOffsets(const std::string& utf8, double pointSize, double scale) const { return Offsets(utf8, pointSize, {.design = Text::FontDesign::Monospaced}, scale); }
    // The line cell's ascent in points: where the baseline sits below the line's top, as LabelRasterCache::Line places it (`frame.y +
    // ascent`); nullopt when this measure holds no font (the line then has no first text baseline). `semibold` is the semibold description's.
    virtual std::optional<double> Ascent(double /*pointSize*/, bool /*semibold*/) const { return std::nullopt; }
    // The size of the SF Symbol `name` at the font's `pointSize` (medium scale, regular weight); nullopt when this measure holds no
    // symbols, and the label is then the title alone (seam "LabelSymbol").
    virtual std::optional<Size> MeasureSymbol(const std::string&, double, double, std::vector<std::string>&) const {
        return std::nullopt;
    }
    // The same at a weight and scale of the mutator (a symbol under Font.system(size:weight:)); nullopt when this measure holds no symbols.
    virtual std::optional<Size> MeasureSymbolAt(const std::string&, double, double, const Symbol::GlyphScalars&) const { return std::nullopt; }
};

// The system font measure: SFNS at the body description (13 pt, regular), shaped and sized as the template's text is
// (Window\Content.h, TextSize with the typesetter's cell), at the optical size
// and the tracking of the point size. With `symbols`, the assets root whose catalogs hold the system's symbols (Symbol::LoadSymbol), a symbol
// is measured as LabelSymbolGlyph and LabelSymbolLayout give it, Image.LayoutMetrics' content box; without it, or for a symbol
// that cannot be read, MeasureSymbol answers nullopt. `cascade`: the fonts of what the system's does not have (Text\FontCascade.h). Null and *error
// when the face cannot be read.
std::unique_ptr<LabelMeasure> MakeSystemLabelMeasure(const std::filesystem::path& font, std::string* error,
                                                     const std::filesystem::path& symbols = {}, std::shared_ptr<Text::FontCascade> cascade = nullptr);

// The label's symbol as SwiftUI asks CoreUI for it: no imageScale on the glass button's label (`.medium`, glyph size 2,
// continuous size 1.276) and the font's weight (regular, 0.0), the three masters of the system symbol `name` under the assets root `symbols` mixed.
// False and *error when the symbol cannot be read or mixed.
bool LabelSymbolGlyph(const std::filesystem::path& symbols, const std::string& name, Symbol::MixedGlyph* glyph,
                      std::string* error);
// The same mixed at `scalars`.
bool LabelSymbolGlyph(const std::filesystem::path& symbols, const std::string& name, const Symbol::GlyphScalars& scalars,
                      Symbol::MixedGlyph* glyph, std::string* error);

// Image.LayoutMetrics of the label's symbol at the display scale: its glyph point size is the font's (VectorKey.init), so the
// requested-size ratio is `pointSize` over the glyph's reference point size (-[CUINamedVectorGlyph _requestedPointSizeRatio]).
Symbol::GlyphLayout LabelSymbolLayout(const Symbol::MixedGlyph& glyph, double pointSize, double scale);

// How a line gives way when it is short of room: a menu bar's title.
struct LineSqueeze {
    bool condensed = false, squished = false;   // the semi-condensed face; Text::SquishLine
    std::optional<double> width = {};           // in points, past which it ends in an ellipsis (Text::TruncateLine)
    bool operator==(const LineSqueeze&) const = default;
};
// The regular or bold system font's description at a size for such a line, and the line of `text` in it, `face` left at the description.
Text::SystemFontDescription SqueezedDescription(const Text::FontFace& face, double pointSize, bool bold, const LineSqueeze& squeeze);
Text::ShapedLine SqueezedLine(Text::FontFace& face, const std::string& text, const Text::SystemFontDescription& description, const LineSqueeze& squeeze, const Text::TextFace& look = {});

// The files of the system font's other faces and of the fonts that are not the system's, read when a text first asks for one.
class FaceFiles {
public:
    // The file `face` is drawn from, `upright` being SFNS.ttf's; what the assets do not have is taken out of the face.
    Text::FontFace& Of(Text::FontFace& upright, const std::filesystem::path& assets, Text::TextFace& face);

private:
    struct File {
        std::unique_ptr<Text::FontFace> face;
        bool asked = false;
    };
    std::array<std::array<File, 2>, 4> system_;                                                 // by design, upright and italic
    std::map<std::string, std::unique_ptr<Text::FontFace>> custom_;                             // by file and PostScript name
    struct Matched {
        Text::FontFace* file = nullptr;   // null: no font has the name
        Text::FontWeight weight = Text::FontWeight::Regular;
    };
    std::map<std::tuple<Text::CustomFont, Text::FontWeight, bool>, Matched> matched_;
};

// A label's text rasterized: the line's pixels (the layer's x and y are the caller's to set), where the line's origin sits in
// them (RasterizeLine's), and the line cell's ascent in points.
struct LabelTextRaster {
    Window::ContentLayer layer;
    Point origin;
    double ascent = 0.0;
    double width = 0.0;   // the line's, in points
};

// A label's symbol rasterized: the glyph's pixels and its content box in points (LabelSymbolLayout's). The layer's x and y are where the pixels
// begin from the box's corner, 0 but for a symbol with something past it, as a badge is.
struct LabelSymbolRaster {
    Window::ContentLayer layer;
    Size content;
};

// A symbol on its way from others, rasterized: its pixels, x and y where they lie, and a number no other has.
struct LabelChangeRaster {
    Window::ContentLayer layer;
    std::size_t serial = 0;
};

// The painters' rasters of their labels' texts and symbols, Glassier's own: what the painter would rasterize anew on every
// frame, made once per key and kept. A text's key is the file, the look, the string, the point size, the colour and the scale;
// a symbol's the symbols' directory, the name,
// the weight's row of the mutator (`scalars`), the point size, the scale and the colour. Colours and sizes are compared bit for
// bit. Each kind keeps at most its capacity (kCapacity) of entries, the least recently used dropped first; an entry's address holds until it is
// dropped. One thread only.
class LabelRasterCache {
public:
    static constexpr std::size_t kCapacity = 32;
    explicit LabelRasterCache(std::size_t capacity = kCapacity) : capacity_(capacity) {}

    // The text in `look`, shaped and rasterized as the glass button's label is: MakeFaceDescription at `pointSize`, the title's features, its
    // tracking with the last glyph tracked, RasterizeLine at `scale` in `color`. `face` is the file of the look (FaceFiles::Of). Null when it lacks
    // every axis of the description. `stroke` over 0: the glyphs' outlines at that width in points instead of the glyphs. `squeeze`: of the regular
    // and the bold.
    LabelTextRaster* Line(Text::FontFace& face, const std::string& text, double pointSize, const Color& color, double scale, const Text::TextFace& look = {},
                          double stroke = 0.0, const LineSqueeze& squeeze = {});
    // The same in a weight alone.
    LabelTextRaster* Line(Text::FontFace& face, const std::string& text, double pointSize, const Color& color, double scale, bool semibold, bool medium = false, bool bold = false) {
        using Weight = Text::FontWeight;
        return Line(face, text, pointSize, color, scale, Text::TextFace{.weight = bold ? Weight::Bold : semibold ? Weight::Semibold : medium ? Weight::Medium : Weight::Regular});
    }
    // The symbol `name` of `bundle`'s catalog under the assets root `symbols`, mixed at `scalars`, laid out as LabelSymbolLayout lays it at `pointSize` and
    // rasterized at `scale` in `color`. Null when it cannot be read or mixed (that answer is not kept).
    // `variableValue` under 1: the layers it does not light at `unlit` of the colour, or not at all, how they are dimmed without a palette being
    // unread (seam SymbolUnlitLayers). `rightToLeft`: the symbol for that direction.
    LabelSymbolRaster* Glyph(const std::filesystem::path& symbols, const std::string& name, const Symbol::GlyphScalars& scalars,
                             double pointSize, double scale, const Color& color,
                             Symbol::SymbolBundle bundle = Symbol::SymbolBundle::System, double variableValue = 1.0, double unlit = 0.0,
                             bool hierarchical = false, bool rightToLeft = false);
    // The symbol `name` while `changes` lead to it, each symbol centred in `frame` as one at rest is. Null once they are over, or when one of the
    // symbols cannot be drawn so: the symbol is then at rest. Drawn anew each time; only the glyphs are kept.
    const LabelChangeRaster* Changing(const std::filesystem::path& symbols, const std::string& name, std::span<const SymbolChange> changes,
                                      const Symbol::GlyphScalars& scalars, double pointSize, double scale, const Color& color, const Rect& frame,
                                      Symbol::SymbolBundle bundle = Symbol::SymbolBundle::System, bool hierarchical = false, bool rightToLeft = false);

    std::size_t Rasterizations() const;   // texts and symbols rasterized so far
    std::size_t Texts() const;            // texts kept
    std::size_t Symbols() const;          // symbols kept

private:
    struct TextEntry {
        const Text::FontFace* face = nullptr;
        std::string text;
        double pointSize = 0.0, scale = 0.0;
        Color color;
        Text::TextFace look;
        double stroke = 0.0;
        LineSqueeze squeeze;
        LabelTextRaster raster;
    };
    struct SymbolEntry {
        std::filesystem::path symbols;
        std::string name;
        Symbol::SymbolBundle bundle = Symbol::SymbolBundle::System;
        Symbol::GlyphScalars scalars;
        double pointSize = 0.0, scale = 0.0, variableValue = 1.0, unlit = 0.0;
        bool hierarchical = false, rightToLeft = false;
        Color color;
        LabelSymbolRaster raster;
    };
    struct DrawingEntry {
        std::filesystem::path symbols;
        std::string name;
        Symbol::SymbolBundle bundle = Symbol::SymbolBundle::System;
        Symbol::GlyphScalars scalars;
        bool rightToLeft = false;
        SymbolDrawing drawing;
    };
    const SymbolDrawing* Drawing(const std::filesystem::path& symbols, const std::string& name, const Symbol::GlyphScalars& scalars, Symbol::SymbolBundle bundle, bool rightToLeft);
    std::size_t capacity_;
    std::list<TextEntry> texts_;
    std::list<SymbolEntry> symbols_;
    std::list<DrawingEntry> drawings_;
    LabelChangeRaster change_;
    std::size_t rasterizations_ = 0;
};

} // namespace Glassier::Components
