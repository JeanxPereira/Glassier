// The Liquid Glass preview's scrolling (GlassierApp/LiquidGlassPreview.h), headless: the card is a ScrollView (GlassStylePreviewView,
// AppearancePreferencesFramework 0x2612e1534) whose content scrolls under the toolbar, from the hero photograph to the Rainbow
// section; the wheel moves it, the indicator follows it (Notes Settings\LiquidGlassPreview.md).
#include <GlassierApp/LiquidGlassPreview.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;

namespace {

App::LiquidGlassLayout LayoutOf(App::LiquidGlassPreview& preview) {
    return preview.Layout(App::kLiquidGlassBody, Appearance::Light, 1.0);
}

Platform::ScrollEvent Wheel(const App::LiquidGlassLayout& layout, double lines, bool precise = false) {
    Platform::ScrollEvent event;
    event.position = {layout.card.x + layout.card.width / 2.0, layout.card.y + layout.card.height / 2.0};
    event.lines = lines;
    event.precise = precise;
    return event;
}

const App::LiquidGlassImage* ImageNamed(const App::LiquidGlassLayout& layout, const std::string& name) {
    const auto it = std::find_if(layout.images.begin(), layout.images.end(), [&](const App::LiquidGlassImage& i) { return i.name == name; });
    return it == layout.images.end() ? nullptr : &*it;
}

} // namespace

TEST_CASE("liquid glass scroll: the wheel moves the content under the toolbar by lines of 10 points, and the knob follows") {
    App::LiquidGlassPreview preview(std::make_shared<FixedMeasure>());
    const App::LiquidGlassLayout top = LayoutOf(preview);
    CHECK(preview.OnScroll(Wheel(top, -3.0), 0.0)); // three lines towards the user: the content goes up 30 points
    preview.Advance(0.0);
    preview.Advance(1.0);
    const App::LiquidGlassLayout moved = LayoutOf(preview);
    CHECK(moved.scrollOffset == 30.0);
    CHECK(ImageNamed(moved, "apple-park")->frame.y == doctest::Approx(top.card.y - 30.0));
    CHECK(moved.indicator.y > top.indicator.y);
    // The toolbar does not move with it.
    CHECK(moved.buttons.hits[0].frame.y == top.buttons.hits[0].frame.y);
    CHECK(preview.OnScroll(Wheel(moved, 3.0), 1.1));
    preview.Advance(1.1), preview.Advance(2.1);
    CHECK(LayoutOf(preview).scrollOffset == 0.0);
    CHECK_FALSE(preview.OnScroll(Wheel(moved, 3.0), 2.2)); // already at the top: nothing changes
}

TEST_CASE("liquid glass scroll: a wheel turn outside the card does nothing") {
    App::LiquidGlassPreview preview(std::make_shared<FixedMeasure>());
    const App::LiquidGlassLayout layout = LayoutOf(preview);
    Platform::ScrollEvent event = Wheel(layout, -3.0);
    event.position = {layout.card.x - 5.0, layout.card.y + 20.0};
    CHECK_FALSE(preview.OnScroll(event, 0.0));
    CHECK(LayoutOf(preview).scrollOffset == 0.0);
}

TEST_CASE("liquid glass scroll: scrolled to its end the Rainbow section's caption is in the card, the toolbar over its photograph") {
    App::LiquidGlassPreview preview(std::make_shared<FixedMeasure>());
    preview.SetScroll(1.0e9);
    const App::LiquidGlassLayout layout = LayoutOf(preview);
    CHECK(layout.scrollOffset == doctest::Approx(layout.contentHeight - layout.card.height));
    REQUIRE(layout.indicator.visible);
    CHECK(layout.indicator.y + layout.indicator.length == doctest::Approx(layout.card.height - 16.0 - 3.0));
    const App::LiquidGlassImage* rainbow = ImageNamed(layout, "rainbow");
    REQUIRE(rainbow != nullptr);
    CHECK(rainbow->frame.y + rainbow->frame.height < layout.card.y + layout.card.height);
}

TEST_CASE("liquid glass scroll: the strings come from the framework's table when it is loaded, and are their own keys when not") {
    // A bundle of its own whose root Localizable.strings (the "" language, always searched) holds one German string.
    const std::filesystem::path bundle = std::filesystem::temp_directory_path() / "GlassierPreviewBundle";
    std::filesystem::create_directories(bundle / "Resources");
    std::ofstream(bundle / "Resources/Localizable.strings")
        << "<?xml version=\"1.0\"?><plist version=\"1.0\"><dict><key>Welcome to Apple Park</key><string>Willkommen im Apple Park</string></dict></plist>";
    App::AppearancePreviewAssets assets;
    std::string error;
    assets.bundle = Glassier::Asset::Bundle::Open(bundle, &error);
    REQUIRE_MESSAGE(assets.bundle != nullptr, error);
    App::LiquidGlassPreview preview(std::make_shared<FixedMeasure>(), std::move(assets));
    const App::LiquidGlassLayout layout = LayoutOf(preview);
    bool welcome = false, cupertino = false;
    for (const App::LiquidGlassText& text : layout.texts) {
        if (text.text.find("Willkommen") != std::string::npos) welcome = true;
        if (text.text.find("Cupertino") != std::string::npos) cupertino = true;
    }
    CHECK(welcome);
    CHECK(cupertino);
}

namespace {

Platform::ScrollEvent Pan(const App::LiquidGlassLayout& layout, Platform::ScrollPhase phase, double points = 0.0) {
    Platform::ScrollEvent event;
    event.position = {layout.card.x + layout.card.width / 2.0, layout.card.y + layout.card.height / 2.0};
    event.phase = phase;
    event.points = points;
    return event;
}

} // namespace

TEST_CASE("liquid glass scroll: a pan that began outside the card does not scroll it") {
    App::LiquidGlassPreview preview(std::make_shared<FixedMeasure>());
    const App::LiquidGlassLayout top = LayoutOf(preview);
    Platform::ScrollEvent outside = Pan(top, Platform::ScrollPhase::Began);
    outside.position = {top.card.x - 5.0, top.card.y + 20.0};
    preview.OnScroll(outside, 0.0);
    outside.phase = Platform::ScrollPhase::Changed;
    outside.points = -40.0;
    CHECK_FALSE(preview.OnScroll(outside, 0.01));
    CHECK(LayoutOf(preview).scrollOffset == 0.0);
}

TEST_CASE("liquid glass scroll: a dump at 2.3 s of the peek has the content up") {
    App::LiquidGlassPreview preview(std::make_shared<FixedMeasure>());
    preview.SetPeekAt(2.3);
    CHECK(LayoutOf(preview).scrollOffset > 40.0);
}
