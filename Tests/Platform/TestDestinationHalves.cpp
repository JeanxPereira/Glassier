// The hand-off of the window's destination (Platform::WindowRenderer::HandOff, Material/Kernels/DestinationHalves.comp) against the
// conversion it replaces, bit for bit: LinearHalves over the same values as floats (k / 255), the corner mask applied as the body's
// mask is (Material::BodyMaskRow), and a rectangle of the destination converted tile by tile against the same rectangle of the whole.
#include <Glassier/Material/ContinuousCorner.h>
#include "Material/ImageOps.h"
#include <Glassier/Render/GpuDevice.h>
#include "Render/GpuLinearHalves.h"
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Window/FrameKit.h>

#include <doctest/doctest.h>

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "../Unverified.h"

#pragma clang diagnostic ignored "-Wlanguage-extension-token"

using namespace Glassier;

namespace {

struct Rig {
    std::shared_ptr<Platform::GpuDevice> device;
    std::unique_ptr<Platform::WindowRenderer> window;
    std::unique_ptr<Platform::GpuLinearHalves> halves;
    std::unique_ptr<Platform::GpuSurface> tile;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;

    bool Open(int width, int height) {
        std::string error;
        device = Platform::GpuDevice::Create(nullptr, &error);
        if (!device) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        window = Platform::WindowRenderer::Create(device, &error);
        if (!window) {
            Unverified() << "NOT VERIFIED: the window renderer (" << error << ")\n";
            return false;
        }
        halves = Platform::GpuLinearHalves::Create(device, &error);
        REQUIRE_MESSAGE(halves != nullptr, error);
        REQUIRE_MESSAGE(window->Resize(width, height, &error), error);
        tile = Platform::GpuSurface::Create(device, Platform::WindowRenderer::kTileWidth, Platform::WindowRenderer::kTileHeight, &error);
        REQUIRE_MESSAGE(tile != nullptr, error);
        D3D11_TEXTURE2D_DESC description {};
        tile->Texture()->GetDesc(&description);
        description.Usage = D3D11_USAGE_STAGING;
        description.BindFlags = 0;
        description.MiscFlags = 0;
        description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        REQUIRE(SUCCEEDED(device->D3D11()->CreateTexture2D(&description, nullptr, &staging)));
        return true;
    }

    // `bytes` (B, G, R, A per texel) are the destination's texels.
    void Fill(const std::vector<std::uint8_t>& bytes, int width, int height) {
        std::string error;
        Render::Context& context = window->Context();
        Render::Frame* frame = context.BeginFrame(&error);
        REQUIRE_MESSAGE(frame != nullptr, error);
        const std::optional<Render::BufferRange> range = frame->Allocate(Render::Arena::Staging, bytes.size(), 4);
        REQUIRE(range.has_value());
        std::memcpy(frame->Bytes(*range).data(), bytes.data(), bytes.size());
        REQUIRE(frame->CopyToSurface(*range, window->Destination(), {0, 0, width, height}));
        REQUIRE_MESSAGE(context.EndFrame(Render::FrameEnd::Wait, &error), error);
    }

    // The half texels (four 16-bit words a pixel) of `rect`, converted in tiles from the rectangle's own origin.
    std::vector<std::uint16_t> HandOff(const Render::Bounds& rect, int shadow = -1) {
        std::vector<std::uint16_t> out(4 * static_cast<std::size_t>(rect.w) * static_cast<std::size_t>(rect.h));
        std::string error;
        for (int y = 0; y < rect.h; y += Platform::WindowRenderer::kTileHeight)
            for (int x = 0; x < rect.w; x += Platform::WindowRenderer::kTileWidth) {
                const Render::Bounds part {rect.x + x, rect.y + y, std::min(Platform::WindowRenderer::kTileWidth, rect.w - x),
                                           std::min(Platform::WindowRenderer::kTileHeight, rect.h - y)};
                const bool handed = shadow >= 0 ? window->HandOffShadowed(shadow, part, *tile, &error) : window->HandOff(part, *tile, &error);
                REQUIRE_MESSAGE(handed, error);
                REQUIRE_MESSAGE(tile->CopyTo(staging.Get(), 0, 0, &error), error);
                D3D11_MAPPED_SUBRESOURCE mapped {};
                REQUIRE(SUCCEEDED(device->D3D11Context()->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
                for (int row = 0; row < part.h; ++row)
                    std::memcpy(out.data() + 4 * (static_cast<std::size_t>(y + row) * rect.w + x),
                                static_cast<const std::uint8_t*>(mapped.pData) + mapped.RowPitch * static_cast<std::size_t>(row),
                                8 * static_cast<std::size_t>(part.w));
                device->D3D11Context()->Unmap(staging.Get(), 0);
            }
        return out;
    }
};

// LinearHalves' half texels of floats, as 16-bit words a pixel.
std::vector<std::uint16_t> Reference(Platform::GpuLinearHalves& halves, const std::vector<float>& rgba) {
    std::vector<std::uint32_t> words;
    std::string error;
    REQUIRE_MESSAGE(halves.ConvertWords(rgba, words, &error), error);
    std::vector<std::uint16_t> out(2 * words.size());
    std::memcpy(out.data(), words.data(), 4 * words.size());
    return out;
}

std::vector<std::uint8_t> RandomBytes(int width, int height, unsigned seed) {
    std::mt19937 random(seed);
    std::vector<std::uint8_t> bytes(4 * static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    for (std::uint8_t& b : bytes) b = static_cast<std::uint8_t>(random() & 255);
    return bytes;
}

// The floats of BGRA bytes, as k / 255 in the image's R, G, B, A order.
std::vector<float> FloatsOf(const std::vector<std::uint8_t>& bytes) {
    std::vector<float> rgba(bytes.size());
    for (std::size_t i = 0; i < bytes.size(); i += 4) {
        rgba[i] = static_cast<float>(bytes[i + 2]) / 255.0f;
        rgba[i + 1] = static_cast<float>(bytes[i + 1]) / 255.0f;
        rgba[i + 2] = static_cast<float>(bytes[i]) / 255.0f;
        rgba[i + 3] = static_cast<float>(bytes[i + 3]) / 255.0f;
    }
    return rgba;
}

std::size_t Differences(const std::vector<std::uint16_t>& a, const std::vector<std::uint16_t>& b) {
    REQUIRE(a.size() == b.size());
    std::size_t wrong = 0;
    for (std::size_t i = 0; i < a.size(); i += 4) wrong += std::memcmp(a.data() + i, b.data() + i, 8) != 0;
    return wrong;
}

} // namespace

TEST_CASE("the hand-off: DestinationHalves equals LinearHalves on the same values") {
    constexpr int kSide = 256;
    Rig rig;
    if (!rig.Open(kSide, kSide)) return;
    // Every level of colour over every alpha (a pixel at (c, a)), premultiplied, then random bytes, premultiplied or not.
    std::vector<std::uint8_t> bytes(4 * kSide * kSide);
    for (int a = 0; a < kSide; ++a)
        for (int c = 0; c < kSide; ++c) {
            std::uint8_t* p = bytes.data() + 4 * (static_cast<std::size_t>(a) * kSide + c);
            p[2] = static_cast<std::uint8_t>(c * a / 255);
            p[1] = static_cast<std::uint8_t>(((c * 7 + 3) % 256) * a / 255);
            p[0] = static_cast<std::uint8_t>((255 - c) * a / 255);
            p[3] = static_cast<std::uint8_t>(a);
        }
    rig.Fill(bytes, kSide, kSide);
    CHECK(Differences(rig.HandOff({0, 0, kSide, kSide}), Reference(*rig.halves, FloatsOf(bytes))) == 0);
    const std::vector<std::uint8_t> random = RandomBytes(kSide, kSide, 1213);
    rig.Fill(random, kSide, kSide);
    CHECK(Differences(rig.HandOff({0, 0, kSide, kSide}), Reference(*rig.halves, FloatsOf(random))) == 0);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("the hand-off: the corner squares are multiplied by the mask") {
    constexpr int kWidth = 200, kHeight = 150;
    constexpr double kScale = 1.0;
    Rig rig;
    if (!rig.Open(kWidth, kHeight)) return;
    const Image mask = Material::CornerMaskImage(kScale);
    rig.window->SetCorner(&mask, (mask.width - 1) / 2);
    const std::vector<std::uint8_t> bytes = RandomBytes(kWidth, kHeight, 77);
    rig.Fill(bytes, kWidth, kHeight);
    // The same floats, each channel multiplied by the body mask's row, then converted.
    std::vector<float> rgba = FloatsOf(bytes);
    std::vector<float> row(kWidth);
    for (int y = 0; y < kHeight; ++y) {
        Material::BodyMaskRow(kWidth, kHeight, kScale, y, row.data());
        for (int x = 0; x < kWidth; ++x)
            for (int c = 0; c < 4; ++c) rgba[4 * (static_cast<std::size_t>(y) * kWidth + x) + c] *= row[static_cast<std::size_t>(x)];
    }
    CHECK(Differences(rig.HandOff({0, 0, kWidth, kHeight}), Reference(*rig.halves, rgba)) == 0);
    // The mask does cut the corner: its first pixel is transparent.
    CHECK(rgba[3] == 0.0f);
    // Without a corner (full screen) the same destination is not cut.
    rig.window->SetCorner(nullptr, 0);
    CHECK(Differences(rig.HandOff({0, 0, kWidth, kHeight}), Reference(*rig.halves, FloatsOf(bytes))) == 0);
}

TEST_CASE("the hand-off: the tiles of a damage's bounds equal the same rectangle of a whole conversion, bit for bit") {
    constexpr int kWidth = 2200, kHeight = 700;
    Rig rig;
    if (!rig.Open(kWidth, kHeight)) return;
    const Image mask = Material::CornerMaskImage(1.0);
    rig.window->SetCorner(&mask, (mask.width - 1) / 2);
    rig.Fill(RandomBytes(kWidth, kHeight, 5), kWidth, kHeight);
    const std::vector<std::uint16_t> whole = rig.HandOff({0, 0, kWidth, kHeight});
    // A rectangle that crosses the 2048 x 512 tile in both directions, one that touches the top-left corner square, one the
    // bottom-right, and a small one inside.
    for (const Render::Bounds rect : {Render::Bounds {100, 50, 2050, 600}, Render::Bounds {0, 0, 300, 200}, Render::Bounds {1900, 500, 300, 200},
                                      Render::Bounds {33, 21, 17, 9}}) {
        INFO("rect " << rect.x << " " << rect.y << " " << rect.w << " " << rect.h);
        const std::vector<std::uint16_t> part = rig.HandOff(rect);
        std::vector<std::uint16_t> expected(4 * static_cast<std::size_t>(rect.w) * rect.h);
        for (int y = 0; y < rect.h; ++y)
            std::memcpy(expected.data() + 4 * static_cast<std::size_t>(y) * rect.w, whole.data() + 4 * (static_cast<std::size_t>(rect.y + y) * kWidth + rect.x),
                        8 * static_cast<std::size_t>(rect.w));
        CHECK(Differences(part, expected) == 0);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("the hand-off: opaque texels, every byte in every channel, are LinearHalves' bits") {
    Rig rig;
    constexpr int kWidth = 256, kHeight = 64;
    if (!rig.Open(kWidth, kHeight)) return;
    std::vector<std::uint8_t> bytes = RandomBytes(kWidth, kHeight, 11);
    for (int i = 0; i < kWidth * kHeight; ++i) {
        std::uint8_t* p = bytes.data() + 4 * static_cast<std::size_t>(i);
        if (i < 3 * 256) p[0] = p[1] = p[2] = 0, p[i / 256] = static_cast<std::uint8_t>(i % 256);
        p[3] = 255;
    }
    rig.Fill(bytes, kWidth, kHeight);
    CHECK(Differences(rig.HandOff({0, 0, kWidth, kHeight}), Reference(*rig.halves, FloatsOf(bytes))) == 0);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

namespace {

// A nine-part shadow of random pieces, the centre and one corner transparent (not shown), as a window's is.
Window::NinePatch RandomPatch(unsigned seed, int left, int top, int right, int bottom) {
    Window::NinePatch patch;
    patch.capLeft = left, patch.capTop = top, patch.capRight = right, patch.capBottom = bottom;
    const int sizes[9][2] = {{left, top}, {right, top}, {left, bottom}, {right, bottom}, {1, top}, {1, bottom}, {left, 1}, {right, 1}, {1, 1}};
    std::mt19937 random(seed);
    for (std::size_t i = 0; i < 9; ++i) {
        if (i == 1 || i == 8) continue;
        patch.pieces[i] = Image::Make(sizes[i][0], sizes[i][1]);
        for (std::size_t p = 0; p < patch.pieces[i].rgba.size(); p += 4) {
            const float alpha = static_cast<float>(random() % 4096) / 4095.0f;
            for (std::size_t c = 0; c < 3; ++c) patch.pieces[i].rgba[p + c] = alpha * static_cast<float>(random() % 4096) / 4095.0f;
            patch.pieces[i].rgba[p + 3] = alpha;
        }
    }
    return patch;
}

} // namespace

TEST_CASE("the hand-off: the window over its shadow is the CPU's composition of the two, bit for bit") {
    constexpr int kWidth = 2100, kHeight = 560;   // across the tile in both directions
    Rig rig;
    if (!rig.Open(kWidth, kHeight)) return;
    const Image mask = Material::CornerMaskImage(1.0);
    // Opaque texels, as most of a window is, and one in four of any bytes.
    std::vector<std::uint8_t> bytes = RandomBytes(kWidth, kHeight, 31);
    for (std::size_t i = 0; i < bytes.size(); i += 4)
        if (i / 4 % 4 != 0) bytes[i + 3] = 255;
    rig.Fill(bytes, kWidth, kHeight);
    for (const unsigned seed : {3u, 4u, 5u}) {   // the second shadow takes the first one's place, the third is the other state's
        CAPTURE(seed);
        const bool corner = seed == 3u;
        rig.window->SetCorner(corner ? &mask : nullptr, corner ? (mask.width - 1) / 2 : 0);
        const Window::NinePatch patch = RandomPatch(seed, 90, 70 + static_cast<int>(seed), 95, 110);
        const Platform::WindowRenderer::ShadowMargins margins {40, 25, 41, 60};
        std::string error;
        REQUIRE_MESSAGE(rig.window->SetShadow(seed == 5u ? 1 : 0, patch, margins, &error), error);
        const int width = kWidth + margins.left + margins.right, height = kHeight + margins.top + margins.bottom;
        Image body = Image::Make(kWidth, kHeight);
        body.rgba = FloatsOf(bytes);
        if (corner) {
            std::vector<float> row(kWidth);
            for (int y = 0; y < kHeight; ++y) {
                Material::BodyMaskRow(kWidth, kHeight, 1.0, y, row.data());
                for (int x = 0; x < kWidth; ++x)
                    for (int c = 0; c < 4; ++c) body.Pixel(x, y)[c] *= row[static_cast<std::size_t>(x)];
            }
        }
        Image expected = Window::ComposeNinePatch(patch, width, height);
        CompositeOver(expected, body, margins.left, margins.top);
        CHECK(Differences(rig.HandOff({0, 0, width, height}, seed == 5u ? 1 : 0), Reference(*rig.halves, expected.rgba)) == 0);
    }
    // The other state's shadow left the first state's as it was.
    const std::vector<std::uint16_t> first = rig.HandOff({0, 0, 300, 200}, 0);
    CHECK(Differences(first, rig.HandOff({0, 0, 300, 200}, 1)) != 0);
    // A layer smaller than the shadow's corners together has no shadow to show.
    std::string error;
    REQUIRE_MESSAGE(rig.window->SetShadow(0, RandomPatch(5, 1200, 70, 1200, 70), {40, 25, 41, 60}, &error), error);
    CHECK_FALSE(rig.window->HandOffShadowed(0, {0, 0, 64, 64}, *rig.tile, &error));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("the hand-off: a tile of a monitor in HDR takes the colour at the monitor's white, the alpha as it is") {
    constexpr int kSide = 256;
    constexpr double kWhite = 2.5;
    Rig rig;
    if (!rig.Open(kSide, kSide)) return;
    rig.Fill(RandomBytes(kSide, kSide, 11u), kSide, kSide);
    const std::vector<std::uint16_t> plain = rig.HandOff({0, 0, kSide, kSide});
    rig.tile->SetWhite(kWhite);
    const std::vector<std::uint16_t> lit = rig.HandOff({0, 0, kSide, kSide});
    const auto value = [](std::uint16_t h) {
        const int exponent = h >> 10 & 31;
        return exponent == 0 ? std::ldexp(h & 1023, -24) : std::ldexp(1024 + (h & 1023), exponent - 25);
    };
    std::size_t wrong = 0, alphas = 0;
    for (std::size_t i = 0; i < plain.size(); ++i) {
        if (i % 4 == 3) alphas += lit[i] != plain[i];
        else wrong += std::abs(value(lit[i]) - value(plain[i]) * kWhite) > std::max(value(lit[i]) / 1024.0, std::ldexp(1.0, -24));
    }
    CHECK(wrong == 0);
    CHECK(alphas == 0);
    rig.tile->SetWhite(1.0);
    CHECK(Differences(rig.HandOff({0, 0, kSide, kSide}), plain) == 0);
    CHECK(Platform::GetValidationCounts().errors == 0);
}
