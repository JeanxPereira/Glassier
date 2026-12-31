#pragma once

// What the files of a Wayland window share: an object let go of by its own function, and the points that are whole pixels.
#include <cmath>
#include <memory>
#include <numeric>

namespace Glassier::Platform {

template <auto Destroy>
struct Released {
    template <class T>
    void operator()(T* object) const { Destroy(object); }
};
template <class T, auto Destroy>
using Owned = std::unique_ptr<T, Released<Destroy>>;

// The least whole number of points that is a whole number of pixels at a scale in 120ths; 1 where that is far apart.
//@own: the grid a surface's edges keep to
inline int PointStep(double scale) {
    const int least = 120 / std::gcd(static_cast<int>(std::lround(scale * 120.0)), 120);
    return least <= 24 ? least : 1;
}

} // namespace Glassier::Platform
