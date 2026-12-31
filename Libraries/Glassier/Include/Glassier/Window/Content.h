#pragma once

#include <Glassier/Types.h>
#include <Glassier/Window/Title.h>

// A window's text: its colour, the size its layout takes and its picture. Notes: SwiftUI\TemplateContent.md, CoreText\TextLayoutDefaults.md.
namespace Glassier::Window {

// `.primary` is the hierarchical level 0, which the AppKit system colour definition resolves to
// labelColor: black (Aqua) or white (DarkAqua) at 0xd8 of 0xff.
Color PrimaryTextColor(Appearance appearance);

// The size of a Text: the string drawing's bounding size rounded up to the pixel grid, width from
// the advance in points and height from the line's cell.
Size TextSize(double advance, const TitleCell& cell, double scale);

// A picture of text or a symbol: premultiplied pixels and where their top-left sits, in device pixels.
struct ContentLayer {
    Image image;
    int x{}, y{};
};

} // namespace Glassier::Window
