#pragma once

// The harness of the primitive tests: a context, a surface holding a pattern, a draw under a gstate with its read-back, and
// the CPU planes the coverage functions are evaluated over.

#include <doctest/doctest.h>

#include "Reference/RefUber.h"

#include "Material/Filter/SdfBounds.h"
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include "Render/Primitives.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "Unverified.h"

namespace Harness {

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;
namespace Ref = Glassier::Reference;

inline constexpr int kSide = 64;
inline constexpr std::uint32_t kKept = kExactSize | kPersistent | 0xF;

inline F::Transform Identity() {
    F::Transform t;
    t.m[0] = t.m[5] = t.m[10] = t.m[15] = 1.0;
    return t;
}

inline std::unique_ptr<Context> MakeContext(std::shared_ptr<Platform::GpuDevice>& gpu) {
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

inline Surface* Holding(Context& context, const std::vector<std::uint8_t>& bytes) {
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

inline std::vector<std::uint8_t> Pattern(int side, unsigned a, unsigned b) {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(side) * side * 4);
    for (std::size_t k = 0; k < bytes.size(); ++k) bytes[k] = static_cast<std::uint8_t>((k * a + b) % 256);
    for (std::size_t k = 3; k < bytes.size(); k += 4) bytes[k] = 255;
    return bytes;
}

inline Ref::Rgba Texel(const std::vector<std::uint8_t>& bytes, int side, int x, int y) {
    const std::uint8_t* p = bytes.data() + (static_cast<std::size_t>(y) * side + x) * 4;
    return {p[2] / 255.0f, p[1] / 255.0f, p[0] / 255.0f, p[3] / 255.0f};
}

template <class Body> std::vector<float> DrawOn(Context& context, Surface* target, Body&& body) {
    std::string error;
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    F::Transform identity = Identity();
    F::Gstate state;
    state.transform = &identity;
    state.clip = F::shape_from_rect(0, 0, kSide, kSide);
    state.flags = 3;   // blend 3, source over
    state.parent = frame->set_gstate(&state);
    frame->PushSurface(target, false, 0);
    frame->ArrayStartChecked();
    F::DrawState& d = frame->State();
    d.uber_fixed = true;
    body(*frame);
    d.uber_fixed = false;
    frame->PopSurface();
    frame->set_gstate(state.parent);
    REQUIRE_MESSAGE(context.EndFrame(FrameEnd::Wait, &error), error);
    REQUIRE_MESSAGE(context.Failure().empty(), context.Failure());
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context.ReadBack(target, 0, {0, 0, kSide, kSide}, rgba, &error), error);
    return rgba;
}

inline Ref::Rgba Got(const std::vector<float>& gpu, int x, int y) {
    const float* p = gpu.data() + (static_cast<std::size_t>(y) * kSide + x) * 4;
    return {p[0], p[1], p[2], p[3]};
}

// A grid of cells: the lines in x and y and the coverage coordinate at each, linear across each cell.
struct Grid {
    std::vector<double> xs, ys;
    std::vector<float> s, t;
};

// The cell holding a pixel centre, or -1 outside (a centre on a left or top line belongs to the cell on its right).
inline int CellOf(const std::vector<double>& lines, double p) {
    for (std::size_t i = 0; i + 1 < lines.size(); ++i)
        if (p >= lines[i] && p < lines[i + 1]) return static_cast<int>(i);
    return -1;
}

// The coordinate of the cell holding (x, y)'s centre, extended over the whole plane: what a 2 x 2 quad's helper lanes
// interpolate.
inline Ref::Texcoord PlaneOf(const Grid& g, int x, int y) {
    const int cx = CellOf(g.xs, x + 0.5), cy = CellOf(g.ys, y + 0.5);
    return [=, &g](int i, int j) {
        const auto lerp = [](const std::vector<double>& lines, const std::vector<float>& v, int c, double p) {
            const double span = lines[c + 1] - lines[c];
            const double f = span == 0.0 ? 0.0 : (p - lines[c]) / span;
            return static_cast<float>(v[c] + (v[c + 1] - v[c]) * f);
        };
        return std::array<float, 2> {lerp(g.xs, g.s, cx, i + 0.5), lerp(g.ys, g.t, cy, j + 0.5)};
    };
}

// The nine-part grid fill_round_rect gives: lines at the reach in from each side, -1 0 0 1, crossed lines met in the
// middle (clamp_nine_part_rect).
inline Grid NinePart(const F::Rect& r, double rx, double ry) {
    Grid g {{r.x, r.x + rx, r.w + r.x - rx, r.w + r.x}, {r.y, r.y + ry, r.h + r.y - ry, r.h + r.y}, {-1, 0, 0, 1}, {-1, 0, 0, 1}};
    const auto clamp = [](std::vector<double>& p, std::vector<float>& v) {
        if (!(p[1] > p[2])) return;
        const double m = static_cast<float>((p[1] + p[2]) * 0.5);
        const auto f = static_cast<float>((m - p[0]) / (p[1] - p[0]));
        p[1] = p[2] = m;
        v[1] = std::fma(v[1] - v[0], f, v[0]);
        v[2] = std::fma(v[2] - v[3], f, v[3]);
    };
    clamp(g.xs, g.s);
    clamp(g.ys, g.t);
    return g;
}

inline float CoverageAt(const Grid& g, std::uint8_t function, std::array<float, 2> p, int x, int y) {
    if (CellOf(g.xs, x + 0.5) < 0 || CellOf(g.ys, y + 0.5) < 0) return -1.0f;
    return Ref::Coverage(function, PlaneOf(g, x, y), p, x, y);
}

// S + D (1 - Sa), S the colour (in halves) times the coverage.
inline Ref::Rgba Over(const Ref::Rgba& c, float k, const Ref::Rgba& d) {
    Ref::Rgba out;
    float h[4];
    for (int i = 0; i < 4; ++i) h[i] = Ref::FromHalf(Ref::ToHalf(c[i]));
    for (int i = 0; i < 4; ++i) out[i] = h[i] * k + d[i] * (1.0f - h[3] * k);
    return out;
}

inline int Worst(const std::vector<float>& gpu, const auto& want, int& wx, int& wy) {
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

inline float HalfShorterSide() {
    return std::bit_cast<float>(0x7FE00000u);
}

} // namespace Harness
