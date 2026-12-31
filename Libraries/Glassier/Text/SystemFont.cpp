#include <Glassier/Text/SystemFont.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>

namespace Glassier::Text {

namespace {

//@own: big-endian reads from the trak table bytes, zero outside the table
std::uint32_t ReadU16(std::span<const std::uint8_t> bytes, std::size_t offset) {
    if (offset + 2 > bytes.size()) return 0;
    return (static_cast<std::uint32_t>(bytes[offset]) << 8) | bytes[offset + 1];
}

//@own: big-endian 32-bit read, zero outside the table
std::uint32_t ReadU32(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return (ReadU16(bytes, offset) << 16) | ReadU16(bytes, offset + 2);
}

//@own: big-endian signed 16-bit read
int ReadI16(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return static_cast<std::int16_t>(ReadU16(bytes, offset));
}

//@own: a Fixed 16.16 read as a double
double ReadFixed(std::span<const std::uint8_t> bytes, std::size_t offset) {
    return static_cast<std::int32_t>(ReadU32(bytes, offset)) / 65536.0;
}

struct Bracket {
    std::size_t first{}, second{};
    double fraction{};
};

//@re D CoreText TAATTrakTable::UnscaledTrackAmountForSize
Bracket BracketValue(const std::vector<double>& values, double x) {
    const std::size_t count = values.size();
    if (count == 1 || x < values.front()) return {0, 0, 0.0};
    if (x >= values.back()) return {count - 1, count - 1, 0.0};
    std::size_t i = 0;
    while (i + 2 < count && x >= values[i + 1]) ++i;
    //@re D CoreText TAATTrakTable::UnscaledTrackAmountForSize
    constexpr double ExactHit = 2.2e-16;
    if (std::fabs(x - values[i]) < ExactHit) return {i, i, 0.0};
    return {i, i + 1, (x - values[i]) / (values[i + 1] - values[i])};
}

} // namespace

//@re D CoreText TTenuousComponentFont::InitWithOpticalSize
double ClampOpticalSize(double pointSize) {
    //@re D CoreText TTenuousComponentFont::InitWithOpticalSize
    constexpr double OpszMinimum = 17.0;
    constexpr double OpszMaximum = 96.0;
    return std::clamp(pointSize, OpszMinimum, OpszMaximum);
}

//@re D CoreText setOpticalSizeComponent
double LeadingOverrideUnits(double lineHeight, double pointSize, double unitsPerEm,
                            double ascenderUnits, double descenderUnits) {
    return lineHeight * unitsPerEm / pointSize - (ascenderUnits + descenderUnits);
}

//@re D CoreText TDescriptorSource::MakeSpliceDescriptor
SystemFontDescription MakeTitleDescription() {
    SystemFontDescription description;
    //@re D CoreText kFont2XPro
    description.instanceName = ".SFNS-Bold";
    //@re D CoreText FindTextStyle
    description.pointSize = 13.0;
    //@re D CoreText TTenuousComponentFont::InitWithOpticalSize
    const double opsz = ClampOpticalSize(description.pointSize);
    //@re D CoreText kFont2XPro
    description.axes = {{Tag('w', 'g', 'h', 't'), 700.0},
                        {Tag('w', 'd', 't', 'h'), 100.0},
                        {Tag('G', 'R', 'A', 'D'), 400.0},
                        {Tag('o', 'p', 's', 'z'), opsz}};
    //@re D CoreText TBaseFont::GetUnscaledTrackAmount
    description.trackingUnits = -12;
    //@re D CoreText kFont2XPro
    constexpr double UnitsPerEm = 2048.0, HheaAscender = 1980.0, HheaDescender = 432.0;
    //@re D CoreText kTypeHierarchySpecMac
    constexpr double HeadlineLineHeight = 16.0;
    description.leadingOverrideUnits = LeadingOverrideUnits(
        HeadlineLineHeight, description.pointSize, UnitsPerEm, HheaAscender, HheaDescender);
    return description;
}

//@re D CoreText TDescriptorSource::GetNameForSystemFontOfWeight
SystemFontDescription MakeBodyDescription() {
    SystemFontDescription description;
    description.instanceName = ".SFNS-Regular";
    //@re D SwiftUICore CTFontDescriptorRef.fontDescriptor(size:design:weight:legibilityWeight:)
    description.pointSize = 13.0;
    //@re D CoreText TTenuousComponentFont::InitWithOpticalSize
    const double opsz = ClampOpticalSize(description.pointSize);
    //@re D CoreText kFont2XPro
    description.axes = {{Tag('w', 'g', 'h', 't'), 400.0},
                        {Tag('w', 'd', 't', 'h'), 100.0},
                        {Tag('G', 'R', 'A', 'D'), 400.0},
                        {Tag('o', 'p', 's', 'z'), opsz}};
    //@re D CoreText TBaseFont::GetUnscaledTrackAmount
    description.trackingUnits = -12;
    //@re D CoreText InterpolateOpticalValue
    description.leadingOverrideUnits = 0.0;
    description.openItem =
        "body face selection: the chain from the descriptor to .SFNS-Regular is unread";
    return description;
}

//@re D UIFoundation +[NSFont paletteFontOfSize:]
SystemFontDescription MakePaletteDescription(const FontFace& face) {
    SystemFontDescription description = MakeBodyDescription();
    description.pointSize = 11.0;
    description.trackingUnits = UnscaledTrackAmount(face, 0.0, description.pointSize);
    return description;
}

//@re D CoreText kFont2XPro
SystemFontDescription MakeSemiboldDescription(double pointSize) {
    SystemFontDescription description = MakeBodyDescription();
    description.instanceName = ".SFNS-Semibold";
    description.pointSize = pointSize;
    description.axes.front().value = 590.0;
    return description;
}

//@re D CoreText kFont2XPro
SystemFontDescription MakeBoldDescription(double pointSize) {
    SystemFontDescription description = MakeBodyDescription();
    description.instanceName = ".SFNS-Bold";
    description.pointSize = pointSize;
    description.axes.front().value = 700.0;
    return description;
}

//@re D CoreText kFont2XPro
SystemFontDescription MakeMediumDescription(double pointSize) {
    SystemFontDescription description = MakeBodyDescription();
    description.instanceName = ".SFNS-Medium";
    description.pointSize = pointSize;
    description.axes.front().value = 510.0;
    return description;
}

//@re D CoreText kFont2XPro
SystemFontDescription MakeLightDescription(const FontFace& face, double pointSize) {
    SystemFontDescription description = MakeBodyDescription();
    description.instanceName = ".SFNS-Light";
    description.pointSize = pointSize;
    description.axes.front().value = 274.31500244140625;
    description.axes.back().value = ClampOpticalSize(pointSize);
    description.trackingUnits = UnscaledTrackAmount(face, 0.0, pointSize);
    return description;
}

//@re D CoreText kFontInfoSemiCondensed
SystemFontDescription MakeCondensedDescription(const FontFace& face, double pointSize, bool bold) {
    SystemFontDescription description = MakeBodyDescription();
    description.instanceName = bold ? ".SFNS-SemiCondensedBold" : ".SFNS-SemiCondensedRegular";
    description.pointSize = pointSize;
    description.axes[0].value = bold ? 760.0 : 410.0, description.axes[1].value = 80.0;
    description.trackingUnits = UnscaledTrackAmount(face, 0.0, pointSize);
    return description;
}

//@own: the regular instance as SFNSMono.ttf's fvar names it; CoreText's way from the design to the file is unread
SystemFontDescription MakeMonospacedDescription(double pointSize) {
    SystemFontDescription description;
    description.instanceName = ".SFNSMono-Regular";
    description.pointSize = pointSize;
    description.axes = {{Tag('w', 'g', 'h', 't'), 400.0}, {Tag('Y', 'A', 'X', 'S'), 324.3341064453125}};
    return description;
}

namespace {

struct Instance {
    const char* name;
    double weight, second;   // the second axis: GRAD of the upright, the rounded and the serif, YAXS of the others
};
using Instances = std::array<Instance, 9>;

// By FontWeight, as the `fvar` of each file has them.
constexpr Instances kUpright{{{".SFNS-Ultralight", 30.925003051757812, 400.0}, {".SFNS-Thin", 110.72500610351562, 400.0}, {".SFNS-Light", 274.31500244140625, 400.0},
                              {".SFNS-Regular", 400.0, 400.0}, {".SFNS-Medium", 510.0, 400.0}, {".SFNS-Semibold", 590.0, 400.0},
                              {".SFNS-Bold", 700.0, 400.0}, {".SFNS-Heavy", 860.0, 400.0}, {".SFNS-Black", 1000.0, 400.0}}};
constexpr Instances kItalic{{{".SFNS-UltralightItalic", 28.9299926757812, 400.0}, {".SFNS-ThinItalic", 112.720001220703, 400.0}, {".SFNS-LightItalic", 276.309997558594, 400.0},
                             {".SFNS-RegularItalic", 400.0, 400.0}, {".SFNS-MediumItalic", 508.0, 436.0}, {".SFNS-SemiboldItalic", 590.800003051758, 419.199996948242},
                             {".SFNS-BoldItalic", 700.0, 430.0}, {".SFNS-HeavyItalic", 858.399993896484, 400.0}, {".SFNS-BlackItalic", 1000.0, 400.0}}};
constexpr Instance kMonoLight{".SFNSMono-Light", 294.673095703125, 294.673095703125}, kMonoHeavy{".SFNSMono-Heavy", 900.0, 294.673095703125};
constexpr Instances kMonospaced{{kMonoLight, kMonoLight, kMonoLight,
                                 {".SFNSMono-Regular", 400.0, 324.3341064453125}, {".SFNSMono-Medium", 483.535095214844, 320.702194213867}, {".SFNSMono-Semibold", 571.307495117188, 324.939407348633},
                                 {".SFNSMono-Bold", 683.292999267578, 335.835296630859}, kMonoHeavy, kMonoHeavy}};
constexpr Instances kRounded{{{".SFNSRounded-Ultralight", 28.92999267578125, 400.0}, {".SFNSRounded-Thin", 112.72000122070312, 400.0}, {".SFNSRounded-Light", 276.30999755859375, 400.0},
                              {".SFNSRounded-Regular", 400.0, 400.0}, {".SFNSRounded-Medium", 508.0, 400.0}, {".SFNSRounded-Semibold", 590.8000030517578, 400.0},
                              {".SFNSRounded-Bold", 700.0, 400.0}, {".SFNSRounded-Heavy", 858.3999938964844, 400.0}, {".SFNSRounded-Black", 1000.0, 400.0}}};
constexpr Instance kSerifRegular{".NewYork-Regular", 400.0, 0.0};
constexpr Instances kSerif{{kSerifRegular, kSerifRegular, kSerifRegular, kSerifRegular, {".NewYork-Medium", 496.0, 0.0}, {".NewYork-Semibold", 568.0, 0.0},
                            {".NewYork-Bold", 674.0, 0.0}, {".NewYork-Heavy", 810.0, 0.0}, {".NewYork-Black", 934.0, 0.0}}};

} // namespace

//@re D CoreText kFont2XPro
SystemFontDescription MakeFaceDescription(const FontFace& file, double pointSize, const TextFace& face) {
    const Instance& instance = (face.design == FontDesign::Monospaced ? kMonospaced : face.design == FontDesign::Rounded ? kRounded : face.design == FontDesign::Serif ? kSerif : face.italic ? kItalic : kUpright).at(static_cast<std::size_t>(face.weight));
    SystemFontDescription description;
    description.instanceName = instance.name;
    description.pointSize = pointSize;
    if (face.custom != CustomFont::None) {
        // Of a font that is not the system's the axes it has, each as far as it goes, and its own track.
        description.instanceName = "";
        for (const AxisInfo& axis : file.Axes()) {
            const auto place = [&](double value) { description.axes.push_back({axis.tag, std::clamp(value, axis.minimum, axis.maximum)}); };
            if (axis.tag == Tag('w', 'g', 'h', 't')) place(100.0 * (static_cast<double>(face.weight) + 1.0));
            else if (axis.tag == Tag('o', 'p', 's', 'z')) place(pointSize);
            else if (axis.tag == Tag('i', 't', 'a', 'l') && face.italic) place(1.0);
            else if (axis.tag == Tag('s', 'l', 'n', 't') && face.italic) place(axis.minimum);
        }
        description.trackingUnits = UnscaledTrackAmount(file, 0.0, pointSize);
        return description;
    }
    if (face.design == FontDesign::Monospaced) {
        description.axes = {{Tag('w', 'g', 'h', 't'), instance.weight}, {Tag('Y', 'A', 'X', 'S'), instance.second}};
        return description;
    }
    if (face.design != FontDesign::Default) {
        description.axes = {{Tag('w', 'g', 'h', 't'), instance.weight}, {Tag('G', 'R', 'A', 'D'), instance.second}};
        // New York's optical sizes, as its file has them; the rounded has none.
        if (face.design == FontDesign::Serif) description.axes.push_back({Tag('o', 'p', 's', 'z'), std::clamp(pointSize, 12.0, 256.0)});
        description.trackingUnits = UnscaledTrackAmount(file, 0.0, pointSize);
        return description;
    }
    // The italic's optical sizes end at 28.
    constexpr double kItalicOpticalMaximum = 28.0;
    const double optical = ClampOpticalSize(pointSize);
    if (face.italic) description.axes = {{Tag('w', 'g', 'h', 't'), instance.weight}, {Tag('Y', 'A', 'X', 'S'), instance.second}, {Tag('o', 'p', 's', 'z'), std::min(optical, kItalicOpticalMaximum)}};
    else description.axes = {{Tag('w', 'g', 'h', 't'), instance.weight}, {Tag('w', 'd', 't', 'h'), 100.0}, {Tag('G', 'R', 'A', 'D'), instance.second}, {Tag('o', 'p', 's', 'z'), optical}};
    description.trackingUnits = UnscaledTrackAmount(file, 0.0, pointSize);
    return description;
}

//@re D CoreText TBaseFont::CalculateFontMetrics
LineMetrics MakeLineMetrics(const SystemFontDescription& description, int unitsPerEm,
                            int ascender, int descender, int lineGap) {
    const double scale = description.pointSize / unitsPerEm;
    LineMetrics metrics;
    metrics.ascent = ascender * scale;
    metrics.descent = -descender * scale;
    //@re D CoreText InterpolateOpticalValue
    metrics.leading =
        description.leadingOverrideUnits != 0.0 ? description.leadingOverrideUnits * scale
                                                : lineGap * scale;
    metrics.lineHeight = metrics.ascent + metrics.descent + metrics.leading;
    return metrics;
}

//@own: the face's hhea values into the metrics of a description
LineMetrics MakeLineMetrics(const SystemFontDescription& description, const FontFace& face) {
    return MakeLineMetrics(description, face.UnitsPerEm(), face.Ascender(), face.Descender(),
                           face.LineGap());
}

//@re D CoreText TAATTrakTable::UnscaledTrackAmountForSize
int UnscaledTrackAmount(std::span<const std::uint8_t> trak, double track, double pointSize) {
    if (trak.size() < 12 || ReadU16(trak, 0) != 1) return 0;
    std::size_t data = ReadU16(trak, 6);
    if (data == 0) data = ReadU16(trak, 8);
    if (data == 0) return 0;
    const std::size_t trackCount = ReadU16(trak, data);
    const std::size_t sizeCount = ReadU16(trak, data + 2);
    const std::size_t sizeTable = ReadU32(trak, data + 4);
    if (trackCount == 0 || sizeCount == 0) return 0;
    // A table that does not hold what it declares is refused, not read past its end.
    if (data + 8 + 8 * trackCount > trak.size() || sizeTable + 4 * sizeCount > trak.size()) return 0;
    for (std::size_t i = 0; i < trackCount; ++i) {
        if (ReadU16(trak, data + 8 + 8 * i + 6) + 2 * sizeCount > trak.size()) return 0;
    }

    std::vector<double> sizes;
    for (std::size_t i = 0; i < sizeCount; ++i) sizes.push_back(ReadFixed(trak, sizeTable + 4 * i));
    std::vector<double> trackValues;
    std::vector<std::size_t> valueOffsets;
    for (std::size_t i = 0; i < trackCount; ++i) {
        const std::size_t entry = data + 8 + 8 * i;
        trackValues.push_back(ReadFixed(trak, entry));
        valueOffsets.push_back(ReadU16(trak, entry + 6));
    }

    const Bracket bySize = BracketValue(sizes, pointSize);
    const auto amount = [&](std::size_t trackIndex) {
        const double a = ReadI16(trak, valueOffsets[trackIndex] + 2 * bySize.first);
        const double b = ReadI16(trak, valueOffsets[trackIndex] + 2 * bySize.second);
        return std::lerp(a, b, bySize.fraction);
    };
    const Bracket byTrack = BracketValue(trackValues, track);
    double result = amount(byTrack.first);
    if (byTrack.first != byTrack.second) {
        result = std::lerp(result, amount(byTrack.second), byTrack.fraction);
    }
    //@re D CoreText TFont::GetUnscaledTrackAmount
    return static_cast<int>(result);  // toward zero
}

//@own: the face's trak table into the table reader
int UnscaledTrackAmount(const FontFace& face, double track, double pointSize) {
    const std::vector<std::uint8_t> table = face.CopyTable(Tag('t', 'r', 'a', 'k'));
    return UnscaledTrackAmount(table, track, pointSize);
}

//@own: sets the description's axes on the face, those it has: a font that is not the system's stands in for it while that is on its way
bool ApplyDescription(const SystemFontDescription& description, FontFace& face) {
    std::vector<AxisValue> axes;
    for (const AxisValue& axis : description.axes)
        if (std::ranges::any_of(face.Axes(), [&](const AxisInfo& has) { return has.tag == axis.tag; })) axes.push_back(axis);
    return face.SetVariation(axes);
}

} // namespace Glassier::Text
