// The present's conversion on the GPU (Platform::GpuLinearHalves, Material/Kernels/LinearHalves.glsl) against the CPU's
// ToHalfFloatLinearPremultiplied it replaces, bit for bit:
//   - the conversion: pixels of every 8-bit level of colour over every 8-bit alpha, random premultiplied and unclamped floats,
//     the specials crossed with each other, and random words.
//   - Convert: a rectangle of an image into a GpuSurface at an offset, read back on the D3D11 side, the texels around it kept.
#include "Material/ImageOps.h"
#include <Glassier/Render/GpuDevice.h>
#include "Render/GpuLinearHalves.h"
#include <Glassier/Render/GpuSurface.h>

#include <doctest/doctest.h>

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <limits>
#include <memory>
#include <random>
#include <string>
#include <vector>
#include "../Unverified.h"

// IID_PPV_ARGS expands to __uuidof, a Microsoft extension token that -Wpedantic flags.
#pragma clang diagnostic ignored "-Wlanguage-extension-token"

using namespace Glassier;

namespace {

std::shared_ptr<Platform::GpuDevice> Device() {
    std::string error;
    auto device = Platform::GpuDevice::Create(nullptr, &error);
    if (!device) Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
    return device;
}

std::unique_ptr<Platform::GpuLinearHalves> Halves(const std::shared_ptr<Platform::GpuDevice>& device) {
    std::string error;
    auto halves = Platform::GpuLinearHalves::Create(device, &error);
    if (!halves) Unverified() << "NOT VERIFIED: the present's conversion on the GPU (" << error << ")\n";
    return halves;
}

std::uint32_t Bits(float value) { return std::bit_cast<std::uint32_t>(value); }
float FloatOf(std::uint32_t bits) { return std::bit_cast<float>(bits); }

// Floats every operation meets at its edges.
std::vector<float> Specials() {
    constexpr float kMax = std::numeric_limits<float>::max();
    constexpr float kDenormal = std::numeric_limits<float>::denorm_min();
    std::vector<float> values {0.0f, -0.0f, 1.0f, std::nextafter(1.0f, 2.0f), std::nextafter(1.0f, 0.0f), kDenormal, -kDenormal,
                               1e-40f, -1e-40f, 3e-39f, std::numeric_limits<float>::min(), -std::numeric_limits<float>::min(), kMax, -kMax,
                               0.5f, 2.0f, -1.0f, 0.04045f, std::nextafter(0.04045f, 1.0f), std::nextafter(0.04045f, 0.0f),
                               -0.04045f, 12.92f, 1.055f, 0.055f, 1e-30f, 1e30f, 65504.0f, 65520.0f, 1.0f / 3.0f, 6e-8f, 3e-8f,
                               std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(),
                               FloatOf(0x7FC00000u), FloatOf(0xFFC00000u), FloatOf(0x7F800001u), FloatOf(0xFFA00001u),
                               FloatOf(0x7FC12345u), FloatOf(0x00400000u), FloatOf(0x007FFFFFu), FloatOf(0x80000001u)};
    for (int k = 0; k <= 255; k += 17) values.push_back(static_cast<float>(k) / 255.0f);
    return values;
}

// The CPU's half texel words of `rgba` (ToHalfFloatLinearPremultiplied, two words per pixel as the kernel writes them).
std::vector<std::uint32_t> CpuTexels(const std::vector<float>& rgba) {
    Image image = Image::Make(static_cast<int>(rgba.size() / 4), 1);
    image.rgba = rgba;
    std::vector<std::uint16_t> halves(rgba.size());
    ToHalfFloatLinearPremultiplied(image, halves.data());
    std::vector<std::uint32_t> words(rgba.size() / 2);
    for (std::size_t i = 0; i < words.size(); ++i) words[i] = halves[2 * i] | (std::uint32_t {halves[2 * i + 1]} << 16);
    return words;
}

// Pixels compared word for word; the first differences printed.
int CompareTexels(const std::vector<float>& rgba, const std::vector<std::uint32_t>& gpu, const std::vector<std::uint32_t>& cpu) {
    int wrong = 0;
    for (std::size_t i = 0; i < cpu.size(); ++i) {
        if (gpu[i] == cpu[i]) continue;
        if (++wrong <= 8) {
            const std::size_t p = i / 2;
            std::printf("pixel %zu (%08X %08X %08X %08X) word %zu: gpu %08X cpu %08X\n", p, Bits(rgba[4 * p]), Bits(rgba[4 * p + 1]),
                        Bits(rgba[4 * p + 2]), Bits(rgba[4 * p + 3]), i % 2, gpu[i], cpu[i]);
        }
    }
    return wrong;
}

} // namespace

TEST_CASE("the present's conversion on the GPU: the half texels are ToHalfFloatLinearPremultiplied's, bit for bit") {
    const auto device = Device();
    if (!device) return;
    const auto halves = Halves(device);
    if (!halves) return;
    std::vector<float> rgba;
    // Every 8-bit level of colour (three channels from it) over every 8-bit alpha.
    for (int a = 0; a <= 255; ++a)
        for (int c = 0; c <= 255; ++c)
            rgba.insert(rgba.end(), {static_cast<float>(c) / 255.0f, static_cast<float>((c * 7 + 3) % 256) / 255.0f,
                                     static_cast<float>(c * a / 255) / 255.0f, static_cast<float>(a) / 255.0f});
    // The specials crossed with each other, as a channel over an alpha.
    const std::vector<float> specials = Specials();
    for (float c : specials)
        for (float a : specials) rgba.insert(rgba.end(), {c, -c, a * 0.5f, a});
    std::mt19937 random(9122026);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f), wide(-0.5f, 1.5f);
    std::uniform_int_distribution<std::uint32_t> word;
    for (int i = 0; i < 60000; ++i) {
        const float a = i % 5 == 0 ? 1.0f : unit(random);
        rgba.insert(rgba.end(), {unit(random) * a, unit(random) * a, unit(random) * a, a});
    }
    for (int i = 0; i < 30000; ++i) rgba.insert(rgba.end(), {wide(random), wide(random), wide(random), wide(random)});
    for (int i = 0; i < 30000; ++i) rgba.insert(rgba.end(), {FloatOf(word(random)), FloatOf(word(random)), FloatOf(word(random)), FloatOf(word(random))});
    // Runs of equal pixels (the CPU converts a run once).
    for (int i = 0; i < 64; ++i) rgba.insert(rgba.end(), {0.25f, 0.5f, 0.125f, 0.75f});

    std::vector<std::uint32_t> gpu;
    std::string error;
    REQUIRE_MESSAGE(halves->ConvertWords(rgba, gpu, &error), error);
    CHECK(CompareTexels(rgba, gpu, CpuTexels(rgba)) == 0);
}

TEST_CASE("the present's conversion on the GPU: Convert writes a rectangle into a surface at an offset and keeps the rest") {
    const auto device = Device();
    if (!device) return;
    const auto halves = Halves(device);
    if (!halves) return;
    std::string error;
    constexpr int kWidth = 97, kHeight = 61;
    auto surface = Platform::GpuSurface::Create(device, kWidth, kHeight, &error);
    REQUIRE_MESSAGE(surface != nullptr, error);
    std::mt19937 random(1209);
    std::uniform_real_distribution<float> unit(0.0f, 1.0f);
    const auto imageOf = [&](int width, int height) {
        Image image = Image::Make(width, height);
        for (std::size_t i = 0; i < image.rgba.size(); i += 4) {
            const float a = unit(random);
            image.rgba[i] = unit(random) * a, image.rgba[i + 1] = unit(random) * a, image.rgba[i + 2] = unit(random) * a, image.rgba[i + 3] = a;
        }
        return image;
    };
    // The whole surface first, then a rectangle of another image over it at an offset: twice, so both slots are used.
    const Image first = imageOf(kWidth, kHeight);
    REQUIRE_MESSAGE(halves->Convert(first, 0, 0, kWidth, kHeight, *surface, 0, 0, &error), error);
    const Image second = imageOf(70, 50);
    constexpr int kX = 11, kY = 7, kW = 40, kH = 29, kToX = 50, kToY = 30;
    REQUIRE_MESSAGE(halves->Convert(second, kX, kY, kW, kH, *surface, kToX, kToY, &error), error);
    REQUIRE_MESSAGE(halves->Convert(second, kX, kY, kW, kH, *surface, kToX, kToY, &error), error);

    // The texels read back through a D3D11 staging texture, after the surface's last Render.
    ID3D11Device5* d3d = device->D3D11();
    ID3D11DeviceContext4* context = device->D3D11Context();
    D3D11_TEXTURE2D_DESC description {};
    surface->Texture()->GetDesc(&description);
    description.Usage = D3D11_USAGE_STAGING;
    description.BindFlags = 0;
    description.MiscFlags = 0;
    description.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
    Microsoft::WRL::ComPtr<ID3D11Texture2D> staging;
    REQUIRE(SUCCEEDED(d3d->CreateTexture2D(&description, nullptr, &staging)));
    REQUIRE_MESSAGE(surface->CopyTo(staging.Get(), 0, 0, &error), error);
    D3D11_MAPPED_SUBRESOURCE mapped {};
    REQUIRE(SUCCEEDED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)));
    std::vector<std::uint16_t> expected(4 * static_cast<std::size_t>(kWidth) * kHeight);
    ToHalfFloatLinearPremultiplied(first, expected.data());
    std::vector<std::uint16_t> part(4 * static_cast<std::size_t>(kW) * kH);
    ToHalfFloatLinearPremultipliedRegion(second, kX, kY, kW, kH, part.data(), 1);
    for (int y = 0; y < kH; ++y)
        std::copy_n(part.data() + 4 * static_cast<std::size_t>(y) * kW, 4 * kW,
                    expected.data() + 4 * (static_cast<std::size_t>(kToY + y) * kWidth + kToX));
    int wrong = 0;
    for (int y = 0; y < kHeight; ++y) {
        const auto* row = reinterpret_cast<const std::uint16_t*>(static_cast<const std::uint8_t*>(mapped.pData) + mapped.RowPitch * static_cast<std::size_t>(y));
        wrong += std::memcmp(row, expected.data() + 4 * static_cast<std::size_t>(y) * kWidth, 8 * static_cast<std::size_t>(kWidth)) != 0;
    }
    context->Unmap(staging.Get(), 0);
    CHECK(wrong == 0);
}

TEST_CASE("the present's conversion on the GPU: a conversion after Prepare allocates no memory") {
    const auto device = Device();
    if (!device) return;
    const auto halves = Halves(device);
    if (!halves) return;
    std::string error;
    constexpr int kWidth = 2048, kHeight = 512;
    REQUIRE_MESSAGE(halves->Prepare(std::size_t {kWidth} * kHeight, &error), error);
    const std::uint64_t warmed = halves->Stats().memoryAllocations;
    std::unique_ptr<Platform::GpuSurface> surfaces[2];
    for (auto& surface : surfaces) {
        surface = Platform::GpuSurface::Create(device, kWidth, kHeight, &error);
        REQUIRE_MESSAGE(surface != nullptr, error);
    }
    // The compositor's target: a D3D11 texture each surface is copied into after its conversion.
    D3D11_TEXTURE2D_DESC description {};
    surfaces[0]->Texture()->GetDesc(&description);
    Microsoft::WRL::ComPtr<ID3D11Texture2D> target;
    REQUIRE(SUCCEEDED(device->D3D11()->CreateTexture2D(&description, nullptr, &target)));
    Image tile = Image::Make(kWidth, kHeight);
    for (std::size_t i = 0; i < tile.rgba.size(); i += 4) tile.rgba[i] = tile.rgba[i + 3] = static_cast<float>(i % 251) / 251.0f;
    for (int k = 0; k < 8; ++k) {
        Platform::GpuSurface& surface = *surfaces[k % 2];
        REQUIRE_MESSAGE(halves->Convert(tile, 0, 0, kWidth, kHeight, surface, 0, 0, &error), error);
        REQUIRE_MESSAGE(surface.CopyRegionTo(target.Get(), 0, 0, 0, 0, kWidth, kHeight, &error), error);
    }
    CHECK(halves->Stats().memoryAllocations == warmed);
    CHECK(Platform::GetValidationCounts().errors == 0);
}
