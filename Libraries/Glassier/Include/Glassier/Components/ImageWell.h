#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <memory>

// AppKit's image well: an NSImageView that can be edited, in the grey bezel (Notes\AppKit\ImageWellRuler26B131.md). A picture is dropped on it, or a file
// of one, or pasted; with the focus, Control+C, X and V copy, cut and paste it and Delete takes it away.
//
// Open seams: ImageWellPressed (the bezel is asked for pressed while a picture is held over the well, and the catalogs have none so: what is then drawn is not
// known, and it stays as it is), ImageWellFocus (the ring follows the bezel's own outline there, a rounded rectangle here).
namespace Glassier::Components {

// NSImageScaling.
enum class ImageScaling : std::uint8_t { ProportionallyDown = 0, AxesIndependently = 1, None = 2, ProportionallyUpOrDown = 3 };
// Where a picture of a size is drawn in a rectangle, in its middle.
Rect ImageFrame(Size image, const Rect& in, ImageScaling scaling);

inline constexpr double ImageWellInset = 8.0;

struct ImageWellOptions {
    ImageScaling scaling = ImageScaling::ProportionallyDown;
    int maxPixelSize = 0;   // the longest side of a picture taken from a file or from the clipboard; 0 for as it is
};

// As large as it is proposed, or as its picture with the bezel around it.
Runtime::Element ImageWell(Runtime::Binding<std::shared_ptr<const Image>> image, ImageWellOptions options = {});

} // namespace Glassier::Components
