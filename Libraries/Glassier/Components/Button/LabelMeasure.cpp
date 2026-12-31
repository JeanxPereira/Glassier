#include <Glassier/Components/LabelMeasure.h>

#include <Glassier/Asset/Locations.h>

#include <Glassier/Symbol/Outline.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Fonts.h>
#include <Glassier/Text/Rasterizer.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/Crossings.h>
#include <Glassier/Text/SystemFont.h>
#include <Glassier/Window/Content.h>
#include <Glassier/Window/Title.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>
#include <tuple>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a line shaped in a face, `file` left at its description
Text::ShapedLine FaceLine(Text::FontFace& file, const std::string& text, const Text::SystemFontDescription& description, const Text::TextFace& face) {
    if (!Text::ApplyDescription(description, file)) return {};
    const std::vector<Text::Feature> features = Text::WithDigitVariant(Text::TitleFeatures(), face.digits);
    Text::ShapeOptions options;
    options.features = features;
    //@re D CoreText TFont::GetAdvancesForGlyphs
    options.trackingUnits = description.trackingUnits + face.kerning * file.UnitsPerEm() / description.pointSize;
    options.trackLastGlyph = true, options.pointSize = description.pointSize;
    return Text::Shape(file, text, options);
}

class SystemLabelMeasure final : public LabelMeasure {
public:
    //@own: holds the face and the symbols' directory; the description is applied per point size
    SystemLabelMeasure(std::unique_ptr<Text::FontFace> face, std::filesystem::path symbols)
        : face_(std::move(face)), symbols_(std::move(symbols)) {}

    //@own: the symbol's content box at the font's point size, the glyph mixed once per name
    std::optional<Size> MeasureSymbol(const std::string& name, double pointSize, double scale,
                                      std::vector<std::string>&) const override {
        if (symbols_.empty()) return std::nullopt;
        const std::lock_guard<std::mutex> lock(mutex_);
        auto found = glyphs_.find(name);
        if (found == glyphs_.end()) {
            Symbol::MixedGlyph glyph;
            std::string error;
            if (!LabelSymbolGlyph(symbols_, name, &glyph, &error)) return std::nullopt;
            found = glyphs_.emplace(name, std::move(glyph)).first;
        }
        return LabelSymbolLayout(found->second, pointSize, scale).content;
    }

    //@own: the content box of the symbol mixed at a weight, once per name and weight
    std::optional<Size> MeasureSymbolAt(const std::string& name, double pointSize, double scale, const Symbol::GlyphScalars& weight) const override {
        if (symbols_.empty()) return std::nullopt;
        const std::lock_guard<std::mutex> lock(mutex_);
        const auto key = std::make_tuple(name, weight.size, weight.ultralight, weight.black);
        auto found = weighted_.find(key);
        if (found == weighted_.end()) {
            Symbol::MixedGlyph glyph;
            std::string error;
            if (!LabelSymbolGlyph(symbols_, name, weight, &glyph, &error)) return std::nullopt;
            found = weighted_.emplace(key, std::move(glyph)).first;
        }
        return LabelSymbolLayout(found->second, pointSize, scale).content;
    }

    //@own: shapes the string with the description at `pointSize` and sizes it as the template's text is sized
    Size Measure(const std::string& utf8, double pointSize, double scale, std::vector<std::string>& seams) const override {
        return MeasureDigits(utf8, pointSize, scale, 0, seams);
    }

    //@own: Measure with a digit variant's features
    Size MeasureDigits(const std::string& utf8, double pointSize, double scale, std::uint8_t digits, std::vector<std::string>&) const override {
        const std::lock_guard<std::mutex> lock(mutex_);
        const Text::TextFace face{.digits = digits};
        const Text::SystemFontDescription description = Text::MakeFaceDescription(*face_, pointSize, face);
        const Text::ShapedLine line = FaceLine(*face_, utf8, description, face);
        const double advance = line.TotalAdvance() * description.pointSize / face_->UnitsPerEm();
        return Window::TextSize(advance, Window::MakeTitleCell(Text::MakeLineMetrics(description, *face_)), scale);
    }

    // Every face of the system font has the same ascent.
    //@own: the line cell's ascent of the description LabelRasterCache::Line draws the line with
    std::optional<double> Ascent(double pointSize, bool) const override {
        const std::lock_guard<std::mutex> lock(mutex_);
        const Text::SystemFontDescription description = Text::MakeFaceDescription(*face_, pointSize, {});
        if (!Text::ApplyDescription(description, *face_)) return std::nullopt;
        return Window::MakeTitleCell(Text::MakeLineMetrics(description, *face_)).ascent;
    }

    //@own: the cell of the font's own metrics
    double LineHeightIn(double pointSize, const Text::TextFace& face, double scale) const override {
        const auto cell = CellIn(pointSize, face);
        return cell ? Window::TextSize(0.0, *cell, scale).height : LabelMeasure::LineHeightIn(pointSize, face, scale);
    }
    //@own: see LineHeightIn
    std::optional<double> AscentIn(double pointSize, const Text::TextFace& face) const override {
        const auto cell = CellIn(pointSize, face);
        return cell ? std::optional(cell->ascent) : Ascent(pointSize, false);
    }
    //@own: the pen's place at each cluster of the line shaped as Measure shapes it
    std::vector<double> CaretOffsets(const std::string& utf8, double pointSize, double scale) const override { return Offsets(utf8, pointSize, {}, scale); }
    //@own: the drawn line's glyphs, those of one character together
    LinePlaces Places(const std::string& utf8, double pointSize, const Text::TextFace& asked) const override {
        // The first letter written from right to left, U+0590, begins with 0xD6.
        if (std::ranges::none_of(utf8, [](char c) { return static_cast<unsigned char>(c) >= 0xD6; })) return {};
        const std::lock_guard<std::mutex> lock(mutex_);
        Text::TextFace face = asked;
        Text::FontFace& file = files_.Of(*face_, symbols_, face);
        const Text::ShapedLine shaped = FaceLine(file, utf8, Text::MakeFaceDescription(file, pointSize, face), face);
        if (std::ranges::none_of(shaped.glyphs, &Text::ShapedGlyph::rightToLeft)) return {};
        LinePlaces line;
        line.rightToLeft = shaped.rightToLeft;
        std::vector<std::size_t> begins{utf8.size()};
        for (const Text::ShapedGlyph& glyph : shaped.glyphs) {
            const double wide = glyph.advance * pointSize / file.UnitsPerEm();
            if (line.characters.empty() || line.characters.back().from != glyph.cluster) line.characters.push_back({glyph.cluster, 0, line.width, line.width, glyph.rightToLeft});
            line.characters.back().right = line.width += wide;
            begins.push_back(glyph.cluster);
        }
        std::ranges::sort(begins);
        for (LinePlaces::Character& one : line.characters) one.to = *std::ranges::upper_bound(begins, one.from);
        return line;
    }
    //@own: the pen's places in a face, kept: a tile asks for its title's in every frame
    std::vector<double> Offsets(const std::string& utf8, double pointSize, const Text::TextFace& asked, double) const override {
        const std::lock_guard<std::mutex> lock(mutex_);
        auto key = std::make_tuple(utf8, pointSize, asked.weight, asked.italic, asked.design, asked.digits, asked.kerning, asked.custom);
        if (const auto kept = offsets_.find(key); kept != offsets_.end()) return kept->second;
        Text::TextFace face = asked;
        Text::FontFace& file = files_.Of(*face_, symbols_, face);
        std::vector<double> offsets(utf8.size() + 1, -1.0);
        double pen = 0.0;
        std::vector<Text::ShapedGlyph> glyphs = FaceLine(file, utf8, Text::MakeFaceDescription(file, pointSize, face), face).glyphs;
        std::ranges::stable_sort(glyphs, {}, &Text::ShapedGlyph::cluster);
        for (const Text::ShapedGlyph& glyph : glyphs) {
            if (glyph.cluster < offsets.size() && offsets[glyph.cluster] < 0.0) offsets[glyph.cluster] = pen;
            pen += glyph.advance * pointSize / file.UnitsPerEm();
        }
        offsets.back() = pen;
        double last = 0.0;
        for (double& x : offsets) last = x = x < 0.0 ? last : x;
        if (offsets_.size() >= 1024) offsets_.clear();
        return offsets_.emplace(std::move(key), std::move(offsets)).first->second;
    }

    //@own: the font's own
    RuleMetrics RulesIn(double pointSize, const Text::TextFace& asked) const override {
        const std::lock_guard<std::mutex> lock(mutex_);
        Text::TextFace face = asked;
        Text::FontFace& file = files_.Of(*face_, symbols_, face);
        if (!Text::ApplyDescription(Text::MakeFaceDescription(file, pointSize, face), file)) return LabelMeasure::RulesIn(pointSize, face);
        const Text::FontFace::LineRules rules = file.Rules();
        const double points = pointSize / file.UnitsPerEm();
        return {rules.underline * points, rules.through * points, rules.thickness * points};
    }
    //@own: those of the line shaped as it is drawn, kept
    std::vector<std::pair<double, double>> Crossings(const std::string& utf8, double pointSize, const Text::TextFace& asked, double high, double low) const override {
        const std::lock_guard<std::mutex> lock(mutex_);
        auto key = std::make_tuple(utf8, pointSize, asked.weight, asked.italic, asked.design, asked.digits, asked.kerning, asked.custom);
        if (const auto kept = crossings_.find(key); kept != crossings_.end()) return kept->second;
        Text::TextFace face = asked;
        Text::FontFace& file = files_.Of(*face_, symbols_, face);
        const Text::ShapedLine line = FaceLine(file, utf8, Text::MakeFaceDescription(file, pointSize, face), face);
        if (crossings_.size() >= 256) crossings_.clear();
        return crossings_.emplace(std::move(key), Text::LineCrossings(file, utf8, line, pointSize, high, low)).first->second;
    }

private:
    using LineCell = decltype(Window::MakeTitleCell(Text::LineMetrics{}));
    //@own: whether a face has a line of its own: New York is higher than the system's other faces, which are all as high
    static bool HasOwnLine(const Text::TextFace& face) { return face.custom != Text::CustomFont::None || face.design == Text::FontDesign::Serif; }
    //@own: the line cell of a face that has its own; none when its file is not there
    std::optional<LineCell> CellIn(double pointSize, Text::TextFace face) const {
        if (!HasOwnLine(face)) return std::nullopt;
        const std::lock_guard<std::mutex> lock(mutex_);
        const Text::FontFace& file = files_.Of(*face_, symbols_, face);
        if (!HasOwnLine(face)) return std::nullopt;
        return Window::MakeTitleCell(Text::MakeLineMetrics(Text::MakeFaceDescription(file, pointSize, face), file));
    }

    std::unique_ptr<Text::FontFace> face_;
    mutable FaceFiles files_;
    std::filesystem::path symbols_;
    mutable std::map<std::string, Symbol::MixedGlyph> glyphs_;
    mutable std::map<std::tuple<std::string, double, double, double>, Symbol::MixedGlyph> weighted_;
    using LineKey = std::tuple<std::string, double, Text::FontWeight, bool, Text::FontDesign, std::uint8_t, double, Text::CustomFont>;
    mutable std::map<LineKey, std::vector<double>> offsets_;
    mutable std::map<LineKey, std::vector<std::pair<double, double>>> crossings_;
    mutable std::mutex mutex_;
};

} // namespace

//@own: see the header
double CaretPlace(const LinePlaces& line, std::size_t at) {
    for (const LinePlaces::Character& one : line.characters)
        if (at >= one.from && at < one.to) return one.rightToLeft ? one.right : one.left;
    return line.rightToLeft ? 0.0 : line.width;
}

//@own: see the header
std::size_t IndexAtPlace(const LinePlaces& line, double x) {
    if (line.characters.empty()) return 0;
    const LinePlaces::Character* under = &line.characters.front();
    for (const LinePlaces::Character& one : line.characters)
        if (one.left <= x) under = &one;
    const bool leftHalf = x < (under->left + under->right) * 0.5;
    return leftHalf != under->rightToLeft ? under->from : under->to;
}

//@own: see the header
std::vector<std::pair<double, double>> PlacesOf(const LinePlaces& line, std::size_t from, std::size_t to) {
    std::vector<std::pair<double, double>> places;
    for (const LinePlaces::Character& one : line.characters) {
        if (one.to <= from || one.from >= to) continue;
        if (!places.empty() && places.back().second == one.left) places.back().second = one.right;
        else places.emplace_back(one.left, one.right);
    }
    return places;
}

//@own: the widths of the line's beginnings
std::vector<double> LabelMeasure::CaretOffsets(const std::string& utf8, double pointSize, double scale) const {
    std::vector<double> offsets(utf8.size() + 1, 0.0);
    std::vector<std::string> seams;
    for (std::size_t i = 1; i <= utf8.size(); ++i) offsets[i] = Measure(utf8.substr(0, i), pointSize, scale, seams).width;
    return offsets;
}

//@own: the regular's, with the kerning
std::vector<double> LabelMeasure::Offsets(const std::string& utf8, double pointSize, const Text::TextFace& face, double scale) const {
    std::vector<double> offsets = CaretOffsets(utf8, pointSize, scale);
    if (face.kerning == 0.0) return offsets;
    double added = 0.0;
    for (std::size_t i = 1; i < offsets.size(); ++i) {
        // A byte of 10 in its highest bits goes on a character.
        if (i == utf8.size() || (static_cast<unsigned char>(utf8[i]) & 0xC0) != 0x80) added += face.kerning;
        offsets[i] += added;
    }
    return offsets;
}

//@re D CoreText TFont::GetUnderlinePositionAndThickness
LabelMeasure::RuleMetrics LabelMeasure::RulesIn(double pointSize, const Text::TextFace&) const {
    const double points = pointSize / 2048.0;
    return {310.0 * points, -520.0 * points, 120.0 * points};
}

//@own: a line's of the regular
double LabelMeasure::LineHeightIn(double pointSize, const Text::TextFace&, double scale) const {
    std::vector<std::string> seams;
    return Measure("Ag", pointSize, scale, seams).height;
}

//@own: the line's height, and its width at its last caret where the face is not the regular
Size LabelMeasure::MeasureIn(const std::string& utf8, double pointSize, const Text::TextFace& face, double scale) const {
    std::vector<std::string> seams;
    Size size = MeasureDigits(utf8, pointSize, scale, face.digits, seams);
    if (face == Text::TextFace{.digits = face.digits}) return size;
    if (const std::vector<double> carets = Offsets(utf8, pointSize, face, scale); !carets.empty()) size.width = carets.back();
    if (face.custom != Text::CustomFont::None || face.design == Text::FontDesign::Serif) size.height = LineHeightIn(pointSize, face, scale);
    return size;
}

//@own: a file read at the first asking; what the assets do not have is left out of the face
Text::FontFace& FaceFiles::Of(Text::FontFace& upright, const std::filesystem::path& assets, Text::TextFace& face) {
    using Text::FontDesign;
    const auto read = [&](FontDesign design, bool italic, auto&& path) {
        File& file = system_.at(static_cast<std::size_t>(design)).at(italic ? 1 : 0);
        if (!file.asked && !assets.empty() && (file.face = Text::FontFace::Load(path(assets)))) file.face->SetCascade(upright.Cascade());
        file.asked = true;
        return file.face.get();
    };
    if (face.custom != Text::CustomFont::None) {
        const auto [at, first] = matched_.try_emplace({face.custom, face.weight, face.italic});
        if (first) {
            const auto fonts = Text::AllFonts();
            if (const Text::InstalledFont* const font = Text::MatchFont(*fonts, Text::NameOf(face.custom), face.weight, face.italic)) {
                std::unique_ptr<Text::FontFace>& file = custom_[font->name + "|" + font->path.generic_string()];
                if (!file && (file = Text::FontFace::Load(font->path, font->name))) file->SetCascade(upright.Cascade());
                // A variable font is set at the weight that was found, which a face's own name may say.
                at->second = {file.get(), static_cast<Text::FontWeight>(std::clamp((font->weight + 50) / 100 - 1, 0, 8))};
            }
        }
        if (at->second.file != nullptr) return face.weight = at->second.weight, *at->second.file;
        face.custom = Text::CustomFont::None;
    }
    if (face.design != FontDesign::Default) {
        const bool italic = face.italic;
        if (italic && face.design == FontDesign::Serif)
            if (Text::FontFace* const file = read(face.design, true, Asset::SerifItalicSystemFont)) return *file;
        if (italic && face.design == FontDesign::Monospaced)
            if (Text::FontFace* const file = read(face.design, true, Asset::MonospacedItalicSystemFont)) return *file;
        face.italic = false;
        if (Text::FontFace* const file = read(face.design, false, face.design == FontDesign::Serif ? Asset::SerifSystemFont : face.design == FontDesign::Rounded ? Asset::RoundedSystemFont : Asset::MonospacedSystemFont)) return *file;
        face.design = FontDesign::Default, face.italic = italic;
    }
    if (face.italic) {
        if (Text::FontFace* const file = read(FontDesign::Default, true, Asset::ItalicSystemFont)) return *file;
        face.italic = false;
    }
    return upright;
}

//@own: loads the face file for the measure
std::unique_ptr<LabelMeasure> MakeSystemLabelMeasure(const std::filesystem::path& font, std::string* error,
                                                     const std::filesystem::path& symbols, std::shared_ptr<Text::FontCascade> cascade) {
    auto face = Text::FontFace::Load(font);
    if (!face) {
        if (error != nullptr) *error = "NOT VERIFIED: the font " + font.string() + " cannot be read; run ExtractApple from the repository root";
        return nullptr;
    }
    if (!Text::ApplyDescription(Text::MakeBodyDescription(), *face)) {
        if (error != nullptr) *error = "NOT VERIFIED: the font " + font.string() + " lacks an axis of the body description";
        return nullptr;
    }
    face->SetCascade(std::move(cascade));
    return std::make_unique<SystemLabelMeasure>(std::move(face), symbols);
}

//@own: the outline loaded and mixed at the label's request (see LabelMeasure.h)
bool LabelSymbolGlyph(const std::filesystem::path& symbols, const std::string& name, Symbol::MixedGlyph* glyph,
                      std::string* error) {
    Symbol::SymbolOutline outline;
    if (!Symbol::LoadSymbol(symbols, name, &outline, error)) return false;
    // SwiftUI's Image.Scale.medium (the default, judged at 0x1911df49c) is CoreUI's glyph size 2, continuous size 1.276
    // (namedVectorGlyphWithName:...glyphSize: 0x18f2cf0a0); Font.Weight.regular is glyph weight 4, continuous weight 0.0.
    return Symbol::MixGlyph(outline, Symbol::MediumRegularScalars, glyph, error);
}

//@own: the outline loaded and mixed at a weight (see LabelMeasure.h)
bool LabelSymbolGlyph(const std::filesystem::path& symbols, const std::string& name, const Symbol::GlyphScalars& scalars,
                      Symbol::MixedGlyph* glyph, std::string* error) {
    Symbol::SymbolOutline outline;
    if (!Symbol::LoadSymbol(symbols, name, &outline, error)) return false;
    return Symbol::MixGlyph(outline, scalars, glyph, error);
}

//@re D CoreUI -[CUINamedVectorGlyph _requestedPointSizeRatio]
Symbol::GlyphLayout LabelSymbolLayout(const Symbol::MixedGlyph& glyph, double pointSize, double scale) {
    return Symbol::LayoutGlyph(glyph, scale, pointSize / glyph.referencePointSize);
}

namespace {

//@own: two values of a key alike bit for bit (a NaN alike to itself, -0 another value than +0)
template <class T>
bool SameBits(const T& a, const T& b) {
    return std::memcmp(&a, &b, sizeof(T)) == 0;
}

} // namespace

//@re D MenuBarAgent sub_100041338
Text::SystemFontDescription SqueezedDescription(const Text::FontFace& face, double pointSize, bool bold, const LineSqueeze& squeeze) {
    if (squeeze.condensed) return Text::MakeCondensedDescription(face, pointSize, bold);
    return Text::MakeFaceDescription(face, pointSize, {.weight = bold ? Text::FontWeight::Bold : Text::FontWeight::Regular});
}

// Squished by its justification, then truncated, the ellipsis as the font has it; both hold to 0.0002 points.
//@re D MenuBarAgent sub_100041084
Text::ShapedLine SqueezedLine(Text::FontFace& face, const std::string& text, const Text::SystemFontDescription& description, const LineSqueeze& squeeze, const Text::TextFace& look) {
    Text::ShapedLine line = FaceLine(face, text, description, look);
    if (squeeze.squished) Text::SquishLine(line, text, Text::UnscaledTrackAmount(face, -1.0, description.pointSize) - description.trackingUnits);
    if (!squeeze.width) return line;
    const double units = face.UnitsPerEm() / description.pointSize;
    return Text::TruncateLine(line, text, FaceLine(face, "\xE2\x80\xA6", description, look), *squeeze.width * units, 0.0002 * units);
}

//@own: the text's raster from the cache, made on its first use as the glass button's label is rasterized (see LabelMeasure.h)
LabelTextRaster* LabelRasterCache::Line(Text::FontFace& face, const std::string& text, double pointSize, const Color& color,
                                        double scale, const Text::TextFace& look, double stroke, const LineSqueeze& squeeze) {
    for (auto it = texts_.begin(); it != texts_.end(); ++it) {
        if (it->face != &face || it->text != text || it->look != look || it->squeeze != squeeze || !SameBits(it->stroke, stroke) || !SameBits(it->pointSize, pointSize) || !SameBits(it->scale, scale) ||
            !SameBits(it->color, color))
            continue;
        texts_.splice(texts_.begin(), texts_, it);
        return &texts_.front().raster;
    }
    // A line cut short keeps its weight and its font; only the semi-condensed one has another description.
    const Text::SystemFontDescription description = squeeze.condensed ? SqueezedDescription(face, pointSize, look.weight == Text::FontWeight::Bold, squeeze) : Text::MakeFaceDescription(face, pointSize, look);
    if (!Text::ApplyDescription(description, face)) return nullptr;
    const Text::ShapedLine line = squeeze != LineSqueeze{} ? SqueezedLine(face, text, description, squeeze, look) : FaceLine(face, text, description, look);
    Text::RasterOptions raster;
    raster.pointSize = description.pointSize;
    raster.scale = scale;
    raster.color = color;
    raster.stroke = stroke;
    Text::LineImage image = Text::RasterizeLine(face, line, raster);
    TextEntry entry;
    entry.face = &face;
    entry.text = text;
    entry.pointSize = pointSize, entry.scale = scale;
    entry.color = color, entry.look = look, entry.stroke = stroke, entry.squeeze = squeeze;
    entry.raster.layer.image = std::move(image.image);
    entry.raster.origin = image.origin;
    entry.raster.width = line.TotalAdvance() * description.pointSize / face.UnitsPerEm();
    entry.raster.ascent = Window::MakeTitleCell(Text::MakeLineMetrics(description, face)).ascent;
    ++rasterizations_;
    texts_.push_front(std::move(entry));
    if (texts_.size() > capacity_) texts_.pop_back();
    return &texts_.front().raster;
}

namespace {

//@own: the direction a symbol is asked in
Symbol::LayoutDirection DirectionOf(bool rightToLeft) { return rightToLeft ? Symbol::LayoutDirection::RightToLeft : Symbol::LayoutDirection::LeftToRight; }

struct GlyphPicture {
    Image image;
    int x = 0, y = 0;   // from the content box's corner
};
// Less than a pixel past the box is its rounding's.
//@own: a glyph's layers in its content box, or in a larger picture when it has something past that
GlyphPicture PictureOf(const Symbol::MixedGlyph& glyph, const Symbol::GlyphLayout& layout, double scale, const Color& color, std::span<const Symbol::LayerState> states = {}) {
    double left = 0.0, top = 0.0, right = layout.content.width * scale, bottom = layout.content.height * scale;
    const double width = right, height = bottom, by = layout.pointSizeRatio * scale;
    for (const Symbol::GlyphLayer& layer : glyph.layers)
        for (const Point& p : layer.path.points) {
            const double x = layout.canvasOrigin.x * scale + p.x * by, y = layout.canvasOrigin.y * scale + p.y * by;
            left = std::min(left, x), top = std::min(top, y), right = std::max(right, x), bottom = std::max(bottom, y);
        }
    const auto past = [](double pixels) { return pixels > 1.0 ? static_cast<int>(std::ceil(pixels)) : 0; };
    const int before = past(-left), over = past(-top), after = past(right - width), under = past(bottom - height);
    if (before + over + after + under == 0) return {Symbol::RasterizeGlyph(glyph, layout, scale, color, states)};
    const Point canvas{layout.canvasOrigin.x + before / scale, layout.canvasOrigin.y + over / scale};
    std::vector<Symbol::LayerMix> layers;
    for (std::size_t i = 0; i < glyph.layers.size(); ++i) layers.push_back({{&glyph, i, canvas, i < states.size() ? states[i] : Symbol::LayerState{}}, {}});
    return {Symbol::RasterizeLayers(layers, {layout.content.width + (before + after) / scale, layout.content.height + (over + under) / scale}, layout.pointSizeRatio, scale, color), -before, -over};
}

// The transform and the path are compared: here the points from each metric centre, to what the mix of the masters rounds.
//@re D RenderBox RB::Symbol::Glyph::Layer::mix_layers
bool SameShape(const Symbol::MixedGlyph& from, std::size_t a, const Symbol::MixedGlyph& to, std::size_t b) {
    constexpr double kEven = 1e-3;
    const Symbol::GlyphPath &one = from.layers[a].path, &other = to.layers[b].path;
    if (one.kinds != other.kinds || one.points.size() != other.points.size()) return false;
    const double x = to.metricCenter.x - from.metricCenter.x, y = to.metricCenter.y - from.metricCenter.y;
    for (std::size_t i = 0; i < one.points.size(); ++i)
        if (std::abs(one.points[i].x + x - other.points[i].x) > kEven || std::abs(one.points[i].y + y - other.points[i].y) > kEven) return false;
    return true;
}

} // namespace

//@own: the symbol's raster from the cache, made on its first use from its outline mixed at the weight's row (see LabelMeasure.h)
LabelSymbolRaster* LabelRasterCache::Glyph(const std::filesystem::path& symbols, const std::string& name,
                                           const Symbol::GlyphScalars& scalars, double pointSize, double scale,
                                           const Color& color, Symbol::SymbolBundle bundle, double variableValue, double unlit, bool hierarchical, bool rightToLeft) {
    for (auto it = symbols_.begin(); it != symbols_.end(); ++it) {
        if (it->name != name || it->bundle != bundle || it->symbols != symbols || !SameBits(it->scalars, scalars) || !SameBits(it->pointSize, pointSize) || !SameBits(it->variableValue, variableValue) || !SameBits(it->unlit, unlit) ||
            !SameBits(it->scale, scale) || !SameBits(it->color, color) || it->hierarchical != hierarchical || it->rightToLeft != rightToLeft)
            continue;
        symbols_.splice(symbols_.begin(), symbols_, it);
        return &symbols_.front().raster;
    }
    Symbol::SymbolOutline outline;
    Symbol::MixedGlyph glyph;
    std::string error;
    if (!Symbol::LoadSymbol(symbols, name, &outline, &error, bundle, DirectionOf(rightToLeft))) return nullptr;
    if (!Symbol::MixGlyph(outline, scalars, &glyph, &error)) return nullptr;
    if (variableValue < 1.0 && unlit <= 0.0) std::erase_if(glyph.layers, [&](const Symbol::GlyphLayer& layer) { return layer.threshold >= variableValue; });
    if (variableValue < 1.0)
        for (Symbol::GlyphLayer& layer : glyph.layers)
            if (layer.threshold >= variableValue) layer.opacity *= unlit;
    if (hierarchical)
        for (Symbol::GlyphLayer& layer : glyph.layers) layer.opacity *= Symbol::HierarchicalSymbolOpacity(layer.level);
    const Symbol::GlyphLayout layout = LabelSymbolLayout(glyph, pointSize, scale);
    SymbolEntry entry;
    entry.symbols = symbols;
    entry.name = name;
    entry.bundle = bundle;
    entry.scalars = scalars;
    entry.pointSize = pointSize, entry.scale = scale, entry.variableValue = variableValue, entry.unlit = unlit, entry.hierarchical = hierarchical, entry.rightToLeft = rightToLeft;
    entry.color = color;
    GlyphPicture picture = PictureOf(glyph, layout, scale, color);
    entry.raster.layer.image = std::move(picture.image), entry.raster.layer.x = picture.x, entry.raster.layer.y = picture.y;
    entry.raster.content = layout.content;
    ++rasterizations_;
    symbols_.push_front(std::move(entry));
    if (symbols_.size() > capacity_) symbols_.pop_back();
    return &symbols_.front().raster;
}

//@own: a symbol with its replace's times, read and measured once while it is among the last eight that changed
const SymbolDrawing* LabelRasterCache::Drawing(const std::filesystem::path& symbols, const std::string& name, const Symbol::GlyphScalars& scalars, Symbol::SymbolBundle bundle, bool rightToLeft) {
    for (auto it = drawings_.begin(); it != drawings_.end(); ++it) {
        if (it->name != name || it->bundle != bundle || it->symbols != symbols || !SameBits(it->scalars, scalars) || it->rightToLeft != rightToLeft) continue;
        drawings_.splice(drawings_.begin(), drawings_, it);
        return &drawings_.front().drawing;
    }
    Symbol::SymbolOutline outline;
    Symbol::MixedGlyph glyph;
    std::string error;
    if (!Symbol::LoadSymbol(symbols, name, &outline, &error, bundle, DirectionOf(rightToLeft)) || !Symbol::MixGlyph(outline, scalars, &glyph, &error, true)) return nullptr;
    drawings_.push_front({symbols, name, bundle, scalars, rightToLeft, MakeSymbolDrawing(std::move(glyph))});
    if (drawings_.size() > 8) drawings_.pop_back();
    return &drawings_.front().drawing;
}

//@own: each symbol by itself, as a clear layer erases only its own, then one over the other in the pixels both take
const LabelChangeRaster* LabelRasterCache::Changing(const std::filesystem::path& symbols, const std::string& name, std::span<const SymbolChange> changes,
                                                    const Symbol::GlyphScalars& scalars, double pointSize, double scale, const Color& color,
                                                    const Rect& frame, Symbol::SymbolBundle bundle, bool hierarchical, bool rightToLeft) {
    // More at once than are kept: the oldest are nearly gone.
    if (changes.size() > 6) changes = changes.last(6);
    std::vector<const SymbolDrawing*> drawings;
    for (std::size_t i = 0; i <= changes.size(); ++i) {
        drawings.push_back(Drawing(symbols, i < changes.size() ? changes[i].from : name, scalars, bundle, rightToLeft));
        if (drawings.back() == nullptr) return nullptr;
    }
    bool runs = false;
    for (std::size_t i = 0; i < changes.size(); ++i) {
        const bool drawable = drawings[i]->drawable && drawings[i + 1]->drawable;
        if (!drawable && SymbolReplaceKindOf(*drawings[i], *drawings[i + 1]) == SymbolReplaceKind::Draw) return nullptr;
        runs = runs || changes[i].elapsed < SymbolReplaceDuration(*drawings[i], *drawings[i + 1]);
    }
    if (!runs) return nullptr;
    const SymbolReplaceFrame moved = SymbolReplaceStates(drawings, changes);
    struct Drawn {
        Image image;
        int x, y;
    };
    std::vector<Drawn> drawn;
    int left = 0, top = 0, right = 0, bottom = 0;
    const auto glyphOf = [&](std::size_t i) {
        Symbol::MixedGlyph glyph = drawings[i]->glyph;
        if (hierarchical)
            for (Symbol::GlyphLayer& layer : glyph.layers) layer.opacity *= Symbol::HierarchicalSymbolOpacity(layer.level);
        return glyph;
    };
    const auto place = [&](Drawn one) {
        const bool first = drawn.empty();
        left = first ? one.x : std::min(left, one.x), top = first ? one.y : std::min(top, one.y);
        right = first ? one.x + one.image.width : std::max(right, one.x + one.image.width);
        bottom = first ? one.y + one.image.height : std::max(bottom, one.y + one.image.height);
        drawn.push_back(std::move(one));
    };
    const std::size_t apart = moved.joined.empty() ? drawings.size() : drawings.size() - 2;
    for (std::size_t i = 0; i < apart; ++i) {
        if (moved.states[i].empty()) continue;
        const Symbol::MixedGlyph glyph = glyphOf(i);
        const Symbol::GlyphLayout layout = LabelSymbolLayout(glyph, pointSize, scale);
        GlyphPicture picture = PictureOf(glyph, layout, scale, color, moved.states[i]);
        place({std::move(picture.image), static_cast<int>(std::lround((frame.x + (frame.width - layout.content.width) / 2.0) * scale)) + picture.x,
               static_cast<int>(std::lround((frame.y + (frame.height - layout.content.height) / 2.0) * scale)) + picture.y});
    }
    if (!moved.joined.empty()) {
        // Both about the new symbol's metric centre, so that what they share is in one place; with room around for what swells.
        const Symbol::MixedGlyph from = glyphOf(apart), to = glyphOf(apart + 1);
        const Symbol::GlyphLayout now = LabelSymbolLayout(to, pointSize, scale);
        const double ratio = now.pointSizeRatio;
        const Point shift{(to.metricCenter.x - from.metricCenter.x) * ratio, (to.metricCenter.y - from.metricCenter.y) * ratio};
        double left = 0.0, top = 0.0, right = now.content.width, bottom = now.content.height;
        const auto reach = [&](const Symbol::MixedGlyph& glyph, Point by) {
            for (const Symbol::GlyphLayer& layer : glyph.layers)
                for (const Point& p : layer.path.points) {
                    const double x = now.canvasOrigin.x + by.x + p.x * ratio, y = now.canvasOrigin.y + by.y + p.y * ratio;
                    left = std::min(left, x), top = std::min(top, y), right = std::max(right, x), bottom = std::max(bottom, y);
                }
        };
        reach(from, shift), reach(to, {});
        const double swell = 0.06 * std::max(right - left, bottom - top);
        const auto room = [&](double past) { return std::ceil((past + swell) * scale) / scale; };
        const double before = room(-left), over = room(-top);
        const Size size{before + now.content.width + room(right - now.content.width), over + now.content.height + room(bottom - now.content.height)};
        const Point canvas{now.canvasOrigin.x + before, now.canvasOrigin.y + over};
        std::vector<Symbol::LayerMix> layers;
        for (const SymbolReplaceFrame::Joined& pair : moved.joined) {
            Symbol::LayerMix::Side a, b;
            if (pair.from) a = {&from, *pair.from, {canvas.x + shift.x, canvas.y + shift.y}, moved.states[apart][*pair.from]};
            if (pair.to) b = {&to, *pair.to, canvas, moved.states[apart + 1][*pair.to]};
            if (!pair.from || !pair.to) {
                layers.push_back({pair.from ? a : b, {}});
                continue;
            }
            a.weight = 1.0 - moved.weight, b.weight = moved.weight;
            // One shape in both stands still.
            if (SameShape(from, *pair.from, to, *pair.to)) {
                const double opacity = from.layers[*pair.from].opacity * a.weight + to.layers[*pair.to].opacity * b.weight, own = to.layers[*pair.to].opacity;
                b.weight = own > 0.0 ? opacity / own : 1.0;
                if (own > 0.0 || opacity <= 0.0) {
                    layers.push_back({b, {}});
                    continue;
                }
                b.weight = moved.weight;
            }
            layers.push_back({a, b});
        }
        place({Symbol::RasterizeLayers(layers, size, ratio, scale, color), static_cast<int>(std::lround((frame.x + (frame.width - now.content.width) / 2.0 - before) * scale)),
               static_cast<int>(std::lround((frame.y + (frame.height - now.content.height) / 2.0 - over) * scale))});
    }
    change_.layer.image = Image::Make(right - left, bottom - top);
    change_.layer.x = left, change_.layer.y = top;
    for (Drawn& one : drawn)
        for (int y = 0; y < one.image.height; ++y)
            for (int x = 0; x < one.image.width; ++x) {
                const float* const over = one.image.Pixel(x, y);
                float* const pixel = change_.layer.image.Pixel(x + one.x - left, y + one.y - top);
                for (int channel = 0; channel < 4; ++channel) pixel[channel] = over[channel] + pixel[channel] * (1.0f - over[3]);
            }
    ++rasterizations_, ++change_.serial;
    return &change_;
}

//@own: the texts and symbols rasterized so far
std::size_t LabelRasterCache::Rasterizations() const {
    return rasterizations_;
}

//@own: the texts kept
std::size_t LabelRasterCache::Texts() const {
    return texts_.size();
}

//@own: the symbols kept
std::size_t LabelRasterCache::Symbols() const {
    return symbols_.size();
}

} // namespace Glassier::Components
