#include "../RenderHarness.h"

using namespace Harness;

TEST_CASE("Render::Primitives: a background of rounded, continuous and supercircle corners against the reference") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(kSide, 3, 1);
    const F::Transform identity = Identity();
    struct Scene {
        const char* name;
        F::Rect bounds;
        float radius;
        std::uint8_t curve;
    };
    const Scene scenes[] = {
        {"circular", {6.25, 9.5, 40, 30}, 7.0f, 0},
        {"continuous", {6.25, 9.5, 40, 30}, 7.0f, 1},
        {"ID0", {6, 9, 40, 30}, 6.0f, 2},
        {"ID1", {6, 9, 40, 30}, 6.0f, 3},
        // The capsule: radius half the shorter side (8.5), not one quad; the continuous reach crosses in y.
        {"capsule", {10.25, 7.5, 41, 17}, HalfShorterSide(), 0},
        {"continuous capsule", {10.25, 7.5, 41, 17}, HalfShorterSide(), 1},
        // A square of side twice the radius: one quad.
        {"circle", {20, 20, 16, 16}, 8.0f, 0},
    };
    for (const Scene& scene : scenes) {
        CAPTURE(scene.name);
        Surface* target = Holding(*context, dest);
        LayerPaint layer;
        layer.bounds = scene.bounds;
        layer.transform = &identity;
        layer.hasBackground = true;
        layer.backgroundColor[0] = 0.2f, layer.backgroundColor[1] = 0.4f, layer.backgroundColor[2] = 0.6f;
        layer.backgroundColor[3] = 1.0f;
        layer.cornerRadius = scene.radius;
        layer.cornerCurve = scene.curve;
        const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderSolidBackground(f, layer); });
        const double radius = std::isnan(scene.radius) ? std::min(scene.bounds.w, scene.bounds.h) * 0.5 : scene.radius;
        const double reach = scene.curve != 0 ? radius * 1.528665 : radius;
        const bool oneQuad = scene.bounds.w == scene.bounds.h && std::fabs(scene.bounds.w - 2 * reach) < 1.0;
        const Grid grid = oneQuad ? Grid {{scene.bounds.x, scene.bounds.x + scene.bounds.w}, {scene.bounds.y, scene.bounds.y + scene.bounds.h}, {-1, 1}, {-1, 1}}
                                  : NinePart(scene.bounds, reach, reach);
        const std::array<float, 2> p {SupercircleParameter(scene.bounds.w, reach), SupercircleParameter(scene.bounds.h, reach)};
        const std::uint8_t function = scene.curve == 0 ? 10 : static_cast<std::uint8_t>(10 + scene.curve);
        const Ref::Rgba colour {0.2f, 0.4f, 0.6f, 1.0f};
        int wx = 0, wy = 0;
        const int worst = Worst(got, [&](int x, int y) {
            const float k = CoverageAt(grid, function, p, x, y);
            return k < 0 ? Texel(dest, kSide, x, y) : Over(colour, k, Texel(dest, kSide, x, y));
        }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Primitives: a square background with no radius is fill_rect") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(kSide, 5, 7);
    Surface* target = Holding(*context, dest);
    const F::Transform identity = Identity();
    LayerPaint layer;
    layer.bounds = {8, 8, 30, 20};
    layer.transform = &identity;
    layer.hasBackground = true;
    layer.backgroundColor[0] = 0.25f, layer.backgroundColor[1] = 0.5f, layer.backgroundColor[3] = 0.5f;
    layer.gstateColor = 0x3800380038003800ull;   // opacity 0.5 in all four halves
    const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderSolidBackground(f, layer); });
    const Ref::Rgba colour {0.125f, 0.25f, 0.0f, 0.25f};
    int wx = 0, wy = 0;
    const int worst = Worst(got, [&](int x, int y) {
        const bool in = x >= 8 && x < 38 && y >= 8 && y < 28;
        return in ? Over(colour, 1.0f, Texel(dest, kSide, x, y)) : Texel(dest, kSide, x, y);
    }, wx, wy);
    INFO("worst at (" << wx << ", " << wy << ")");
    CHECK(worst <= 1);
}

TEST_CASE("Render::Primitives: a contents image, plain and through the rounded-image form") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(kSide, 3, 1);
    const std::vector<std::uint8_t> image = Pattern(32, 7, 13);
    std::string error;
    Texture* texture = context->CreateTexture({32, 32, PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    REQUIRE_MESSAGE(context->UpdateTexture(texture, std::as_bytes(std::span(image)), 1, &error), error);
    const F::Transform identity = Identity();
    ContentsPaint contents;
    contents.texture = texture;
    contents.width = contents.height = 32;
    contents.imageFlag800 = true;   // the out pair (0, 0, 1, 1): row 0 at the top
    LayerPaint layer;
    layer.bounds = {8, 12, 32, 32};
    layer.transform = &identity;
    SUBCASE("plain: whole pixels at the texel scale, sampled nearest") {
        Surface* target = Holding(*context, dest);
        const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderContents(f, layer, contents); });
        int wx = 0, wy = 0;
        const int worst = Worst(got, [&](int x, int y) {
            const bool in = x >= 8 && x < 40 && y >= 12 && y < 44;
            return in ? Texel(image, 32, x - 8, y - 12) : Texel(dest, kSide, x, y);
        }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
    SUBCASE("the rounded-image form: the image through the circle on unit 1") {
        Surface* target = Holding(*context, dest);
        layer.cornerRadius = 9.0f;
        contents.masksToBounds = true;
        contents.roundedImageFlags = true;
        const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderContents(f, layer, contents); });
        const Grid grid = NinePart(layer.bounds, 9.0, 9.0);
        int wx = 0, wy = 0;
        const int worst = Worst(got, [&](int x, int y) {
            const float k = CoverageAt(grid, 10, {0, 0}, x, y);
            if (k < 0) return Texel(dest, kSide, x, y);
            return Over(Texel(image, 32, x - 8, y - 12), k, Texel(dest, kSide, x, y));
        }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
    SUBCASE("gravity center: the image at its own size in the middle of larger bounds") {
        Surface* target = Holding(*context, dest);
        layer.bounds = {4, 6, 50, 40};
        contents.gravity = 0;
        const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderContents(f, layer, contents); });
        // x: fma(50 - 32, 0.5, 4) = 13; y: fma(40 - 32, 0.5, 6) = 10.
        int wx = 0, wy = 0;
        const int worst = Worst(got, [&](int x, int y) {
            const bool in = x >= 13 && x < 45 && y >= 10 && y < 42;
            return in ? Texel(image, 32, x - 13, y - 10) : Texel(dest, kSide, x, y);
        }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}
