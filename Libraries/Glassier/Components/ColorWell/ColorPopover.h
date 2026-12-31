#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <optional>

// What NSColorWell's minimal and expanded styles open under them: a row of twelve colours, a grid of 12 by 10, and for the minimal one a button
// that brings the colour panel. Notes: AppKit\ColorPopover26B131.md.
namespace Glassier::Components {

struct ColorPopoverActions {
    std::function<void(Color)> pick = {};     // each colour the press is over
    std::function<void()> close = {};         // the press is let go of
    std::function<void()> showPanel = {};     // the button's; there is no button without it
};
// Without `opacity` the cell of no colour cannot be chosen.
Runtime::Element ColorPopover(ColorPopoverActions actions, bool opacity);

// A colour with alpha 0 that is black: no colour.
bool IsEmptyColor(const Color& color);
// The line drawn in its place: systemRed, none without the system's catalogs.
std::optional<Color> EmptyColorLine();

} // namespace Glassier::Components
