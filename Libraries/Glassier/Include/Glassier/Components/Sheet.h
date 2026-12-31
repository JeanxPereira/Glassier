#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Types.h>

#include <vector>

// A window's sheet as macOS 27 places and moves it (NSWindow's sheetBehavior 2, NSSheetMoveHelper), for a sheet drawn in its window's own tree.
// Note: AppKit\Sheet26B131.md. What a screen would show of a sheet larger than its window is the window's here: it is cut at its edges (seam
// SheetPastWindow), where AppKit's sticks out.
namespace Glassier::Components {

// -[NSThemeFrame _getCachedDefaultWindowCornerRadius] 0x18aca6624 for a titled window; an alert's is AlertCornerRadius.
inline constexpr double SheetCornerRadius = 16.0;

// Where a sheet of a size goes over a body whose title bar and toolbar end at `top`: centred on the whole window, or hanging from that line
// when it would go over it.
Rect PlaceSheet(Size sheet, Size body, double top);

// NSSheetAnimationTime's default, coming and going.
inline constexpr double SheetSeconds = 0.26;
enum class SheetStyle { Sheet, Alert };
struct SheetMotion {
    double rise = 0.0;      // points over its place
    double scale = 1.0;     // about its centre
    double alpha = 1.0;
    double dimming = 1.0;   // how much of the parent's dimming there is
    bool done = true;
};
// Reduce Motion takes the closing's animation away, not the opening's.
SheetMotion SheetShowMotion(double seconds, SheetStyle style);
SheetMotion SheetCloseMotion(double seconds, SheetStyle style, bool reduceMotion = false);

// What covers the window under a sheet, or the sheet under another, at a full amount: material 30, the catalogs' "Mica: SheetUnderlay". Its
// fortieth of the desktop's tint in the dark is not drawn (seam SheetDesktopTint), nor is it cut out around the window's buttons, which a
// window draws over its content.
std::vector<ControlOverlay> SheetUnderlay(const Rect& covered, double cornerRadius, Appearance appearance);

// The sheet's window under its content: its shadow (type 8), its fill, which is no glass (material 11, "Mica: Sheet": white, or the dark grey
// whose tenth of the desktop's tint is the grey here), and the shadow record's inner rim.
std::vector<ControlOverlay> SheetWindow(Size size, Appearance appearance, double scale);

} // namespace Glassier::Components
