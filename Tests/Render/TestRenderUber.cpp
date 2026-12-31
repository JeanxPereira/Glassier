#include <doctest/doctest.h>

#include "../Reference/RefUber.h"

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;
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

// A BGRA8 surface of kSide x kSide holding `bytes` (BGRA order).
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
    return bytes;
}

// The pattern's pixel (x, y) as RGBA floats.
Ref::Rgba Texel(const std::vector<std::uint8_t>& bytes, int x, int y) {
    const std::uint8_t* p = bytes.data() + (static_cast<std::size_t>(y) * kSide + x) * 4;
    return {p[2] / 255.0f, p[1] / 255.0f, p[0] / 255.0f, p[3] / 255.0f};
}

void PutColor(Material::Filter::Vertex& v, const Ref::Rgba& c) {
    const std::uint16_t halves[4] = {Ref::ToHalf(c[0]), Ref::ToHalf(c[1]), Ref::ToHalf(c[2]), Ref::ToHalf(c[3])};
    std::memcpy(v.tail, halves, sizeof halves);
}

struct Draw {
    std::uint8_t textureFunction = 1, blend = 1;
    std::uint8_t image0 = 0, image1 = 0;   // 0: a surface bound; 9..13 a coverage function
    Surface* source0 = nullptr;
    Surface* source1 = nullptr;
    float parameters[2] = {0.3f, 0.7f};
    unsigned curve = 1;
    Ref::Rgba color {1, 1, 1, 1};
};

// One quad over the whole target: a coverage unit's texcoord runs -1..+1 across it, a surface unit's over its texels.
void Record(Frame& frame, const Draw& d) {
    Material::Filter::DrawState& state = frame.State();
    state.uber_fixed = true;
    state.fragment_shader = d.textureFunction;
    state.blend = d.blend;
    state.blend_flags = 1;
    float range[2];
    for (unsigned unit = 0; unit < 2; ++unit) {
        const std::uint8_t f = unit == 0 ? d.image0 : d.image1;
        Surface* s = unit == 0 ? d.source0 : d.source1;
        if (f == 0 && s != nullptr) frame.bind_surface(s, static_cast<int>(unit), 1, Material::Filter::TextureFilter {1}, 0.0f);
        if (f == 9) frame.BindSquare(unit, range);
        if (f == 10) frame.BindCircle(unit, 1, range);
        if (f >= 11) frame.BindSupercircle(unit, 1, range, f - 10u, d.parameters);
    }
    frame.ArrayStartChecked();
    frame.array_rect(0, 0, kSide, kSide);
    Material::Filter::Vertex* v = frame.array.vertices + frame.array.vertex_count - 4;
    const float xs[4] = {0, kSide, kSide, 0}, ys[4] = {0, 0, kSide, kSide};
    for (int k = 0; k < 4; ++k) {
        const bool right = xs[k] > 0, bottom = ys[k] > 0;
        v[k].s0 = d.image0 != 0 ? (right ? 1.0f : -1.0f) : xs[k];
        v[k].t0 = d.image0 != 0 ? (bottom ? 1.0f : -1.0f) : ys[k];
        v[k].s1 = d.image1 != 0 ? (right ? 1.0f : -1.0f) : xs[k];
        v[k].t1 = d.image1 != 0 ? (bottom ? 1.0f : -1.0f) : ys[k];
        PutColor(v[k], d.color);
    }
    frame.array_flush();
    if (d.source0 != nullptr) frame.unbind_surface(d.source0, 0);
    if (d.source1 != nullptr) frame.unbind_surface(d.source1, 1);
    state.uber_fixed = false;
    state.vertex_shader = state.byte_12 = 0;
}

// The target after `d` drawn over `before` (or over an undefined target when `before` is empty, for a draw that writes
// every pixel without reading it).
std::vector<float> DrawOn(Context& context, Surface* target, const Draw& d) {
    std::string error;
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    frame->PushSurface(target, false, 0);
    Record(*frame, d);
    frame->PopSurface();
    REQUIRE_MESSAGE(context.EndFrame(FrameEnd::Wait, &error), error);
    REQUIRE_MESSAGE(context.Failure().empty(), context.Failure());
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context.ReadBack(target, 0, {0, 0, kSide, kSide}, rgba, &error), error);
    return rgba;
}

float Coordinate(int p) { return -1.0f + 2.0f * (static_cast<float>(p) + 0.5f) / kSide; }

// The reference of `d` at (x, y), the images being the sampled patterns `p0`, `p1` or coverage, over the destination `dest`.
Ref::Rgba Expected(const Draw& d, const std::vector<std::uint8_t>* p0, const std::vector<std::uint8_t>* p1,
                   const std::vector<std::uint8_t>* dest, int x, int y) {
    const Ref::Texcoord t = [](int i, int j) { return std::array<float, 2> {Coordinate(i), Coordinate(j)}; };
    const auto image = [&](std::uint8_t f, const std::vector<std::uint8_t>* p) -> Ref::Rgba {
        if (f == 0) return p != nullptr ? Texel(*p, x, y) : Ref::Rgba {};
        const float c = Ref::Coverage(f, t, {d.parameters[0], d.parameters[1]}, x, y);
        return {c, c, c, c};
    };
    const Ref::Rgba i0 = image(d.image0, p0);
    const Ref::Rgba i1 = d.textureFunction == 1 || d.textureFunction == 3 ? Ref::Rgba {} : image(d.image1, p1);
    const Ref::Rgba D = dest != nullptr ? Texel(*dest, x, y) : Ref::Rgba {};
    // Halves: the vertex colour as the vertex carries it.
    Ref::Rgba c;
    for (int k = 0; k < 4; ++k) c[k] = Ref::FromHalf(Ref::ToHalf(d.color[k]));
    return Ref::Blend(d.blend == 3 ? 3 : d.blend, Ref::TextureFunction(d.textureFunction, i0, i1, c, D), D);
}

// Every channel of every pixel within one 8-bit level of the reference (the GPU computes in half and stores in 8 bits).
void CheckWithinOneLevel(const std::vector<float>& gpu, const Draw& d, const std::vector<std::uint8_t>* p0,
                         const std::vector<std::uint8_t>* p1, const std::vector<std::uint8_t>* dest) {
    int worst = 0, wx = 0, wy = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const Ref::Rgba e = Expected(d, p0, p1, dest, x, y);
            for (int k = 0; k < 4; ++k) {
                const int want = static_cast<int>(std::lround(std::clamp(e[k], 0.0f, 1.0f) * 255.0f));
                const int got = static_cast<int>(std::lround(gpu[(static_cast<std::size_t>(y) * kSide + x) * 4 + k] * 255.0f));
                if (std::abs(want - got) > worst) worst = std::abs(want - got), wx = x, wy = y;
            }
        }
    INFO("worst at (" << wx << ", " << wy << ")");
    CHECK(worst <= 1);
}

} // namespace

TEST_CASE("Render::Uber: the coverage functions 9..13 through texture function 1") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Surface* target = Holding(*context, Pattern(3, 1));
    for (std::uint8_t f : {9, 10, 11, 12, 13}) {
        CAPTURE(int {f});
        Draw d;
        d.image0 = f;
        CheckWithinOneLevel(DrawOn(*context, target, d), d, nullptr, nullptr, nullptr);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Uber: texture functions 3, 5, 6, 7, 10 over a surface and a coverage") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> pattern = Pattern(7, 13);
    Surface* source = Holding(*context, pattern);
    Surface* target = Holding(*context, Pattern(3, 1));
    {
        Draw d;
        d.textureFunction = 3;
        d.image0 = 10;
        d.color = {0.4f, 0.2f, 0.6f, 0.8f};
        CheckWithinOneLevel(DrawOn(*context, target, d), d, nullptr, nullptr, nullptr);
    }
    for (std::uint8_t tf : {5, 6, 7, 10}) {
        CAPTURE(int {tf});
        Draw d;
        d.textureFunction = tf;
        d.source0 = source;
        d.image1 = 10;
        d.color = {0.4f, 0.2f, 0.6f, 0.8f};
        CheckWithinOneLevel(DrawOn(*context, target, d), d, &pattern, nullptr, nullptr);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Uber: texture function 15 reads the destination") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> saved = Pattern(7, 13), before = Pattern(5, 40);
    Surface* corners = Holding(*context, saved);
    Surface* target = Holding(*context, before);
    Draw d;
    d.textureFunction = 15;
    d.blend = 63;
    d.image0 = 11;
    d.source1 = corners;
    CheckWithinOneLevel(DrawOn(*context, target, d), d, nullptr, &saved, &before);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Uber: blend 3 lifted to the pipeline, blend 28 kept in the fragment") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    for (std::uint8_t blend : {3, 28}) {
        CAPTURE(int {blend});
        const std::vector<std::uint8_t> before = Pattern(5, 40);
        Surface* target = Holding(*context, before);
        Draw d;
        d.textureFunction = 3;
        d.blend = blend;
        d.image0 = 10;
        d.color = {0.4f, 0.2f, 0.6f, 0.8f};
        CheckWithinOneLevel(DrawOn(*context, target, d), d, nullptr, nullptr, &before);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Uber: a texture function not read is refused") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Surface* target = Holding(*context, Pattern(3, 1));
    Draw d;
    d.textureFunction = 2;
    d.image0 = 10;
    std::string error;
    Frame* frame = context->BeginFrame(&error);
    REQUIRE(frame != nullptr);
    frame->PushSurface(target, false, 0);
    CHECK_THROWS_WITH_AS(Record(*frame, d), doctest::Contains("R1"), std::logic_error);
    frame->PopSurface();
    context->EndFrame(FrameEnd::Wait, &error);
}
