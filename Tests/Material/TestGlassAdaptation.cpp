#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/GlassAdaptation.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Window/WindowRenderer.h>

#include <doctest/doctest.h>

#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Material::Recipe;

TEST_CASE("GlassAdaptation: the sample times sit on the quarter-second grid") {
    CHECK(NextBackdropLumaTime(0.0, 0.25) == doctest::Approx(0.25));
    CHECK(NextBackdropLumaTime(1.1, 0.25) == doctest::Approx(1.25));
    // A rate of nothing still moves to the next quarter.
    CHECK(NextBackdropLumaTime(1.0, 0.0) == doctest::Approx(1.25));
}

TEST_CASE("GlassAdaptation: the scheme is held inside the range the environment chooses") {
    const HysteresisRange range {0.1f, 0.3f, 0.7f, 0.9f};
    bool dark = true;
    ModifyColorScheme(range, 0.8f, true, dark);
    CHECK(dark);
    ModifyColorScheme(range, 0.95f, true, dark);
    CHECK_FALSE(dark);
    ModifyColorScheme(range, 0.8f, true, dark);
    CHECK_FALSE(dark);
    ModifyColorScheme(range, 0.6f, true, dark);
    CHECK(dark);
    // A light environment swings below 0.1 and back above 0.3.
    dark = false;
    ModifyColorScheme(range, 0.2f, false, dark);
    CHECK_FALSE(dark);
    ModifyColorScheme(range, 0.05f, false, dark);
    CHECK(dark);
    ModifyColorScheme(range, 0.2f, false, dark);
    CHECK(dark);
    ModifyColorScheme(range, 0.4f, false, dark);
    CHECK_FALSE(dark);
    CHECK_FALSE(GlassAdaptedColorScheme({}, {}, true, true, range).has_value());
    CHECK(GlassAdaptedColorScheme(false, 0.0f, true, true, range) == false);
}

TEST_CASE("GlassAdaptation: the aggregator smooths a jump and settles on it") {
    LuminanceAggregator aggregator;
    aggregator.Update(1, 0.25f, {0.0, 0.0, 10.0, 10.0}, 0.0);
    CHECK(aggregator.Published() == 0.25f);
    CHECK_FALSE(aggregator.Due().has_value());
    aggregator.Update(1, 1.0f, {0.0, 0.0, 10.0, 10.0}, 1.0);
    // 1 * 0.7 + 0.25 * 0.3 = 0.775, in steps of 1/32.
    CHECK(aggregator.Published() == 0.78125f);
    REQUIRE(aggregator.Due().has_value());
    CHECK(*aggregator.Due() == doctest::Approx(1.35));
    CHECK_FALSE(aggregator.Step(1.2));
    CHECK(aggregator.Step(1.35));
    CHECK(aggregator.Published() == 1.0f);
    // Two producers weigh by their areas.
    aggregator.Reset();
    aggregator.Update(1, 1.0f, {0.0, 0.0, 30.0, 10.0}, 2.0);
    aggregator.Update(2, 0.0f, {0.0, 0.0, 10.0, 10.0}, 2.0);
    CHECK(*aggregator.Aggregated() == doctest::Approx(0.75f));
}

TEST_CASE("GlassAdaptation: an adaptive glass in a still window is measured on a wake and turns to its backdrop's scheme") {
    std::string error;
    const std::shared_ptr<Platform::GpuDevice> device = Platform::GpuDevice::Create(nullptr, &error);
    if (!device) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return;
    }
    const std::unique_ptr<Platform::WindowRenderer> window = Platform::WindowRenderer::Create(device, &error);
    if (!window) {
        Unverified() << "NOT VERIFIED: the window renderer (" << error << ")\n";
        return;
    }
    REQUIRE_MESSAGE(window->Resize(160, 96, &error), error);
    Render::Layer root;
    root.SetBounds({0, 0, 160, 96});
    root.SetPosition(80, 48);
    root.SetBackgroundColor(1.0f, 1.0f, 1.0f, 1.0f);
    Components::GlassGroupLayer glass;
    root.AddSublayer(&glass.Root());
    window->Layers().SetRoot(&root);
    // A dark glass over white.
    Components::GlassShape shape;
    shape.configuration.Appearance = GlassAppearance::Dark;
    shape.configuration.Options = GlassOptionAdaptive;
    shape.configuration.Width = 96.0, shape.configuration.Height = 40.0;
    shape.x = 32.0, shape.y = 28.0;
    const auto frame = [&](double time) {
        glass.Update(window->Layers(), {{shape}, std::nullopt, {}}, {160.0, 96.0}, time);
        Platform::WindowRenderer::Drawn drawn;
        REQUIRE_MESSAGE(window->Draw(time, &drawn, &error), error);
        REQUIRE_MESSAGE(window->Context().Wait(&error), error);
        return drawn;
    };
    // Before a sample the scheme is the environment's, and the first measurement waits for its grid line: the window is asked a frame then.
    const Platform::WindowRenderer::Drawn first = frame(10.0);
    CHECK(glass.Adapted() == Appearance::Dark);
    CHECK(first.nextTime == doctest::Approx(10.25));
    // Nothing changes in the window: the wake measures, and the frame after takes the sample.
    const Platform::WindowRenderer::Drawn woken = frame(10.26);
    CHECK_FALSE(woken.drew);
    CHECK(woken.nextTime == doctest::Approx(10.26));
    frame(10.27);
    CHECK(glass.AdaptedLuminance() == doctest::Approx(1.0f));
    CHECK(glass.Adapted() == Appearance::Light);
    CHECK(glass.Adapting());
    for (double time = 10.3; time < 12.0; time += 0.05) frame(time);
    CHECK(glass.Adapted() == Appearance::Light);
    CHECK_FALSE(glass.Adapting());
    CHECK_FALSE(std::isfinite(frame(12.0).nextTime));
}
