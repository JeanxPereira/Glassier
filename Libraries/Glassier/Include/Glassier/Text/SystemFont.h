#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/TextFace.h>

namespace Glassier::Text {

// What CoreText gives a system UI font request (Notes/CoreText/SystemFontResolution.md): the
// variation coordinates of the named instance with opsz, the tracking amount, the leading
// override of the spliced component. The face file is chosen by the caller.
struct SystemFontDescription {
    const char* instanceName{};         // fvar named instance, e.g. ".SFNS-Bold"
    double pointSize{};
    std::vector<AxisValue> axes;        // wght, wdth, GRAD and opsz (opsz already clamped)
    int trackingUnits{};                // font units added to each non-zero advance
    double leadingOverrideUnits{};      // font units; 0 means the component has none
    const char* openItem{};             // null, or the open reading this description rests on
};

// Ascent, descent, leading and line height in points, as CTFontGetAscent, CTFontGetDescent and
// CTFontGetLeading report them; descent positive.
struct LineMetrics {
    double ascent{}, descent{}, leading{}, lineHeight{};
};

// The window title: `.AppleSystemUIFaceHeadline` at 13 pt.
SystemFontDescription MakeTitleDescription();

// A utility or HUD window's title: +[NSFont paletteFontOfSize:0.0], `.AppleSystemUIFont` regular at 11 pt, its Normal track from the face's
// `trak` at that size.
SystemFontDescription MakePaletteDescription(const FontFace& face);

// The body text: the SwiftUI system font at 13 pt, weight regular. Its weight rests on an open
// item (the chain from the descriptor to `.SFNS-Regular` is unread): see openItem.
SystemFontDescription MakeBodyDescription();

// The system font at a size, weight semibold (Font.Weight.semibold, trait 5 of kFont2XPro): the instance .SFNS-Semibold.
SystemFontDescription MakeSemiboldDescription(double pointSize);

// The system font at a size, weight bold (Font.Weight.bold, kFont2XPro's .SFNS-Bold, wght 700): a style's `.bold()` at its own size.
SystemFontDescription MakeBoldDescription(double pointSize);

// The system font at a size, weight medium (Font.Weight.medium 0.23, SwiftUICore 0x190dfc82c; entry 4 of kFont2XPro, 0x1e0833d78): the
// instance .SFNS-Medium, wght 510 in SFNS.ttf's fvar.
SystemFontDescription MakeMediumDescription(double pointSize);

// The system font at a size, weight light: the instance .SFNS-Light, wght 274.315 in SFNS.ttf's fvar, its optical size and its track those of the size.
SystemFontDescription MakeLightDescription(const FontFace& face, double pointSize);

// The system font with NSFontDescriptor's condensed trait at a size: the instance .SFNS-SemiCondensedRegular (wght 410, wdth 80), with the bold
// trait too .SFNS-SemiCondensedBold (wght 760), the track the face's `trak` gives at that size.
SystemFontDescription MakeCondensedDescription(const FontFace& face, double pointSize, bool bold);

// The system font of the monospaced design at a size, weight regular: the instance .SFNSMono-Regular of SFNSMono.ttf, whose axes are wght
// and YAXS. The face has no `trak`, so nothing is added to its advances.
SystemFontDescription MakeMonospacedDescription(double pointSize);

// A face of the system font at a size, `file` being the file of its design and slant (SFNS.ttf, SFNSItalic.ttf, SFNSMono.ttf, SFNSMonoItalic.ttf, SFNSRounded.ttf, NewYork.ttf, NewYorkItalic.ttf): the instance of its
// weight, at the size's optical size and with the Normal track the file's `trak` gives there. The monospaced design has no instance thinner than
// Light nor heavier than Heavy, and the serif none thinner than Regular: those stand for them.
SystemFontDescription MakeFaceDescription(const FontFace& file, double pointSize, const TextFace& face);

// The requested optical size clamped to the opsz axis [17, 96].
double ClampOpticalSize(double pointSize);

// The leadingOverride a text-style line height gives a component, in font units:
// line * unitsPerEm / size - (ascender + descender).
double LeadingOverrideUnits(double lineHeight, double pointSize, double unitsPerEm,
                            double ascenderUnits, double descenderUnits);

// The hhea ascender, descender (negative) and line gap of a face scaled to the description.
LineMetrics MakeLineMetrics(const SystemFontDescription& description, int unitsPerEm,
                            int ascender, int descender, int lineGap);
LineMetrics MakeLineMetrics(const SystemFontDescription& description, const FontFace& face);

// The `trak` amount in font units for a track value (-1 Tight, 0 Normal, 1 Loose) at a point
// size, from the raw `trak` table bytes; interpolated as CoreText does, truncated toward zero.
// Zero when the table is absent or not version 1.
int UnscaledTrackAmount(std::span<const std::uint8_t> trakTable, double track, double pointSize);
int UnscaledTrackAmount(const FontFace& face, double track, double pointSize);

// SetVariation of the axes the face has.
bool ApplyDescription(const SystemFontDescription& description, FontFace& face);

} // namespace Glassier::Text
