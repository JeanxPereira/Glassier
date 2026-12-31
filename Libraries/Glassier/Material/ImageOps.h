#pragma once

#include <cstdint>
#include <vector>

#include <Glassier/Types.h>

namespace Glassier {

// Premultiplied source-over of src onto dst with src's top-left at (x, y); clipped to dst.
void CompositeOver(Image& dst, const Image& src, int x, int y);

// Unpremultiply, decode each colour channel with the sRGB curve, premultiply; alpha unchanged.
Image ToLinearPremultiplied(const Image& image);

// IEEE 754 binary16 for every float of image.rgba, round to nearest even.
std::vector<std::uint16_t> ToHalfFloatRgba(const Image& image);

// The half floats of ToHalfFloatRgba(ToLinearPremultiplied(image)), bit for bit, written to `out`
// (4 per pixel, row-major) in one pass; `out` holds 4 * width * height values. A pixel equal to the
// one before it is not converted again.
void ToHalfFloatLinearPremultiplied(const Image& image, std::uint16_t* out);

// ToHalfFloatLinearPremultiplied's half floats, bit for bit, with the rows split into up to `bands` bands that are converted at the
// same time, one on the calling thread and each other on a thread of its own.
void ToHalfFloatLinearPremultipliedInBands(const Image& image, std::uint16_t* out, int bands);

// ToHalfFloatLinearPremultiplied's half floats over the rectangle (x, y, width, height) of the image alone, bit for bit, written
// row by row to `out` (4 * width * height values), the rows in up to `bands` bands converted at the same time.
void ToHalfFloatLinearPremultipliedRegion(const Image& image, int x, int y, int width, int height, std::uint16_t* out, int bands);

// Bilinear resample to round(width * factor) x round(height * factor), pixel centres as samples.
Image ResizeBilinear(const Image& image, double factor);

} // namespace Glassier
