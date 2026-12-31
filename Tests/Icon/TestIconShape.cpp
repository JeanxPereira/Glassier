#include <Glassier/Icon/IconShape.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace Glassier::Icon;

namespace {

IconBitmap Painted(int side, const std::function<double(double, double)>& alpha, int r, int g, int b) {
    IconBitmap out{side, side, std::vector<std::uint8_t>(static_cast<std::size_t>(side * side) * 4)};
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const double a = std::clamp(alpha(x + 0.5, y + 0.5), 0.0, 1.0);
            std::uint8_t* const p = out.At(x, y);
            p[0] = static_cast<std::uint8_t>(r * a), p[1] = static_cast<std::uint8_t>(g * a), p[2] = static_cast<std::uint8_t>(b * a), p[3] = static_cast<std::uint8_t>(255.0 * a);
        }
    return out;
}

// How far inside a rounded square inset by `inset` a point is.
double Inside(double x, double y, double side, double inset, double radius) {
    const double half = side / 2.0 - inset, u = std::abs(x - side / 2.0) - (half - radius), v = std::abs(y - side / 2.0) - (half - radius);
    return radius - std::hypot(std::max(u, 0.0), std::max(v, 0.0)) - std::min(std::max(u, v), 0.0);
}

} // namespace

TEST_CASE("IconShape: a rounded square is found with its place and its radius") {
    for (const double radius : {30.0, 52.0, 80.0}) {
        const auto shape = DetectShape(Painted(256, [&](double x, double y) { return Inside(x, y, 256, 20, radius) + 0.5; }, 200, 40, 40));
        REQUIRE(shape);
        CHECK(shape->x == 20);
        CHECK(shape->y == 20);
        CHECK(shape->width == 216);
        CHECK(shape->height == 216);
        CHECK(std::abs(shape->radius - radius) <= 4.0);
    }
}

TEST_CASE("IconShape: a circle is one, a picture without alpha is all of it, a cross and an oblong are none") {
    const auto circle = DetectShape(Painted(256, [](double x, double y) { return 120.0 - std::hypot(x - 128, y - 128) + 0.5; }, 10, 90, 200));
    REQUIRE(circle);
    CHECK(CategorizeShape(circle->width, circle->height, circle->radius) == ShapeCategory::Circle);
    const IconBitmap cross = Painted(256, [](double x, double y) { return std::abs(x - 128) < 30 || std::abs(y - 128) < 30 ? 1.0 : 0.0; }, 9, 9, 9);
    CHECK_FALSE(DetectShape(cross));
    CHECK(DetectShape(cross, true)->radius == 0);
    CHECK_FALSE(DetectShape(Painted(256, [](double, double y) { return std::abs(y - 128) < 60 ? 1.0 : 0.0; }, 9, 9, 9)));
}

TEST_CASE("IconShape: the categories by radius, from the square to the circle") {
    CHECK(CategorizeShape(100, 100, 0) == ShapeCategory::Square);
    CHECK(CategorizeShape(100, 100, 8) == ShapeCategory::RoundSmall);
    CHECK(CategorizeShape(100, 100, 20) == ShapeCategory::RoundBelowStandard);
    CHECK(CategorizeShape(100, 100, 25) == ShapeCategory::Standard);
    CHECK(CategorizeShape(100, 100, 28) == ShapeCategory::RoundAboveStandard);
    CHECK(CategorizeShape(100, 100, 40) == ShapeCategory::RoundLarge);
    CHECK(CategorizeShape(100, 100, 48) == ShapeCategory::Circle);
    CHECK(CategorizeShape(100, 90, 25) == ShapeCategory::Oblong);
}

TEST_CASE("IconShape: outpainting fills the corners up to the standard radius with the colour beside them") {
    const IconBitmap round = Painted(200, [](double x, double y) { return Inside(x, y, 200, 0, 60) + 0.5; }, 40, 160, 90);
    const IconBitmap filled = Outpainted(round, 60, 52);
    int before = 0, after = 0;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 200; ++x) {
            before += round.At(x, y)[3] >= 250, after += filled.At(x, y)[3] >= 250;
            if (filled.At(x, y)[3] >= 250) CHECK(std::abs(filled.At(x, y)[1] - 160) <= 2);
        }
    CHECK(after > before);
    CHECK(filled.At(0, 0)[3] == 0);
}

TEST_CASE("IconShape: a soft dark shadow goes and the face stays; a coloured glow is no shadow") {
    const auto cast = [](int r, int g, int b) {
        IconBitmap out = Painted(128, [](double x, double y) { return 0.4 * std::clamp((60.0 - std::hypot(x - 64, y - 64)) / 25.0, 0.0, 1.0); }, r, g, b);
        const IconBitmap face = Painted(128, [](double x, double y) { return std::abs(x - 64) < 20 && std::abs(y - 64) < 20 ? 1.0 : 0.0; }, 220, 60, 30);
        for (int y = 0; y < 128; ++y)
            for (int x = 0; x < 128; ++x)
                if (face.At(x, y)[3] == 255) std::copy_n(face.At(x, y), 4, out.At(x, y));
        return out;
    };
    const auto clean = WithoutShadow(cast(0, 0, 0));
    REQUIRE(clean);
    CHECK(clean->At(64, 64)[0] == 220);
    CHECK(clean->At(64, 64)[3] == 255);
    CHECK(clean->At(64, 95)[3] == 0);
    CHECK(clean->At(64, 85)[3] <= 2);
    CHECK_FALSE(WithoutShadow(cast(255, 0, 0)));
}
