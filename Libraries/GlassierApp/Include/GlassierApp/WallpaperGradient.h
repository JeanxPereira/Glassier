#pragma once

#include <Glassier/Types.h>

#include <array>

// The Colors wallpaper with its Gradient switch on, as WallpaperGradientExtension makes it on macOS 27.2.1 (26B131): the base colour and one
// derived from it, the pair a CAGradientLayer's two colours; with the switch off the base twice. Notes: Settings\WallpaperPane26B131.md, 12.
namespace Glassier::Components {

// The two colours of the wallpaper, in the layer's order, straight (not premultiplied), sRGB.
std::array<Color, 2> WallpaperGradientColors(Color base, bool gradient);

// The wallpaper's picture: the layer's two colours mixed along its axis, one texel wide, 256 tall, the first colour's end on the bottom
// row (startPoint (0.5, 0) of a layer that is not flipped). Its height is stretched over the body.
Image WallpaperGradientImage(Color base, bool gradient);

}   // namespace Glassier::Components
