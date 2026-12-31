#include <Glassier/Icon/IconSegmentation.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>

using namespace Glassier::Icon;

namespace {

using Paint = std::function<std::array<double, 3>(double, double)>;

// A rounded square of 256 pixels painted with `ground`, the shapes over it by how far inside them a point is.
IconBitmap Drawn(const Paint& ground, const std::vector<std::pair<std::function<double(double, double)>, Paint>>& shapes) {
    IconBitmap out{256, 256, std::vector<std::uint8_t>(256 * 256 * 4)};
    for (int y = 0; y < 256; ++y)
        for (int x = 0; x < 256; ++x) {
            const double u = x + 0.5, v = y + 0.5;
            std::array<double, 3> c = ground(u, v);
            for (const auto& [inside, paint] : shapes) {
                const double a = std::clamp(inside(u, v) + 0.5, 0.0, 1.0);
                const std::array<double, 3> with = paint(u, v);
                for (std::size_t k = 0; k < 3; ++k) c[k] = std::lerp(c[k], with[k], a);
            }
            const double dx = std::max(std::abs(u - 128) - 64.0, 0.0), dy = std::max(std::abs(v - 128) - 64.0, 0.0), alpha = std::clamp(64.5 - std::hypot(dx, dy), 0.0, 1.0);
            for (std::size_t k = 0; k < 3; ++k) out.At(x, y)[k] = static_cast<std::uint8_t>(std::lround(c[k] * alpha * 255.0));
            out.At(x, y)[3] = static_cast<std::uint8_t>(std::lround(alpha * 255.0));
        }
    return out;
}

Paint Flat(double r, double g, double b) {
    return [=](double, double) { return std::array{r, g, b}; };
}
std::function<double(double, double)> Disc(double cx, double cy, double r) {
    return [=](double x, double y) { return r - std::hypot(x - cx, y - cy); };
}
double Near(const std::array<float, 3>& c, double r, double g, double b) { return std::max({std::abs(c[0] - r), std::abs(c[1] - g), std::abs(c[2] - b)}); }

} // namespace

TEST_CASE("IconSegmentation: a white symbol on a flat ground comes out whole, white and with its soft edge") {
    const auto icon = SegmentIcon(Drawn(Flat(0.15, 0.8, 0.4), {{Disc(128, 128, 60), Flat(1, 1, 1)}}));
    REQUIRE(icon);
    CHECK(icon->face.kind == SegmentedPaint::Kind::Flat);
    CHECK(Near(icon->face.colour, 1, 1, 1) < 0.01);
    CHECK(Near(icon->ground.colour, 0.15, 0.8, 0.4) < 0.01);
    CHECK(icon->symbol.At(128, 128)[3] >= 254);
    CHECK(icon->symbol.At(20, 128)[3] == 0);
    CHECK(icon->symbol.At(0, 0)[3] == 0);
    int soft = 0;
    for (int x = 0; x < 256; ++x) soft += icon->symbol.At(x, 100)[3] > 10 && icon->symbol.At(x, 100)[3] < 245;
    CHECK(soft >= 1);
    CHECK(soft <= 4);
}

TEST_CASE("IconSegmentation: two colours are both kept, each as it is") {
    const auto icon = SegmentIcon(Drawn(Flat(1, 1, 1), {{Disc(90, 128, 40), Flat(0.8, 0.1, 0.1)}, {Disc(175, 128, 35), Flat(0.1, 0.2, 0.8)}}));
    REQUIRE(icon);
    CHECK(icon->face.kind == SegmentedPaint::Kind::Several);
    CHECK(std::abs(icon->symbol.At(90, 128)[0] - 204) <= 2);
    CHECK(std::abs(icon->symbol.At(175, 128)[2] - 204) <= 2);
    CHECK(icon->symbol.At(128, 40)[3] == 0);
}

TEST_CASE("IconSegmentation: a white symbol on a gradient, in a square whose corners are clear") {
    const Paint gradient = [](double, double y) { return std::array{0.1 + 0.1 * y / 256, 0.3 + 0.2 * y / 256, 0.75 + 0.2 * y / 256}; };
    const auto icon = SegmentIcon(Drawn(gradient, {{Disc(128, 128, 50), Flat(1, 1, 1)}}));
    REQUIRE(icon);
    CHECK(icon->face.kind == SegmentedPaint::Kind::Flat);
    CHECK(icon->ground.kind == SegmentedPaint::Kind::Bilinear);
    CHECK(icon->ground.corners[0][2] < icon->ground.corners[3][2]);
    CHECK(icon->symbol.At(128, 128)[3] >= 254);
    CHECK(icon->symbol.At(128, 30)[3] == 0);
}

TEST_CASE("IconSegmentation: a gradient symbol on a flat ground keeps its colours") {
    const Paint gradient = [](double x, double) { return std::array{0.1, 0.2 + 0.5 * x / 256, 0.9 - 0.3 * x / 256}; };
    const auto icon = SegmentIcon(Drawn(Flat(1, 1, 1), {{Disc(128, 128, 80), gradient}}));
    REQUIRE(icon);
    CHECK(icon->face.kind == SegmentedPaint::Kind::Complex);
    CHECK(icon->symbol.At(180, 128)[1] > icon->symbol.At(70, 128)[1] + 30);
    CHECK(icon->symbol.At(128, 128)[3] == 255);
}

TEST_CASE("IconSegmentation: one colour alone and a bright colour on a gradient are not told apart") {
    CHECK_FALSE(SegmentIcon(Drawn(Flat(0.5, 0.5, 0.5), {})));
    const Paint gradient = [](double, double y) { return std::array{0.1, 0.1, 0.2 + 0.4 * y / 256}; };
    CHECK_FALSE(SegmentIcon(Drawn(gradient, {{Disc(128, 128, 50), Flat(1, 0.3, 0)}})));
}
