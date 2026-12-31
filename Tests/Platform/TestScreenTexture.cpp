// The desktop's picture on its way to a layer's contents: what D3D11 wrote into a shared surface, taken by the context without the CPU.
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Kernel.h>
#include <GlassierParityKernels.h>

#include <doctest/doctest.h>

#include <windows.h>
#include <d3d11_4.h>
#include <wrl/client.h>

#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <string>
#include <vector>
#include "../Unverified.h"

#pragma clang diagnostic ignored "-Wlanguage-extension-token"

using namespace Glassier;
using Microsoft::WRL::ComPtr;

namespace {

constexpr int kWidth = 70, kHeight = 9;

std::uint16_t Half(float v) {
    // Positive, normal or zero: all this test writes.
    if (v == 0.0f) return 0;
    int exponent = 0;
    const float mantissa = std::frexp(v, &exponent);
    return static_cast<std::uint16_t>(((exponent + 14) << 10) | (static_cast<int>(std::lround(mantissa * 2048.0f)) - 1024));
}

double Linear(double encoded) { return encoded <= 0.04045 ? encoded / 12.92 : std::pow((encoded + 0.055) / 1.055, 2.4); }

} // namespace

TEST_CASE("the desktop's picture as a texture: sRGB bytes as they are, linear halves encoded under their white") {
    std::string error;
    std::shared_ptr<Platform::GpuDevice> gpu = Platform::GpuDevice::Create(nullptr, &error);
    if (!gpu) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    std::unique_ptr<Render::Context> context = Render::Context::Create(gpu, &error);
    REQUIRE_MESSAGE(context != nullptr, error);
    const auto level = [](int x, int y, int channel) { return (x * 3 + y * 7 + channel * 40) % 256; };
    for (const bool halves : {false, true}) {
        const double white = halves ? 2.5 : 1.0;
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kWidth) * kHeight * (halves ? 8 : 4));
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * kWidth + x;
                for (int c = 0; c < 3; ++c) {
                    if (halves) reinterpret_cast<std::uint16_t*>(bytes.data())[i * 4 + c] = Half(static_cast<float>(Linear(level(x, y, c) / 255.0) * white));
                    else bytes[i * 4 + (2 - c)] = static_cast<std::uint8_t>(level(x, y, c));
                }
            }
        D3D11_TEXTURE2D_DESC description{};
        description.Width = kWidth, description.Height = kHeight, description.MipLevels = description.ArraySize = 1;
        description.Format = halves ? DXGI_FORMAT_R16G16B16A16_FLOAT : DXGI_FORMAT_B8G8R8A8_UNORM;
        description.SampleDesc = {1, 0};
        const D3D11_SUBRESOURCE_DATA data{bytes.data(), static_cast<UINT>(kWidth * (halves ? 8 : 4)), 0};
        ComPtr<ID3D11Texture2D> picture;
        REQUIRE(SUCCEEDED(gpu->D3D11()->CreateTexture2D(&description, &data, &picture)));
        std::unique_ptr<Platform::GpuSurface> surface =
            Platform::GpuSurface::Create(gpu, kWidth, kHeight, &error, halves ? Platform::GpuSurface::Kind::Piece : Platform::GpuSurface::Kind::Screen);
        REQUIRE_MESSAGE(surface != nullptr, error);
        Render::Texture* texture = context->CreateTexture({kWidth, kHeight, Render::PixelFormat::Bgra8Unorm, 1}, &error);
        REQUIRE_MESSAGE(texture != nullptr, error);
        // Twice: the second picture waits for the first one's read.
        for (int turn = 0; turn < 2; ++turn) {
            REQUIRE_MESSAGE(surface->CopyFrom(picture.Get(), 0, 0, &error), error);
            REQUIRE_MESSAGE(context->UpdateTextureFrom(texture, *surface, white, &error), error);
        }
        std::vector<float> rgba;
        REQUIRE_MESSAGE(context->ReadBack(context->ImageOf(texture), 0, {0, 0, kWidth, kHeight}, rgba, &error), error);
        int off = 0;
        for (int y = 0; y < kHeight; ++y)
            for (int x = 0; x < kWidth; ++x)
                for (int c = 0; c < 3; ++c)
                    off += std::abs(std::lround(rgba[(static_cast<std::size_t>(y) * kWidth + x) * 4 + c] * 255.0f) - level(x, y, c)) > (halves ? 1 : 0);
        CHECK(off == 0);
        if (halves) CHECK(rgba[3] == 1.0f);
        // The same picture again is no change; one texel of another is a box of one, wherever the part begins.
        std::vector<Render::Bounds> parts{{1, 1, 1, 1}};
        REQUIRE_MESSAGE(context->UpdateTextureFrom(texture, *surface, white, {2, 1, kWidth - 2, kHeight - 1}, &parts, &error), error);
        CHECK(parts.empty());
        std::vector<std::uint8_t> black(halves ? 8 : 4, 0);
        const D3D11_BOX spot{5, 3, 0, 6, 4, 1};
        gpu->D3D11Context()->UpdateSubresource(picture.Get(), 0, &spot, black.data(), 64, 0);
        REQUIRE_MESSAGE(surface->CopyFrom(picture.Get(), 0, 0, {4, 2, 4, 4}, &error), error);
        REQUIRE_MESSAGE(context->UpdateTextureFrom(texture, *surface, white, {4, 2, 4, 4}, &parts, &error), error);
        REQUIRE(parts.size() == 1);
        const Render::Bounds box = parts[0];
        CHECK(box.x == 5);
        CHECK(box.y == 3);
        CHECK(box.w == 1);
        CHECK(box.h == 1);
        REQUIRE_MESSAGE(context->ReadBack(context->ImageOf(texture), 0, {5, 3, 2, 1}, rgba, &error), error);
        CHECK(rgba[0] == 0.0f);
        CHECK(std::lround(rgba[4] * 255.0f) == doctest::Approx(level(6, 3, 0)).epsilon(0.02));
        context->ReleaseTexture(texture);
        REQUIRE(context->Wait(&error));
    }
}

TEST_CASE("a picture of ten bits a channel as a texture, through a kernel of the program's") {
    std::string error;
    std::shared_ptr<Platform::GpuDevice> gpu = Platform::GpuDevice::Create(nullptr, &error);
    if (!gpu) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    std::unique_ptr<Render::Context> context = Render::Context::Create(gpu, &error);
    REQUIRE_MESSAGE(context != nullptr, error);
    static constexpr Render::KernelBinding kBindings[] = {{0, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage},
                                                          {1, Render::BindingKind::StorageBuffer, false, Render::BindingResource::Storage}};
    const std::uint32_t arguments[2] = {kWidth, kHeight};
    Render::Kernel kernel;
    kernel.name = "TestDeepTexels";
    kernel.compute = Glassier::ParityKernels::DeepTexelsComp();
    kernel.bindings = kBindings;
    kernel.constantBytes = sizeof arguments;
    const Render::KernelId id = Render::KernelRegistry::Register(kernel);
    const auto level = [](int x, int y, int channel) { return static_cast<std::uint32_t>(x * 13 + y * 31 + channel * 200) % 1024; };
    std::vector<std::uint32_t> words(static_cast<std::size_t>(kWidth) * kHeight);
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x) words[static_cast<std::size_t>(y) * kWidth + x] = level(x, y, 0) | level(x, y, 1) << 10 | level(x, y, 2) << 20;
    D3D11_TEXTURE2D_DESC description{};
    description.Width = kWidth, description.Height = kHeight, description.MipLevels = description.ArraySize = 1;
    description.Format = DXGI_FORMAT_R10G10B10A2_UNORM;
    description.SampleDesc = {1, 0};
    const D3D11_SUBRESOURCE_DATA data{words.data(), static_cast<UINT>(kWidth * 4), 0};
    ComPtr<ID3D11Texture2D> picture;
    REQUIRE(SUCCEEDED(gpu->D3D11()->CreateTexture2D(&description, &data, &picture)));
    std::unique_ptr<Platform::GpuSurface> surface = Platform::GpuSurface::Create(gpu, kWidth, kHeight, &error, Platform::GpuSurface::Kind::Deep);
    REQUIRE_MESSAGE(surface != nullptr, error);
    Render::Texture* texture = context->CreateTexture({kWidth, kHeight, Render::PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    REQUIRE_MESSAGE(surface->CopyFrom(picture.Get(), 0, 0, &error), error);
    CHECK_FALSE(context->UpdateTextureFrom(texture, *surface, 1.0, &error));
    REQUIRE_MESSAGE(context->UpdateTextureFrom(texture, *surface, id, std::as_bytes(std::span{arguments}), (kWidth + 7) / 8, (kHeight + 7) / 8, &error), error);
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context->ReadBack(context->ImageOf(texture), 0, {0, 0, kWidth, kHeight}, rgba, &error), error);
    int off = 0;
    for (int y = 0; y < kHeight; ++y)
        for (int x = 0; x < kWidth; ++x)
            for (int c = 0; c < 3; ++c)
                off += std::lround(rgba[(static_cast<std::size_t>(y) * kWidth + x) * 4 + c] * 255.0f) != static_cast<long>(level(x, y, c) >> 2);
    CHECK(off == 0);
    context->ReleaseTexture(texture);
    REQUIRE(context->Wait(&error));
}
