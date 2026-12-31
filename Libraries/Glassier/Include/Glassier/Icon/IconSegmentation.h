#pragma once

// The symbol of a program's icon told from its ground, when the icon is only a picture (IconServices' ISIconSegmentation, the part the
// light appearance asks for). Read on 26B131 in Glassier-Evidence Notes/System/DockIconStyles26B131.md, section 6.4. A square icon of
// 256 pixels takes milliseconds: not for the thread that draws.

#include <Glassier/Icon/IconShape.h>

#include <array>
#include <optional>

namespace Glassier::Icon {

struct SegmentedPaint {
    enum class Kind { Flat, Several, Bilinear, Complex };
    Kind kind = Kind::Flat;
    std::array<float, 3> colour{};   // encoded sRGB: the colour, or the mean of them
    std::array<float, 3> edge{};     // the mean along the edge between the two; `colour` for a flat one
    std::array<std::array<float, 3>, 4> corners{};   // top left, top right, bottom right, bottom left, of a bilinear ground
};

struct SegmentedIcon {
    IconBitmap symbol;   // of the icon's size, clear where the ground is
    SegmentedPaint face, ground;
};

// None when the two cannot be told apart: the icon is used as it is.
std::optional<SegmentedIcon> SegmentIcon(const IconBitmap& icon);

} // namespace Glassier::Icon
