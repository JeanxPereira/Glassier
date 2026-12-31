#include <doctest/doctest.h>

#include "../ReferenceGpu.h"
#include "../Reference/RefUber.h"

#include "Material/Filter/SdfBounds.h"
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include "Render/Graph.h"
#include "Render/Update.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;
namespace Ref = Glassier::Reference;

namespace {

constexpr int kSide = 64;
constexpr Bounds kAll {0, 0, kSide, kSide};

// A layer placed by its top-left corner, its colour given straight.
void Place(Layer& l, double x, double y, double w, double h, float r, float g, float b, float a) {
    l.SetBounds({0, 0, w, h});
    l.SetPosition(x + w * 0.5, y + h * 0.5);
    l.SetBackgroundColor(r * a, g * a, b * a, a);
}

struct Scene {
    Layer root;
    LayerContext context;
    std::unique_ptr<Update> update;
    std::unique_ptr<Graph> graph;
    Scene() { root.SetBounds({0, 0, kSide, kSide}), root.SetPosition(kSide / 2.0, kSide / 2.0); }
    void Build(const Region& clip = Region(kAll)) {
        context.SetRoot(&root);
        context.Commit();
        update = std::make_unique<Update>(kAll);
        update->AddContext(context);
        update->AddedAllContexts();
        graph = std::make_unique<Graph>(kAll);
        graph->Prepare(update->Roots(), clip);
    }
    // The records of the root's sublayers, rear to front.
    std::vector<GraphLayer*> Children() {
        REQUIRE(graph->Roots().size() == 1);
        return graph->SublayersOf(*graph->Roots()[0]->layerNode);
    }
};

bool Same(const Bounds& a, const Bounds& b) { return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h; }

} // namespace

TEST_CASE("Render::Graph: Graph_OpaqueSubtraction, a layer under an opaque one is not drawn") {
    Scene s;
    Layer under, half, over;
    Place(under, 20, 20, 10, 10, 1, 0, 0, 1);
    Place(half, 0, 16, 30, 8, 0, 0, 1, 1);
    Place(over, 16, 16, 20, 20, 0, 1, 0, 1);
    s.root.AddSublayer(&under);
    s.root.AddSublayer(&half);
    s.root.AddSublayer(&over);
    s.Build();
    const auto children = s.Children();
    REQUIRE(children.size() == 2);
    CHECK(children[0]->tree->handle == s.context.HandleOf(half));
    CHECK(Same(children[0]->clip.GetBounds(), {0, 16, 16, 8}));
    CHECK(children[1]->tree->handle == s.context.HandleOf(over));
}

namespace {

// A CPU compositor of whole-pixel scenes: every layer is drawn over what is there; an opacity and a clip blend what the
// layer drew with what was there before (the same as a group times its opacity or mask, for premultiplied colour).
struct RefLayer {
    double x = 0, y = 0, w = 0, h = 0;   // on the target
    Ref::Rgba colour {};                 // premultiplied
    float opacity = 1.0f;
    double radius = 0.0;
    bool clips = false;
    bool masked = false;   // the clip is a mask image: only MaskCorners draws the background square
    std::vector<RefLayer> sublayers;
    const RefLayer* mask = nullptr;
    bool invertsMask = false;
};
using Canvas = std::vector<Ref::Rgba>;

float CornerCoverage(const RefLayer& l, int x, int y) {
    const double px = x + 0.5 - l.x, py = y + 0.5 - l.y;
    if (px < 0 || py < 0 || px > l.w || py > l.h) return 0.0f;
    if (l.radius <= 0.0) return 1.0f;
    const bool right = px > l.w / 2, low = py > l.h / 2;
    const auto axis = [&](double p, double size, bool far) {
        return static_cast<float>(std::min((far ? size - p : p) / l.radius - 1.0, 0.0));
    };
    const Ref::Texcoord t = [&](int i, int j) -> std::array<float, 2> {
        return {axis(i + 0.5 - l.x, l.w, right), axis(j + 0.5 - l.y, l.h, low)};
    };
    if (axis(px, l.w, right) == 0.0f || axis(py, l.h, low) == 0.0f) return 1.0f;
    return Ref::Coverage(10, t, {0, 0}, x, y);
}

void Compose(const RefLayer& l, Canvas& canvas) {
    Canvas drawn = l.opacity < 1.0f ? Canvas(canvas.size()) : canvas;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const float k = CornerCoverage(l, x, y);
            Ref::Rgba& d = drawn[static_cast<std::size_t>(y * kSide + x)];
            for (std::size_t c = 0; c < 4; ++c) d[c] = l.colour[c] * k + d[c] * (1.0f - l.colour[3] * k);
        }
    // Under MaskCorners the corners are cut once, after everything is drawn.
    if (l.clips && !l.masked) {
        drawn = l.opacity < 1.0f ? Canvas(canvas.size()) : canvas;
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x) {
                Ref::Rgba& d = drawn[static_cast<std::size_t>(y * kSide + x)];
                const double px = x + 0.5, py = y + 0.5;
                if (px < l.x || py < l.y || px > l.x + l.w || py > l.y + l.h) continue;
                for (std::size_t c = 0; c < 4; ++c) d[c] = l.colour[c] + d[c] * (1.0f - l.colour[3]);
            }
    }
    for (const RefLayer& s : l.sublayers) Compose(s, drawn);
    Canvas mask;
    if (l.mask != nullptr) {
        mask.resize(canvas.size());
        Compose(*l.mask, mask);
    }
    for (std::size_t i = 0; i < canvas.size(); ++i) {
        float k = 1.0f;
        if (l.clips) k *= CornerCoverage(l, static_cast<int>(i % kSide), static_cast<int>(i / kSide));
        if (l.mask != nullptr) k *= l.invertsMask ? 1.0f - mask[i][3] : mask[i][3];
        for (std::size_t c = 0; c < 4; ++c) {
            const float after = l.opacity < 1.0f ? drawn[i][c] * l.opacity + canvas[i][c] * (1.0f - drawn[i][3] * l.opacity) : drawn[i][c];
            canvas[i][c] += (after - canvas[i][c]) * k;
        }
    }
}

std::vector<std::uint8_t> Pattern() {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kSide) * kSide * 4);
    for (std::size_t k = 0; k < bytes.size(); ++k) bytes[k] = k % 4 == 3 ? 255 : static_cast<std::uint8_t>((k * 3 + 1) % 256);
    return bytes;
}

// The scene drawn over a pattern by the graph, and the reference over the same pattern, within `tolerance` steps of 8 bits.
void Compare(Scene& s, const std::vector<RefLayer>& want, const Region& clip = Region(kAll), int tolerance = 1) {
    std::string error;
    const std::shared_ptr<Platform::GpuDevice> gpu = Platform::GpuDevice::Create(nullptr, &error);
    if (!gpu) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    const std::unique_ptr<Context> context = Context::Create(gpu, &error);
    REQUIRE_MESSAGE(context != nullptr, error);
    s.Build(clip);
    SurfaceProperties properties;
    properties.format = PixelFormat::Bgra8Unorm;
    Surface* target = context->CreateSurface(kAll, kExactSize | kPersistent | 0xF, properties, "target", &error);
    REQUIRE_MESSAGE(target != nullptr, error);
    Frame* frame = context->BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    const std::vector<std::uint8_t> pattern = Pattern();
    const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, pattern.size(), 4);
    REQUIRE(range.has_value());
    std::memcpy(frame->Bytes(*range).data(), pattern.data(), pattern.size());
    REQUIRE(frame->CopyToSurface(*range, target, kAll));
    frame->PushSurface(target, false, 0);
    frame->ArrayStartChecked();
    s.graph->Render(*frame);
    frame->PopSurface();
    CHECK(frame->AtRest());
    REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
    REQUIRE_MESSAGE(context->Failure().empty(), context->Failure());
    std::vector<float> got;
    REQUIRE_MESSAGE(context->ReadBack(target, 0, kAll, got, &error), error);

    Canvas before(static_cast<std::size_t>(kSide) * kSide);
    for (std::size_t i = 0; i < before.size(); ++i)
        before[i] = {pattern[4 * i + 2] / 255.0f, pattern[4 * i + 1] / 255.0f, pattern[4 * i] / 255.0f, 1.0f};
    Canvas canvas = before;
    for (const RefLayer& l : want) Compose(l, canvas);
    int worst = 0, wx = 0, wy = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const std::size_t i = static_cast<std::size_t>(y * kSide + x);
            const Ref::Rgba& w = clip.Contains({x, y, 1, 1}) ? canvas[i] : before[i];
            for (std::size_t c = 0; c < 4; ++c) {
                const int d = std::abs(static_cast<int>(std::lround(got[4 * i + c] * 255.0f)) - static_cast<int>(std::lround(w[c] * 255.0f)));
                if (d > worst) worst = d, wx = x, wy = y;
            }
        }
    INFO("worst " << worst << " at (" << wx << ", " << wy << ")");
    CHECK(worst <= tolerance + (Glassier::Tests::OnReferenceGpu() ? 0 : 1));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

RefLayer RefOf(double x, double y, double w, double h, float r, float g, float b, float a) {
    RefLayer l;
    l.x = x, l.y = y, l.w = w, l.h = h;
    l.colour = {r * a, g * a, b * a, a};
    return l;
}

} // namespace

TEST_CASE("Render::Graph: scenes on the GPU against the CPU compositor") {
    Scene s;
    Layer a, b, m;
    Place(a, 10, 12, 36, 30, 0.9f, 0.2f, 0.1f, 1);
    Place(b, 20, 16, 30, 24, 0.1f, 0.7f, 0.3f, 0.6f);
    RefLayer ra = RefOf(10, 12, 36, 30, 0.9f, 0.2f, 0.1f, 1);
    RefLayer rb = RefOf(30, 28, 30, 24, 0.1f, 0.7f, 0.3f, 0.6f);
    RefLayer rm;
    a.AddSublayer(&b);
    s.root.AddSublayer(&a);
    Region clip(kAll);
    int tolerance = 1;
    SUBCASE("a sublayer past its parent's bounds") {}
    SUBCASE("an opacity group") {
        a.SetOpacity(0.5f);
        ra.opacity = a.Fields().opacity / 255.0f;
    }
    SUBCASE("a compositing group alone changes nothing") { a.SetCreatesCompositingGroup(true); }
    SUBCASE("masksToBounds, square") {
        a.SetMasksToBounds(true);
        ra.clips = true;
    }
    SUBCASE("masksToBounds, rounded: MaskCorners") {
        a.SetMasksToBounds(true);
        a.SetCornerRadius(10.4);
        ra.clips = true, ra.radius = 10.4f;
    }
    SUBCASE("an opacity group under a rounded clip: the mask over the group") {
        a.SetMasksToBounds(true);
        a.SetCornerRadius(10.4);
        a.SetOpacity(0.5f);
        ra.clips = ra.masked = true, ra.radius = 10.4f, ra.opacity = a.Fields().opacity / 255.0f;
    }
    SUBCASE("a mask layer") {
        Place(m, 4, 6, 24, 20, 0, 0, 0, 0.5f);
        a.SetMask(&m);
        rm = RefOf(14, 18, 24, 20, 0, 0, 0, 0.5f);
        ra.mask = &rm;
    }
    SUBCASE("a mask layer, inverted") {
        Place(m, 4, 6, 24, 20, 0, 0, 0, 0.5f);
        a.SetMask(&m);
        a.SetInvertsMask(true);
        rm = RefOf(14, 18, 24, 20, 0, 0, 0, 0.5f);
        ra.mask = &rm, ra.invertsMask = true;
    }
    SUBCASE("a mask layer and a rounded clip at once") {
        Place(m, 4, 6, 40, 20, 0, 0, 0, 0.5f);
        a.SetMask(&m);
        a.SetMasksToBounds(true);
        a.SetCornerRadius(10.4);
        rm = RefOf(14, 18, 40, 20, 0, 0, 0, 0.5f);
        ra.mask = &rm, ra.clips = ra.masked = true, ra.radius = 10.4f;
    }
    SUBCASE("a clip of two rectangles across a rounded corner and a group") {
        clip = Region(Bounds {8, 10, 14, 9});
        clip.Unite(Bounds {26, 20, 20, 30});
        a.SetMasksToBounds(true);
        a.SetCornerRadius(10.4);
        ra.clips = true, ra.radius = 10.4f;
        b.SetCreatesCompositingGroup(true);
    }
    ra.sublayers.push_back(rb);
    Compare(s, {ra}, clip, tolerance);
}

TEST_CASE("Render::Graph: a blurred layer whose only content is a sublayer reaches as far as the blur spreads it") {
    // The sublayers take the op list their parent pushed (prepare_layer, the FilterOp among the ops at [X19,#0x1B0]): their
    // rectangles reach the parent's through its blur, so the clip the subtree's bounds give is not the sublayer's own.
    Scene s;
    Layer a, b;
    a.SetBounds({0, 0, 40, 40});
    a.SetPosition(10 + 20, 12 + 20);
    Place(b, 5, 5, 10, 10, 0, 1, 0, 1);
    a.AddSublayer(&b);
    auto blur = Filter::Make(Filter::kGaussianBlur);
    blur->values.set_numbers("inputRadius", {5.0});
    a.SetFilters({blur});
    SUBCASE("alone") {}
    SUBCASE("with an opacity and plusLIgnoreAlpha") { a.SetOpacity(0.4f), a.SetCompositingFilter(Filter::Make(Filter::kPlusLIgnoreAlpha)); }
    s.root.AddSublayer(&a);
    s.Build();
    const GraphLayer& l = *s.Children().at(0);
    REQUIRE(l.top != nullptr);
    const Node* filter = l.top;
    while (filter != nullptr && filter->kind != NodeKind::Filter) filter = filter->sources[0];
    REQUIRE(filter != nullptr);
    // The sublayer's 10 by 10 at (15, 17), grown by 2.8 radii (14) on each side.
    CHECK(filter->roi.x <= 1);
    CHECK(filter->roi.y <= 3);
    CHECK(filter->roi.x + filter->roi.w >= 39);
    CHECK(filter->roi.y + filter->roi.h >= 41);
}
