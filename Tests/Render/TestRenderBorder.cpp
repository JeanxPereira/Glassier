#include "../RenderHarness.h"

#include <Glassier/Render/Layer.h>
#include <Glassier/Render/GpuDevice.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

using namespace Harness;

namespace {

// The twenty-part grid stroke_round_rect draws for a circular corner (NinePartRect26B131.md, The stroke's coordinate
// arithmetic): the outer coverage on texcoord0 (s, t), the inner on texcoord1 (u, v); lo -1, hi 1, mid 0.
struct Stroke {
    Grid outer, inner;
};

Stroke TwentyPart(const F::Rect& r, double radius, double width) {
    const double x1 = r.x + r.w, y1 = r.y + r.h;
    const std::vector<double> xs {r.x, r.x + width, r.x + radius, x1 - radius, x1 - width, x1};
    const std::vector<double> ys {r.y, r.y + width, r.y + radius, y1 - radius, y1 - width, y1};
    const float lo = -1.0f, hi = 1.0f, h = (hi - lo) * 0.5f, mid = h + lo;
    const auto s1 = static_cast<float>(std::fma(width / radius, static_cast<double>(h), static_cast<double>(lo)));
    const auto s4 = static_cast<float>(std::fma(width / radius, static_cast<double>(mid - hi), static_cast<double>(hi)));
    const std::vector<float> s {lo, s1, mid, mid, s4, hi};
    const auto k = static_cast<float>(0.5 - radius * 0.5 / (radius - width));
    const std::vector<float> u {std::fma(hi - lo, k, lo), lo, mid, mid, hi, std::fma(lo - hi, k, hi)};
    return {{xs, ys, s, s}, {xs, ys, u, u}};
}

// Whether the 8 by 8 grid's mesh covers the pixel: emit_forty_nine_part_rect::indices (0x18e10e020) is the ring of 28 cells, the
// 24 of the outer ring and the four corner cells (1, 1), (1, 5), (5, 1), (5, 5); the other 21 are the hole, which no quad
// covers, so the inner coverage's ramp does not reach past the inner edge into it.
bool RingDrawn(const Grid& g, int x, int y) {
    const int cx = CellOf(g.xs, x + 0.5), cy = CellOf(g.ys, y + 0.5);
    if (cx < 0 || cy < 0) return false;
    const bool hole = cx >= 1 && cx <= 5 && cy >= 1 && cy <= 5;
    const bool corner = (cx == 1 || cx == 5) && (cy == 1 || cy == 5);
    return !hole || corner;
}

// C * I0 * (1 - I1.a) over the destination, or the destination outside the grid (and, for the 8 by 8 ring, inside its hole).
Ref::Rgba Stroked(const Stroke& stroke, const Ref::Rgba& colour, const Ref::Rgba& under, int x, int y, std::uint8_t function = 10,
                  std::array<float, 2> outerParameters = {0, 0}, std::array<float, 2> innerParameters = {0, 0}, bool ring = false) {
    if (ring && !RingDrawn(stroke.outer, x, y)) return under;
    const float c0 = CoverageAt(stroke.outer, function, outerParameters, x, y);
    if (c0 < 0) return under;
    const float c1 = CoverageAt(stroke.inner, function, innerParameters, x, y);
    return Over(colour, c0 * (1.0f - c1), under);
}

} // namespace

TEST_CASE("Render::Border: a border of width 0.001 or less is not drawn") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(kSide, 3, 1);
    const F::Transform identity = Identity();
    for (const float width : {0.0f, 0.001f}) {
        CAPTURE(width);
        Surface* target = Holding(*context, dest);
        LayerPaint layer;
        layer.bounds = {6, 9, 40, 30};
        layer.transform = &identity;
        layer.cornerRadius = 8.0f;
        layer.borderWidth = width;
        layer.borderColor[0] = 0.5f, layer.borderColor[3] = 0.5f;
        const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderBorder(f, layer); });
        int wx = 0, wy = 0;
        CHECK(Worst(got, [&](int x, int y) { return Texel(dest, kSide, x, y); }, wx, wy) <= 1);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Border: a border: stroke_round_rect over the sublayers") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    std::string error;
    SurfaceProperties properties;
    properties.format = PixelFormat::Bgra8Unorm;
    Surface* destination = context->CreateSurface({0, 0, kSide, kSide}, kKept, properties, "destination", &error);
    REQUIRE_MESSAGE(destination != nullptr, error);
    std::unique_ptr<Renderer> renderer = Renderer::Create(*context);
    renderer->SetDestination(destination);
    LayerContext layers;
    // A root, a layer with only a border, and under the border a sublayer that covers its top-left corner and edges.
    Layer root, bordered, sub;
    root.SetBounds({0, 0, kSide, kSide});
    root.SetPosition(kSide * 0.5, kSide * 0.5);
    root.SetBackgroundColor(0.2f, 0.4f, 0.6f, 1.0f);
    bordered.SetBounds({0, 0, 40, 30});
    bordered.SetPosition(6 + 20, 9 + 15);
    bordered.SetCornerRadius(8.0);
    bordered.SetBorderWidth(3.0f);
    const float premultiplied[4] = {0.5f, 0.25f, 0.0f, 0.5f};
    bordered.SetBorderColor(premultiplied);
    sub.SetBounds({0, 0, 20, 20});
    sub.SetPosition(10, 10);
    sub.SetBackgroundColor(1.0f, 0.0f, 0.0f, 1.0f);
    bordered.AddSublayer(&sub);
    root.AddSublayer(&bordered);
    layers.SetRoot(&root);
    layers.Commit();
    Update update({0, 0, kSide, kSide}, 1);
    update.AddContext(layers);
    update.AddedAllContexts();
    REQUIRE_MESSAGE(renderer->Render(update, &error), error);
    REQUIRE_MESSAGE(context->Wait(&error), error);
    std::vector<float> got;
    REQUIRE_MESSAGE(context->ReadBack(destination, 0, {0, 0, kSide, kSide}, got, &error), error);

    const Stroke stroke = TwentyPart({6, 9, 40, 30}, 8.0, 3.0);
    const Ref::Rgba colour {0.5f, 0.25f, 0.0f, 0.5f};
    int wx = 0, wy = 0;
    const int worst = Worst(got, [&](int x, int y) {
        const bool covered = x >= 6 && x < 26 && y >= 9 && y < 29;
        const Ref::Rgba under = covered ? Ref::Rgba {1, 0, 0, 1} : Ref::Rgba {0.2f, 0.4f, 0.6f, 1.0f};
        return Stroked(stroke, colour, under, x, y);
    }, wx, wy);
    INFO("worst at (" << wx << ", " << wy << ")");
    CHECK(worst <= 1);
    // The sublayer is under the border: the corner of the border over the sublayer's red is the border's own colour over red.
    const Ref::Rgba edge = Got(got, 6 + 1, 9 + 14);
    CHECK(edge[0] > 0.5f);
    CHECK(edge[1] > 0.1f);
}

TEST_CASE("Render::Border: masked corners leave the other corners square, and a fractional rectangle antialiases its edges") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(kSide, 3, 1);
    const F::Transform identity = Identity();
    for (const std::uint8_t curve : {std::uint8_t {0}, std::uint8_t {1}}) {
        CAPTURE(int(curve));
        Surface* target = Holding(*context, dest);
        LayerPaint layer;
        layer.bounds = {6, 9, 40, 30};
        layer.transform = &identity;
        layer.cornerRadius = 8.0f;
        layer.cornerCurve = curve;
        layer.maskedCorners = 1;   // min-x min-y only
        layer.borderWidth = 3.0f;
        layer.borderColor[0] = 0.5f, layer.borderColor[3] = 0.5f;
        const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderBorder(f, layer); });
        const Ref::Rgba rounded = Got(got, 6, 9), square = Got(got, 45, 38);
        // The rounded corner leaves its outermost pixel alone; the square ones are the border's colour over the pattern.
        CHECK(std::fabs(rounded[0] - Texel(dest, kSide, 6, 9)[0]) < 0.01f);
        const Ref::Rgba want = Over({0.5f, 0.0f, 0.0f, 0.5f}, 1.0f, Texel(dest, kSide, 45, 38));
        CHECK(std::fabs(square[0] - want[0]) < 0.01f);
        CHECK(std::fabs(square[2] - want[2]) < 0.01f);
    }
    // Fractional edges with the edge mask: the border's outer rows are partial.
    Surface* target = Holding(*context, dest);
    LayerPaint layer;
    layer.bounds = {6.25, 9.5, 40, 30};
    layer.transform = &identity;
    layer.cornerRadius = 8.0f;
    layer.edgeMask = 15;
    layer.borderWidth = 3.0f;
    layer.borderColor[0] = 0.5f, layer.borderColor[3] = 0.5f;
    const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderBorder(f, layer); });
    const Ref::Rgba top = Got(got, 25, 9), inside = Got(got, 25, 10), dry = Got(got, 25, 8);
    const Ref::Rgba base = Texel(dest, kSide, 25, 9);
    CHECK(top[0] != base[0]);
    CHECK(top[0] < inside[0] + 0.5f);
    CHECK(std::fabs(dry[0] - Texel(dest, kSide, 25, 8)[0]) < 0.01f);
    CHECK(Platform::GetValidationCounts().errors == 0);
}
