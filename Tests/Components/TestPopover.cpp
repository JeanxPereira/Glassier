// NSPopover's placement and motion (AppKit\Popover26B131.md 4 and 6), and its layers cut to the popover's shape.
#include <Glassier/Components/Popover.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>

#include <doctest/doctest.h>

#include <iostream>
#include <memory>
#include <string>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Components;
using Material::PopoverEdge;

TEST_CASE("Popover: the frame touches the rectangle on the preferred edge, then the opposite, then the perpendicular ones") {
    const Rect screen{0.0, 0.0, 1000.0, 800.0};
    const Size content{200.0, 100.0};   // the frame is 226 by 126
    // Below a button in the middle: the arrow on top, the frame centred on it.
    PopoverPlacement p = PlacePopover({480.0, 300.0, 40.0, 20.0}, content, PopoverEdge::Top, screen, screen);
    CHECK(p.edge == PopoverEdge::Top);
    CHECK(p.frame.x == 387.0);
    CHECK(p.frame.y == 320.0);
    CHECK(p.frame.width == 226.0);
    CHECK(p.frame.height == 126.0);
    CHECK(p.position == 113.0);
    CHECK(p.Content().x == 400.0);
    CHECK(p.Content().width == 200.0);
    // No room below: above, the arrow at the bottom.
    p = PlacePopover({480.0, 760.0, 40.0, 20.0}, content, PopoverEdge::Top, screen, screen);
    CHECK(p.edge == PopoverEdge::Bottom);
    CHECK(p.frame.y == 760.0 - 126.0);
    // Near the left end the frame slides in and the arrow stays over the button.
    p = PlacePopover({10.0, 300.0, 40.0, 20.0}, content, PopoverEdge::Top, screen, screen);
    CHECK(p.frame.x == 0.0);
    CHECK(p.position == 30.0);
    // Neither below nor above: beside it.
    const Rect low{0.0, 0.0, 1000.0, 200.0};
    p = PlacePopover({480.0, 90.0, 40.0, 20.0}, content, PopoverEdge::Top, low, low);
    CHECK(p.edge == PopoverEdge::Left);
    CHECK(p.frame.x == 520.0);
    // No side has room: centred, without an arrow.
    const Rect small{0.0, 0.0, 300.0, 200.0};
    p = PlacePopover({130.0, 90.0, 40.0, 20.0}, content, PopoverEdge::Top, small, small);
    CHECK(p.edge == PopoverEdge::None);
    CHECK(p.frame.x == 37.0);
    CHECK(p.frame.y == 37.0);
}

TEST_CASE("Popover: the window comes from nothing at the anchor and goes back to it") {
    CHECK(PopoverShowMotion(0.0).scale == doctest::Approx(0.0));
    CHECK(PopoverShowMotion(0.0).alpha == doctest::Approx(0.0));
    CHECK_FALSE(PopoverShowMotion(0.2).done);
    CHECK(PopoverShowMotion(0.2).scale > 0.9);
    CHECK(PopoverShowMotion(0.5).done);
    CHECK(PopoverShowMotion(0.5).scale == 1.0);
    CHECK(PopoverCloseMotion(0.0).scale == doctest::Approx(1.0));
    CHECK(PopoverCloseMotion(0.52).alpha == 0.0);
    // Reduce Motion: the alpha alone, over a quarter second.
    CHECK(PopoverShowMotion(0.1, true).scale == 1.0);
    CHECK(PopoverShowMotion(0.1, true).alpha < 1.0);
    CHECK(PopoverShowMotion(0.25, true).done);
}

TEST_CASE("Popover: the layers are the glass in the popover's shape, and nothing outside it") {
    std::string error;
    const std::shared_ptr<Platform::GpuDevice> device = Platform::GpuDevice::Create(nullptr, &error);
    std::unique_ptr<Platform::WindowRenderer> window = device ? Platform::WindowRenderer::Create(device, &error) : nullptr;
    if (!window) {
        Unverified() << "NOT VERIFIED: no GPU device or window renderer (" << error << ")\n";
        return;
    }
    const Rect screen{0.0, 0.0, 1000.0, 800.0};
    const PopoverPlacement p = PlacePopover({480.0, 300.0, 40.0, 20.0}, {200.0, 100.0}, PopoverEdge::Top, screen, screen);
    REQUIRE_MESSAGE(window->Resize(226, 126, &error), error);
    Image behind = Image::Make(226, 126);
    for (int y = 0; y < behind.height; ++y)
        for (int x = 0; x < behind.width; ++x) {
            float* to = behind.Pixel(x, y);
            to[0] = (x / 12) % 2 ? 0.9f : 0.2f, to[1] = 0.5f, to[2] = (y / 12) % 2 ? 0.8f : 0.3f, to[3] = 1.0f;
        }
    const std::unique_ptr<PopoverLayers> layers = PopoverLayers::Create(window->Context());
    REQUIRE_MESSAGE(layers->Update(window->Layers(), p, behind, "behind", Appearance::Light, 1.0, nullptr, std::nullopt, &error), error);
    window->Layers().SetRoot(&layers->Root());
    REQUIRE_MESSAGE(window->Draw(1.0, nullptr, &error), error);
    Image out;
    REQUIRE_MESSAGE(window->ReadBack(out, &error), error);
    const auto alpha = [&](int x, int y) { return out.Pixel(x, y)[3]; };
    CHECK(alpha(113, 60) == doctest::Approx(1.0));    // the body
    CHECK(alpha(113, 6) == doctest::Approx(1.0));     // the arrow
    CHECK(alpha(113, 1) < 0.05f);                     // past the arrow's rounded apex: the rim's last trace
    CHECK(alpha(60, 6) == doctest::Approx(0.0));      // the margin beside the arrow
    CHECK(alpha(3, 60) == doctest::Approx(0.0));      // the margin at the side
    CHECK(alpha(15, 15) == doctest::Approx(0.0));     // outside the body's corner
    CHECK(alpha(113, 122) == doctest::Approx(0.0));   // the margin below
    // The shadow: the shape under the Gaussian, a quarter dense, heavier below than above.
    const PopoverShadow shadow = PopoverShadowOf(p, Appearance::Light, ActiveState::Active, 1.0);
    REQUIRE(shadow.image.width == 226 + 48);
    REQUIRE(shadow.image.height == 126 + 52);
    const auto dark = [&](int x, int y) { return shadow.image.Pixel(x + 24, y + 24)[3]; };
    CHECK(dark(113, 70) == doctest::Approx(0.25).epsilon(0.02));
    CHECK(dark(40, 123) > dark(40, 3));
    CHECK(dark(113, 150) == doctest::Approx(0.0).epsilon(0.001));
    CHECK(dark(113, 2) > dark(60, 2));   // the arrow's own shadow
}
