#include <Glassier/Material/ContinuousCorner.h>

#include <algorithm>
#include <cmath>
#include <ostream>
#include <vector>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Material;

namespace {

constexpr double F = 1.528665; // AppKit\WindowFrame.md, judged
constexpr double R = 16.0;     // AppKit\WindowFrame.md radius 16.0

} // namespace

TEST_CASE("ContinuousRoundedRect: straight edges between corners and a closed path") {
    const std::vector<PathSegment> path = ContinuousRoundedRect({0, 0, 100, 100}, R);
    // Corner 2 starts with a line from (24.45864, 0) to (100 - 24.45864, 0).
    CHECK(path[4].kind == PathSegment::Kind::Line);
    CHECK(path[4].p[0].x == doctest::Approx(100.0 - F * R));
    CHECK(path[4].p[0].y == doctest::Approx(0.0));
    CHECK(path[8].kind == PathSegment::Kind::Line); // corner 8 start
    CHECK(path[8].p[0].x == doctest::Approx(100.0));
    CHECK(path[8].p[0].y == doctest::Approx(100.0 - F * R));
    CHECK(path[12].kind == PathSegment::Kind::Line); // corner 4 start
    CHECK(path[12].p[0].x == doctest::Approx(F * R));
    CHECK(path[12].p[0].y == doctest::Approx(100.0));
    // Closed: the last segment returns to the first Move point.
    CHECK(path.back().kind == PathSegment::Kind::Line);
    CHECK(path.back().p[0].x == doctest::Approx(path[0].p[0].x));
    CHECK(path.back().p[0].y == doctest::Approx(path[0].p[0].y));
}

TEST_CASE("BodyMask: symmetry") {
    const std::vector<float> mask = BodyMask(480, 300, 1.0);
    REQUIRE(mask.size() == 480u * 300u);
    for (int y = 0; y < 300; ++y) {
        for (int x = 0; x < 480; ++x) {
            const float v = mask[static_cast<std::size_t>(y) * 480 + x];
            CHECK(v == mask[static_cast<std::size_t>(y) * 480 + (479 - x)]);
            CHECK(v == mask[static_cast<std::size_t>(299 - y) * 480 + x]);
        }
    }
}

TEST_CASE("BodyMask: coverage that needs no reference") {
    const std::vector<float> mask = BodyMask(480, 300, 1.0);
    const auto at = [&](int x, int y) { return mask[static_cast<std::size_t>(y) * 480 + x]; };
    CHECK(at(0, 0) == 0.0f);
    CHECK(at(25, 25) == 1.0f);
    CHECK(at(240, 0) == 1.0f);
    CHECK(at(0, 150) == 1.0f);
}

TEST_CASE("BodyMask: nine-part stretch of the corner image") {
    const std::vector<float> mask = BodyMask(480, 300, 1.0);
    const Image corner = CornerMaskImage(1.0);
    CHECK(corner.width == 51);
    CHECK(corner.height == 51);
    const auto at = [&](int x, int y) { return mask[static_cast<std::size_t>(y) * 480 + x]; };
    for (int y = 0; y < 25; ++y) {
        for (int x = 0; x < 25; ++x) CHECK(at(x, y) == corner.Pixel(x, y)[3]);
    }
    CHECK(at(100, 0) == at(25, 0));
}

TEST_CASE("BodyMask: coverage never decreases along the corner diagonal") {
    const std::vector<float> mask = BodyMask(480, 300, 1.0);
    float previous = 0.0f;
    for (int i = 0; i <= 25; ++i) {
        const float v = mask[static_cast<std::size_t>(i) * 480 + i];
        CHECK(v >= previous);
        previous = v;
    }
}

TEST_CASE("CornerMaskImage: other scales still produce an image") {
    CHECK(CornerMaskImage(2.0).width == 101);
    CHECK(CornerMaskImage(1.25).width == 2 * 31 + 1);
}

namespace {

// The coverage CornerMaskImage stands for, computed the plain way: the path of ContinuousRoundedRect over the (2c + 1) square,
// each cubic flattened into 32 straight segments, each pixel the share of its 8 x 8 grid of sample points that the even-odd
// rule puts inside, every sample tested against every edge.
Image PlainCornerMask(double scale) {
    const int side = 2 * static_cast<int>(std::lround(25.0 * scale)) + 1;
    std::vector<Point> polygon;
    Point current{};
    for (const PathSegment& segment : ContinuousRoundedRect({0.0, 0.0, static_cast<double>(side), static_cast<double>(side)}, R * scale)) {
        if (segment.kind == PathSegment::Kind::Cubic) {
            const Point a = current, b = segment.p[0], c = segment.p[1], d = segment.p[2];
            for (int i = 1; i <= 32; ++i) {
                const double t = static_cast<double>(i) / 32;
                const double u = 1.0 - t;
                polygon.push_back({u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x,
                                   u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y});
            }
            current = d;
        } else {
            polygon.push_back(segment.p[0]);
            current = segment.p[0];
        }
    }
    const auto inside = [&polygon](double x, double y) {
        bool in = false;
        for (std::size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
            const Point& a = polygon[i];
            const Point& b = polygon[j];
            if ((a.y > y) != (b.y > y) && x < (b.x - a.x) * (y - a.y) / (b.y - a.y) + a.x) in = !in;
        }
        return in;
    };
    Image image = Image::Make(side, side);
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            int hits = 0;
            for (int sy = 0; sy < 8; ++sy)
                for (int sx = 0; sx < 8; ++sx)
                    if (inside(x + (sx + 0.5) / 8, y + (sy + 0.5) / 8)) ++hits;
            const float coverage = static_cast<float>(hits) / 64;
            image.Pixel(x, y)[0] = coverage;
            image.Pixel(x, y)[3] = coverage;
        }
    }
    return image;
}

} // namespace

TEST_CASE("CornerMaskImage is the plain supersampled coverage of the flattened path, bit for bit") {
    for (const double scale : {1.0, 1.25, 2.0}) {
        CAPTURE(scale);
        const Image plain = PlainCornerMask(scale);
        const Image mask = CornerMaskImage(scale);
        REQUIRE(mask.width == plain.width);
        REQUIRE(mask.height == plain.height);
        CHECK(mask.rgba == plain.rgba);
    }
}

TEST_CASE("CornerMaskSide is the side of CornerMaskImage without making it") {
    for (const double scale : {1.0, 1.25, 1.5, 1.75, 2.0, 2.5, 3.0}) {
        CAPTURE(scale);
        CHECK(CornerMaskSide(scale) == CornerMaskImage(scale).width);
    }
}
