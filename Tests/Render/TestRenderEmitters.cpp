#include <doctest/doctest.h>

#include "../Reference/RefUber.h"

#include "Material/Filter/ClippedArray.h"
#include "Material/Filter/SdfBounds.h"
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include "Render/Emitters.h"
#include <Glassier/Render/Frame.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <numbers>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;
namespace Ref = Glassier::Reference;

namespace {

F::Transform Translation(double x, double y) {
    F::Transform t;
    t.m[0] = t.m[5] = t.m[10] = t.m[15] = 1.0;
    t.m[12] = x, t.m[13] = y;
    return t;
}

F::Transform Matrix(double a, double b, double c, double d, double x, double y) {
    F::Transform t = Translation(x, y);
    t.m[0] = a, t.m[1] = b, t.m[4] = c, t.m[5] = d;
    t.flags = F::Transform::kMatrix;
    return t;
}

// A context that keeps the indices it is given: 32 vertices, quads as four indices.
class Recorder final : public F::GlassDrawContext {
public:
    std::array<F::Vertex, 32> vertexStorage {};
    std::array<std::uint16_t, 512> indexStorage {};
    std::vector<std::vector<std::uint16_t>> draws;
    std::uint8_t lastTextureFunction = 0xFF;
    std::vector<std::uint8_t> textureFunctions;
    F::Gstate state {};
    F::Transform identity = Translation(0, 0);

    Recorder() {
        array.vertices = vertexStorage.data();
        array.vertex_capacity = vertexStorage.size();
        array.index_storage = indexStorage.data();
        array.index_cursor = indexStorage.data();
        array.index_capacity = indexStorage.size();
        state.transform = &identity;
        state.clip = F::shape_from_rect(-1000, -1000, 4000, 4000);
        state.flags = 1;
        gstate = &state;
    }
    F::Buffer* create_buffer(unsigned, unsigned) override { return nullptr; }
    void finalize_buffer(F::Buffer*) override {}
    void set_data_buffer(F::Buffer*) override {}
    void bind_surface(F::Surface*, int, unsigned, F::TextureFilter, float) override {}
    void unbind_surface(F::Surface*, int) override {}
    void array_flush() override {
        if (array.index_count == 0) return;
        const auto* p = static_cast<const std::uint16_t*>(array.index_cursor);
        draws.emplace_back(p, p + array.index_count);
        textureFunctions.push_back(draw_state.fragment_shader);
    }
    void array_rect(float, float, float, float) override {}
    void clipped_array_start(F::ClippedArray& a) override { F::context_clipped_array_start(*this, a); }
    bool clipped_array_next_rect(F::ClippedArray& a, F::Bounds& rect) override {
        return F::context_clipped_array_next_rect(*this, a, rect);
    }
    F::Gstate* set_gstate(F::Gstate* s) override { return F::context_set_gstate(*this, s); }
};

} // namespace

// The GPU half: the fills drawn on a 64 x 64 BGRA8 target, compared with the exact area each pixel is covered by.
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

Surface* Holding(Context& context, const std::vector<std::uint8_t>& bytes) {
    std::string error;
    SurfaceProperties properties;
    properties.format = PixelFormat::Bgra8Unorm;
    Surface* surface = context.CreateSurface({0, 0, kSide, kSide}, kKept, properties, "test", &error);
    REQUIRE_MESSAGE(surface != nullptr, error);
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, bytes.size(), 4);
    REQUIRE(range.has_value());
    std::memcpy(frame->Bytes(*range).data(), bytes.data(), bytes.size());
    REQUIRE(frame->CopyToSurface(*range, surface, {0, 0, kSide, kSide}));
    REQUIRE_MESSAGE(context.EndFrame(FrameEnd::Wait, &error), error);
    return surface;
}

std::vector<std::uint8_t> Pattern(unsigned a, unsigned b) {
    std::vector<std::uint8_t> bytes(kSide * kSide * 4);
    for (std::size_t k = 0; k < bytes.size(); ++k) bytes[k] = static_cast<std::uint8_t>((k * a + b) % 256);
    for (std::size_t k = 3; k < bytes.size(); k += 4) bytes[k] = 255;
    return bytes;
}

std::vector<std::uint8_t> Uniform(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    std::vector<std::uint8_t> bytes(kSide * kSide * 4);
    for (std::size_t k = 0; k < bytes.size(); k += 4) bytes[k] = b, bytes[k + 1] = g, bytes[k + 2] = r, bytes[k + 3] = 255;
    return bytes;
}

Ref::Rgba Texel(const std::vector<std::uint8_t>& bytes, int x, int y) {
    const std::uint8_t* p = bytes.data() + (static_cast<std::size_t>(y) * kSide + x) * 4;
    return {p[2] / 255.0f, p[1] / 255.0f, p[0] / 255.0f, p[3] / 255.0f};
}

std::uint64_t Word(const Ref::Rgba& c) {
    std::uint64_t w = 0;
    for (int k = 0; k < 4; ++k) w |= std::uint64_t {Ref::ToHalf(c[k])} << (16 * k);
    return w;
}

// The area of pixel (x, y) inside the axis-aligned rectangle.
double Area(const F::Rect& r, int x, int y) {
    const double w = std::clamp(std::min(r.x + r.w, x + 1.0) - std::max(r.x, double(x)), 0.0, 1.0);
    const double h = std::clamp(std::min(r.y + r.h, y + 1.0) - std::max(r.y, double(y)), 0.0, 1.0);
    return w * h;
}

template <class Body> std::vector<float> DrawOn(Context& context, Surface* target, Body&& body) {
    std::string error;
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    F::Transform identity = Translation(0, 0);
    F::Gstate state;
    state.transform = &identity;
    state.clip = F::shape_from_rect(0, 0, kSide, kSide);
    state.flags = 1;
    state.parent = frame->set_gstate(&state);
    frame->PushSurface(target, false, 0);
    frame->ArrayStartChecked();
    F::DrawState& d = frame->State();
    d.uber_fixed = true;
    body(*frame);
    d.uber_fixed = false;
    d.vertex_shader = d.byte_12 = 0;
    frame->PopSurface();
    frame->set_gstate(state.parent);
    REQUIRE_MESSAGE(context.EndFrame(FrameEnd::Wait, &error), error);
    REQUIRE_MESSAGE(context.Failure().empty(), context.Failure());
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context.ReadBack(target, 0, {0, 0, kSide, kSide}, rgba, &error), error);
    return rgba;
}

Ref::Rgba Got(const std::vector<float>& gpu, int x, int y) {
    const float* p = gpu.data() + (static_cast<std::size_t>(y) * kSide + x) * 4;
    return {p[0], p[1], p[2], p[3]};
}

template <class Want> int WorstLevel(const std::vector<float>& gpu, Want&& want, int& wx, int& wy) {
    int worst = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const Ref::Rgba e = want(x, y), g = Got(gpu, x, y);
            for (int k = 0; k < 4; ++k) {
                const int a = static_cast<int>(std::lround(std::clamp(e[k], 0.0f, 1.0f) * 255.0f));
                const int b = static_cast<int>(std::lround(g[k] * 255.0f));
                if (std::abs(a - b) > worst) worst = std::abs(a - b), wx = x, wy = y;
            }
        }
    return worst;
}

// S + D (1 - Sa) with S the colour times the covered fraction (blend 3 over an opaque colour).
Ref::Rgba Over(const Ref::Rgba& c, double k, const Ref::Rgba& d) {
    Ref::Rgba out;
    for (int i = 0; i < 4; ++i) {
        const float s = Ref::FromHalf(Ref::ToHalf(Ref::FromHalf(Ref::ToHalf(c[i])) * static_cast<float>(k)));
        const float sa = Ref::FromHalf(Ref::ToHalf(static_cast<float>(k)));
        out[i] = s + d[i] * (1.0f - sa);
    }
    return out;
}

// fill_rect under blend 3 with `rgba` as 0xRRGGBBAA, not premultiplied.
void Fill(Frame& f, const F::RectState& state, std::uint32_t rgba) {
    F::DrawState& d = f.State();
    const auto word = d.vertex_word;
    const auto blend = d.blend, flags = d.blend_flags;
    d.vertex_word = 0, d.blend = 3, d.blend_flags |= 1u;
    for (int i = 0; i < 4; ++i) d.vertex_word |= std::uint64_t {Ref::ToHalf(static_cast<float>((rgba >> (24 - 8 * i)) & 0xFF) / 255.0f)} << (16 * i);
    FillRect(f, state);
    d.vertex_word = word, d.blend = blend, d.blend_flags = flags;
}

} // namespace

TEST_CASE("Render::Emitters: fill_rect at a fractional rectangle covers each pixel by its area") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(3, 1);
    Surface* target = Holding(*context, dest);
    const F::Rect rect {10.25, 12.5, 20.5, 15.75};
    const F::Transform at = Translation(0, 0);
    F::RectState state;
    state.rect = &rect;
    state.transform = &at;
    state.bits = RectFilterBits(rect, at, TransformFilterBits(at, 1, 1), 1, 1);
    state.edge_mask = 15;
    CHECK(state.bits == 9);
    const std::vector<float> gpuPixels = DrawOn(*context, target, [&](Frame& f) { Fill(f, state, 0x3366CCFFu); });
    const Ref::Rgba c {0x33 / 255.0f, 0x66 / 255.0f, 0xCC / 255.0f, 1.0f};
    int wx = 0, wy = 0;
    const int worst = WorstLevel(gpuPixels, [&](int x, int y) { return Over(c, Area(rect, x, y), Texel(dest, x, y)); }, wx, wy);
    INFO("worst at (" << wx << ", " << wy << ")");
    CHECK(worst <= 1);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Emitters: fill_rect with no edge mask snaps to whole pixels") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(5, 9);
    Surface* target = Holding(*context, dest);
    const F::Rect rect {8, 8, 30, 20};
    const F::Transform at = Translation(0, 0);
    F::RectState state;
    state.rect = &rect;
    state.transform = &at;
    const std::vector<float> gpuPixels = DrawOn(*context, target, [&](Frame& f) { Fill(f, state, 0x80FF40FFu); });
    const Ref::Rgba c {0x80 / 255.0f, 1.0f, 0x40 / 255.0f, 1.0f};
    int wx = 0, wy = 0;
    const int worst = WorstLevel(gpuPixels, [&](int x, int y) { return Over(c, Area(rect, x, y), Texel(dest, x, y)); }, wx, wy);
    INFO("worst at (" << wx << ", " << wy << ")");
    CHECK(worst <= 1);
}

TEST_CASE("Render::Emitters: fill_rect under a rotation covers its inside and leaves its outside") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(3, 1);
    Surface* target = Holding(*context, dest);
    const double c = std::cos(std::numbers::pi / 6), s = std::sin(std::numbers::pi / 6);
    const F::Rect rect {-15, -10, 30, 20};
    const F::Transform turn = Matrix(c, s, -s, c, 32, 32);
    F::RectState state;
    state.rect = &rect;
    state.transform = &turn;
    state.bits = RectFilterBits(rect, turn, TransformFilterBits(turn, 1, 1), 1, 1);
    state.edge_mask = 15;
    const std::vector<float> gpuPixels = DrawOn(*context, target, [&](Frame& f) { Fill(f, state, 0x3366CCFFu); });
    const Ref::Rgba colour {0x33 / 255.0f, 0x66 / 255.0f, 0xCC / 255.0f, 1.0f};
    int inside = 0, outside = 0, between = 0, wrong = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            // The pixel centre in the rectangle's own space: the distance past its nearest edge.
            const double px = x + 0.5 - 32, py = y + 0.5 - 32;
            const double u = c * px + s * py, v = -s * px + c * py;
            const double past = std::max(std::fabs(u) - 15, std::fabs(v) - 10);
            const Ref::Rgba g = Got(gpuPixels, x, y);
            const Ref::Rgba want = past < -1.5 ? Over(colour, 1, {}) : Texel(dest, x, y);
            if (std::fabs(past) <= 1.5) {
                ++between;
                continue;
            }
            (past < 0 ? inside : outside)++;
            for (int k = 0; k < 3; ++k)
                if (std::abs(std::lround(g[k] * 255) - std::lround(want[k] * 255)) > 1) ++wrong;
        }
    CHECK(inside > 300);
    CHECK(outside > 2000);
    CHECK(between > 0);
    CHECK(wrong == 0);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Emitters: fill_rect_tex's paths") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(3, 1);
    SUBCASE("whole pixels, no edge mask: one quad of the texels") {
        const std::vector<std::uint8_t> pattern = Pattern(7, 13);
        Surface* source = Holding(*context, pattern);
        Surface* target = Holding(*context, dest);
        const F::Rect rect {8, 8, 32, 32};
        const F::Transform at = Translation(0, 0);
        F::RectState state;
        state.rect = &rect;
        state.transform = &at;
        const float q[4] = {0, 0, 32, 32};
        const std::vector<float> gpuPixels = DrawOn(*context, target, [&](Frame& f) {
            f.bind_surface(source, 0, 0, F::TextureFilter {0}, 0.0f);
            F::DrawState& d = f.State();
            d.vertex_word = Word({1, 1, 1, 1});
            d.blend = 3;
            d.blend_flags = 1;
            FillRectTex(f, state, q);
            f.unbind_surface(source, 0);
        });
        int wx = 0, wy = 0;
        const int worst = WorstLevel(gpuPixels, [&](int x, int y) {
            const bool in = x >= 8 && x < 40 && y >= 8 && y < 40;
            return in ? Texel(pattern, x - 8, y - 8) : Texel(dest, x, y);
        }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
    SUBCASE("a fractional translation with antialiased edges: the covered fraction as alpha") {
        const std::vector<std::uint8_t> flat = Uniform(0x20, 0xA0, 0x60);
        Surface* source = Holding(*context, flat);
        Surface* target = Holding(*context, dest);
        const F::Rect rect {4.75, 6.25, 25.5, 17.5};
        const F::Transform at = Translation(3, 2);
        F::RectState state;
        state.rect = &rect;
        state.transform = &at;
        state.bits = RectFilterBits(rect, at, TransformFilterBits(at, 1, 1), 1, 1);
        state.edge_mask = 15;
        const float q[4] = {0, 0, 25.5f, 17.5f};
        const std::vector<float> gpuPixels = DrawOn(*context, target, [&](Frame& f) {
            f.bind_surface(source, 0, 1, F::TextureFilter {1}, 0.0f);
            F::DrawState& d = f.State();
            d.vertex_word = Word({1, 1, 1, 1});
            d.blend = 3;
            d.blend_flags = 1;
            FillRectTex(f, state, q);
            f.unbind_surface(source, 0);
        });
        const F::Rect moved {7.75, 8.25, 25.5, 17.5};
        int wx = 0, wy = 0;
        const int worst = WorstLevel(gpuPixels, [&](int x, int y) {
            return Over(Texel(flat, 0, 0), Area(moved, x, y), Texel(dest, x, y));
        }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
    SUBCASE("a scale with antialiased edges: the nine-part form with the square coverage on unit 1") {
        const std::vector<std::uint8_t> flat = Uniform(0x20, 0xA0, 0x60);
        Surface* source = Holding(*context, flat);
        Surface* target = Holding(*context, dest);
        const F::Rect rect {5.25, 6.5, 10, 8};
        const F::Transform twice = Matrix(2, 0, 0, 2, 0, 0);
        F::RectState state;
        state.rect = &rect;
        state.transform = &twice;
        state.bits = 9;
        state.edge_mask = 15;
        const float q[4] = {0, 0, 10, 8};
        const std::vector<float> gpuPixels = DrawOn(*context, target, [&](Frame& f) {
            f.bind_surface(source, 0, 1, F::TextureFilter {1}, 0.0f);
            F::DrawState& d = f.State();
            d.vertex_word = Word({1, 1, 1, 1});
            d.blend = 3;
            d.blend_flags = 1;
            FillRectTex(f, state, q);
            f.unbind_surface(source, 0);
            CHECK(d.fragment_shader == 0);
        });
        // Target rectangle (10.5, 13) to (30.5, 29): the inside two pixels in is the texture, the outside the target.
        int wrong = 0, edge = 0;
        for (int y = 0; y < kSide; ++y)
            for (int x = 0; x < kSide; ++x) {
                const double cx = x + 0.5, cy = y + 0.5;
                const double past = std::max({10.5 - cx, cx - 30.5, 13 - cy, cy - 29});
                const Ref::Rgba g = Got(gpuPixels, x, y);
                if (past > 0.5 || past < -2.5) {
                    const Ref::Rgba want = past > 0 ? Texel(dest, x, y) : Texel(flat, 0, 0);
                    for (int k = 0; k < 3; ++k)
                        if (std::abs(std::lround(g[k] * 255) - std::lround(want[k] * 255)) > 1) ++wrong;
                } else if (past >= -1 && past <= 0) {
                    // A pixel at an edge: neither the texture nor the target.
                    const Ref::Rgba t = Texel(flat, 0, 0), d = Texel(dest, x, y);
                    if (std::lround(g[1] * 255) != std::lround(t[1] * 255) && std::lround(g[1] * 255) != std::lround(d[1] * 255)) ++edge;
                }
            }
        CHECK(wrong == 0);
        CHECK(edge > 20);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}
