// What a SwiftUI material asks of the renderer: a backdrop at a quarter of the pixels, saturated and blurred under inputNormalizeEdges, and a
// layer that lightens or darkens what is under it (Notes\QuartzCore\MaterialFilters26B131.md).
#include "../WholeGlassHarness.h"

#include <algorithm>
#include <cmath>

using namespace Glassier;
using namespace Glassier::Render;
using namespace WholeGlassHarness;

namespace {

const float* At(const std::vector<float>& image, int x, int y) { return image.data() + (static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x)) * 4; }

// Two colours, left and right of the middle, under a round backdrop layer of 80 by 60 about the middle.
struct Scene {
    Layer root, right, glass;
    LayerContext layers;
    static constexpr int kW = 80, kH = 60;
    Scene(const float (&left)[3], const float (&other)[3], double saturation, double radius, float alpha = 0.001f, float scale = 0.25f) {
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(left[0], left[1], left[2], 1.0f);
        Place(right, kWidth / 2, 0, kWidth - kWidth / 2, kHeight);
        right.SetBackgroundColor(other[0], other[1], other[2], 1.0f);
        root.AddSublayer(&right);
        Place(glass, (kWidth - kW) / 2, (kHeight - kH) / 2, kW, kH);
        glass.SetCornerRadius(20.0);
        BackdropRecord record;
        record.flags = BackdropRecord::kEnabled, record.scale = scale;
        glass.SetBackdrop(record);
        glass.SetBackgroundColor(0.0f, 0.0f, 0.0f, alpha);
        FilterList filters;
        if (saturation != 1.0) filters.push_back(Filter::Make(Filter::kColorSaturate));
        if (saturation != 1.0) std::const_pointer_cast<Filter>(filters.back())->values.set_numbers("inputAmount", {saturation});
        auto blur = Filter::Make(Filter::kGaussianBlur);
        blur->values.set_numbers("inputRadius", {radius}), blur->values.set_numbers("inputNormalizeEdges", {1.0}), blur->values.set_numbers("inputDither", {1.0});
        if (radius > 0.0) filters.push_back(blur);
        glass.SetFilters(filters);
        root.AddSublayer(&glass);
        layers.SetRoot(&root);
    }
};

} // namespace

TEST_CASE("Render::MaterialBackdrop: one colour stays itself through the blur and its edges, saturated by Rec.709's weights") {
    Rig rig;
    if (!rig.Open()) return;
    const float colour[3] = {0.5f, 0.4f, 0.3f};
    for (const double s : {1.0, 1.6}) {
        Scene scene(colour, colour, s, 60.0);
        const std::vector<float> image = rig.Draw(scene.layers);
        const double luma = 0.2126 * 0.5 + 0.7152 * 0.4 + 0.0722 * 0.3;
        for (const auto& [x, y] : {std::pair{kWidth / 2, kHeight / 2}, {kWidth / 2 - 38, kHeight / 2}, {kWidth / 2, kHeight / 2 - 28}, {kWidth / 2 + 38, kHeight / 2 + 2}})
            for (int c = 0; c < 3; ++c) {
                INFO("saturation " << s << " at " << x << ", " << y << " channel " << c);
                CHECK(At(image, x, y)[c] == doctest::Approx(luma + (colour[c] - luma) * s).epsilon(0.012));
                CHECK(At(image, x, y)[3] == 1.0f);
            }
        // Its corners are cut, and past it nothing changes.
        for (const auto& [x, y] : {std::pair{kWidth / 2 - 39, kHeight / 2 - 29}, {5, 5}, {kWidth / 2 - 45, kHeight / 2}})
            for (int c = 0; c < 3; ++c) CHECK(At(image, x, y)[c] == doctest::Approx(colour[c]).epsilon(0.005));
    }
}

TEST_CASE("Render::MaterialBackdrop: an edge is spread by the radius' deviation, evenly about where it was") {
    Rig rig;
    if (!rig.Open()) return;
    const float white[3] = {1, 1, 1}, black[3] = {0, 0, 0};
    Scene scene(white, black, 1.0, 8.0);
    const std::vector<float> image = rig.Draw(scene.layers);
    const int middle = kWidth / 2, row = kHeight / 2;
    double sum = 0.0, first = 0.0, second = 0.0;
    for (int x = middle - 38; x < middle + 38; ++x) {
        const double step = At(image, x - 1, row)[0] - At(image, x, row)[0], at = x - middle;
        CHECK(step > -1.5 / 255.0);
        sum += step, first += step * at, second += step * at * at;
    }
    CHECK(sum == doctest::Approx(1.0).epsilon(0.02));
    CHECK(std::abs(first / sum) < 1.0);
    CHECK(std::sqrt(second / sum) == doctest::Approx(8.0).epsilon(0.2));
    // With its background over what it draws.
    Scene tinted(white, white, 1.0, 60.0, 0.4f);
    CHECK(At(rig.Draw(tinted.layers), middle, row)[0] == doctest::Approx(0.6).epsilon(0.01));
}

TEST_CASE("Render::MaterialBackdrop: from a half up the capture is one bilinear copy, in its place, with a blur or with a saturation alone") {
    Rig rig;
    if (!rig.Open()) return;
    const float white[3] = {1, 1, 1}, black[3] = {0, 0, 0}, colour[3] = {0.5f, 0.4f, 0.3f};
    const int middle = kWidth / 2, row = kHeight / 2;
    for (const auto& [radius, deviation] : {std::pair{8.0, 8.0}, {0.0, 0.0}}) {
        Scene scene(white, black, radius > 0.0 ? 1.0 : 2.0, radius, 0.001f, 0.625f);
        const std::vector<float> image = rig.Draw(scene.layers);
        double sum = 0.0, first = 0.0, second = 0.0;
        for (int x = middle - 38; x < middle + 38; ++x) {
            const double step = At(image, x - 1, row)[0] - At(image, x, row)[0], at = x - middle;
            sum += step, first += step * at, second += step * at * at;
        }
        INFO("radius " << radius);
        CHECK(sum == doctest::Approx(1.0).epsilon(0.02));
        CHECK(std::abs(first / sum) < 1.0);
        if (deviation > 0.0) CHECK(std::sqrt(second / sum) == doctest::Approx(deviation).epsilon(0.2));
        else CHECK(std::sqrt(second / sum) < 2.0);
    }
    Scene plain(colour, colour, 2.0, 0.0, 0.001f, 0.625f);
    const std::vector<float> image = rig.Draw(plain.layers);
    const double luma = 0.2126 * 0.5 + 0.7152 * 0.4 + 0.0722 * 0.3;
    for (int c = 0; c < 3; ++c) CHECK(At(image, middle, row)[c] == doctest::Approx(luma + (colour[c] - luma) * 2.0).epsilon(0.012));
}

TEST_CASE("Render::MaterialBackdrop: what moves under it is seen again, what is still keeps the surface") {
    Rig rig;
    if (!rig.Open()) return;
    const float white[3] = {1, 1, 1}, black[3] = {0, 0, 0};
    Scene scene(white, black, 1.0, 60.0);
    const float before = At(rig.Draw(scene.layers), kWidth / 2, kHeight / 2)[0];
    scene.right.SetBackgroundColor(1.0f, 1.0f, 1.0f, 1.0f);
    const float after = At(rig.Draw(scene.layers), kWidth / 2, kHeight / 2)[0];
    CHECK(before == doctest::Approx(0.5).epsilon(0.1));
    CHECK(after == doctest::Approx(1.0).epsilon(0.005));
}

TEST_CASE("Render::MaterialBackdrop: a change under a part of it gives the picture a whole drawing gives") {
    // Scales and radii of the materials, and a capture without a blur.
    for (const auto& [radius, scale] : {std::pair{4.0, 0.25f}, {6.0, 0.625f}, {0.0, 0.25f}, {0.0, 0.625f}}) {
        const float left[3] = {0.8f, 0.6f, 0.3f}, other[3] = {0.2f, 0.4f, 0.7f};
        const auto picture = [&](bool again) {
            Rig rig;
            if (!rig.Open()) return std::vector<float>();
            Scene scene(left, other, 1.6, radius, 0.4f, scale);
            Place(scene.glass, 20, 40, 216, 80);
            Layer spot;
            Place(spot, 181, 71, 13, 9);
            spot.SetBackgroundColor(again ? 0.0f : 1.0f, 1.0f, 1.0f, 1.0f);
            scene.right.SetBounds({128, 0, 128, kHeight});
            scene.right.AddSublayer(&spot);
            if (again) {
                rig.Draw(scene.layers);
                spot.SetBackgroundColor(1.0f, 1.0f, 1.0f, 1.0f);
            }
            return rig.Draw(scene.layers);
        };
        const std::vector<float> whole = picture(false), part = picture(true);
        if (whole.empty()) return;
        float worst = 0.0f;
        for (std::size_t i = 0; i < whole.size(); ++i) worst = std::max(worst, std::abs(whole[i] - part[i]));
        INFO("radius " << radius << " at " << scale);
        CHECK(worst < 1.6f / 255.0f);
    }
}

TEST_CASE("Render::Compositing: clearIconBlendMode weighs the backdrop by its channels, screenBlendMode screens it") {
    Rig rig;
    if (!rig.Open()) return;
    const float d[3] = {0.2f, 0.5f, 0.7f};
    const auto drawn = [&](std::uint16_t filter, float r, float g, float b) {
        Layer root, over;
        LayerContext layers;
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(d[0], d[1], d[2], 1.0f);
        Place(over, 10, 10, 40, 40);
        over.SetBackgroundColor(r, g, b, 1.0f);
        over.SetCompositingFilter(Filter::Make(filter));
        root.AddSublayer(&over);
        layers.SetRoot(&root);
        const std::vector<float> image = rig.Draw(layers);
        return std::array<float, 3> {At(image, 30, 30)[0], At(image, 30, 30)[1], At(image, 30, 30)[2]};
    };
    const auto near = [](const std::array<float, 3>& a, std::array<double, 3> b) {
        for (int c = 0; c < 3; ++c) CHECK(std::abs(a[c] - std::clamp(b[c], 0.0, 1.0)) < 1.6 / 255.0);
    };
    near(drawn(Filter::kClearIconBlendMode, 0, 0, 0), {d[0], d[1], d[2]});                         // no weight: the backdrop
    near(drawn(Filter::kClearIconBlendMode, 0, 0.3f, 0), {d[0] - 0.3, d[1] - 0.3, d[2] - 0.3});    // green darkens
    const double light = 1.0864 * 0.5;                                                             // the lightened backdrop is past its limit in every channel
    near(drawn(Filter::kClearIconBlendMode, 0.5f, 0, 0), {light + 0.5 * d[0], light + 0.5 * d[1], light + 0.5 * d[2]});
    const double glow[3] = {1.34668 * d[0] - 0.178955 * d[1] - 0.0180054 * d[2] + 0.19995, -0.053009 * d[0] + 1.2207 * d[1] - 0.0180054 * d[2] + 0.19995,
                            -0.053009 * d[0] - 0.178955 * d[1] + 1.38184 * d[2] + 0.19995};
    near(drawn(Filter::kClearIconBlendMode, 0, 0, 0.5f), {0.5 * (glow[0] + d[0]), 0.5 * (glow[1] + d[1]), 0.5 * (glow[2] + d[2])});
    near(drawn(Filter::kScreenBlendMode, 0.4f, 0.4f, 0.4f), {0.4 + 0.6 * d[0], 0.4 + 0.6 * d[1], 0.4 + 0.6 * d[2]});
}

TEST_CASE("Render::Compositing: lightenBlendMode and darkenBlendMode take the lighter and the darker, by their opacity") {
    Rig rig;
    if (!rig.Open()) return;
    for (const bool lighten : {true, false})
        for (const double opacity : {1.0, 0.8}) {
            Layer root, over;
            LayerContext layers;
            Place(root, 0, 0, kWidth, kHeight);
            root.SetBackgroundColor(0.2f, 0.5f, 0.7f, 1.0f);
            Place(over, 10, 10, 40, 40);
            over.SetBackgroundColor(0.4f, 0.4f, 0.4f, 1.0f);
            over.SetOpacity(static_cast<float>(opacity));
            over.SetCompositingFilter(Filter::Make(lighten ? Filter::kLightenBlendMode : Filter::kDarkenBlendMode));
            root.AddSublayer(&over);
            layers.SetRoot(&root);
            const std::vector<float> image = rig.Draw(layers);
            const float under[3] = {0.2f, 0.5f, 0.7f};
            for (int c = 0; c < 3; ++c) {
                const double taken = lighten ? std::max(under[c], 0.4f) : std::min(under[c], 0.4f);
                CHECK(std::abs(At(image, 30, 30)[c] - (under[c] + (taken - under[c]) * opacity)) < 1.6 / 255.0);
                CHECK(std::abs(At(image, 60, 60)[c] - under[c]) < 1.0 / 255.0);
            }
            CHECK(At(image, 30, 30)[3] == 1.0f);
        }
}

TEST_CASE("Render::Compositing: the blend modes give what their names do, over an opaque backdrop") {
    Rig rig;
    if (!rig.Open()) return;
    using Rgb = std::array<double, 3>;
    const Rgb d{0.2, 0.5, 0.7}, s{0.6, 0.4, 0.1};
    const auto drawn = [&](std::uint16_t filter) {
        Layer root, over;
        LayerContext layers;
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.2f, 0.5f, 0.7f, 1.0f);
        Place(over, 10, 10, 40, 40);
        over.SetBackgroundColor(0.6f, 0.4f, 0.1f, 1.0f);
        over.SetCompositingFilter(Filter::Make(filter));
        root.AddSublayer(&over);
        layers.SetRoot(&root);
        const std::vector<float> image = rig.Draw(layers);
        return Rgb{At(image, 30, 30)[0], At(image, 30, 30)[1], At(image, 30, 30)[2]};
    };
    const auto each = [&](std::uint16_t filter, auto f) {
        const Rgb got = drawn(filter);
        for (std::size_t c = 0; c < 3; ++c) {
            INFO("filter " << filter << " channel " << c);
            CHECK(std::abs(got[c] - f(s[c], d[c])) < 2.0 / 255.0);
        }
    };
    each(Filter::kMultiplyBlendMode, [](double a, double b) { return a * b; });
    each(Filter::kOverlayBlendMode, [](double a, double b) { return b < 0.5 ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b); });
    each(Filter::kHardLightBlendMode, [](double a, double b) { return a < 0.5 ? 2 * a * b : 1 - 2 * (1 - a) * (1 - b); });
    each(Filter::kSoftLightBlendMode, [](double a, double b) { return 2 * a * b - (2 * a - 1) * b * b; });
    each(Filter::kColorDodgeBlendMode, [](double a, double b) { return std::min(1.0, b / (1 - a)); });
    each(Filter::kColorBurnBlendMode, [](double a, double b) { return std::max(0.0, 1 - (1 - b) / a); });
    each(Filter::kDifferenceBlendMode, [](double a, double b) { return std::abs(a - b); });
    each(Filter::kExclusionBlendMode, [](double a, double b) { return a + b - 2 * a * b; });
    each(Filter::kSourceAtop, [](double a, double) { return a; });
    each(Filter::kDestOver, [](double, double b) { return b; });

    const auto luminance = [](const Rgb& c) { return 0.300048828125 * c[0] + 0.58984375 * c[1] + 0.1099853515625 * c[2]; };
    const auto spread = [](const Rgb& c) { return std::max({c[0], c[1], c[2]}) - std::min({c[0], c[1], c[2]}); };
    // The colour of one at the luminance of the other: neither leaves 0 to 1 here but the backdrop's blue under the layer's hue.
    CHECK(luminance(drawn(Filter::kColorBlendMode)) == doctest::Approx(luminance(d)).epsilon(0.01));
    CHECK(spread(drawn(Filter::kColorBlendMode)) == doctest::Approx(spread(s)).epsilon(0.02));
    CHECK(luminance(drawn(Filter::kLuminosityBlendMode)) == doctest::Approx(luminance(s)).epsilon(0.01));
    CHECK(spread(drawn(Filter::kLuminosityBlendMode)) == doctest::Approx(spread(d)).epsilon(0.02));
    CHECK(luminance(drawn(Filter::kHueBlendMode)) == doctest::Approx(luminance(d)).epsilon(0.01));
    CHECK(luminance(drawn(Filter::kSaturationBlendMode)) == doctest::Approx(luminance(d)).epsilon(0.01));
}

TEST_CASE("Render::Compositing: a group of one layer meets what is behind it by its own blend mode") {
    Rig rig;
    if (!rig.Open()) return;
    Layer root, group, over;
    LayerContext layers;
    Place(root, 0, 0, kWidth, kHeight);
    root.SetBackgroundColor(0.2f, 0.5f, 0.7f, 1.0f);
    Place(group, 0, 0, kWidth, kHeight);
    group.SetCreatesCompositingGroup(true);
    group.SetCompositingFilter(Filter::Make(Filter::kMultiplyBlendMode));
    Place(over, 10, 10, 40, 40);
    over.SetBackgroundColor(0.6f, 0.4f, 0.1f, 1.0f);
    group.AddSublayer(&over), root.AddSublayer(&group);
    layers.SetRoot(&root);
    const std::vector<float> image = rig.Draw(layers);
    const double under[3] = {0.2, 0.5, 0.7}, own[3] = {0.6, 0.4, 0.1};
    for (int c = 0; c < 3; ++c) {
        CHECK(std::abs(At(image, 30, 30)[c] - under[c] * own[c]) < 2.0 / 255.0);
        CHECK(std::abs(At(image, 60, 60)[c] - under[c]) < 1.0 / 255.0);
    }
}

TEST_CASE("Render::Filters: a full turn of the hue is the colour itself, a monochrome is the luminance in its colour") {
    Rig rig;
    if (!rig.Open()) return;
    const auto drawn = [&](std::shared_ptr<Filter> filter) {
        Layer root, over;
        LayerContext layers;
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
        Place(over, 10, 10, 40, 40);
        over.SetBackgroundColor(0.5f, 0.4f, 0.3f, 1.0f);
        over.SetFilters({std::move(filter)});
        root.AddSublayer(&over);
        layers.SetRoot(&root);
        const std::vector<float> image = rig.Draw(layers);
        return std::array<double, 3>{At(image, 30, 30)[0], At(image, 30, 30)[1], At(image, 30, 30)[2]};
    };
    const double luma = 0.2126 * 0.5 + 0.7152 * 0.4 + 0.0722 * 0.3;
    auto turn = Filter::Make(Filter::kColorHueRotate);
    turn->values.set_numbers("inputAngle", {6.283185307179586});
    const auto same = drawn(turn);
    auto half = Filter::Make(Filter::kColorHueRotate);
    half->values.set_numbers("inputAngle", {3.141592653589793});
    const auto across = drawn(half);
    auto mono = Filter::Make(Filter::kColorMonochrome);
    mono->values.set_numbers("inputAmount", {1.0}), mono->values.set_numbers("inputColor", {1.0, 0.5, 0.0, 1.0});
    const auto one = drawn(mono);
    const double colour[3] = {0.5, 0.4, 0.3}, tint[3] = {1.0, 0.5, 0.0};
    for (std::size_t c = 0; c < 3; ++c) {
        CHECK(std::abs(same[c] - colour[c]) < 1.6 / 255.0);
        CHECK(std::abs(across[c] - (2.0 * luma - colour[c])) < 2.0 / 255.0);   // a half turn is the other side of the luminance
        CHECK(std::abs(one[c] - luma * tint[c]) < 1.6 / 255.0);
    }
}
