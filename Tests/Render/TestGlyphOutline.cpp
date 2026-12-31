// The edge of overlapping contours: what an 8 of two rings, or two shapes laid over one another, is as one shape.
#include <Glassier/Render/PathField.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace Glassier;

namespace {

//@own: a rectangle's four segments, clockwise as drawn (y down), or the other way
void AddRect(std::vector<std::array<float, 4>>& out, float x0, float y0, float x1, float y1, bool reversed = false) {
    const std::array<std::array<float, 2>, 4> p{{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}};
    for (int i = 0; i < 4; ++i) {
        const auto& a = p[static_cast<std::size_t>(i)];
        const auto& b = p[static_cast<std::size_t>((i + 1) % 4)];
        if (reversed) out.push_back({b[0], b[1], a[0], a[1]});
        else out.push_back({a[0], a[1], b[0], b[1]});
    }
}

//@own: the pieces' length
double Length(const std::vector<std::array<float, 4>>& segments) {
    double sum = 0.0;
    for (const auto& s : segments) sum += std::hypot(s[2] - s[0], s[3] - s[1]);
    return sum;
}

} // namespace

TEST_CASE("OutlineOf drops the edges two overlapping contours have inside each other") {
    std::vector<std::array<float, 4>> segments;
    AddRect(segments, 0, 0, 10, 10);
    AddRect(segments, 4, 6, 14, 16);
    const auto outline = Render::OutlineOf(segments);
    // The union's perimeter: both perimeters less the overlap's (6 by 4).
    CHECK(Length(outline) == doctest::Approx(80.0 - 20.0));
    for (const auto& s : outline) {
        const double x = 0.5 * (s[0] + s[2]), y = 0.5 * (s[1] + s[3]);
        CHECK_FALSE((x > 0.01 && x < 9.99 && y > 0.01 && y < 9.99));
        CHECK_FALSE((x > 4.01 && x < 13.99 && y > 6.01 && y < 15.99));
    }
}

TEST_CASE("OutlineOf keeps a counter and a shape apart") {
    std::vector<std::array<float, 4>> segments;
    AddRect(segments, 0, 0, 10, 10);
    AddRect(segments, 3, 3, 7, 7, true);
    AddRect(segments, 20, 0, 30, 10);
    CHECK(Length(Render::OutlineOf(segments)) == doctest::Approx(40.0 + 16.0 + 40.0));
}
