// The glass material on Render::Context (Platform/GlassDraw): its requests and filter keys, then the blur
// pyramid and the regular light capsule drawn offscreen over a 256 x 128 synthetic backdrop.
//
// Every draw is checked against Apple's own kernel run on the CPU with the draw's own arguments. With
// GLASSIER_GLASS_DRAW_CASES set to a folder the test writes each draw there (the kernel, its encoded buffers, the per-pixel
// inputs the vertex kernel interpolates, and which earlier draw or the backdrop each texture is); Glassier-Evidence's
// Tools/Glass/KernelCases.py --glass-draw <folder> runs them through `re kernels run`, chaining the pyramid's levels from
// Apple's own results, and writes GlassierReferences/QuartzCore/GlassDraw/<configuration>/. Without those files, or when they
// were made from other arguments, the comparison prints NOT VERIFIED and is skipped. A pyramid's base level drawn by the
// uber copy (program 1) is not run by the oracle: its function constants are not the oracle's; the chain takes the GPU's level
// (checked texel for texel against the backdrop it copies) as an image of draws.txt.
//
// Set GLASSIER_GLASS_DRAW_OUT to a folder to have the glass result written there as PNGs.
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Material/BlurPyramid.h>
#include "Material/Filter/GlassFilters.h"
#include <Glassier/Material/KeyValueArray.h>
#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Material/GlassRecipe.h>
#include "../ReferenceGpu.h"
#include "../Reference/GlassDrivers.h"
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Platform/ImageIo.h>

#include <GlassierKernels.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Platform;
namespace F = Glassier::Material::Filter;
namespace R = Glassier::Material::Recipe;
namespace fs = std::filesystem;

namespace {

template <class T>
T At(std::span<const std::uint8_t> bytes, std::size_t offset) {
    T value {};
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

// The backdrop: every channel an 8-bit unorm value (k / 255), what the window's BGRA8Unorm capture holds, so the CPU
// reference and the GPU start from the same texels.
std::vector<float> Backdrop(int width, int height) {
    std::vector<float> rgba(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            float* p = rgba.data() + 4 * (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x));
            p[0] = static_cast<float>(x % 256) / 255.0f;
            p[1] = static_cast<float>((2 * y) % 256) / 255.0f;
            p[2] = (((x >> 3) + (y >> 3)) & 1) != 0 ? 191.0f / 255.0f : 64.0f / 255.0f;
            p[3] = 1.0f;
        }
    return rgba;
}

// The render keys of the recipe's inputs, as the draw makes them.
F::KeyValueArray KeysOf(const std::vector<R::FilterInput>& inputs) {
    return GlassFilterKeys(inputs);
}

fs::path AppleFolder(const std::string& name) {
    return AppleResource(std::filesystem::path("QuartzCore/GlassDraw") / name);
}

void WriteBytes(const fs::path& path, const void* bytes, std::size_t size) {
    std::ofstream(path, std::ios::binary).write(static_cast<const char*>(bytes), static_cast<std::streamsize>(size));
}

std::uint64_t Fnv(std::uint64_t hash, const void* bytes, std::size_t size) {
    const auto* p = static_cast<const std::uint8_t*>(bytes);
    for (std::size_t i = 0; i < size; ++i) hash = (hash ^ p[i]) * 0x100000001B3ull;
    return hash;
}

// What a draw's fragments read per pixel, on the grid of the level it drew: the vertex kernel's outputs at each pixel
// centre (they are affine over the draw: one transform, one grid), and which pixels its triangles cover for sure (the
// pixel centre and four points 0.01 around it inside the triangles, so a pixel on the draw's outline is not judged).
struct DrawPixels {
    int x0 = 0, y0 = 0, width = 0, height = 0, inputs = 0;   // the grid: the level's pixels x0.., y0..
    std::vector<float> values;                               // `inputs` float2 per pixel
    std::vector<std::uint8_t> covered, certain;
    bool affine = true;
};

DrawPixels PixelsOf(const GlassDrawRecord& d) {
    DrawPixels out;
    const bool field = d.textureFunction >= 0x4E;
    out.inputs = field ? 2 : 1;
    const double sx = static_cast<double>(d.levelWidth) / d.surfaceWidth;
    const double sy = static_cast<double>(d.levelHeight) / d.surfaceHeight;
    const auto px = [&](const F::Vertex& v) {
        return std::pair {(static_cast<double>(v.x) - d.surfaceX) * sx, (static_cast<double>(v.y) - d.surfaceY) * sy};
    };
    const auto attributes = [&](const F::Vertex& v) {
        if (field) return std::array<double, 4> {v.s0, v.t0, v.s1, v.t1};
        return std::array<double, 4> {static_cast<double>(d.textureMatrix[0] * v.s0 + d.textureMatrix[2]),
                                      static_cast<double>(d.textureMatrix[1] * v.t0 + d.textureMatrix[3]), 0.0, 0.0};
    };
    // The affine map, from the triangle of largest area.
    std::size_t best = 0;
    double bestArea = 0.0;
    for (std::size_t i = 0; i + 2 < d.indices.size(); i += 3) {
        const auto [ax, ay] = px(d.vertices[d.indices[i]]);
        const auto [bx, by] = px(d.vertices[d.indices[i + 1]]);
        const auto [cx, cy] = px(d.vertices[d.indices[i + 2]]);
        const double area = std::abs((bx - ax) * (cy - ay) - (cx - ax) * (by - ay));
        if (area > bestArea) bestArea = area, best = i;
    }
    const F::Vertex& a = d.vertices[d.indices[best]];
    const F::Vertex& b = d.vertices[d.indices[best + 1]];
    const F::Vertex& c = d.vertices[d.indices[best + 2]];
    const auto [ax, ay] = px(a);
    const auto [bx, by] = px(b);
    const auto [cx, cy] = px(c);
    const double det = (bx - ax) * (cy - ay) - (cx - ax) * (by - ay);
    const std::array<double, 4> fa = attributes(a), fb = attributes(b), fc = attributes(c);
    std::array<double, 4> gx {}, gy {};
    for (std::size_t k = 0; k < 4; ++k) {
        gx[k] = ((fb[k] - fa[k]) * (cy - ay) - (fc[k] - fa[k]) * (by - ay)) / det;
        gy[k] = ((fc[k] - fa[k]) * (bx - ax) - (fb[k] - fa[k]) * (cx - ax)) / det;
    }
    const auto eval = [&](double x, double y, std::size_t k) { return fa[k] + gx[k] * (x - ax) + gy[k] * (y - ay); };
    for (const F::Vertex& v : d.vertices) {
        const auto [x, y] = px(v);
        const std::array<double, 4> f = attributes(v);
        for (std::size_t k = 0; k < 4; ++k)
            if (std::abs(eval(x, y, k) - f[k]) > 1e-3 * std::max(1.0, std::abs(f[k]))) out.affine = false;
    }
    const auto inside = [&](double x, double y) {
        for (std::size_t i = 0; i + 2 < d.indices.size(); i += 3) {
            const auto [x0, y0] = px(d.vertices[d.indices[i]]);
            const auto [x1, y1] = px(d.vertices[d.indices[i + 1]]);
            const auto [x2, y2] = px(d.vertices[d.indices[i + 2]]);
            const double e0 = (x1 - x0) * (y - y0) - (y1 - y0) * (x - x0);
            const double e1 = (x2 - x1) * (y - y1) - (y2 - y1) * (x - x1);
            const double e2 = (x0 - x2) * (y - y2) - (y0 - y2) * (x - x2);
            if ((e0 >= 0 && e1 >= 0 && e2 >= 0) || (e0 <= 0 && e1 <= 0 && e2 <= 0)) return true;
        }
        return false;
    };
    // The grid: the pixels of the level the vertices reach.
    double minX = 1e30, minY = 1e30, maxX = -1e30, maxY = -1e30;
    for (const std::uint16_t index : d.indices) {
        const auto [x, y] = px(d.vertices[index]);
        minX = std::min(minX, x), minY = std::min(minY, y), maxX = std::max(maxX, x), maxY = std::max(maxY, y);
    }
    // The oracle runs even grids and takes its derivatives over 2 x 2 quads, as a GPU does over the quads of even pixel
    // coordinates: the grid starts and ends on even pixels.
    const int levelW = static_cast<int>(d.levelWidth), levelH = static_cast<int>(d.levelHeight);
    out.x0 = std::clamp(static_cast<int>(std::floor(minX)), 0, levelW) & ~1;
    out.y0 = std::clamp(static_cast<int>(std::floor(minY)), 0, levelH) & ~1;
    out.width = std::min((std::clamp(static_cast<int>(std::ceil(maxX)), out.x0, levelW) + 1) & ~1, levelW) - out.x0;
    out.height = std::min((std::clamp(static_cast<int>(std::ceil(maxY)), out.y0, levelH) + 1) & ~1, levelH) - out.y0;
    const std::size_t count = static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height);
    const std::size_t stride = 2 * static_cast<std::size_t>(out.inputs);
    out.values.resize(count * stride);
    out.covered.resize(count);
    out.certain.resize(count);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(out.width) + static_cast<std::size_t>(x);
            const double px0 = out.x0 + x + 0.5, py0 = out.y0 + y + 0.5;
            for (std::size_t k = 0; k < stride; ++k) out.values[i * stride + k] = static_cast<float>(eval(px0, py0, k));
            out.covered[i] = inside(px0, py0);
            out.certain[i] = out.covered[i] && inside(px0 - 0.01, py0) && inside(px0 + 0.01, py0) && inside(px0, py0 - 0.01) &&
                             inside(px0, py0 + 0.01);
        }
    return out;
}

// The oracle's kernel name for a texture function.
std::string KernelOf(std::uint8_t function) {
    static const char* const variants[8] = {"minimal", "e", "r", "re", "c", "ce", "cr", "all"};
    if (function == 39) return "variable_blur_downsample_frag_lph";
    if (function == 40) return "variable_blur_clamp_downsample_frag_lph";
    if (function >= 0x4E && function < 0x56) return std::string("glass_background_sdf_") + variants[function - 0x4E] + "_lph";
    if (function == 0x57) return "glass_foreground_sdf_lph";
    return {};
}

// A draw for KernelCases.py --glass-draw: its manifest and files in <folder>/<name>/.
void WriteDraw(const fs::path& folder, const std::string& name, const GlassDrawRecord& d, const DrawPixels& pixels,
               const std::vector<std::string>& textureSources) {
    const fs::path at = folder / name;
    fs::create_directories(at);
    const bool field = d.textureFunction >= 0x4E;
    WriteBytes(at / "inputs.bin", pixels.values.data(), pixels.values.size() * 4);
    WriteBytes(at / "u.bin", d.uniforms.data(), d.uniforms.size());
    WriteBytes(at / "edr_scale.bin", &d.edrScale, 2);
    std::ofstream manifest(at / "draw.txt");
    manifest << "kernel " << KernelOf(d.textureFunction) << "\n";
    manifest << "grid " << pixels.width << " " << pixels.height << "\n";
    manifest << "origin " << pixels.x0 << " " << pixels.y0 << "\n";
    manifest << "inputs inputs.bin\n";
    manifest << "buffer u u.bin\n";
    manifest << "buffer edr_scale edr_scale.bin\n";
    if (field) {
        WriteBytes(at / "u_ext.bin", d.data.data(), d.data.size());
        manifest << "buffer u_ext u_ext.bin\n";
    }
    manifest << "texture " << (field ? "source_texture" : "texture0");
    for (const std::string& source : textureSources) manifest << " " << source;
    manifest << "\n";
}

// Apple's result for a draw against the GPU's, over the pixels the draw owns: every channel within 1.5e-2 of Apple's
// (scaled by the larger of 1 and Apple's magnitude) and a signed mean within 5e-5, the limits TestKernelParity holds the
// kernels to. A pixel Apple discards is transparent black in the target, which the draw cleared.
void Compare(const std::string& what, const std::vector<float>& apple, const std::vector<float>& gpu, int gpuWidth,
             const DrawPixels& pixels, const std::vector<std::uint8_t>& owned) {
    REQUIRE(apple.size() == owned.size() * 4);
    double worst = 0.0, sum = 0.0;
    std::size_t count = 0;
    for (std::size_t i = 0; i < owned.size(); ++i) {
        if (!owned[i]) continue;
        const std::size_t x = i % static_cast<std::size_t>(pixels.width) + static_cast<std::size_t>(pixels.x0);
        const std::size_t y = i / static_cast<std::size_t>(pixels.width) + static_cast<std::size_t>(pixels.y0);
        const std::size_t g = y * static_cast<std::size_t>(gpuWidth) + x;
        for (std::size_t k = 0; k < 4; ++k) {
            double expected = apple[4 * i + k];
            if (std::isnan(expected)) expected = 0.0;
            const double diff = (static_cast<double>(gpu[4 * g + k]) - expected) / std::max(1.0, std::abs(expected));
            worst = std::max(worst, std::abs(diff));
            sum += diff;
            ++count;
        }
    }
    const double bias = count == 0 ? 0.0 : sum / static_cast<double>(count);
    std::cout << what << ": " << count / 4 << " pixels against Apple's kernel, worst " << worst << ", signed mean " << bias << "\n";
    INFO(what);
    CHECK(count > 0);
    CHECK(worst <= 1.5e-2);
    if (Glassier::Tests::OnReferenceGpu()) CHECK(std::abs(bias) <= 5e-5);
}

} // namespace

TEST_CASE("GlassPyramidRequestOf: prepare_blur_mipmap's arguments") {
    Glassier::Material::VariableBlurParameters p;
    p.bounds = {-64, 0, 384, 128};
    p.rect[0] = -64.0, p.rect[1] = 0.0, p.rect[2] = 384.0, p.rect[3] = 128.0;
    p.firstLevel = 2;
    p.levelCount = 5;
    const GlassPyramidRequest r = GlassPyramidRequestOf(p, 2.0f);
    CHECK(r.bounds.x == -64);
    CHECK(r.bounds.w == 384);
    CHECK(r.rect[2] == 384.0);
    CHECK(r.firstLevel == 2);
    CHECK(r.levelCount == 5);
    CHECK(r.sourceScale == 2.0f);
}

TEST_CASE("GlassFilterKeys: numbers as they are, colours premultiplied, absent colours and sublayer names left out") {
    std::vector<R::FilterInput> inputs(5);
    inputs[0] = {"inputBlurRadius", R::FilterInput::Kind::Double, {12.5, 0, 0, 0}};
    inputs[1] = {"inputShadowOffset", R::FilterInput::Kind::Size, {1.0, -2.0, 0, 0}};
    inputs[2] = {"inputTint", R::FilterInput::Kind::Color, {0.5, 0.25, 1.0, 0.5}};
    inputs[3] = {"inputNothing", R::FilterInput::Kind::NilColor, {}};
    inputs[4] = {"inputSdfLayer", R::FilterInput::Kind::SublayerIndex, {0, 0, 0, 0}};
    const F::KeyValueArray keys = GlassFilterKeys(inputs);
    CHECK(keys.get_float_key("inputBlurRadius", 0.0) == 12.5);
    const auto offset = keys.get_vec2_key("inputShadowOffset", F::Vec2<double> {0.0, 0.0});
    CHECK(offset.x == 1.0);
    CHECK(offset.y == -2.0);
    float tint[4] = {};
    REQUIRE(keys.get_float_color_key("inputTint", tint));
    CHECK(tint[0] == 0.25f);
    CHECK(tint[1] == 0.125f);
    CHECK(tint[2] == 0.5f);
    CHECK(tint[3] == 0.5f);
    CHECK(keys.get_float_key("inputNothing", -1.0) == -1.0);
    CHECK(keys.get_float_key("inputSdfLayer", -1.0) == -1.0);
}

TEST_CASE("GlassDraw: a rectangle read back, stored and copied: the rectangle alone, texel for texel") {
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    auto draw = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);
    constexpr int kW = 64, kH = 48;
    std::vector<float> bytes(std::size_t {kW} * kH * 4);
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<float>((i * 53) % 256) / 255.0f;
    GlassSurface* surface = draw->Upload(kW, kH, bytes, &error);
    REQUIRE_MESSAGE(surface != nullptr, error);
    const auto cut = [](const std::vector<float>& image, int width, const F::Bounds& r) {
        std::vector<float> out;
        for (int y = r.y; y < r.y + r.h; ++y)
            for (int x = r.x; x < r.x + r.w; ++x)
                for (int k = 0; k < 4; ++k) out.push_back(image[4 * (static_cast<std::size_t>(y) * width + x) + k]);
        return out;
    };

    // The rectangle read back is the whole level's, cut.
    const F::Bounds rect {5, 7, 20, 11};
    std::vector<float> part;
    REQUIRE_MESSAGE(draw->ReadBack(surface, 0, rect, part, &error), error);
    CHECK(part == cut(bytes, kW, rect));
    std::vector<float> none {1.0f};
    REQUIRE_MESSAGE(draw->ReadBack(surface, 0, F::Bounds {3, 3, 0, 5}, none, &error), error);
    CHECK(none.empty());
    CHECK_FALSE(draw->ReadBack(surface, 0, F::Bounds {60, 0, 8, 4}, part, &error));

    // Stored into the rectangle: the rectangle takes the new texels, the rest keeps its own.
    std::vector<float> other(std::size_t {20} * 11 * 4);
    for (std::size_t i = 0; i < other.size(); ++i) other[i] = static_cast<float>((i * 29 + 7) % 256) / 255.0f;
    REQUIRE_MESSAGE(draw->UploadRegion(surface, rect, other, &error), error);
    std::vector<float> whole;
    REQUIRE_MESSAGE(draw->ReadBack(surface, 0, whole, &error), error);
    std::vector<float> expected = bytes;
    for (int y = 0; y < rect.h; ++y)
        for (int x = 0; x < rect.w; ++x)
            for (int k = 0; k < 4; ++k)
                expected[4 * (static_cast<std::size_t>(rect.y + y) * kW + rect.x + x) + k] = other[4 * (static_cast<std::size_t>(y) * rect.w + x) + k];
    CHECK(whole == expected);

    // AsStored: what an upload and a read give, without the GPU.
    std::vector<float> values {0.5f, -0.25f, 1.75f, 0.1234f, 0.0f, 1.0f, 0.333f, 0.9999f};
    GlassSurface* small = draw->Upload(2, 1, values, &error);
    REQUIRE_MESSAGE(small != nullptr, error);
    std::vector<float> stored;
    REQUIRE_MESSAGE(draw->ReadBack(small, 0, stored, &error), error);
    GlassDraw::AsStored(small->format, values);
    CHECK(values == stored);
    CHECK(GetValidationCounts().errors == 0);
}

// AsStored over BGRA8Unorm: each value clamped to [0, 1] (NaN as 0), scaled by 255, rounded to nearest with ties to even
// (std::nearbyint under the default rounding mode) and divided by 255, bit for bit; every tie between two bytes is met.
TEST_CASE("GlassDraw: AsStored rounds a BGRA8 value as nearbyint does, ties to even, bit for bit") {
    std::vector<float> values {0.0f, -0.0f, 1.0f, -1.0f, 2.0f, std::nanf(""), 1e-30f, 0.99999994f, 3.0e38f, -3.0e38f};
    for (int k = 0; k <= 255; ++k) {
        values.push_back((static_cast<float>(k) + 0.5f) / 255.0f);
        values.push_back(static_cast<float>(k) / 255.0f);
        values.push_back(std::nextafter(static_cast<float>(k) / 255.0f, 2.0f));
        values.push_back(std::nextafter(static_cast<float>(k) / 255.0f, -1.0f));
    }
    for (int i = 0; i < 4096; ++i) values.push_back(static_cast<float>((i * 7919) % 100003) / 100002.0f);
    while (values.size() % 4 != 0) values.push_back(0.5f);
    std::vector<float> expected = values;
    for (float& v : expected) {
        const float c = std::clamp(std::isnan(v) ? 0.0f : v, 0.0f, 1.0f);
        v = static_cast<float>(static_cast<unsigned char>(std::nearbyint(c * 255.0f))) / 255.0f;
    }
    GlassDraw::AsStored(Glassier::Render::PixelFormat::Bgra8Unorm, values);
    REQUIRE(values.size() == expected.size());
    for (std::size_t i = 0; i < values.size(); ++i) {
        std::uint32_t a = 0, b = 0;
        std::memcpy(&a, &values[i], 4);
        std::memcpy(&b, &expected[i], 4);
        CHECK_MESSAGE(a == b, "value " << i);
    }
}

TEST_CASE("GlassDraw: a surface given back waits in the recycle list and is taken again, cleared as a new one") {
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    auto draw = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);
    std::vector<float> values(std::size_t {40} * 30 * 4, 0.5f);
    GlassSurface* a = draw->Upload(40, 30, values, &error);
    REQUIRE_MESSAGE(a != nullptr, error);
    draw->Release(a);
    CHECK(draw->Context().Stats().tracked == 0);
    CHECK(draw->Context().Stats().recycled == 1);

    // The same request: the listed surface, cleared, at the new origin (the copy that filled it marked it as a draw does).
    GlassSurface* b = draw->CreateSurface({3, 4, 40, 30}, 1, &error, kCaptureSurfaceFlags);
    REQUIRE_MESSAGE(b != nullptr, error);
    CHECK(b == a);
    CHECK(draw->Context().Stats().recycled == 0);
    CHECK(b->origin_x == 3);
    CHECK(b->origin_y == 4);
    std::vector<float> back;
    REQUIRE_MESSAGE(draw->ReadBack(b, 0, back, &error), error);
    CHECK(std::all_of(back.begin(), back.end(), [](float v) { return v == 0.0f; }));

    // Two levels (kMipLevels and its level count) is another surface; given back, the two age out after four collects.
    draw->Release(b);
    GlassSurface* c = draw->CreateSurface({0, 0, 40, 30}, 2, &error, kCaptureSurfaceFlags);
    REQUIRE_MESSAGE(c != nullptr, error);
    CHECK(c != b);
    CHECK(c->levels == 2);
    draw->Release(c);
    for (int i = 0; i < 3; ++i) draw->Context().Collect();
    CHECK(draw->Context().Stats().recycled == 2);
    draw->Context().Collect();
    CHECK(draw->Context().Stats().recycled == 0);
    CHECK(draw->Context().Stats().tracked == 0);
    CHECK(GetValidationCounts().errors == 0);
}

TEST_CASE("GlassDraw: surfaces of every size share one block of memory; one made where a freed one was is cleared") {
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    auto draw = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);
    // Many sizes, each filled and given back: the recycle list keeps them until they age out, and their ranges are taken
    // again. After the first two (the surfaces' block, the pool's buffers, which alternate between frames), nothing
    // allocates device memory.
    std::uint64_t first = 0;
    for (int i = 0; i < 32; ++i) {
        if (i == 2) first = draw->Context().Stats().memoryAllocations;
        const int w = 20 + i, h = 10 + i;
        std::vector<float> values(static_cast<std::size_t>(w) * h * 4, 0.5f);
        GlassSurface* s = draw->Upload(w, h, values, &error);
        REQUIRE_MESSAGE(s != nullptr, error);
        draw->Release(s);
    }
    draw->Context().Collect(true);
    CHECK(draw->Context().Stats().memoryAllocations == first);
    GlassSurface* fresh = draw->CreateSurface({0, 0, 21, 12}, 1, &error, kCaptureSurfaceFlags);
    REQUIRE_MESSAGE(fresh != nullptr, error);
    std::vector<float> back;
    REQUIRE_MESSAGE(draw->ReadBack(fresh, 0, back, &error), error);
    CHECK(std::all_of(back.begin(), back.end(), [](float v) { return v == 0.0f; }));
    draw->Release(fresh);
    CHECK(GetValidationCounts().errors == 0);
}

TEST_CASE("GlassDraw: a released surface is gone, the others stay; an image larger than the pool goes up and comes back") {
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    auto draw = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);
    GlassSurface* a = draw->CreateSurface({0, 0, 16, 16}, 1, &error);
    GlassSurface* b = draw->CreateSurface({0, 0, 32, 8}, 2, &error);
    REQUIRE((a != nullptr && b != nullptr));
    CHECK(draw->Context().Stats().tracked == 2);
    draw->Release(a);
    CHECK(draw->Context().Stats().tracked == 1);
    CHECK(b->width == 32);
    std::vector<float> level1;
    REQUIRE_MESSAGE(draw->ReadBack(b, 1, level1, &error), error);
    CHECK(level1.size() == std::size_t {16} * 4 * 4);
    draw->Release(b);
    draw->Release(nullptr);
    CHECK(draw->Context().Stats().tracked == 0);

    // An SDR window: the capture and every surface are BGRA8Unorm (80), and an 8-bit value comes back as it went.
    CHECK(draw->Context().DestinationFormat() == Glassier::Render::PixelFormat::Bgra8Unorm);
    std::vector<float> bytes(std::size_t {8} * 4 * 4);
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = static_cast<float>((i * 37) % 256) / 255.0f;
    GlassSurface* small = draw->Upload(8, 4, bytes, &error);
    REQUIRE_MESSAGE(small != nullptr, error);
    CHECK(small->format == Glassier::Render::PixelFormat::Bgra8Unorm);
    std::vector<float> smallBack;
    REQUIRE_MESSAGE(draw->ReadBack(small, 0, smallBack, &error), error);
    CHECK(smallBack == bytes);
    draw->Release(small);

    // An extended-range destination (115): 1024 x 1024 half floats are 8 MiB, twice the pool the draw starts with; every
    // value is a binary16 value.
    draw->Context().SetDestinationFormat(Glassier::Render::PixelFormat::Rgba16Float);
    constexpr int kSide = 1024;
    std::vector<float> big(std::size_t {kSide} * kSide * 4);
    for (std::size_t i = 0; i < big.size(); ++i) big[i] = static_cast<float>(i % 1024) / 1024.0f;
    GlassSurface* large = draw->Upload(kSide, kSide, big, &error);
    REQUIRE_MESSAGE(large != nullptr, error);
    CHECK(large->format == Glassier::Render::PixelFormat::Rgba16Float);
    std::vector<float> back;
    REQUIRE_MESSAGE(draw->ReadBack(large, 0, back, &error), error);
    CHECK(back == big);
    draw->Release(large);
    CHECK(GetValidationCounts().errors == 0);
}

TEST_CASE("GlassDraw: a pyramid that keeps its base level copies the backdrop with program 1") {
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    auto draw = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);
    const std::vector<float> backdrop = Backdrop(256, 128);
    GlassSurface* source = draw->Upload(256, 128, backdrop, &error);
    REQUIRE_MESSAGE(source != nullptr, error);
    GlassPyramidRequest request;
    request.bounds = {0, 0, 256, 128};
    request.rect[2] = 256.0, request.rect[3] = 128.0;
    request.firstLevel = 0;
    request.levelCount = 3;
    GlassSurface* pyramid = draw->CreateVariableBlurMipSurface(source, request, &error);
    REQUIRE_MESSAGE(pyramid != nullptr, error);
    CHECK(pyramid->levels == 3);
    CHECK_FALSE(pyramid->baseSkipped);
    CHECK(pyramid->width == 256);
    CHECK(pyramid->height == 128);
    const std::vector<GlassDrawRecord> draws = draw->Draws();
    REQUIRE(draws.size() == 3);
    CHECK(draws[0].textureFunction == 1);
    for (const GlassDrawRecord& d : draws) {
        CHECK(d.pipelineFunction == 0x3F);   // the pyramid's state: blend 1
        CHECK_FALSE(d.scissored);
    }
    CHECK(draws[1].textureFunction == 39);
    CHECK(draws[2].textureFunction == 39);
    std::vector<float> level0, level2;
    REQUIRE_MESSAGE(draw->ReadBack(pyramid, 0, level0, &error), error);
    REQUIRE_MESSAGE(draw->ReadBack(pyramid, 2, level2, &error), error);
    // The copy samples every texel at its centre, inside the clamp: level 0 is the backdrop, bit for bit.
    CHECK(level0 == backdrop);
    CHECK(level2.size() == std::size_t {64} * 32 * 4);
    CHECK(GetValidationCounts().errors == 0);
}


namespace {

// The draws' coverage on one level, pixel for pixel: whether any of the draws from `from` on covers it.
std::vector<std::uint8_t> CoverageOf(const std::vector<DrawPixels>& draws, std::size_t from, int width, int height) {
    std::vector<std::uint8_t> any(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (std::size_t k = from; k < draws.size(); ++k)
        for (std::size_t i = 0; i < draws[k].covered.size(); ++i)
            if (draws[k].covered[i]) {
                const std::size_t x = i % static_cast<std::size_t>(draws[k].width) + static_cast<std::size_t>(draws[k].x0);
                const std::size_t y = i / static_cast<std::size_t>(draws[k].width) + static_cast<std::size_t>(draws[k].y0);
                any[y * static_cast<std::size_t>(width) + x] = 1;
            }
    return any;
}

// The glass drawn into a fresh target over `source`'s pyramid; the result's level 0.
std::vector<float> GlassOver(GlassDraw& draw, GlassSurface* source, const GlassPyramidRequest& request,
                             const R::ResolvedGlass& glass, const GlassPlacement& placement, int width, int height) {
    std::string error;
    GlassSurface* pyramid = draw.CreateVariableBlurMipSurface(source, request, &error);
    REQUIRE_MESSAGE(pyramid != nullptr, error);
    GlassSurface* target = draw.CreateSurface({0, 0, width, height}, 1, &error);
    REQUIRE_MESSAGE(target != nullptr, error);
    REQUIRE_MESSAGE(draw.DrawGlass(glass, placement, pyramid, target, &error), error);
    std::vector<float> result;
    REQUIRE_MESSAGE(draw.ReadBack(target, 0, result, &error), error);
    return result;
}

} // namespace

TEST_CASE("GlassDraw: the blur pyramid and the regular light capsule over a 256 x 128 backdrop") {
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    auto draw = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);

    constexpr int kWidth = 256, kHeight = 128;
    const std::vector<float> backdrop = Backdrop(kWidth, kHeight);
    GlassSurface* source = draw->Upload(kWidth, kHeight, backdrop, &error);
    REQUIRE_MESSAGE(source != nullptr, error);

    R::GlassConfiguration configuration;
    configuration.Width = 120.0;
    configuration.Height = 44.0;
    const R::ResolvedGlass glass = R::ResolveGlass(configuration);
    REQUIRE(glass.GlassForeground.empty());   // the regular light capsule has no foreground filter
    const F::KeyValueArray keys = KeysOf(glass.GlassBackground);

    // The radius range: prepare_layer's accumulation over the background filter, then prepare_blur_mipmap's arguments for a
    // capture at scale 1 under the identity.
    Glassier::Material::BackdropGroupBlur group;
    Glassier::Material::AccumulateGlassBackgroundBlur(group, keys);
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    const auto prepared = Glassier::Material::PrepareBlurMipmap(group, *source, identity, 1.0f);
    REQUIRE(prepared.has_value());
    const Glassier::Material::VariableBlurParameters& parameters = *prepared;
    std::cout << "pyramid: radii " << group.minRadius << ".." << group.maxRadius << (group.hasBlurFill ? " with fill" : "")
              << ", first level " << parameters.firstLevel << ", levels " << parameters.levelCount << ", bounds "
              << parameters.bounds.x << " " << parameters.bounds.y << " " << parameters.bounds.w << " " << parameters.bounds.h
              << "\n";

    const GlassPyramidRequest request = GlassPyramidRequestOf(parameters, 1.0f);
    GlassSurface* pyramid = draw->CreateVariableBlurMipSurface(source, request, &error);
    REQUIRE_MESSAGE(pyramid != nullptr, error);
    const bool skipped = parameters.firstLevel != 0;
    const std::uint32_t filled = skipped ? parameters.levelCount - 1 : parameters.levelCount;
    CHECK(pyramid->levels == filled);
    CHECK(pyramid->width == (skipped ? parameters.bounds.w / 2 : parameters.bounds.w));
    CHECK(pyramid->height == (skipped ? parameters.bounds.h / 2 : parameters.bounds.h));
    CHECK(pyramid->baseSkipped == skipped);
    CHECK(pyramid->sampleScale == Glassier::Material::PrepareBlurMipmapSourceScale(1.0f, skipped));
    const std::vector<GlassDrawRecord> pyramidDraws = draw->Draws();
    REQUIRE(pyramidDraws.size() == filled);
    CHECK(pyramidDraws[0].textureFunction == (skipped ? 40 : 1));
    for (std::size_t i = 1; i < filled; ++i) {
        CHECK(pyramidDraws[i].textureFunction == 39);
        CHECK(pyramidDraws[i].level == i);
    }
    std::vector<std::vector<float>> levels(filled);
    for (std::uint32_t level = 0; level < filled; ++level) {
        REQUIRE_MESSAGE(draw->ReadBack(pyramid, level, levels[level], &error), error);
        const std::size_t w = static_cast<std::size_t>(std::max(1, pyramid->width >> level));
        const std::size_t h = static_cast<std::size_t>(std::max(1, pyramid->height >> level));
        CHECK(levels[level].size() == w * h * 4);
    }

    // The glass: the capsule's field at the centre of the target.
    GlassSurface* target = draw->CreateSurface({0, 0, kWidth, kHeight}, 1, &error);
    REQUIRE_MESSAGE(target != nullptr, error);
    GlassPlacement placement;
    placement.transform.m[0] = placement.transform.m[5] = placement.transform.m[10] = placement.transform.m[15] = 1.0;
    placement.transform.m[12] = (kWidth - configuration.Width) / 2.0;
    placement.transform.m[13] = (kHeight - configuration.Height) / 2.0;
    // The field's padding (Layer+0x68, +0x6C): sdf_padding of the recipe's outputSDF layer, as the host takes it.
    const F::SdfPadding padding = F::sdf_padding(Glassier::Components::GlassFieldLayerOf(glass));
    placement.paddingX = padding.inner;
    placement.paddingY = padding.outer;
    REQUIRE_MESSAGE(draw->DrawGlass(glass, placement, pyramid, target, &error), error);
    const std::vector<GlassDrawRecord> glassDraws = draw->Draws();
    REQUIRE_FALSE(glassDraws.empty());
    std::vector<float> result;
    REQUIRE_MESSAGE(draw->ReadBack(target, 0, result, &error), error);

    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    for (const GlassDrawRecord& record : glassDraws) {
        CHECK(record.textureFunction >= 0x4E);
        CHECK(record.textureFunction < 0x56);
        CHECK(record.uniforms.size() == 288);
        CHECK(record.data.size() == 28);
        CHECK(record.pipelineFunction == 0x3F);   // the FilterNode's state: blend 1, a copy into its intermediate
        CHECK(record.scissored);                  // the walk's scissor: the clip, the target's rectangle
        CHECK(record.scissor.x == 0);
        CHECK(record.scissor.y == 0);
        CHECK(record.scissor.w == kWidth);
        CHECK(record.scissor.h == kHeight);
        minX = std::min(minX, record.minX), minY = std::min(minY, record.minY);
        maxX = std::max(maxX, record.maxX), maxY = std::max(maxY, record.maxY);
    }
    // The reach the quads may have: the field grown by its padding, the drop shadow (twice its radius, moved by its offset)
    // and the ring shadow (its expansion, moved by its offset).
    const double shadowRadius = keys.get_float_key("inputShadowRadius", 25.0);
    const auto shadowOffset = keys.get_vec2_key("inputShadowOffset", F::Vec2<double> {0.0, 0.0});
    const double ringMask = keys.get_float_key("inputRingShadowMask", 1.0);
    const double ringExpansion =
        ringMask >= 1.0 ? 0.0
                        : keys.get_float_key("inputRingShadowBlurRadius", 0.0) * 1.4142271248762552 *
                              F::gaussian_expansion_factor(keys.get_float_key("inputRingShadowOpacity", 0.0) * (1.0 - std::min(ringMask, 0.0)));
    const auto ringOffset = keys.get_vec2_key("inputRingShadowOffset", F::Vec2<double> {0.0, 0.0});
    const double reach = std::max({2.0 * shadowRadius + std::abs(shadowOffset.x) + std::abs(shadowOffset.y),
                                   ringExpansion + std::abs(ringOffset.x) + std::abs(ringOffset.y),
                                   static_cast<double>(placement.paddingX)}) +
                         1.0;
    const double x0 = placement.transform.m[12], y0 = placement.transform.m[13];
    std::cout << "glass: " << glassDraws.size() << " draws of texture function " << int(glassDraws[0].textureFunction)
              << ", quads over (" << minX << ", " << minY << ")..(" << maxX << ", " << maxY << "), reach allowed " << reach << "\n";
    CHECK(minX >= x0 - reach);
    CHECK(minY >= y0 - reach);
    CHECK(maxX <= x0 + configuration.Width + reach);
    CHECK(maxY <= y0 + configuration.Height + reach);

    // Nothing written outside the quads; something written inside them.
    int outside = 0, written = 0;
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) {
            const float* p = result.data() + 4 * (static_cast<std::size_t>(y) * kWidth + static_cast<std::size_t>(x));
            const bool any = p[0] != 0.0f || p[1] != 0.0f || p[2] != 0.0f || p[3] != 0.0f;
            const bool inQuads = x + 1 > minX && x < maxX && y + 1 > minY && y < maxY;
            if (any && !inQuads) ++outside;
            if (any) ++written;
        }
    CHECK(outside == 0);
    CHECK(written > 0);
    const float* centre = result.data() + 4 * (static_cast<std::size_t>(kHeight / 2) * kWidth + kWidth / 2);
    std::cout << "glass: " << written << " pixels written; at the centre " << centre[0] << " " << centre[1] << " " << centre[2]
              << " " << centre[3] << "\n";

    // The glass reads the backdrop: over black and over white its face differs.
    {
        std::vector<float> black(backdrop.size()), white(backdrop.size());
        for (std::size_t i = 0; i < backdrop.size(); ++i) black[i] = i % 4 == 3 ? 1.0f : 0.0f, white[i] = 1.0f;
        GlassSurface* blackSource = draw->Upload(kWidth, kHeight, black, &error);
        GlassSurface* whiteSource = draw->Upload(kWidth, kHeight, white, &error);
        REQUIRE((blackSource != nullptr && whiteSource != nullptr));
        const std::vector<float> overBlack = GlassOver(*draw, blackSource, request, glass, placement, kWidth, kHeight);
        const std::vector<float> overWhite = GlassOver(*draw, whiteSource, request, glass, placement, kWidth, kHeight);
        const std::size_t at = 4 * (static_cast<std::size_t>(kHeight / 2) * kWidth + kWidth / 2);
        std::cout << "glass at the centre over black " << overBlack[at] << ", over white " << overWhite[at] << "\n";
        CHECK(overWhite[at] > overBlack[at] + 0.25f);
    }

    // Apple's kernels on the same arguments.
    std::vector<DrawPixels> pyramidPixels, glassPixels;
    for (const GlassDrawRecord& d : pyramidDraws) pyramidPixels.push_back(PixelsOf(d));
    for (const GlassDrawRecord& d : glassDraws) glassPixels.push_back(PixelsOf(d));
    std::uint64_t hash = Fnv(0xCBF29CE484222325ull, backdrop.data(), backdrop.size() * 4);
    std::vector<std::pair<std::string, std::vector<std::string>>> names;
    // Level 0 drawn by the copy is not the oracle's: the chain takes the GPU's (checked below against the backdrop it copies).
    if (!skipped) hash = Fnv(hash, levels[0].data(), levels[0].size() * 4);
    const auto levelName = [&](std::size_t k) { return "level" + std::to_string(k); };
    for (std::size_t i = 0; i < pyramidDraws.size(); ++i) {
        std::vector<std::string> sources;
        if (pyramidDraws[i].textureFunction == 40) sources = {"backdrop"};
        if (pyramidDraws[i].textureFunction == 39)
            for (std::size_t k = 0; k < i; ++k) sources.push_back(levelName(k));
        names.push_back({"level" + std::to_string(i), sources});
    }
    std::vector<std::string> pyramidSources;
    for (std::size_t k = 0; k < filled; ++k) pyramidSources.push_back(levelName(k));
    for (std::size_t i = 0; i < glassDraws.size(); ++i) names.push_back({"glass" + std::to_string(i), pyramidSources});
    const auto recordOf = [&](std::size_t i) -> const GlassDrawRecord& {
        return i < pyramidDraws.size() ? pyramidDraws[i] : glassDraws[i - pyramidDraws.size()];
    };
    const auto pixelsOf = [&](std::size_t i) -> const DrawPixels& {
        return i < pyramidDraws.size() ? pyramidPixels[i] : glassPixels[i - pyramidDraws.size()];
    };
    for (std::size_t i = 0; i < names.size(); ++i) {
        const GlassDrawRecord& d = recordOf(i);
        const DrawPixels& p = pixelsOf(i);
        CHECK_MESSAGE(p.affine, names[i].first);
        hash = Fnv(hash, d.uniforms.data(), d.uniforms.size());
        hash = Fnv(hash, d.data.data(), d.data.size());
        hash = Fnv(hash, &d.edrScale, 2);
        hash = Fnv(hash, p.values.data(), p.values.size() * 4);
        for (const std::string& s : names[i].second) hash = Fnv(hash, s.data(), s.size());
    }
    char hex[17];
    std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(hash));
    const std::string configurationName = "Backdrop256x128RegularLight120x44";
    if (const char* cases = std::getenv("GLASSIER_GLASS_DRAW_CASES")) {
        const fs::path folder = fs::path(cases) / configurationName;
        fs::create_directories(folder);
        WriteBytes(folder / "backdrop.bin", backdrop.data(), backdrop.size() * 4);
        std::ofstream list(folder / "draws.txt");
        list << "inputs " << hex << "\n";
        list << "format bgra8unorm\n";
        list << "backdrop " << kWidth << " " << kHeight << " backdrop.bin\n";
        if (!skipped) {
            WriteBytes(folder / "level0.bin", levels[0].data(), levels[0].size() * 4);
            list << "image level0 " << pyramid->width << " " << pyramid->height << " level0.bin\n";
        }
        for (std::size_t i = 0; i < names.size(); ++i) {
            const GlassDrawRecord& d = recordOf(i);
            if (d.textureFunction == 1) continue;   // the uber copy: not the oracle's
            WriteDraw(folder, names[i].first, d, pixelsOf(i), names[i].second);
            list << "draw " << names[i].first << "\n";
        }
        std::cout << "glass draw cases written to " << folder.string() << "\n";
    }
    const fs::path apple = AppleFolder(configurationName);
    std::string manifest;
    if (!apple.empty()) {
        std::ifstream in(apple / "manifest.txt");
        std::getline(in, manifest);
    }
    if (!skipped) {
        // The copy samples every texel at its centre, its coordinates clamped half a texel inside the backdrop: level 0 is the
        // backdrop bit for bit where they overlap, and the backdrop's nearest edge texel over the outset around it.
        std::size_t differing = 0;
        for (int y = 0; y < pyramid->height; ++y)
            for (int x = 0; x < pyramid->width; ++x) {
                const int sx = std::clamp(x + pyramid->origin_x, 0, kWidth - 1);
                const int sy = std::clamp(y + pyramid->origin_y, 0, kHeight - 1);
                for (std::size_t k = 0; k < 4; ++k)
                    if (levels[0][4 * (static_cast<std::size_t>(y) * static_cast<std::size_t>(pyramid->width) + static_cast<std::size_t>(x)) + k] !=
                        backdrop[4 * (static_cast<std::size_t>(sy) * kWidth + static_cast<std::size_t>(sx)) + k])
                        ++differing;
            }
        CHECK(differing == 0);
    }
    if (manifest != std::string("inputs ") + hex) {
        Unverified() << "NOT VERIFIED: the pyramid and the glass against Apple's kernels (no GlassierReferences/QuartzCore/GlassDraw/"
                  << configurationName << " for inputs " << hex << "; GLASSIER_GLASS_DRAW_CASES and KernelCases.py --glass-draw "
                  << "make it)\n";
    } else {
        for (std::size_t i = 0; i < pyramidDraws.size(); ++i) {
            if (pyramidDraws[i].textureFunction == 1) continue;
            const DrawPixels& p = pyramidPixels[i];
            Compare("pyramid level " + std::to_string(i), ReadFloats(apple / ("level" + std::to_string(i) + ".bin")), levels[i],
                    static_cast<int>(pyramidDraws[i].levelWidth), p, p.certain);
        }
        for (std::size_t i = 0; i < glassDraws.size(); ++i) {
            // A pixel is this draw's when it covers it for sure and no later draw covers it at all.
            const std::vector<std::uint8_t> later = CoverageOf(glassPixels, i + 1, kWidth, kHeight);
            const DrawPixels& p = glassPixels[i];
            std::vector<std::uint8_t> owned(p.certain.size());
            for (std::size_t k = 0; k < owned.size(); ++k) {
                const std::size_t x = k % static_cast<std::size_t>(p.width) + static_cast<std::size_t>(p.x0);
                const std::size_t y = k / static_cast<std::size_t>(p.width) + static_cast<std::size_t>(p.y0);
                owned[k] = p.certain[k] && !later[y * kWidth + x];
            }
            Compare("glass draw " + std::to_string(i), ReadFloats(apple / ("glass" + std::to_string(i) + ".bin")), result, kWidth, p,
                    owned);
        }
    }

    if (const char* out = std::getenv("GLASSIER_GLASS_DRAW_OUT")) {
        Glassier::Image image = Glassier::Image::Make(kWidth, kHeight);
        image.rgba = result;
        Glassier::Image composite = Glassier::Image::Make(kWidth, kHeight);
        for (std::size_t i = 0; i < result.size(); i += 4)
            for (std::size_t k = 0; k < 4; ++k)
                composite.rgba[i + k] = result[i + k] + backdrop[i + k] * (1.0f - std::clamp(result[i + 3], 0.0f, 1.0f));
        const fs::path dir = out;
        CHECK(Glassier::SavePng(image, (dir / "GlassDrawResult.png").wstring()));
        CHECK(Glassier::SavePng(composite, (dir / "GlassDrawOverBackdrop.png").wstring()));
    }

    std::cout << "validation errors " << GetValidationCounts().errors << "\n";
    CHECK(GetValidationCounts().errors == 0);
}

namespace {

// The pyramid request prepare_blur_mipmap makes for the regular light capsule over `source` at scale 1 under the identity.
GlassPyramidRequest CapsuleRequest(const GlassSurface& source) {
    R::GlassConfiguration configuration;
    configuration.Width = 120.0;
    configuration.Height = 44.0;
    const R::ResolvedGlass glass = R::ResolveGlass(configuration);
    Glassier::Material::BackdropGroupBlur group;
    Glassier::Material::AccumulateGlassBackgroundBlur(group, KeysOf(glass.GlassBackground));
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    const auto prepared = Glassier::Material::PrepareBlurMipmap(group, source, identity, 1.0f);
    REQUIRE(prepared.has_value());
    return GlassPyramidRequestOf(*prepared, 1.0f);
}

// Every level of a pyramid read back.
std::vector<std::vector<float>> LevelsOf(GlassDraw& draw, const GlassSurface* pyramid, std::uint32_t levels) {
    std::string error;
    std::vector<std::vector<float>> out(levels);
    for (std::uint32_t level = 0; level < levels; ++level) REQUIRE_MESSAGE(draw.ReadBack(pyramid, level, out[level], &error), error);
    return out;
}

// Floats compared as their bits.
bool SameBits(const std::vector<float>& a, const std::vector<float>& b) {
    return a.size() == b.size() && (a.empty() || std::memcmp(a.data(), b.data(), a.size() * sizeof(float)) == 0);
}

} // namespace

TEST_CASE("GlassDraw: a pyramid made over a recycled pyramid surface is the pyramid made fresh") {
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    constexpr int kWidth = 256, kHeight = 128;
    std::vector<float> second = Backdrop(kWidth, kHeight);
    for (float& v : second) v = 1.0f - v;
    auto draw = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);
    GlassSurface* first = draw->Upload(kWidth, kHeight, Backdrop(kWidth, kHeight), &error);
    REQUIRE_MESSAGE(first != nullptr, error);
    const GlassPyramidRequest request = CapsuleRequest(*first);
    GlassSurface* old = draw->CreateVariableBlurMipSurface(first, request, &error);
    REQUIRE_MESSAGE(old != nullptr, error);
    draw->Release(old);
    draw->Context().Collect();
    GlassSurface* source = draw->Upload(kWidth, kHeight, second, &error);
    REQUIRE_MESSAGE(source != nullptr, error);
    GlassSurface* recycled = draw->CreateVariableBlurMipSurface(source, request, &error);
    REQUIRE_MESSAGE(recycled != nullptr, error);
    CHECK(recycled == old);

    auto fresh = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(fresh != nullptr, error);
    GlassSurface* freshSource = fresh->Upload(kWidth, kHeight, second, &error);
    REQUIRE_MESSAGE(freshSource != nullptr, error);
    GlassSurface* made = fresh->CreateVariableBlurMipSurface(freshSource, request, &error);
    REQUIRE_MESSAGE(made != nullptr, error);
    REQUIRE(made->levels == recycled->levels);
    const auto a = LevelsOf(*draw, recycled, recycled->levels), b = LevelsOf(*fresh, made, made->levels);
    for (std::uint32_t level = 0; level < made->levels; ++level) CHECK_MESSAGE(SameBits(a[level], b[level]), "level " << level);
    CHECK(GetValidationCounts().errors == 0);
}

TEST_CASE("GlassDraw: a recycled pyramid with more levels than asked gives the glass of a fresh one") {
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    constexpr int kWidth = 256, kHeight = 128;
    const std::vector<float> backdrop = Backdrop(kWidth, kHeight);
    R::GlassConfiguration configuration;
    configuration.Width = 120.0;
    configuration.Height = 44.0;
    const R::ResolvedGlass glass = R::ResolveGlass(configuration);
    GlassPlacement placement;
    placement.transform.m[0] = placement.transform.m[5] = placement.transform.m[10] = placement.transform.m[15] = 1.0;
    placement.transform.m[12] = (kWidth - configuration.Width) / 2.0;
    placement.transform.m[13] = (kHeight - configuration.Height) / 2.0;
    const F::SdfPadding padding = F::sdf_padding(Glassier::Components::GlassFieldLayerOf(glass));
    placement.paddingX = padding.inner;
    placement.paddingY = padding.outer;

    auto draw = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(draw != nullptr, error);
    GlassSurface* source = draw->Upload(kWidth, kHeight, backdrop, &error);
    REQUIRE_MESSAGE(source != nullptr, error);
    GlassPyramidRequest six = CapsuleRequest(*source);
    six.firstLevel = 0;
    six.levelCount = 6;
    GlassPyramidRequest four = six;
    four.levelCount = 4;
    GlassSurface* old = draw->CreateVariableBlurMipSurface(source, six, &error);
    REQUIRE_MESSAGE(old != nullptr, error);
    REQUIRE(old->levels == 6);
    draw->Release(old);
    draw->Context().Collect();
    GlassSurface* recycled = draw->CreateVariableBlurMipSurface(source, four, &error);
    REQUIRE_MESSAGE(recycled != nullptr, error);
    CHECK(recycled == old);
    GlassSurface* target = draw->CreateSurface({0, 0, kWidth, kHeight}, 1, &error);
    REQUIRE_MESSAGE(target != nullptr, error);
    REQUIRE_MESSAGE(draw->DrawGlass(glass, placement, recycled, target, &error), error);
    std::vector<float> overRecycled;
    REQUIRE_MESSAGE(draw->ReadBack(target, 0, overRecycled, &error), error);

    auto fresh = GlassDraw::Create(device, &error);
    REQUIRE_MESSAGE(fresh != nullptr, error);
    GlassSurface* freshSource = fresh->Upload(kWidth, kHeight, backdrop, &error);
    REQUIRE_MESSAGE(freshSource != nullptr, error);
    const std::vector<float> overFresh = GlassOver(*fresh, freshSource, four, glass, placement, kWidth, kHeight);
    CHECK(SameBits(overRecycled, overFresh));
    CHECK(GetValidationCounts().errors == 0);
}
