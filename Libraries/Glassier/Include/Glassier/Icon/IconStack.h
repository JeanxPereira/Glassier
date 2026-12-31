#pragma once

// What a program's icon that is only a picture is drawn from: a ground, its picture or the symbol told from it, and how the light falls
// on it (IconServices' composition over ISFallbackIconFactory). Read on 26B131 in Glassier-Evidence Notes/System/DockIconStyles26B131.md,
// sections 6.1, 6.2, 6.5 and 6.6. Takes milliseconds: not for the thread that draws. The pixels are the BitmapIcon kernel's.

#include <Glassier/Icon/IconSegmentation.h>

#include <array>
#include <optional>

namespace Glassier::Icon {

// How the symbol's group is lit. None: the picture has no light of its own.
struct IconLighting {
    double translucency{};        // 0 for a symbol of several colours
    bool darklightsFirst{};       // the specular placement 2; else each entry after the picture (1)
    bool chromaticShadow{};       // the shadow style 2: the picture's own colours; else black (3)
};

struct IconStack {
    bool plain{};                                    // no ground of its own: the system's plate, a grey one in the light
    std::array<float, 3> top{}, bottom{};            // the ground's gradient, encoded sRGB; the same for one colour, the light plate's for a plain one
    IconBitmap picture;                              // centred, its longer side `scale` of the icon's
    double scale = 1.0;
    double radius{};                                 // the picture's continuous corners cut to this radius, in its own pixels; 0 whole
    std::optional<IconLighting> lighting;
    std::optional<IconBitmap> glints;                // a symbol that only lights the picture, over a ground of many colours
};

// Whether a symbol's outline takes the light well: no soft body, no crowded edges, enough of it filled.
bool TakesSpecular(const IconBitmap& symbol);

// `opaque`: the picture has no alpha. The picture is square.
IconStack StackOf(const IconBitmap& picture, bool opaque = false);

} // namespace Glassier::Icon
