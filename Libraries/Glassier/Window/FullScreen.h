#pragma once

#include <Glassier/Types.h>

// The title bar of a window in full screen (Notes: AppKit\FullScreen.md "Title bar in full screen and the menu bar reveal"): the
// title bar view moves into a companion window parked above the screen and comes down with the menu bar's reveal. The reveal's
// trigger, delay and duration are the menu bar agent's, outside the corpus; Glassier stands in for it here.
namespace Glassier::Window {

// Whether the bar is shown after the pointer moved to `pointer` (body points), given whether it was shown before: it comes down
// when the pointer reaches the screen's top device row and stays while the pointer is over its 32 points.
bool FullScreenTitleBarShown(bool shown, Point pointer, double scale);

} // namespace Glassier::Window
