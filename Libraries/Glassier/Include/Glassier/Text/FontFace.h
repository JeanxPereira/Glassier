#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace Glassier::Text {

// An OpenType tag as the big-endian integer FreeType and HarfBuzz use ('w','g','h','t').
constexpr std::uint32_t Tag(char a, char b, char c, char d) {
    return (static_cast<std::uint32_t>(static_cast<unsigned char>(a)) << 24) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(b)) << 16) |
           (static_cast<std::uint32_t>(static_cast<unsigned char>(c)) << 8) |
           static_cast<std::uint32_t>(static_cast<unsigned char>(d));
}

// A design-space coordinate of one variation axis (fvar units, before avar).
struct AxisValue {
    std::uint32_t tag{};
    double value{};
};

// One fvar axis, in fvar order.
struct AxisInfo {
    std::uint32_t tag{};
    double minimum{}, defaultValue{}, maximum{};
};

class FontCascade;

// A font file loaded into FreeType and HarfBuzz at once, both holding the same variation
// coordinates. Metrics are in font units (hhea, descender negative) or scaled to a point size.
// Not thread safe: setting a variation or rasterizing mutates the FreeType face.
class FontFace {
public:
    struct Impl;

    // Reads the whole file. Returns null when the file cannot be read or is not an sfnt font.
    static std::unique_ptr<FontFace> Load(const std::filesystem::path& path);
    // The face of that PostScript name in a font collection (.ttc), or the face with a named instance of that name, at the instance. Null
    // too when no face of the file has the name.
    static std::unique_ptr<FontFace> Load(const std::filesystem::path& path, std::string_view postScriptName);

    ~FontFace();
    FontFace(const FontFace&) = delete;
    FontFace& operator=(const FontFace&) = delete;

    // Sets the variation of both FreeType (design coordinates, avar applied by FreeType) and
    // HarfBuzz. Axes not listed return to their default. False when a tag names no fvar axis
    // (nothing changes then) or the face is not variable and axes is not empty.
    bool SetVariation(std::span<const AxisValue> axes);

    const std::vector<AxisInfo>& Axes() const;
    // Where an axis stands, in design space: what SetVariation gave it, else its default; 0 for an axis the face does not have.
    double Coordinate(std::uint32_t tag) const;

    // The design coordinates of every named instance, in fvar axis order.
    std::vector<std::vector<double>> NamedInstanceCoordinates() const;

    int UnitsPerEm() const;
    int Ascender() const;   // hhea ascender, font units
    int Descender() const;  // hhea descender, font units, negative
    int LineGap() const;    // hhea line gap, font units

    // Where an underline's middle is under the baseline and a line's through the text over it, half the x height, and how thick both are, font units.
    struct LineRules {
        double underline = 0.0, through = 0.0, thickness = 0.0;
    };
    LineRules Rules() const;

    // The same, units * pointSize / unitsPerEm, no rounding. ScaledDescender is negative.
    double ScaledAscender(double pointSize) const;
    double ScaledDescender(double pointSize) const;
    double ScaledLineGap(double pointSize) const;

    // Whether the font has a glyph for every character of the text.
    bool Covers(std::string_view utf8) const;

    // The fonts that stand in for this one where it has no glyph (Text/FontCascade.h), for Shape. None by default: what the font does not have is
    // then an empty box.
    void SetCascade(std::shared_ptr<FontCascade> cascade);
    std::shared_ptr<FontCascade> Cascade() const;

    // The raw bytes of an sfnt table; empty when the font has none.
    std::vector<std::uint8_t> CopyTable(std::uint32_t tag) const;

    // The library handles, for the shaper and the rasterizer; opaque outside the library.
    Impl& Handle() const;

private:
    FontFace();
    static std::unique_ptr<FontFace> Open(const std::filesystem::path& path, const std::string_view* postScriptName);
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Text
