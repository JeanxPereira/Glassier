#include <Glassier/Icon/BitmapIcon.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>

using namespace Glassier;
using namespace Glassier::Icon;

namespace {

struct Paint {
    double r{}, g{}, b{}, a{};
};

IconBitmap Drawn(int side, const std::function<Paint(double, double)>& at) {
    IconBitmap out{side, side, std::vector<std::uint8_t>(static_cast<std::size_t>(side * side) * 4)};
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const Paint p = at(x + 0.5, y + 0.5);
            const double a = std::clamp(p.a, 0.0, 1.0);
            std::uint8_t* const to = out.At(x, y);
            for (const auto& [i, v] : {std::pair{0, p.r * a}, {1, p.g * a}, {2, p.b * a}, {3, a}}) to[i] = static_cast<std::uint8_t>(std::lround(v * 255.0));
        }
    return out;
}

double Disc(double x, double y, double cx, double cy, double r) { return std::clamp(r + 0.5 - std::hypot(x - cx, y - cy), 0.0, 1.0); }

// A rounded square of the system's own corner in one colour, a white disc on it.
IconBitmap DiscOnColour(double r, double g, double b) {
    return Drawn(256, [=](double x, double y) {
        const double half = 114.0, corner = 59.0, u = std::abs(x - 128.0) - (half - corner), v = std::abs(y - 128.0) - (half - corner);
        const double in = corner - std::hypot(std::max(u, 0.0), std::max(v, 0.0)) - std::min(std::max(u, v), 0.0), d = Disc(x, y, 128, 128, 60);
        return Paint{std::lerp(r, 1.0, d), std::lerp(g, 1.0, d), std::lerp(b, 1.0, d), in + 0.5};
    });
}

const float* At(const Image& image, int x, int y) { return image.rgba.data() + (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4; }

} // namespace

TEST_CASE("IconStack: a loose picture stands smaller in the system's plate, a disc smaller still") {
    const IconStack loose = StackOf(Drawn(256, [](double x, double y) { return Paint{1, 0, 0, Disc(x, y, 90, 128, 60) + Disc(x, y, 190, 128, 40)}; }));
    CHECK(loose.plain);
    CHECK(loose.scale == 0.84);
    CHECK_FALSE(loose.lighting);
    const IconStack disc = StackOf(Drawn(256, [](double x, double y) { return Paint{1, 0, 0, Disc(x, y, 128, 128, 120)}; }));
    CHECK(disc.plain);
    CHECK(disc.scale == 0.73);
    CHECK(disc.radius > 100.0);
}

TEST_CASE("IconStack: a symbol on one colour leaves it as the ground and is lit") {
    const IconStack stack = StackOf(DiscOnColour(0.1, 0.4, 0.9));
    CHECK_FALSE(stack.plain);
    CHECK(stack.scale == 1.0);
    REQUIRE(stack.lighting);
    CHECK(stack.lighting->translucency == 0.3);
    CHECK(stack.lighting->darklightsFirst);
    CHECK_FALSE(stack.lighting->chromaticShadow);
    CHECK(stack.top[2] == doctest::Approx(0.9).epsilon(0.02));
    CHECK(stack.picture.At(8, stack.picture.height / 2)[3] == 0);
}

TEST_CASE("IconStack: an opaque square is used whole over white") {
    const IconStack stack = StackOf(Drawn(256, [](double x, double) { return Paint{x / 256.0, 0.5, 0.5, 1.0}; }));
    CHECK_FALSE(stack.plain);
    CHECK_FALSE(stack.lighting);
    CHECK(stack.top[0] == 1.0f);
    CHECK(stack.picture.width == 256);
}

TEST_CASE("IconStack: specular asks for a hard outline that is not crowded") {
    CHECK(TakesSpecular(Drawn(228, [](double x, double y) { return Paint{1, 1, 1, Disc(x, y, 114, 114, 60)}; })));
    CHECK_FALSE(TakesSpecular(Drawn(228, [](double x, double y) { return Paint{1, 1, 1, Disc(x, y, 114, 114, 60) * 0.4}; })));   // a soft body
    CHECK_FALSE(TakesSpecular(Drawn(228, [](double x, double) { return Paint{1, 1, 1, static_cast<int>(x) / 2 % 2 == 0 ? 1.0 : 0.0}; })));   // stripes
    CHECK_FALSE(TakesSpecular(Drawn(228, [](double, double) { return Paint{}; })));
}

TEST_CASE("BitmapIcon: the ground of each appearance") {
    const IconStack stack = StackOf(DiscOnColour(0.1, 0.4, 0.9));
    // Beside the disc, in the middle of the plate's height and away from every edge.
    const auto ground = [&](IconLook look, Color tint = {1, 1, 1, 1}) {
        const Image image = DrawBitmapIcon(stack, look, 128, 2, tint);
        const float* const p = At(image, 52, 128);
        return std::array<double, 4>{p[0], p[1], p[2], p[3]};
    };
    const auto near = [](const std::array<double, 4>& a, std::array<double, 4> b) {
        for (std::size_t i = 0; i < 4; ++i) CHECK(std::abs(a[i] - b[i]) < 0.012);
    };
    near(ground(IconLook::Light), {0.1, 0.4, 0.9, 1.0});
    near(ground(IconLook::Dark), {23 / 255.0, 23 / 255.0, 23 / 255.0, 1.0});
    near(ground(IconLook::Clear), {0.0, 0.0, 0.0, 1.0});   // no weight: the glass as it is
    near(ground(IconLook::TintedDark, {0.2f, 0.4f, 1.0f, 1.0f}), {0.075 * 0.2, 0.075 * 0.4, 0.075, 1.0});
    const Image light = DrawBitmapIcon(stack, IconLook::Light, 128, 2), clear = DrawBitmapIcon(stack, IconLook::Clear, 128, 2);
    CHECK(At(light, 2, 2)[3] < 0.05f);       // outside the plate, but for its shadow
    CHECK(At(clear, 128, 240)[3] == 0.0f);   // which the clear one has not
    CHECK(At(light, 128, 240)[3] > 0.02f);
    CHECK(At(clear, 128, 90)[0] > 0.6f);     // the white disc lightens
}
