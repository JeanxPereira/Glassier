#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Window/Frame.h>

#include <Glassier/Window/FrameKit.h>
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/TitleBarMaterial.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>

using namespace Glassier;
using namespace Glassier::Window;

namespace {

// The size in pixels of a body of `points` at `scale`, rounded up so that the smallest body is not below its minimum.
int Px(double points, double scale) {
    return static_cast<int>(std::ceil(points * scale));
}

// How many pixels of `a` and `b` differ by more than FloatTolerance in any component. The painters compute each size on its own, so
// a pixel the stretch reuses can differ from the painted one by rounding in the last bits of a float; 1e-5 is a tenth of the
// 8-bit step in sRGB and well below what the half-float surface the pixels are shown on can tell apart.
constexpr float FloatTolerance = 1e-5f;

std::size_t Differing(const Image& a, const Image& b) {
    REQUIRE(a.width == b.width);
    REQUIRE(a.height == b.height);
    std::size_t count = 0;
    for (std::size_t i = 0; i < a.rgba.size(); i += 4) {
        for (std::size_t c = 0; c < 4; ++c) {
            if (std::fabs(a.rgba[i + c] - b.rgba[i + c]) > FloatTolerance) {
                ++count;
                break;
            }
        }
    }
    return count;
}
// The layers the painter makes for a body, the shadow with the body cut out as the host shows it.
FrameLayers Painted(int width, int height, double scale, Appearance appearance, ActiveState state) {
    std::string error;
    FrameLayers layers;
    REQUIRE_MESSAGE(PaintFrameShadow({width, height, scale, appearance, state}, layers, &error), error);
    CutBodyOutOfShadow(layers.shadow, width, height, scale, layers.marginPx);
    return layers;
}

} // namespace

TEST_CASE("The shadow layer of a frame equals its pieces stretched, at every size, in both appearances and states") {
    for (const double scale : {1.0, 1.25, 2.0}) {
        for (const Appearance appearance : {Appearance::Light, Appearance::Dark}) {
            for (const ActiveState state : {ActiveState::Active, ActiveState::Inactive}) {
                const FrameLayers reference = Painted(Px(420, scale), Px(420, scale), scale, appearance, state);
                NinePatch patch;
                std::string error;
                REQUIRE_MESSAGE(MakeShadowPatch(reference.shadow, &patch, &error), error);
                const double sizes[][2] = {{161, 161}, {162, 200}, {200, 161}, {333, 217}, {480, 300}, {640, 480}, {1000, 700}};
                for (const auto& size : sizes) {
                    const int w = Px(std::ceil(size[0] * 1.0), scale), h = Px(size[1], scale);
                    const FrameLayers painted = Painted(w, h, scale, appearance, state);
                    const Image composed = ComposeNinePatch(patch, painted.shadow.width, painted.shadow.height);
                    CHECK_MESSAGE(Differing(composed, painted.shadow) == 0,
                                  "scale " << scale << " body " << w << "x" << h << " appearance " << static_cast<int>(appearance) << " state " << static_cast<int>(state));
                }
            }
        }
    }
}

TEST_CASE("A stretched region that is not constant is refused, naming the piece") {
    Image image = Image::Make(40, 40);
    for (int y = 0; y < 40; ++y) {
        for (int x = 0; x < 40; ++x) image.Pixel(x, y)[3] = 1.0f;
    }
    image.Pixel(20, 3)[0] = 0.5f; // inside the top edge's stretched columns
    NinePatch patch;
    std::string error;
    CHECK_FALSE(MakeNinePatch(image, 8, 8, 8, 8, &patch, &error));
    CHECK(error.rfind("NOT VERIFIED:", 0) == 0);
    CHECK(error.find("top edge") != std::string::npos);
}

TEST_CASE("The layout of a layer smaller than its corners together is empty") {
    Image image = Image::Make(40, 40);
    for (float& value : image.rgba) value = 1.0f;
    NinePatch patch;
    std::string error;
    REQUIRE(MakeNinePatch(image, 8, 8, 8, 8, &patch, &error));
    CHECK(LayoutNinePatch(patch, 15, 40).empty());
    CHECK(LayoutNinePatch(patch, 16, 16).size() == 4);
    CHECK(LayoutNinePatch(patch, 17, 17).size() == 9);
}

TEST_CASE("A layer composed into an image another size left is the one composed anew, bit for bit") {
    const double scale = 1.0;
    const FrameLayers reference = Painted(Px(420, scale), Px(420, scale), scale, Appearance::Dark, ActiveState::Active);
    NinePatch patch;
    std::string error;
    REQUIRE_MESSAGE(MakeShadowPatch(reference.shadow, &patch, &error), error);
    // The image reused holds the pixels of the sizes before, and a size too small for the pieces is all transparent.
    Image layer;
    const int sizes[][2] = {{1920, 1080}, {900, 600}, {2000, 1200}, {100, 100}, {1640, 1030}};
    for (const auto& size : sizes) {
        CAPTURE(size[0]);
        ComposeNinePatch(layer, patch, size[0], size[1]);
        const Image layerFresh = ComposeNinePatch(patch, size[0], size[1]);
        CHECK((layer.width == layerFresh.width && layer.height == layerFresh.height && layer.rgba == layerFresh.rgba));
    }
}
