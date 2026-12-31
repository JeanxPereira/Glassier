#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Downsample.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <span>
#include <string>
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

std::vector<std::uint8_t> Noise(int w, int h, unsigned seed) {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(w) * h * 4);
    unsigned v = seed;
    for (std::uint8_t& b : bytes) {
        v = v * 1664525u + 1013904223u;
        b = static_cast<std::uint8_t>(v >> 24);
    }
    return bytes;
}

std::span<const std::byte> AsBytes(const std::vector<std::uint8_t>& bytes) {
    return std::as_bytes(std::span {bytes});
}

int Level(float v) {
    return static_cast<int>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

std::vector<float> Read(Context& context, const Texture* texture, std::uint32_t level, int w, int h) {
    std::vector<float> rgba;
    std::string error;
    const Surface* image = context.ImageOf(texture);
    REQUIRE(image != nullptr);
    REQUIRE_MESSAGE(context.ReadBack(image, level, {0, 0, w, h}, rgba, &error), error);
    return rgba;
}

} // namespace

TEST_CASE("Render::MipLevels: each level is the blit of the one above, a box of 2 x 2") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    std::string error;
    Texture* texture = context->CreateTexture({16, 16, PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    // The trilinear filter asked before the first upload makes the record mipmapped (CG Mip levels).
    Frame* frame = context->BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    frame->BindTexture(texture, 0, 2, 1, 0.0f);
    REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
    const std::vector<std::uint8_t> bytes = Noise(16, 16, 7);
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(bytes), 1, &error), error);
    REQUIRE(context->ImageOf(texture) != nullptr);
    CHECK(context->ImageOf(texture)->levels == 5);   // 16, 8, 4, 2, 1
    for (std::uint32_t level = 1; level < 5; ++level) {
        const int size = 16 >> level, above = size * 2;
        const std::vector<float> from = Read(*context, texture, level - 1, above, above);
        const std::vector<float> to = Read(*context, texture, level, size, size);
        int worst = 0;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                for (int k = 0; k < 4; ++k) {
                    float sum = 0.0f;
                    for (int dy = 0; dy < 2; ++dy)
                        for (int dx = 0; dx < 2; ++dx) sum += from[(static_cast<std::size_t>(2 * y + dy) * above + 2 * x + dx) * 4 + k];
                    worst = std::max(worst, std::abs(Level(sum * 0.25f) - Level(to[(static_cast<std::size_t>(y) * size + x) * 4 + k])));
                }
        INFO("level " << level);
        CHECK(worst <= 1);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::MipLevels: an image of more than one level uploads its own levels") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    std::string error;
    Texture* texture = context->CreateTexture({8, 8, PixelFormat::Bgra8Unorm, 3}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    const std::vector<std::uint8_t> l0 = Noise(8, 8, 1), l1 = Noise(4, 4, 2), l2 = Noise(2, 2, 3);
    std::vector<std::uint8_t> all = l0;
    all.insert(all.end(), l1.begin(), l1.end());
    all.insert(all.end(), l2.begin(), l2.end());
    // The bytes of every level, one after the other: not the level 0 alone.
    CHECK_FALSE(context->UpdateTexture(texture, AsBytes(l0), 1, &error));
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(all), 1, &error), error);
    REQUIRE(context->ImageOf(texture) != nullptr);
    CHECK(context->ImageOf(texture)->levels == 3);
    const auto floats = [](const std::vector<std::uint8_t>& bytes) {
        std::vector<float> rgba(bytes.size());
        Context::FromTexels(PixelFormat::Bgra8Unorm, bytes, rgba);
        return rgba;
    };
    CHECK(Read(*context, texture, 0, 8, 8) == floats(l0));
    CHECK(Read(*context, texture, 1, 4, 4) == floats(l1));   // supplied, not generated
    CHECK(Read(*context, texture, 2, 2, 2) == floats(l2));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::MipLevels: a layer minified with the trilinear filter samples the chain") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    std::string error;
    // A smooth image, so that the level the hardware picks from its derivatives (2 for a quarter) matters to a texel, not to a tie.
    std::vector<std::uint8_t> bytes(16 * 16 * 4);
    for (int y = 0; y < 16; ++y)
        for (int x = 0; x < 16; ++x) {
            std::uint8_t* t = bytes.data() + (static_cast<std::size_t>(y) * 16 + x) * 4;
            t[0] = 128, t[1] = static_cast<std::uint8_t>(y * 16), t[2] = static_cast<std::uint8_t>(x * 16), t[3] = 255;
        }
    Texture* texture = context->CreateTexture({16, 16, PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    Frame* frame = context->BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    frame->BindTexture(texture, 0, 2, 1, 0.0f);
    REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(bytes), 1, &error), error);

    constexpr Bounds kAll {0, 0, 32, 32};
    SurfaceProperties properties;
    properties.format = PixelFormat::Bgra8Unorm;
    Surface* destination = context->CreateSurface(kAll, kExactSize | kPersistent | 0xF, properties, "destination", &error);
    REQUIRE_MESSAGE(destination != nullptr, error);
    std::unique_ptr<Renderer> renderer = Renderer::Create(*context);
    renderer->SetDestination(destination);
    Layer root, layer;
    root.SetBounds({0, 0, 32, 32});
    root.SetPosition(16, 16);
    root.SetBackgroundColor(0, 0, 0, 1);
    layer.SetBounds({0, 0, 4, 4});
    layer.SetPosition(10 + 2, 12 + 2);
    layer.SetContents(texture, 16, 16);
    layer.SetContentsFilters(2, 1);
    root.AddSublayer(&layer);
    LayerContext layers;
    layers.SetRoot(&root);
    layers.Commit();
    Update update(kAll, 1);
    update.AddContext(layers);
    update.AddedAllContexts();
    REQUIRE_MESSAGE(renderer->Render(update, &error), error);
    REQUIRE_MESSAGE(context->Wait(&error), error);
    std::vector<float> got;
    REQUIRE_MESSAGE(context->ReadBack(destination, 0, kAll, got, &error), error);
    // Level 2 of the chain is the box of 4 x 4: the texel (i, j) the mean of the block, here along each ramp the block's middle.
    int worst = 0;
    for (int j = 0; j < 4; ++j)
        for (int i = 0; i < 4; ++i) {
            const float* p = got.data() + (static_cast<std::size_t>(12 + j) * 32 + 10 + i) * 4;
            const int want[3] = {(i * 4 * 16 + 24), (j * 4 * 16 + 24), 128};   // r from x, g from y, b constant
            for (int k = 0; k < 3; ++k) worst = std::max(worst, std::abs(Level(p[k]) - want[k]));
        }
    CHECK(worst <= 2);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Downsample: a layer minified with Lanczos's filter keeps a flat image, evens out stripes and moves nothing") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    std::string error;
    constexpr int kSide = 256;
    // Blue flat, green in stripes of a texel, red a disc in the middle.
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kSide) * kSide * 4);
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            std::uint8_t* t = bytes.data() + (static_cast<std::size_t>(y) * kSide + static_cast<std::size_t>(x)) * 4;
            t[0] = 100, t[1] = x % 2 == 0 ? 200 : 0, t[2] = std::hypot(x + 0.5 - 128, y + 0.5 - 128) < 60 ? 255 : 0, t[3] = 255;
        }
    Texture* texture = context->CreateTexture({kSide, kSide, PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(bytes), 1, &error), error);
    // A sixth, a quarter, and between a half and three quarters: with halvings and without.
    for (const int side : {43, 64, 180}) {
        CAPTURE(side);
        const Bounds all {0, 0, 200, 200};
        SurfaceProperties properties;
        properties.format = PixelFormat::Bgra8Unorm;
        Surface* destination = context->CreateSurface(all, kExactSize | kPersistent | 0xF, properties, "destination", &error);
        REQUIRE_MESSAGE(destination != nullptr, error);
        std::unique_ptr<Renderer> renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        Layer root, layer;
        root.SetBounds({0, 0, 200, 200});
        root.SetPosition(100, 100);
        root.SetBackgroundColor(0, 0, 0, 1);
        layer.SetBounds({0, 0, static_cast<double>(side), static_cast<double>(side)});
        layer.SetPosition(side * 0.5, side * 0.5);
        layer.SetContents(texture, kSide, kSide);
        layer.SetContentsFilters(4, 1);
        root.AddSublayer(&layer);
        LayerContext layers;
        layers.SetRoot(&root);
        layers.Commit();
        Update update(all, 1);
        update.AddContext(layers);
        update.AddedAllContexts();
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, all, got, &error), error);
        double red = 0, atX = 0, atY = 0;
        int blue = 0, green = 0;
        for (int y = 0; y < side; ++y)
            for (int x = 0; x < side; ++x) {
                const float* p = got.data() + (static_cast<std::size_t>(y) * 200 + static_cast<std::size_t>(x)) * 4;
                red += p[0], atX += p[0] * (x + 0.5), atY += p[0] * (y + 0.5);
                if (x < 4 || y < 4 || x >= side - 4 || y >= side - 4) continue;
                blue = std::max(blue, std::abs(Level(p[2]) - 100)), green = std::max(green, std::abs(Level(p[1]) - 100));
            }
        CHECK(blue <= 1);
        if (side <= 64) CHECK(green <= 3);
        CHECK(std::abs(atX / red - side * 0.5) < 0.05);
        CHECK(std::abs(atY / red - side * 0.5) < 0.05);
        const double scale = side / 256.0;
        CHECK(red == doctest::Approx(3.14159265 * 60 * 60 * scale * scale).epsilon(0.02));
        context->ReleaseSurface(destination);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Downsample: an image made smaller is kept until its texels change or no frame asks for it") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    std::string error;
    constexpr int kSide = 256;
    Texture* texture = context->CreateTexture({kSide, kSide, PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    const auto fill = [&](std::uint8_t value, std::uint32_t seed) {
        const std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kSide) * kSide * 4, value);
        REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(bytes), seed, &error), error);
    };
    // The passes an image at this scale took, and its middle pixel.
    float middle = 0.0f;
    const auto make = [&](double scale) {
        Frame* frame = context->BeginFrame(&error);
        REQUIRE_MESSAGE(frame != nullptr, error);
        const std::uint64_t before = context->Stats().passes;
        const DownsampledImage image = DownsampleImage(*frame, texture, scale, scale);
        const std::uint64_t passes = context->Stats().passes - before;
        REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Submit, &error), error);
        std::vector<float> got;
        const int at = static_cast<int>(image.width) / 2;
        REQUIRE_MESSAGE(context->ReadBack(image.surface, 0, {at, at, 1, 1}, got, &error), error);
        middle = got[0];
        context->Collect();
        return passes;
    };
    fill(255, 1);
    CHECK(make(0.45) == 6);
    CHECK(make(0.45) == 0);
    CHECK(make(0.4) == 4);   // the halved image is the same
    CHECK(middle == doctest::Approx(1.0f).epsilon(0.01));
    fill(0, 2);
    CHECK(make(0.4) == 6);
    CHECK(middle == doctest::Approx(0.0f));
    CHECK(make(0.4) == 0);
    for (int i = 0; i < 31; ++i) context->Collect();
    CHECK(make(0.4) == 6);
    context->ReleaseTexture(texture);
    CHECK(Platform::GetValidationCounts().errors == 0);
}
