#pragma once

// The numbers an icon's glass is drawn with in a year's systems (ICRRenderingParameters), at the one size class the painter draws: an icon of
// 206 points, which 27 draws as its large class and 26 as its display one. Lengths are in points of the canvas of 1024 unless they say pixels.

#include <Glassier/Icon/IconScene.h>

#include <span>

namespace Glassier::Icon {

// One light along an edge.
struct EdgeLight {
    double brightness, opacity;
    double outside;                 // the opacity of a dark light that falls outside the shape; below 0 it never does
    double distance, leastDistance; // how far in it reaches; the second in pixels
    double inset, leastInset;       // where it begins; the second in pixels
    double spread, bias, angle;     // radians from the light's own way
    double curvature;
    bool Dark() const { return brightness < 0.5; }
};

// Which lights: by the plate's own brightness, or by the look of an icon without its colours.
enum class LightSet { Default, Bright, Dim, Clear, Screened };

// A colour's luma moved into a range and its chroma scaled.
struct Vibrancy {
    double low, high, chroma;
};

struct IconYear {
    bool year26;

    double lightFrom;                               // the light's longitude
    bool lightsMoveColor;                           // a glyph's lights move the colour beneath them, rather than add to it
    double dim = 0.2, bright = 0.99;                // the plate's lightness below and above which it is one or the other
    bool dimByLightest;                             // dim when its lightest colour is, rather than its darkest
    bool plateByAppearance;                         // the plate's lights are the appearance's, not its brightness's

    double lightTop, lightBottom, darkTop, darkBottom;   // the greys of the system's two fills
    double gradientBase, gradientDim, gradientMidDim, gradientMidBright, gradientBright;   // the automatic gradient's

    double refraction;                              // the farthest the glass moves what is behind it
    bool nearestField;                              // where two layers' glass meet, the deeper one's edge counts

    double shadowX, shadowY, shadowBlur, shadowRing;   // without a ring the whole shape casts it
    double shadowVibrant, shadowNeutral;            // opacities
    double shadowBrightness;                        // of its own colour, when it has one
    IconBlend shadowBlend, shadowOnDim;
    bool shadowOverContent, shadowOfOpaqueFill;

    double glowRadius, glowOpacity;                 // none at 0
    bool simpleTranslucency;                        // down the whole frame, rather than another one along the edge
    bool systemFillsWholeCanvas, paintsHiddenFills;
    bool tintsPlateLights, clearLooks;

    std::span<const EdgeLight> Plate(LightSet set) const;
    std::span<const EdgeLight> Glyph(LightSet set) const;
};

const IconYear& IconYearOf(bool year26);

} // namespace Glassier::Icon
