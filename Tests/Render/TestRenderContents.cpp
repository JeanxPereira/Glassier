#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Layer.h>
#include "Render/Update.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;

namespace {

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

// Floats that land between texel values, past the range and not a number, so the rounding of every case is asked.
Image Pattern(int w, int h, float phase) {
    Image image = Image::Make(w, h);
    for (std::size_t k = 0; k < image.rgba.size(); ++k) {
        const float v = std::fmod(static_cast<float>(k) * 0.0371f + phase, 1.37f) - 0.1f;
        image.rgba[k] = v;
    }
    image.rgba[5] = std::numeric_limits<float>::quiet_NaN();
    image.rgba[6] = 0.5f / 255.0f;     // a tie: rounds to even
    image.rgba[7] = 1.5f / 255.0f;
    return image;
}

// The texture drawn texel for texel into a surface of its size and read back, as the texture tests do.
std::vector<float> Drawn(Context& context, Texture* texture, int w, int h) {
    std::string error;
    Surface* target = context.CreateSurface({0, 0, w, h}, kExactSize | kPersistent | 0xF, {}, "test", &error);
    REQUIRE_MESSAGE(target != nullptr, error);
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    frame->PushSurface(target, true, 0);
    frame->BindTexture(texture, 0, 1, 1, 0.0f);
    Material::Filter::DrawState& state = frame->State();
    state.fragment_shader = 1;
    state.blend = 1;
    float (&coord)[4] = frame->CoordFunctionArguments();
    coord[0] = 0.5f / static_cast<float>(w);
    coord[1] = 0.5f / static_cast<float>(h);
    coord[2] = (static_cast<float>(w) - 0.5f) / static_cast<float>(w);
    coord[3] = (static_cast<float>(h) - 0.5f) / static_cast<float>(h);
    frame->ArrayStart();
    frame->array_rect(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
    Material::Filter::Vertex* v = frame->array.vertices + frame->array.vertex_count - 4;
    v[0].s0 = 0.0f, v[0].t0 = 0.0f;
    v[1].s0 = 1.0f, v[1].t0 = 0.0f;
    v[2].s0 = 1.0f, v[2].t0 = 1.0f;
    v[3].s0 = 0.0f, v[3].t0 = 1.0f;
    frame->array_flush();
    frame->PopSurface();
    REQUIRE_MESSAGE(context.EndFrame(FrameEnd::Wait, &error), error);
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context.ReadBack(target, 0, {0, 0, w, h}, rgba, &error), error);
    context.ReleaseSurface(target);
    return rgba;
}

std::set<std::pair<int, int>> Pixels(const Region& r) {
    std::set<std::pair<int, int>> out;
    for (const Bounds& b : r.Rects())
        for (int y = b.y; y < b.y + b.h; ++y)
            for (int x = b.x; x < b.x + b.w; ++x) out.insert({x, y});
    return out;
}

std::set<std::pair<int, int>> Pixels(const Bounds& b) {
    return Pixels(Region(b));
}

Region FrameOf(LayerContext& ctx, std::uint32_t seed) {
    Update u({0, 0, 200, 200}, seed);
    u.AddContext(ctx);
    u.AddedAllContexts();
    Region d;
    d.Unite(u.Damage());
    return d;
}

} // namespace

TEST_CASE("Render::Contents: an image rounded to k / 255 on the GPU equals the CPU's rounding, bit for bit") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const Image image = Pattern(37, 23, 0.3f);
    std::unique_ptr<Contents> contents = Contents::Create(*context);
    std::string error;
    Texture* texture = contents->Set(image, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    std::vector<float> want = image.rgba;
    Context::AsStored(PixelFormat::Bgra8Unorm, want);
    CHECK(Drawn(*context, texture, 37, 23) == want);
    CHECK(contents->Dirty().empty());
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Contents: a dirty rectangle uploads only its texels") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Image image = Pattern(40, 30, 0.1f);
    std::unique_ptr<Contents> contents = Contents::Create(*context);
    std::string error;
    Texture* texture = contents->Set(image, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    const std::uint64_t whole = context->Stats().uploadedBytes;
    CHECK(whole > 0);

    // Two rectangles change; the rest of the image changes too, which the upload must not carry.
    const Image next = Pattern(40, 30, 0.6f);
    Image mixed = image;
    const Bounds a {3, 4, 5, 6}, b {20, 10, 9, 3};
    for (const Bounds& r : {a, b})
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x) std::copy_n(&next.rgba[(static_cast<std::size_t>(y) * 40 + x) * 4], 4, &mixed.rgba[(static_cast<std::size_t>(y) * 40 + x) * 4]);
    const Bounds dirty[2] = {a, b};
    CHECK(contents->Set(mixed, dirty, &error) == texture);
    CHECK(context->Stats().uploadedBytes - whole == whole / (40 * 30) * (5 * 6 + 9 * 3));
    CHECK(contents->Dirty().size() == 2);

    // The texture holds the rectangles' new texels and the old ones elsewhere (the image `mixed` differs from `next` there).
    Image held = image;
    for (const Bounds& r : {a, b})
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x) std::copy_n(&next.rgba[(static_cast<std::size_t>(y) * 40 + x) * 4], 4, &held.rgba[(static_cast<std::size_t>(y) * 40 + x) * 4]);
    std::vector<float> want = held.rgba;
    Context::AsStored(PixelFormat::Bgra8Unorm, want);
    CHECK(Drawn(*context, texture, 40, 30) == want);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Contents: a contents dirty rectangle: outset by one texel into the damage, flags 0x100000000014") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    // The damage reads the texture's size and the dirty shape the layer commits, not its texels.
    std::string error;
    Texture* texture = context->CreateTexture({50, 40, PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);

    Layer root, layer;
    root.SetBounds({0, 0, 200, 200});
    root.SetPosition(100, 100);
    // A layer of 100 x 80 at (10, 20) on the target over a texture of 50 x 40: two pixels to the texel.
    layer.SetBounds({0, 0, 100, 80});
    layer.SetPosition(10 + 50, 20 + 40);
    layer.SetContents(texture, 50, 40);
    root.AddSublayer(&layer);
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();
    CHECK(Pixels(FrameOf(ctx, 1)) == Pixels(Bounds {10, 20, 100, 80}));

    const Bounds dirty[1] = {{10, 12, 5, 4}};
    layer.SetContents(texture, 50, 40, dirty);
    ctx.Commit();
    // The commit carries contents alone with a dirty shape: bits 2 and 4, not the two invalidations of the bounds (0 and 1).
    CHECK(ctx.HandleOf(layer)->flags[0] == 0x100000000014ull);
    // The rectangle (10, 12, 5, 4) outset by a texel is (9, 11, 7, 6), twice over and moved by (10, 20): (28, 42, 14, 12).
    CHECK(Pixels(FrameOf(ctx, 2)) == Pixels(Bounds {28, 42, 14, 12}));
    // The pending dirty shape was handed to the damage: an update with no commit has none.
    CHECK(FrameOf(ctx, 3).Empty());
}

TEST_CASE("Render::Contents: a contents change with no dirty rectangle damages the layer's bounds") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    std::string error;
    Texture* texture = context->CreateTexture({50, 40, PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    Layer root, layer;
    root.SetBounds({0, 0, 200, 200});
    root.SetPosition(100, 100);
    layer.SetBounds({0, 0, 100, 80});
    layer.SetPosition(10 + 50, 20 + 40);
    layer.SetContents(texture, 50, 40);
    root.AddSublayer(&layer);
    LayerContext ctx;
    ctx.SetRoot(&root);
    ctx.Commit();
    FrameOf(ctx, 1);

    layer.SetContents(texture, 50, 40);
    ctx.Commit();
    CHECK(ctx.HandleOf(layer)->flags[0] == (0x100000000007ull | 0x10 | 0x10000000));
    CHECK(Pixels(FrameOf(ctx, 2)) == Pixels(Bounds {10, 20, 100, 80}));

    // A commit of contents with another group drops the dirty shape: the whole bounds, though the rectangle is given.
    const Bounds dirty[1] = {{10, 12, 5, 4}};
    layer.SetContents(texture, 50, 40, dirty);
    layer.SetOpacity(0.5f);
    ctx.Commit();
    CHECK(Pixels(FrameOf(ctx, 3)) == Pixels(Bounds {10, 20, 100, 80}));

    // Two commits before an update: the first's rectangle is not lost to the second's.
    const Bounds first[1] = {{0, 0, 4, 4}}, second[1] = {{40, 30, 4, 4}};
    layer.SetContents(texture, 50, 40, first);
    ctx.Commit();
    layer.SetContents(texture, 50, 40, second);
    ctx.Commit();
    const Region both = FrameOf(ctx, 4);
    CHECK(Pixels(both).count({10 + 0, 20 + 0}) == 1);
    CHECK(Pixels(both).count({10 + 2 * 41, 20 + 2 * 31}) == 1);
    CHECK(Pixels(both).count({50, 60}) == 0);
}
