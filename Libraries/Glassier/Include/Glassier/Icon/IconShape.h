#pragma once

// The shape of a program's icon that is only a picture, and what is done to the picture before its symbol is told from its ground
// (IconServices' ISShapeDetection and ISFallbackIconFactory). Read on 26B131 in Glassier-Evidence Notes/System/DockIconStyles26B131.md,
// sections 6.2 and 6.3.

#include <cstdint>
#include <optional>
#include <vector>

namespace Glassier::Icon {

// Premultiplied, encoded sRGB, R, G, B, A bytes, row-major, top row first.
struct IconBitmap {
    int width{}, height{};
    std::vector<std::uint8_t> rgba;

    const std::uint8_t* At(int x, int y) const { return rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4; }
    std::uint8_t* At(int x, int y) { return rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4; }
};

// A square or rectangle with round corners found in a picture, in pixels.
struct IconShape {
    int x{}, y{}, width{}, height{};
    int radius{};
};

// None for an outline that is no such shape. `opaque`: the picture has no alpha, and is its own shape.
std::optional<IconShape> DetectShape(const IconBitmap& picture, bool opaque = false);

enum class ShapeCategory { Circle, RoundLarge, RoundAboveStandard, Standard, RoundBelowStandard, RoundSmall, Square, Oblong };   // 0 to 7
ShapeCategory CategorizeShape(double width, double height, double radius);
// The corner radius of the system's own icon of that size.
double StandardCornerRadius(double width, double height);

IconBitmap Cropped(const IconBitmap& picture, int x, int y, int width, int height);
// The corners outside `radius` filled from what is beside them, inwards out, until only those of `standard` are left.
IconBitmap Outpainted(const IconBitmap& picture, int radius, int standard);
// The picture without the soft dark shadow around it. None when it has no such shadow.
std::optional<IconBitmap> WithoutShadow(const IconBitmap& picture);

} // namespace Glassier::Icon
