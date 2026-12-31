// A layer's shadow of a known shape (Glassier-Evidence Notes/QuartzCore/LayerShadow26B131.md): render_shadow_path, the path
// emit_shadow_round_rect takes, emit_shadow_path's raster, blur and rectangle, the draw, and the extent in the graph and the damage.

#include "../RenderHarness.h"

#include <Glassier/Render/Layer.h>
#include <Glassier/Render/GpuDevice.h>
#include "Render/Renderer.h"
#include "Material/ShadowFit.h"
#include "Render/Shadow.h"
#include "Render/Update.h"

#include <numbers>

using namespace Harness;

namespace {

// A destination with a tree on it: a white or coloured root and one layer with a shadow, in points under `scale`.
struct Scene {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    LayerContext layers;
    Layer root, shape;
    double scale = 1.0;
    std::uint32_t seed = 0;

    bool Open(double deviceScale = 1.0) {
        if (!context) return false;
        scale = deviceScale;
        std::string error;
        SurfaceProperties properties;
        properties.format = PixelFormat::Bgra8Unorm;
        destination = context->CreateSurface({0, 0, kSide, kSide}, kKept, properties, "destination", &error);
        REQUIRE_MESSAGE(destination != nullptr, error);
        renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        renderer->SetDeviceScale(scale);
        const double side = kSide / scale;
        root.SetBounds({0, 0, side, side});
        root.SetPosition(side * 0.5, side * 0.5);
        root.SetBackgroundColor(1.0f, 1.0f, 1.0f, 1.0f);
        root.AddSublayer(&shape);
        layers.SetRoot(&root);
        return true;
    }
    // A circle of `side` points about (x, y) whose only drawing is its shadow.
    void Circle(double side, double x, double y, float radius) {
        shape.SetBounds({0, 0, side, side});
        shape.SetPosition(x, y);
        shape.SetCornerRadius(side * 0.5);
        shape.SetContentsScale(scale);
        shape.SetShadowPathIsBounds(true);
        shape.SetShadowOpacity(1.0f);
        shape.SetShadowRadius(radius);
        shape.SetShadowOffset(0.0f, 0.0f);
        const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        shape.SetShadowColor(black);
    }
    // The damage of the frame drawn.
    Bounds Frame() {
        layers.Commit();
        const int side = static_cast<int>(kSide / scale);
        Update update({0, 0, side, side}, ++seed);
        update.AddContext(layers);
        update.AddedAllContexts();
        std::string error;
        const Bounds damage = update.Damage().GetBounds();
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        return damage;
    }
    std::vector<float> Read() {
        std::string error;
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, {0, 0, kSide, kSide}, got, &error), error);
        return got;
    }
};

// A disc of radius `r` under a Gaussian of `sigma`, at `d` from its centre, by midpoint sums over the disc.
double BlurredDisc(double r, double sigma, double d) {
    const int n = 120;
    const double step = 2.0 * r / n;
    double sum = 0.0;
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            const double x = -r + (i + 0.5) * step, y = -r + (j + 0.5) * step;
            if (x * x + y * y > r * r) continue;
            sum += std::exp(-((x - d) * (x - d) + y * y) / (2.0 * sigma * sigma));
        }
    return sum * step * step / (2.0 * std::numbers::pi * sigma * sigma);
}

} // namespace

TEST_CASE("Render::Shadow: the fit's numbers at Apple's ratios, and which shapes have a profile") {
    // The asm's arithmetic over its own tables (LayerShadow26B131.md, Path 2).
    const std::array<float, 5> one = Material::ShadowFit(1.0f, true), far = Material::ShadowFit(25.0f, false);
    const float ones[] = {0.0255149473f, 0.117280953f, 0.163481563f, 0.177159131f, 0.0964601338f};
    const float fars[] = {0.0438219793f, 0.0214467235f, 0.0452050753f, 0.0385085344f, 0.0924249515f};
    for (std::size_t i = 0; i < 5; ++i) {
        CHECK(one[i] == doctest::Approx(ones[i]).epsilon(1e-5));
        CHECK(far[i] == doctest::Approx(fars[i]).epsilon(1e-5));
    }
    const auto dimming = ShadowProfileOf({0, 0, 444, 444}, 50.0, 15, 1, 50.0);
    REQUIRE(dimming);
    CHECK(dimming->reach == doctest::Approx(216.43325));
    CHECK(dimming->uniform[5] == doctest::Approx(3.06082f).epsilon(1e-4));
    CHECK(dimming->uniform[6] == doctest::Approx(0.29525f).epsilon(1e-4));
    CHECK_FALSE(ShadowProfileOf({0, 0, 444, 368}, 50.0, 15, 1, 50.0));   // an image
    CHECK_FALSE(ShadowProfileOf({0, 0, 444, 444}, 50.0, 7, 1, 50.0));
}

TEST_CASE("Render::Shadow: a rounded rectangle large beside its blur is drawn by its profile, near the Gaussian of its shape") {
    for (const double device : {1.0, 2.0}) {
        CAPTURE(device);
        Scene s;
        if (!s.Open(device)) return;
        const double side = 44.0, corner = 8.0, sigma = 3.0;
        s.Circle(side / device, 32.0 / device, 32.0 / device, static_cast<float>(sigma / device));
        s.shape.SetCornerRadius(corner / device);
        s.Frame();
        CHECK(s.renderer->Shadows().Made() == 0);
        const std::vector<float> got = s.Read();
        // The shape's Gaussian by midpoint sums, four to a pixel.
        const auto inside = [&](double x, double y) {
            const double dx = std::max(std::abs(x - 32.0) - (side * 0.5 - corner), 0.0), dy = std::max(std::abs(y - 32.0) - (side * 0.5 - corner), 0.0);
            return dx * dx + dy * dy <= corner * corner;
        };
        double worst = 0.0;
        for (int y = 2; y < 33; y += 3)
            for (int x = 2; x < 33; x += 3) {
                double sum = 0.0, all = 0.0;
                for (double v = -12.0 + 0.125; v < 12.0; v += 0.25)
                    for (double u = -12.0 + 0.125; u < 12.0; u += 0.25) {
                        const double weight = std::exp(-(u * u + v * v) / (2.0 * sigma * sigma));
                        all += weight;
                        if (inside(x + 0.5 + u, y + 0.5 + v)) sum += weight;
                    }
                worst = std::max(worst, std::abs(Got(got, x, y)[0] - (1.0 - sum / all)));
            }
        MESSAGE("device scale " << device << ": worst " << worst * 255.0 << "/255 from the ideal Gaussian");
        CHECK(worst <= 5.0 / 255.0);
        CHECK(Got(got, 32, 32)[0] == 0.0f);
        CHECK(Platform::GetValidationCounts().errors == 0);
    }
}

TEST_CASE("Render::Shadow: shadowRadius is the sigma: a circle's shadow is its disc under that Gaussian") {
    for (const double device : {1.0, 2.0}) {
        CAPTURE(device);
        Scene s;
        if (!s.Open(device)) return;
        const double side = 20.0 / device, centre = 32.0 / device;
        const auto radius = static_cast<float>(4.0 / device);
        s.Circle(side, centre, centre, radius);
        s.Frame();
        const std::vector<float> got = s.Read();
        double worst = 0.0;
        for (int y = 21; y < 43; ++y)
            for (int x = 21; x < 43; ++x) {
                const double want = 1.0 - BlurredDisc(10.0, 4.0, std::hypot(x + 0.5 - 32.0, y + 0.5 - 32.0));
                worst = std::max(worst, std::abs(Got(got, x, y)[0] - want));
            }
        MESSAGE("device scale " << device << ": worst " << worst * 255.0 << "/255 from the ideal Gaussian");
        CHECK(worst <= 4.0 / 255.0);
        CHECK(Got(got, 1, 1)[0] == 1.0f);
        CHECK(Platform::GetValidationCounts().errors == 0);
    }
}

TEST_CASE("Render::Shadow: the colour is the shadow's times its opacity byte, in all four channels of the coverage") {
    Scene s;
    if (!s.Open()) return;
    s.root.SetBackgroundColor(0.0f, 0.0f, 0.0f, 1.0f);
    s.Circle(40.0, 32.0, 32.0, 2.0f);
    const float tint[4] = {1.0f, 0.5f, 0.25f, 1.0f};
    s.shape.SetShadowColor(tint);
    s.shape.SetShadowOpacity(0.5f);
    s.Frame();
    const Ref::Rgba centre = Got(s.Read(), 32, 32);
    const double opacity = 128.0 / 255.0;
    CHECK(std::abs(centre[0] - opacity) <= 1.5 / 255.0);
    CHECK(std::abs(centre[1] - 0.5 * opacity) <= 1.5 / 255.0);
    CHECK(std::abs(centre[2] - 0.25 * opacity) <= 1.5 / 255.0);
}

TEST_CASE("Render::Shadow: it lies under the layer's own background, moved by its offset") {
    Scene s;
    if (!s.Open()) return;
    s.Circle(20.0, 32.0, 24.0, 2.0f);
    s.shape.SetBackgroundColor(0.0f, 1.0f, 0.0f, 1.0f);
    s.shape.SetShadowOffset(0.0f, 14.0f);
    s.Frame();
    const std::vector<float> got = s.Read();
    const Ref::Rgba over = Got(got, 32, 24), under = Got(got, 32, 41), above = Got(got, 32, 8);
    CHECK(over[1] == 1.0f);
    CHECK(over[0] == 0.0f);
    CHECK(under[1] < 0.1f);
    CHECK(above[0] == 1.0f);
}

TEST_CASE("Render::Shadow: its damage is the bounds outset by 2.8 radii and moved, and an unchanged shadow makes no image") {
    Scene s;
    if (!s.Open()) return;
    s.Circle(10.0, 32.0, 32.0, 2.0f);
    s.Frame();
    CHECK(s.renderer->Shadows().Made() == 1);
    s.shape.SetShadowOpacity(0.5f);
    const Bounds damage = s.Frame();
    // 27 - 5.6 = 21.4 and 37 + 5.6 = 42.6, rounded outward.
    CHECK(damage.x == 21);
    CHECK(damage.y == 21);
    CHECK(damage.w == 22);
    CHECK(damage.h == 22);
    CHECK(s.renderer->Shadows().Made() == 1);
    s.shape.SetPosition(30.0, 30.0);
    s.Frame();
    CHECK(s.renderer->Shadows().Made() == 1);   // the image is in the layer's space
    s.shape.SetShadowOpacity(0.0f);
    s.Frame();
    CHECK(Got(s.Read(), 30, 30)[0] == 1.0f);
}

TEST_CASE("Render::Shadow: a shadow of the content's silhouette is its alpha under the Gaussian, moved, under the content") {
    for (const double device : {1.0, 2.0}) {
        CAPTURE(device);
        Scene s;
        if (!s.Open(device)) return;
        // A green square of 20 device pixels about (32, 32), its shadow of sigma 3 and offset (6, 5) device pixels.
        s.shape.SetBounds({0, 0, 20.0 / device, 20.0 / device});
        s.shape.SetPosition(32.0 / device, 32.0 / device);
        s.shape.SetBackgroundColor(0.0f, 1.0f, 0.0f, 1.0f);
        s.shape.SetShadowOpacity(1.0f);
        s.shape.SetShadowRadius(static_cast<float>(3.0 / device));
        s.shape.SetShadowOffset(static_cast<float>(6.0 / device), static_cast<float>(5.0 / device));
        const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
        s.shape.SetShadowColor(black);
        s.Frame();
        const std::vector<float> got = s.Read();
        const auto edge = [](double from, double to, double at) {
            return 0.5 * (std::erf((to - at) / (3.0 * std::numbers::sqrt2)) - std::erf((from - at) / (3.0 * std::numbers::sqrt2)));
        };
        double worst = 0.0;
        for (int y = 14; y < 56; ++y)
            for (int x = 14; x < 56; ++x) {
                if (x >= 22 && x < 42 && y >= 22 && y < 42) {
                    CHECK(Got(got, x, y)[1] == 1.0f);
                    continue;
                }
                const double want = 1.0 - edge(28.0, 48.0, x + 0.5) * edge(27.0, 47.0, y + 0.5);
                worst = std::max(worst, std::abs(Got(got, x, y)[0] - want));
            }
        MESSAGE("device scale " << device << ": worst " << worst * 255.0 << "/255 from the ideal Gaussian");
        CHECK(worst <= 4.0 / 255.0);
        CHECK(Platform::GetValidationCounts().errors == 0);
    }
}

TEST_CASE("Render::Shadow: in a layer that is not opaque the shadow shows between what is in it, at the layer's opacity") {
    Scene s;
    if (!s.Open()) return;
    Layer left, right;
    for (Layer* const each : {&left, &right}) {
        each->SetBounds({0, 0, 12, 24}), each->SetPosition(each == &left ? 20 : 44, 32);
        each->SetBackgroundColor(0.0f, 1.0f, 0.0f, 1.0f);
        s.shape.AddSublayer(each);
    }
    s.shape.SetBounds({0, 0, kSide, kSide}), s.shape.SetPosition(kSide * 0.5, kSide * 0.5);
    s.shape.SetShadowOpacity(1.0f), s.shape.SetShadowRadius(6.0f), s.shape.SetShadowOffset(0.0f, 0.0f);
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    s.shape.SetShadowColor(black);
    s.Frame();
    const float whole = Got(s.Read(), 32, 32)[0];
    CHECK(whole < 0.75f);
    s.shape.SetOpacity(0.5f);
    s.Frame();
    const std::vector<float> got = s.Read();
    CHECK(Got(got, 32, 32)[0] == doctest::Approx(1.0f - (1.0f - whole) * 0.5f).epsilon(0.02));
    CHECK(Got(got, 20, 32)[1] == doctest::Approx(1.0f).epsilon(0.01));
}
