#include <doctest/doctest.h>

#include "../Reference/RefUber.h"

#include "Material/Filter/SdfBounds.h"
#include <Glassier/Render/GpuDevice.h>
#include "Render/Combine.h"
#include <Glassier/Render/Context.h>
#include "Render/Emitters.h"
#include <Glassier/Render/Frame.h>
#include "Render/MaskCorners.h"
#include "Render/Primitives.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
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
constexpr std::uint32_t kKept = kExactSize | kPersistent | 0xF;

std::unique_ptr<Context> MakeContext(std::shared_ptr<Platform::GpuDevice>& gpu) {
    std::string error;
    gpu = Platform::GpuDevice::Create(nullptr, &error);
    if (!gpu) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return nullptr;
    }
    std::unique_ptr<Context> context = Context::Create(gpu, &error);
    REQUIRE_MESSAGE(context != nullptr, error);
    return context;
}

// A premultiplied image of `b`'s size, its alpha varied too when `translucent`.
struct Picture {
    Bounds b;
    std::vector<std::uint8_t> bytes;
    Ref::Rgba At(int x, int y) const {
        const std::uint8_t* p = bytes.data() + (static_cast<std::size_t>(y - b.y) * b.w + (x - b.x)) * 4;
        return {p[2] / 255.0f, p[1] / 255.0f, p[0] / 255.0f, p[3] / 255.0f};
    }
    bool Holds(int x, int y) const { return x >= b.x && y >= b.y && x < b.x + b.w && y < b.y + b.h; }
};

Picture Make(const Bounds& b, unsigned a, bool translucent) {
    Picture p {b, std::vector<std::uint8_t>(static_cast<std::size_t>(b.w) * b.h * 4)};
    for (std::size_t i = 0; i < p.bytes.size() / 4; ++i) {
        const unsigned alpha = translucent ? static_cast<unsigned>((i * 5 + a) % 256) : 255u;
        for (unsigned k = 0; k < 3; ++k)
            p.bytes[4 * i + k] = static_cast<std::uint8_t>((i * a + 40 * k) % 256 * alpha / 255);
        p.bytes[4 * i + 3] = static_cast<std::uint8_t>(alpha);
    }
    return p;
}

Surface* Holding(Context& context, const Picture& picture) {
    std::string error;
    SurfaceProperties properties;
    properties.format = PixelFormat::Bgra8Unorm;
    Surface* surface = context.CreateSurface(picture.b, kKept, properties, "test", &error);
    REQUIRE_MESSAGE(surface != nullptr, error);
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, picture.bytes.size(), 4);
    REQUIRE(range.has_value());
    std::memcpy(frame->Bytes(*range).data(), picture.bytes.data(), picture.bytes.size());
    REQUIRE(frame->CopyToSurface(*range, surface, {0, 0, picture.b.w, picture.b.h}));
    REQUIRE_MESSAGE(context.EndFrame(FrameEnd::Wait, &error), error);
    return surface;
}

F::Transform Moved(double x, double y) {
    F::Transform t;
    t.m[0] = t.m[5] = t.m[10] = t.m[15] = 1.0;
    t.m[12] = x, t.m[13] = y;
    return t;
}

template <class Body>
std::vector<float> DrawOn(Context& context, Surface* target, const Bounds& clip, std::uint32_t blend, Body&& body) {
    std::string error;
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    F::Transform identity = Moved(0, 0);
    F::Gstate state;
    state.transform = &identity;
    state.clip = F::shape_from_rect(clip.x, clip.y, clip.w, clip.h);
    state.flags = blend;
    state.parent = frame->set_gstate(&state);
    frame->PushSurface(target, false, 0);
    frame->ArrayStartChecked();
    frame->State().uber_fixed = true;
    body(*frame);
    frame->State().uber_fixed = false;
    frame->PopSurface();
    frame->set_gstate(state.parent);
    REQUIRE_MESSAGE(context.EndFrame(FrameEnd::Wait, &error), error);
    REQUIRE_MESSAGE(context.Failure().empty(), context.Failure());
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context.ReadBack(target, 0, {0, 0, target->bounds.w, target->bounds.h}, rgba, &error), error);
    return rgba;
}

template <class Want> void Compare(const std::vector<float>& got, const Bounds& b, Want&& want) {
    int worst = 0, wx = 0, wy = 0;
    for (int y = b.y; y < b.y + b.h; ++y)
        for (int x = b.x; x < b.x + b.w; ++x) {
            const float* p = got.data() + (static_cast<std::size_t>(y - b.y) * b.w + (x - b.x)) * 4;
            const Ref::Rgba w = want(x, y);
            for (std::size_t c = 0; c < 4; ++c) {
                const int d = std::abs(static_cast<int>(std::lround(p[c] * 255.0f)) -
                                       static_cast<int>(std::lround(std::clamp(w[c], 0.0f, 1.0f) * 255.0f)));
                if (d > worst) worst = d, wx = x, wy = y;
            }
        }
    INFO("worst " << worst << " at (" << wx << ", " << wy << ")");
    CHECK(worst <= 1);
}

} // namespace

TEST_CASE("Render::Combine: a clip of two rectangles draws both and nothing between") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const Picture dest = Make({0, 0, kSide, kSide}, 3, false), image = Make({4, 4, 50, 50}, 7, false);
    Surface* target = Holding(*context, dest);
    Surface* a = Holding(*context, image);
    Region region(Bounds {0, 0, 10, 64});
    region.Unite(Bounds {30, 8, 10, 10});
    const std::vector<float> got =
        DrawOn(*context, target, {0, 0, kSide, kSide}, 3, [&](Frame& f) { EmitCombine(f, 1, a, nullptr, region); });
    Compare(got, dest.b, [&](int x, int y) {
        return region.Contains({x, y, 1, 1}) && image.Holds(x, y) ? image.At(x, y) : dest.At(x, y);
    });
}

TEST_CASE("Render::Combine: a clip of more rectangles than the array has indices for draws them all") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const Picture dest = Make({0, 0, kSide, kSide}, 3, false), image = Make({0, 0, kSide, kSide}, 7, false);
    Surface* target = Holding(*context, dest);
    Surface* a = Holding(*context, image);
    Region region;
    for (int y = 0; y < kSide; y += 4)
        for (int x = y / 4 % 2 * 4; x < kSide; x += 8) region.Unite(Bounds {x, y, 4, 4});
    REQUIRE(region.Rects().size() * 6 > F::ArrayState::kIndexCapacityAfterFlush);
    const std::vector<float> got = DrawOn(*context, target, {0, 0, kSide, kSide}, 3, [&](Frame& f) { EmitCombine(f, 1, a, nullptr, region); });
    Compare(got, dest.b, [&](int x, int y) { return region.Contains({x, y, 1, 1}) ? image.At(x, y) : dest.At(x, y); });
}

TEST_CASE("Render::MaskCorners: a square drawing between begin and finish is cut to the curve") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const Picture dest = Make({-4, 6, kSide, kSide}, 3, false);
    Surface* target = Holding(*context, dest);
    const F::Transform move = Moved(3, 9);
    const F::Rect bounds {1, 2, 44, 36};
    const F::Rect onTarget {4, 11, 44, 36};
    RoundedClip clip;
    clip.bounds = bounds;
    clip.transform = &move;
    clip.radius = 11.0;
    clip.clip = dest.b;
    const float colour[4] = {0.2f, 0.6f, 0.4f, 1.0f};
    std::uint8_t function = 10;
    SUBCASE("circular") {}
    SUBCASE("two corners only") { clip.maskedCorners = 0b1001; }
    SUBCASE("a clip that holds one corner") { clip.clip = {4, 11, 20, 20}; }
    SUBCASE("continuous") { clip.curve = 1, clip.radius = 8.0, function = 11; }
    bool skipped[4] {};
    const std::vector<float> got = DrawOn(*context, target, clip.clip, 3, [&](Frame& f) {
        MaskCorners corners(f);
        corners.Begin(clip);
        LayerPaint layer;
        layer.bounds = bounds;
        layer.transform = &move;
        std::copy(std::begin(colour), std::end(colour), layer.backgroundColor);
        layer.hasBackground = true;
        RenderSolidBackground(f, layer);
        corners.Finish(Region(clip.clip));
        for (int i = 0; i < 4; ++i) skipped[i] = corners.Skipped(i);
    });
    const double reach = clip.curve != 0 ? clip.radius * 1.528665 : clip.radius;
    const std::array<float, 2> parameters {SupercircleParameter(bounds.w, reach), SupercircleParameter(bounds.h, reach)};
    const Picture area {clip.clip, {}};
    Compare(got, dest.b, [&](int x, int y) -> Ref::Rgba {
        const double px = x + 0.5 - onTarget.x, py = y + 0.5 - onTarget.y;
        const Ref::Rgba d = dest.At(x, y);
        if (!area.Holds(x, y) || px < 0 || py < 0 || px > bounds.w || py > bounds.h) return d;
        const bool right = px > bounds.w / 2, low = py > bounds.h / 2;
        const int corner = (right ? 1 : 0) + (low ? 2 : 0);
        const Ref::Rgba c {colour[0], colour[1], colour[2], colour[3]};
        if ((clip.maskedCorners >> corner & 1) == 0) return c;
        const auto axis = [&](double p, double size, bool far) {
            const double q = far ? size - p : p;
            return static_cast<float>(q / reach - 1.0);
        };
        if (axis(px, bounds.w, right) >= 0 || axis(py, bounds.h, low) >= 0) return c;
        // The corner is a triangle, its inner vertex dropped: a centre on the chord belongs to it only where the chord is
        // a left edge (the right corners), by the top-left rule.
        const double sum = (right ? bounds.w - px : px) + (low ? bounds.h - py : py);
        if (right ? sum > reach : sum >= reach) return c;
        const Ref::Texcoord t = [&](int i, int j) -> std::array<float, 2> {
            return {axis(i + 0.5 - onTarget.x, bounds.w, right), axis(j + 0.5 - onTarget.y, bounds.h, low)};
        };
        const float k = Ref::Coverage(function, t, parameters, x, y);
        Ref::Rgba out;
        for (std::size_t n = 0; n < 4; ++n) out[n] = d[n] + (c[n] - d[n]) * k;
        return out;
    });
    for (int i = 0; i < 4; ++i) {
        const bool away = clip.clip.w == 20 && i != 0;
        CHECK(skipped[i] == ((clip.maskedCorners >> i & 1) == 0 || away));
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::CopyDestination: a target pushed to be cleared is copied cleared, not as it held") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    // copy_destination attaches the current target first (prepare_destination_(0)): a clear still pending is done before the copy reads it.
    const Picture held = Make({0, 0, kSide, kSide}, 7, false);
    const Picture into = Make({0, 0, kSide, kSide}, 5, false);
    Surface* fresh = Holding(*context, held);
    Surface* to = Holding(*context, into);
    std::string error;
    Frame* frame = context->BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    F::Transform identity = Moved(0, 0);
    F::Gstate state;
    state.transform = &identity;
    state.clip = F::shape_from_rect(0, 0, kSide, kSide);
    state.flags = 3;
    state.parent = frame->set_gstate(&state);
    frame->PushSurface(fresh, true, 0);
    frame->ArrayStartChecked();
    const Bounds rects[] {{8, 8, 32, 32}};
    const Bounds origins[] {{8, 8, 0, 0}};
    CopyDestination(*frame, to, rects, origins);
    frame->PopSurface();
    frame->set_gstate(state.parent);
    REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
    REQUIRE_MESSAGE(context->Failure().empty(), context->Failure());
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context->ReadBack(to, 0, {0, 0, kSide, kSide}, rgba, &error), error);
    Compare(rgba, into.b, [&](int x, int y) -> Ref::Rgba {
        if (x >= 8 && y >= 8 && x < 40 && y < 40) return {0.0f, 0.0f, 0.0f, 0.0f};
        return into.At(x, y);
    });
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::CopyCollected: the surfaces outermost first, the first a copy, the next over it, each where it lies") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    // capture_backdrop's copy: the outermost surface copied, a nearer one (here a translucent picture over part of it) drawn over.
    const Picture outer = Make({0, 0, kSide, kSide}, 3, false);
    const Picture inner = Make({16, 20, 32, 24}, 9, true);
    const Picture into = Make({4, 4, 48, 48}, 5, false);
    Surface* a = Holding(*context, outer);
    Surface* b = Holding(*context, inner);
    Surface* to = Holding(*context, into);
    std::string error;
    Frame* frame = context->BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    F::Transform identity = Moved(0, 0);
    F::Gstate state;
    state.transform = &identity;
    state.clip = F::shape_from_rect(0, 0, kSide, kSide);
    state.flags = 3;
    state.parent = frame->set_gstate(&state);
    frame->PushSurface(a, false, 0);
    frame->ArrayStartChecked();
    Surface* const surfaces[] {a, b};
    const Bounds rects[] {{10, 12, 40, 36}};
    const Bounds origins[] {{10, 12, 0, 0}};
    frame->State().uber_fixed = true;
    CopyCollected(*frame, to, surfaces, rects, origins);
    frame->State().uber_fixed = false;
    frame->PopSurface();
    frame->set_gstate(state.parent);
    REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
    REQUIRE_MESSAGE(context->Failure().empty(), context->Failure());
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context->ReadBack(to, 0, {0, 0, into.b.w, into.b.h}, rgba, &error), error);
    Compare(rgba, into.b, [&](int x, int y) -> Ref::Rgba {
        if (!(x >= 10 && y >= 12 && x < 50 && y < 48)) return into.At(x, y);
        const Ref::Rgba d = outer.At(x, y);
        if (!inner.Holds(x, y)) return d;
        const Ref::Rgba s = inner.At(x, y);
        Ref::Rgba out;
        for (std::size_t n = 0; n < 4; ++n) out[n] = s[n] + d[n] * (1.0f - s[3]);
        return out;
    });
    CHECK(Platform::GetValidationCounts().errors == 0);
}
