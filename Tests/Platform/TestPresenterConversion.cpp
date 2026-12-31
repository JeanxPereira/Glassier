#include "Material/ImageOps.h"
#include <Glassier/Window/Frame.h>
#include <Glassier/Window/Presenter.h>

#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <vector>

#include <doctest/doctest.h>

using namespace Glassier;

TEST_CASE("Presenter staging conversion gives exact half bit patterns") {
    // Pixel 0 opaque white; pixel 1 black with alpha 0.5, premultiplied so its colour is zero.
    // binary16: 1.0 is 0x3C00, 0.5 is 0x3800, 0.0 is 0x0000.
    Image image = Image::Make(2, 1);
    float* white = image.Pixel(0, 0);
    white[0] = white[1] = white[2] = white[3] = 1.0f;
    image.Pixel(1, 0)[3] = 0.5f;

    const std::vector<std::uint16_t> staging = Platform::StagingFromImage(image);
    REQUIRE(staging.size() == 8);
    CHECK(staging[0] == 0x3C00);
    CHECK(staging[1] == 0x3C00);
    CHECK(staging[2] == 0x3C00);
    CHECK(staging[3] == 0x3C00);
    CHECK(staging[4] == 0x0000);
    CHECK(staging[5] == 0x0000);
    CHECK(staging[6] == 0x0000);
    CHECK(staging[7] == 0x3800);
}

// A piece uploaded again converts only the pixels that changed: the staging made from the last one's, those pixels converted,
// is StagingFromImage of the new image, bit for bit, whatever changed (single pixels, runs, whole rows, a pixel's sign of zero).
TEST_CASE("Presenter staging: restaged from the last image, only the changed pixels converted, it is StagingFromImage's") {
    constexpr int kW = 37, kH = 23;
    Image before = Image::Make(kW, kH);
    for (std::size_t i = 0; i < before.rgba.size(); ++i) before.rgba[i] = static_cast<float>((i * 7919) % 1009) / 1008.0f;
    for (int y = 0; y < kH; ++y)
        for (int x = 0; x < kW; ++x) before.Pixel(x, y)[3] = (x + y) % 5 == 0 ? 0.0f : 1.0f;
    Image now = before;
    now.Pixel(0, 0)[1] = 0.25f;
    now.Pixel(kW - 1, 0)[2] = 0.75f;
    for (int x = 5; x < 19; ++x) now.Pixel(x, 4)[0] = 0.125f * static_cast<float>(x % 8);
    for (int x = 0; x < kW; ++x) now.Pixel(x, 9)[3] = 0.5f;
    now.Pixel(3, 12)[0] = -0.0f;
    now.Pixel(20, kH - 1)[3] = 0.0f;
    std::vector<std::uint16_t> staging = Platform::StagingFromImage(before);
    Platform::RestageChangedPixels(before, now, staging);
    CHECK(staging == Platform::StagingFromImage(now));
}

TEST_CASE("The one-pass staging conversion is the two-pass conversion, bit for bit") {
    // A painted shadow, and an image of runs and special values.
    std::vector<Image> images;
    std::string error;
    Window::FrameLayers layers;
    REQUIRE_MESSAGE(Window::PaintFrameShadow({333, 207, 1.0, Appearance::Light, ActiveState::Active}, layers, &error), error);
    images.push_back(layers.shadow);
    Image odd = Image::Make(37, 5);
    const float values[] = {0.0f, -0.0f, 1.0f, 0.5f, 0.04045f, 1.0e-8f, 3.0e-5f, 70000.0f, -0.25f,
                            std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()};
    for (std::size_t i = 0; i < odd.rgba.size(); ++i) {
        odd.rgba[i] = values[(i / 3 + i * 7) % std::size(values)];
        if (i % 40 > 20) odd.rgba[i] = i >= 4 ? odd.rgba[i - 4] : 0.0f; // runs of equal pixels
    }
    images.push_back(odd);
    for (const Image& image : images) {
        const std::vector<std::uint16_t> twoPass = ToHalfFloatRgba(ToLinearPremultiplied(image));
        const std::vector<std::uint16_t> onePass = Platform::StagingFromImage(image);
        CHECK(onePass.size() == twoPass.size());
        CHECK(std::memcmp(onePass.data(), twoPass.data(), twoPass.size() * sizeof(std::uint16_t)) == 0);
    }
}
