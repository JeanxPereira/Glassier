#pragma once

// The finished picture of a program's icon that is only a picture, in each of the system's icon appearances (IconRendering's
// renderedIcon over an IconStack). Read on 26B131 in Glassier-Evidence Notes/System/IconRenderingModes26B131.md, sections 7 and 8.
//
// Drawn once for an icon, on the CPU, off the thread that draws: the distance filter its highlights need is two sweeps in series, a
// few milliseconds here and a stall of the whole GPU there.

#include <Glassier/Icon/IconStack.h>
#include <Glassier/Types.h>

namespace Glassier::Icon {

enum class IconLook {
    Light,
    Dark,
    Clear,        // weights, not colours: laid with clearIconBlendMode over the glass, light or dark
    TintedDark,   // laid with screenBlendMode over the glass
};

// The icon `side` points wide at `scale`, premultiplied encoded sRGB. `tint` is of TintedDark's alone.
Image DrawBitmapIcon(const IconStack& stack, IconLook look, double side, double scale, Color tint = {1, 1, 1, 1});

} // namespace Glassier::Icon
