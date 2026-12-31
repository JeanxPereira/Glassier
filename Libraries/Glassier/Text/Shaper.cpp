#include <Glassier/Text/Shaper.h>

#include "EmojiFont.h"
#include "FontFaceImpl.h"
#include "TextRuns.h"

#include <Glassier/Text/Emoji.h>

#include <algorithm>
#include <cstddef>

namespace Glassier::Text {

//@own: HarfBuzz's default horizontal feature list (hb-ot-shape.cc), each set to 0
std::vector<Feature> AllFeaturesOff() {
    constexpr std::uint32_t tags[] = {
        Tag('a', 'b', 'v', 'm'), Tag('b', 'l', 'w', 'm'), Tag('c', 'c', 'm', 'p'),
        Tag('l', 'o', 'c', 'l'), Tag('m', 'a', 'r', 'k'), Tag('m', 'k', 'm', 'k'),
        Tag('r', 'l', 'i', 'g'), Tag('c', 'a', 'l', 't'), Tag('c', 'l', 'i', 'g'),
        Tag('c', 'u', 'r', 's'), Tag('d', 'i', 's', 't'), Tag('k', 'e', 'r', 'n'),
        Tag('l', 'i', 'g', 'a'), Tag('r', 'c', 'l', 't'), Tag('r', 'v', 'r', 'n'),
        Tag('l', 't', 'r', 'a'), Tag('l', 't', 'r', 'm')};
    std::vector<Feature> features;
    for (const std::uint32_t tag : tags) features.push_back({tag, 0});
    return features;
}

// The window title's set. On: CoreText's default-on horizontal list filtered by the font (abvm, blwm,
// calt, clig, curs, dist, kern, liga, mark, mkmk, rclt, rlig) plus the fixed GSUB lists of
// TOpenTypeMorph::ShapeGlyphs left to right (rvrn, ccmp, locl, ltra, ltrm); for SFNS latn that leaves
// calt, liga, rlig, kern, ccmp, locl, rvrn effective (TextLayoutDefaults.md). Off: the features the note
// reads as not default-on (no flag 0x2 in kMasterFeatureMap, no feature setting in the system descriptor).
//@re D CoreText GetDefaultFeatureList
std::vector<Feature> TitleFeatures() {
    std::vector<Feature> features;
    for (const Feature& feature : AllFeaturesOff()) features.push_back({feature.tag, 1});
    constexpr std::uint32_t off[] = {
        Tag('c', 'a', 's', 'e'), Tag('s', 'm', 'c', 'p'), Tag('c', '2', 's', 'c'), Tag('f', 'r', 'a', 'c'),
        Tag('o', 'r', 'd', 'n'), Tag('p', 'n', 'u', 'm'), Tag('t', 'n', 'u', 'm'), Tag('s', 'u', 'b', 's'),
        Tag('s', 'u', 'p', 's'), Tag('s', 's', '0', '1'), Tag('s', 's', '0', '2'), Tag('s', 's', '0', '3'),
        Tag('s', 's', '0', '4'), Tag('s', 's', '0', '5'), Tag('s', 's', '0', '6'), Tag('s', 's', '0', '7'),
        Tag('s', 's', '0', '9'), Tag('c', 'v', '0', '1'), Tag('c', 'v', '0', '2'), Tag('c', 'v', '0', '3'),
        Tag('c', 'v', '0', '4'), Tag('c', 'v', '0', '5'), Tag('c', 'v', '0', '6'), Tag('c', 'v', '0', '7'),
        Tag('c', 'v', '0', '8'), Tag('c', 'v', '0', '9'), Tag('c', 'v', '1', '0'), Tag('c', 'v', '1', '1'),
        Tag('c', 'v', '1', '2'), Tag('c', 'v', '1', '3')};
    for (const std::uint32_t tag : off) features.push_back({tag, 0});
    return features;
}

//@own: open item "GPOS kerning and GSUB applied by CoreText in these paths": every feature off, the only set whose widths the notes establish (no GPOS kerning), so the caller decides once the reading closes
std::vector<Feature> DefaultFeatures() { return AllFeaturesOff(); }

//@re D UIFoundation ___NSGetSystemFontVariants
std::vector<Feature> WithDigitVariant(std::vector<Feature> features, std::uint8_t variant) {
    const auto on = [&](std::uint32_t tag) {
        bool found = false;
        for (Feature& f : features)
            if (f.tag == tag) f.value = 1, found = true;
        if (!found) features.push_back({tag, 1});
    };
    // pnum and tnum are exclusive: tnum on turns pnum off.
    if (variant >= 1) {
        on(Tag('t', 'n', 'u', 'm'));
        for (Feature& f : features)
            if (f.tag == Tag('p', 'n', 'u', 'm')) f.value = 0;
    }
    if (variant >= 2) on(Tag('s', 's', '0', '3'));
    return features;
}

//@own: sum of advances including tracking
double ShapedLine::TotalAdvance() const {
    double total = 0.0;
    for (const ShapedGlyph& glyph : glyphs) total += glyph.advance;
    return total;
}

namespace {

//@own: a piece of the text shaped by HarfBuzz after what the line has, in the line's units
void Append(ShapedLine& line, const FontFace& face, std::string_view utf8, const TextRun& run, std::span<const Feature> features, double trackingUnits, double unitsPerEm) {
    FontFace::Impl& impl = face.Handle();
    hb_buffer_t* buffer = hb_buffer_create();
    // The whole text goes with it: a letter is joined by what is beside it.
    hb_buffer_add_utf8(buffer, utf8.data(), static_cast<int>(utf8.size()), static_cast<unsigned>(run.from), static_cast<int>(run.to - run.from));
    hb_buffer_set_direction(buffer, run.rightToLeft ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    hb_buffer_set_script(buffer, run.script);
    hb_buffer_set_language(buffer, hb_language_from_string(run.font.face ? run.font.language : "en", -1));

    std::vector<hb_feature_t> asked;
    for (const Feature& feature : features) asked.push_back({feature.tag, feature.value, 0, static_cast<unsigned>(-1)});
    hb_shape(impl.hbFont, buffer, asked.data(), static_cast<unsigned>(asked.size()));

    unsigned count = 0;
    const hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buffer, &count);
    const hb_glyph_position_t* position = hb_buffer_get_glyph_positions(buffer, &count);
    const double units = run.font.face ? unitsPerEm / impl.unitsPerEm : 1.0;
    for (unsigned i = 0; i < count; ++i) {
        ShapedGlyph glyph;
        glyph.glyphId = info[i].codepoint;
        glyph.cluster = info[i].cluster;
        glyph.advance = position[i].x_advance * units;
        glyph.xOffset = position[i].x_offset * units;
        glyph.yOffset = position[i].y_offset * units;
        if (glyph.advance != 0.0) glyph.advance += trackingUnits * units;
        glyph.face = run.font.face, glyph.rightToLeft = run.rightToLeft;
        line.glyphs.push_back(std::move(glyph));
    }
    hb_buffer_destroy(buffer);
}

//@own: whether a letter written from right to left may be in the text: the first of them, U+0590, begins with 0xD6
bool MayRunBack(std::string_view utf8) {
    return std::ranges::any_of(utf8, [](char c) { return static_cast<unsigned char>(c) >= 0xD6; });
}

} // namespace

//@own: HarfBuzz shaping at units-per-em scale, tracking added per glyph as the notes describe (trackLastGlyph is a parameter), each part of the line by the font that has it, in the order they are drawn; the language is fixed to "en" in the line's own font, while CoreText's locl follows the preferred language for system UI fonts (machine state, TOpenTypeMorph::GetInitialScriptAndLangSys), which stays open
ShapedLine Shape(const FontFace& face, std::string_view utf8, const ShapeOptions& options) {
    ShapedLine line;
    if (utf8.empty()) return line;
    const FontFace::Impl& impl = face.Handle();
    const bool plain = std::ranges::all_of(utf8, [](char c) { return static_cast<unsigned char>(c) < 0x80; });
    const std::shared_ptr<const EmojiFont> emoji = options.pointSize > 0.0 && !plain ? EmojiFont::Current() : nullptr;
    double last = options.trackingUnits;
    FontCascade* const cascade = impl.cascade ? impl.cascade.get() : plain ? nullptr : FontCascade::Current();
    const bool back = MayRunBack(utf8);
    line.rightToLeft = back && StartsRightToLeft(utf8);
    if (!emoji && !back && (cascade == nullptr || face.Covers(utf8))) {
        Append(line, face, utf8, {.from = 0, .to = utf8.size(), .font = {}}, options.features, options.trackingUnits, impl.unitsPerEm);
    } else {
        const double size = options.pointSize > 0.0 ? options.pointSize : face.Coordinate(Tag('o', 'p', 's', 'z'));
        for (const TextRun& run : TextRuns(face, cascade, emoji.get(), utf8, face.Coordinate(Tag('w', 'g', 'h', 't')), size)) {
            // The features that are asked for are the system font's; another has its script's own, which HarfBuzz turns on.
            if (run.emoji) {
                const auto first = static_cast<std::ptrdiff_t>(line.glyphs.size());
                emoji->Shape(utf8, run.from, run.to, options.pointSize, face.UnitsPerEm() / options.pointSize, line), last = 0.0;
                if (run.rightToLeft) std::reverse(line.glyphs.begin() + first, line.glyphs.end());
                for (std::size_t i = static_cast<std::size_t>(first); i < line.glyphs.size(); ++i) line.glyphs[i].rightToLeft = run.rightToLeft;
            } else if (run.font.face) Append(line, *run.font.face, utf8, run, {}, run.font.trackingUnits, impl.unitsPerEm), last = run.font.trackingUnits * impl.unitsPerEm / run.font.face->UnitsPerEm();
            else Append(line, face, utf8, run, options.features, options.trackingUnits, impl.unitsPerEm), last = options.trackingUnits;
        }
    }
    if (!options.trackLastGlyph && !line.glyphs.empty() && line.glyphs.back().advance != 0.0) line.glyphs.back().advance -= last;
    return line;
}

// The left and right shares of the generic engine (0x18e2c9b88) at the floor of option 1 (0x18e2c8014), the class factors all 1: the gap, the
// whole line's width, is past every share.
//@re D CoreText TJustEngine::CreateJustifiedLine
void SquishLine(ShapedLine& line, std::string_view utf8, double floorUnits) {
    const std::size_t count = line.glyphs.size();
    const auto space = [&](std::size_t i) { return line.glyphs[i].cluster < utf8.size() && utf8[line.glyphs[i].cluster] == ' '; };
    const auto left = [&](std::size_t i) {
        if (space(i)) return i > 0 && !space(i - 1) ? 0.0 : floorUnits * 0.5;
        return i + 1 < count && space(i + 1) ? floorUnits : floorUnits * 0.5;
    };
    const auto right = [&](std::size_t i) {
        if (space(i)) return i > 0 && !space(i - 1) ? floorUnits : floorUnits * 0.5;
        return i + 1 < count && space(i + 1) ? 0.0 : floorUnits * 0.5;
    };
    for (std::size_t i = 0; i + 1 < count; ++i) line.glyphs[i].advance += right(i) + left(i + 1);
}

//@re D CoreText TTruncator
ShapedLine TruncateLine(const ShapedLine& line, std::string_view utf8, const ShapedLine& token, double width, double slack) {
    const double room = width - token.TotalAdvance();
    if (line.TotalAdvance() <= width + slack || room < 0.0) return line;
    std::size_t kept = 0;
    double pen = 0.0;
    while (kept < line.glyphs.size() && pen + line.glyphs[kept].advance <= room + slack) pen += line.glyphs[kept++].advance;
    // Back to where a character begins, then past the spaces before it.
    while (kept > 0 && kept < line.glyphs.size() && line.glyphs[kept].cluster == line.glyphs[kept - 1].cluster) --kept;
    while (kept > 0 && line.glyphs[kept - 1].cluster < utf8.size() && utf8[line.glyphs[kept - 1].cluster] == ' ') --kept;
    ShapedLine shown;
    shown.glyphs.assign(line.glyphs.begin(), line.glyphs.begin() + static_cast<std::ptrdiff_t>(kept));
    shown.glyphs.insert(shown.glyphs.end(), token.glyphs.begin(), token.glyphs.end());
    return shown;
}

} // namespace Glassier::Text
