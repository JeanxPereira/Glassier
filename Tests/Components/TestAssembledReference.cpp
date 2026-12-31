// A glass on the render tree against the same composition assembled from Apple's own kernels, pixel by pixel: a container of two shapes, the
// demo's button row with a prominent button, and a prominent button alone.
//
// Apple's frames (GlassierReferences/QuartzCore/Assembled/<configuration>/frame.bin, written by Glassier-Evidence's Tools/Glass/KernelCases.py
// --assembled) were run through `re kernels run` on the steps QuartzCore's notes give: the backdrop's capture and blur pyramid, the field,
// the glass, blend 3 over the body, the tint group, the highlight. The arguments of each draw were those of the host stage 4 removed, which
// stored the glass in 8 bits before composing it and drew a container's tint fill twice, so the tree may differ where those choices show: on
// the shapes' edges. Without the files the case prints NOT VERIFIED. The 2x containers were assembled from arguments made at scale 1 and placed
// at 2, which is not what the device scale does (R5), and are no judge of the tree.
#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include "../ReferenceGpu.h"
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Platform;
namespace C = Glassier::Components;
namespace R = Glassier::Material::Recipe;
namespace fs = std::filesystem;

namespace {

fs::path AppleFolder(const std::string& name) {
    return AppleResource(std::filesystem::path("QuartzCore/Assembled") / name);
}

// A body with structure, every channel an 8-bit unorm value (k / 255), so the capture holds the body exactly: a gradient,
// a ramp down and an 8-pixel checker, opaque.
Image Body(int width, int height) {
    Image body = Image::Make(width, height);
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x) {
            float* p = body.Pixel(x, y);
            p[0] = static_cast<float>(x % 256) / 255.0f;
            p[1] = static_cast<float>((2 * y) % 256) / 255.0f;
            p[2] = (((x >> 3) + (y >> 3)) & 1) != 0 ? 191.0f / 255.0f : 64.0f / 255.0f;
            p[3] = 1.0f;
        }
    return body;
}

// The same composition on the render tree, the backdrop an image's contents under the glass, against Apple's frame.
void Assemble(const std::string& name, const Image& backdrop, std::vector<C::GlassShape> shapes, std::optional<double> spacing, std::size_t allowed) {
    const fs::path apple = AppleFolder(name);
    if (apple.empty() || !fs::exists(apple / "frame.bin")) {
        Unverified() << "NOT VERIFIED: " << name << " (no GlassierReferences/QuartzCore/Assembled/" << name << ")\n";
        return;
    }
    std::string error;
    auto device = GpuDevice::Create(nullptr, &error);
    std::unique_ptr<WindowRenderer> window = device ? WindowRenderer::Create(device, &error) : nullptr;
    if (!window) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    const int width = backdrop.width, height = backdrop.height;
    const double scale = shapes[0].scale;
    REQUIRE_MESSAGE(window->Resize(width, height, &error), error);
    window->SetDeviceScale(scale);
    Glassier::Render::Layer root;
    C::SetLayerFrame(root, {0.0, 0.0, width / scale, height / scale});
    C::ContentsLayer under(window->Context());
    under.Show("backdrop", backdrop, 0, 0, scale);
    root.AddSublayer(&under.Root());
    C::GlassLayers glass;
    glass.Update(window->Layers(), root, {shapes, spacing, {}});
    window->Layers().SetRoot(&root);
    WindowRenderer::Drawn drawn;
    REQUIRE_MESSAGE(window->Draw(0.0, &drawn, &error), error);
    REQUIRE_MESSAGE(window->Context().Wait(&error), error);
    Image ours;
    REQUIRE_MESSAGE(window->ReadBack(ours, &error), error);

    const std::vector<float> frame = ReadFloats(apple / "frame.bin");
    REQUIRE(frame.size() == ours.rgba.size());
    std::size_t changed = 0, off = 0;
    double worst = 0.0, sum = 0.0;
    for (std::size_t i = 0; i < frame.size(); i += 4) {
        double change = 0.0, difference = 0.0;
        for (std::size_t k = 0; k < 4; ++k) {
            change = std::max(change, std::abs(static_cast<double>(frame[i + k]) - backdrop.rgba[i + k]));
            const double d = static_cast<double>(ours.rgba[i + k]) - frame[i + k];
            difference = std::max(difference, std::abs(d));
            sum += d;
        }
        worst = std::max(worst, difference);
        if (difference > 1.5e-2) ++off;
        if (change > 2.0 / 255.0) ++changed;
    }
    std::cout << name << ": Apple's frame changes " << changed << " pixels; ours is off by more than 1.5e-2 at " << off << ", worst " << worst * 255.0
              << "/255, signed mean " << sum / static_cast<double>(frame.size()) << "\n";
    CHECK(changed > 1000);
    CHECK(GetValidationCounts().errors == 0);
    // Measured: a container within 2/255 of Apple's everywhere; with a tint at most 52 pixels past the limit (the host's tint edge).
    // Another card moves the glass's refraction by a rounding, which a step of the backdrop from 255 to 0 shows: one pixel of a hundred.
    CHECK(off <= (Glassier::Tests::OnReferenceGpu() ? allowed : std::max(allowed, changed / 100)));
    CHECK(std::abs(sum / static_cast<double>(frame.size())) < 1.0e-4);
}

// The demo's light or dark capsule configuration: 120 x 44 points, regular.
C::GlassShape DemoCapsule(R::GlassAppearance appearance, double x, double y, double scale) {
    C::GlassShape shape;
    shape.configuration.Variant = R::GlassVariant::Regular;
    shape.configuration.Appearance = appearance;
    shape.configuration.Width = 120.0;
    shape.configuration.Height = 44.0;
    shape.scale = scale;
    shape.x = x * scale;
    shape.y = y * scale;
    return shape;
}

// The demo's row of buttons laid out with a fixed label measure: GlassEffectContainer
// { HStack { Back, Share with its symbol, Done as .glassProminent } }; `prominentAlone` puts Done alone, outside the
// container.
std::vector<C::GlassShape> DemoButtons(Appearance appearance, bool prominentAlone) {
    using namespace Glassier::Runtime;
    Element row = prominentAlone
                      ? std::move(C::Button("Done")).Environment<C::ButtonStyleKey>(C::ButtonStyle::GlassProminent())
                      : C::GlassEffectContainer(std::nullopt,
                                                HStack({}, C::Button("Back"), C::Button("Share", "square.and.arrow.up"),
                                                       std::move(C::Button("Done"))
                                                           .Environment<C::ButtonStyleKey>(C::ButtonStyle::GlassProminent())));
    Graph graph(std::move(row)
                    .Environment<C::ButtonStyleKey>(C::ButtonStyle::GlassStyle())
                    .Environment<C::LabelMeasureKey>(std::make_shared<FixedMeasure>())
                    .Environment<C::AppearanceKey>(appearance)
                    .Environment<C::DisplayScaleKey>(1.0));
    graph.Update();
    graph.Layout({600, 200});
    const C::GlassButtonScene scene = C::GlassButtonSceneOf(graph.Draw(), {16.0, 24.0}, 1.0);
    REQUIRE(scene.groups.size() == 1);
    return scene.groups[0].shapes;
}

} // namespace

TEST_CASE("Assembled reference: the demo's container, two capsules 8 points apart fused by spacing 24, light and dark") {
    for (const double scale : {1.0})
        for (const R::GlassAppearance appearance : {R::GlassAppearance::Light, R::GlassAppearance::Dark}) {
            const std::string name = std::string("Container") + (appearance == R::GlassAppearance::Dark ? "Dark" : "Light") +
                                     (scale == 1.0 ? "1x" : "2x");
            const int width = static_cast<int>(320 * scale), height = static_cast<int>(112 * scale);
            Assemble(name, Body(width, height),
                     {DemoCapsule(appearance, 36.0, 34.0, scale), DemoCapsule(appearance, 164.0, 34.0, scale)}, 24.0, 0);
        }
}

TEST_CASE("Assembled reference: the demo's button row, Back and Share with Done prominent in one container, light and dark") {
    for (const Appearance appearance : {Appearance::Light, Appearance::Dark}) {
        const std::vector<C::GlassShape> shapes = DemoButtons(appearance, false);
        REQUIRE(shapes.size() == 3);
        Assemble(std::string("ButtonRow") + (appearance == Appearance::Dark ? "Dark" : "Light"), Body(320, 96), shapes,
                 std::nullopt, 60);
    }
}

TEST_CASE("Assembled reference: a prominent button alone, its tint inlined, light and dark") {
    for (const Appearance appearance : {Appearance::Light, Appearance::Dark}) {
        const std::vector<C::GlassShape> shapes = DemoButtons(appearance, true);
        REQUIRE(shapes.size() == 1);
        Assemble(std::string("Prominent") + (appearance == Appearance::Dark ? "Dark" : "Light"), Body(128, 96), shapes,
                 std::nullopt, 60);
    }
}
