#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace Glassier {

// Points or pixels, top-left origin, y down.
struct Point {
    double x{}, y{};
    bool operator==(const Point&) const = default;
};

struct Size {
    double width{}, height{};
    bool operator==(const Size&) const = default;
};

struct Rect {
    double x{}, y{}, width{}, height{};
    bool operator==(const Rect&) const = default;
};

enum class Appearance { Light, Dark };

enum class ActiveState { Active, Inactive };

// Straight alpha, encoded sRGB, each component 0 to 1.
struct Color {
    float r{}, g{}, b{}, a{};
    bool operator==(const Color&) const = default;
};

// Premultiplied, encoded sRGB, 4 floats per pixel, row-major, top row first.
struct Image {
    int width{}, height{};
    std::vector<float> rgba;

    static Image Make(int w, int h) {
        Image image;
        image.width = w;
        image.height = h;
        image.rgba.assign(static_cast<std::size_t>(4) * w * h, 0.0f);
        return image;
    }

    // The image made w x h in the storage it holds: nothing is allocated when that many pixels fit in it; more storage is taken
    // without the old pixels copied, half as much again as it held when that is more, so that sizes growing step by step (a
    // zoom) allocate a few times. The pixels are then unspecified: the caller writes every pixel it reads.
    void Reshape(int w, int h) {
        const std::size_t size = static_cast<std::size_t>(4) * static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
        if (rgba.capacity() < size) {
            std::vector<float> storage;
            storage.reserve(std::max(size, rgba.capacity() + rgba.capacity() / 2));
            rgba.swap(storage);
        }
        rgba.resize(size);
        width = w;
        height = h;
    }

    float* Pixel(int x, int y) {
        return rgba.data() + 4 * (static_cast<std::size_t>(y) * width + x);
    }

    const float* Pixel(int x, int y) const {
        return rgba.data() + 4 * (static_cast<std::size_t>(y) * width + x);
    }
};

struct Margins {
    double left{}, top{}, right{}, bottom{};
};

} // namespace Glassier
