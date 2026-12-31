#pragma once

// IconRendering (ICR): the chiclet icon as IconFoundation asks it of `renderedIconWithConfiguration:` under Solarium, for a
// graphic icon configuration (an enclosure colour and a symbol). Read on 26B131 in Glassier-Evidence
// Notes/Settings/SettingsWindow26B131.md, section 39. The pixels are drawn by the IconRender compute kernel.

#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Types.h>

#include <optional>
#include <span>
#include <vector>

namespace Glassier::Icon {

// An sRGB colour's Display P3 components (gamma encoded, extended) and back: IconColor holds its colours as RenderBox colours of
// space 3 (DisplayP3), and RenderBox converts a gradient's P3 stops to its pass's space before interpolating.
Color DisplayP3FromSRGB(Color srgb);
Color SRGBFromDisplayP3(Color p3);

// The automatic gradient a one-colour enclosure becomes: `top` at the gradient's start, `bottom` at its end.
struct AutomaticGradientStops {   // Display P3 components, as the enclosure's
    Color top;
    Color bottom;
};

// `Icon.Fill.resolve`'s automatic gradient of `color` (encoded components, alpha kept). Empty for a colour whose band darkens
// (luma above 0.75): that band's stop order is not read.
std::optional<AutomaticGradientStops> AutomaticGradient(Color color);

// Where ICR draws in an icon of `side` points: the chiclet's square, its continuous corner radius, the 1024 canvas's scale onto
// it and the size class its parameters are taken at.
struct IconGeometry {
    Rect chiclet;
    double cornerRadius{};
    double canvasScale{};   // points per canvas unit
    int sizeClass{};        // 0 to 3
};

IconGeometry IconGeometryFor(double side);

// One resolved highlight (HighlightSettings at the icon's size class): distances in canvas units, angles in radians from the
// light's direction.
struct HighlightEntry {
    double brightness{};
    double opacity{};
    double distance{};
    double minDistancePixels{};
    double gain{};          // the distance mask's alpha gain
    double spread{};
    double bias{};
    double angle{};
};

// The chiclet's drop shadow at a size class, in canvas units.
struct ChicletShadow {
    double opacity{};
    double radius{};
    double offsetX{}, offsetY{};
};

ChicletShadow ChicletShadowAt(int sizeClass);

// The chiclet's six highlight entries (keySharp, keyDiffuse, fillSharp, fillDiffuse, the dark one twice at +-pi/2, rim) as the
// default, bright and dim sets hold them, at every size class.
std::span<const HighlightEntry> ChicletHighlights();

// A closed outline as line segments (x0, y0, x1, y1), in points, y down.
using Outline = std::vector<Point>;

// A continuous rounded rect's.
Outline ContinuousOutline(const Rect& frame, double radius);

// One layer of the symbol: its outlines, whether it clears what lies under it, its opacity.
struct GlyphLayerOutlines {
    std::vector<Outline> outlines;
    bool clearBehind{};
    double opacity = 1.0;
};

// What one icon needs: its side in points, the device scale, the fill's stops, the chiclet's highlights, the glyph's outlines
// (placed, in points) and colour.
struct IconDrawing {
    double side{};
    double scale{};
    AutomaticGradientStops fill;
    std::span<const HighlightEntry> highlights;
    std::span<const GlyphLayerOutlines> glyph;
    Color glyphColor{1, 1, 1, 1};
    double glyphTranslucency{};   // the glyph layer's translucency, as CoreUI sets it for the icon's size
};

// The glyph layer's translucency CoreUI sets for an icon stack `side` points wide (sub_18F3038B8): 0.3 from 48 points, else 0.1.
double GlyphLayerTranslucency(double side);

// A graphic icon's symbol placed in an icon of `side` points (IconFoundation's icon stack, CoreUI's encapsulated glyph): the
// symbol at `pointSize` and `scalars`, its metric centre on the stack's centre, moved by the automatic centring in the stack's
// rounded rect (corner 0.26 of its width), then the stack mapped onto the chiclet. Its layers' outlines in icon points, y down.
std::vector<GlyphLayerOutlines> PlaceGraphicSymbol(const Symbol::MixedGlyph& glyph, double side, double pointSize);

// The IconRender kernel's uniforms for `drawing` (floats, the chiclet's and the glyph's segments after them).
// RenderBox's distance filter table: the sub-pixel offset of an edge pixel's centre to the edge, by its coverage (column) and
// its gradient's aspect (row).
std::span<const float, 256> DistanceTable();

std::vector<float> IconUniforms(const IconDrawing& drawing);

} // namespace Glassier::Icon
