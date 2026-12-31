#include "Window/FullScreen.h"

#include <Glassier/Window/Metrics.h>

namespace Glassier::Window {

//@own: Windows stand-in for the menu bar agent's reveal (not in the corpus), agreed with the owner on 2026-12-07: the top device row brings the bar down at once (AppKit's zero-duration path sets the reveal without animation) and the pointer leaving the bar's 32 points takes it up
bool FullScreenTitleBarShown(bool shown, Point pointer, double scale) {
    if (!shown) return pointer.y < 1.0 / scale;
    return pointer.y < TitleBarHeight;
}

} // namespace Glassier::Window
