// The demo's Liquid Glass preview (GlassierApp/LiquidGlassPreview.h), headless: System Settings > Appearance > Liquid Glass as
// AppearancePreferencesFramework lays it out (Notes Settings\LiquidGlassPreview.md): the card with the toolbar over its scrolling
// content, the slider under it driving the clear / tinted preference.
#include <GlassierApp/LiquidGlassPreview.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;

namespace {

App::LiquidGlassLayout LayoutOf(App::LiquidGlassPreview& preview, Appearance appearance = Appearance::Light, double scale = 1.0) {
    return preview.Layout(App::kLiquidGlassBody, appearance, scale);
}

Platform::PointerEvent Pointer(Platform::PointerEvent::Type type, double x, double y) {
    return Platform::PointerEvent{type, {x, y}, 0};
}

} // namespace

TEST_CASE("liquid glass preview: dragging the slider moves the preference, and the copy button's state is its own") {
    App::LiquidGlassPreview preview(std::make_shared<FixedMeasure>());
    App::LiquidGlassLayout layout = LayoutOf(preview);
    CHECK(preview.State().amount == GlassTintAmountDefault);
    const Rect slider = layout.slider.hits[0].frame;
    const double y = slider.y + slider.height / 2.0;
    const double knob = slider.x + 10.0 + 0.5 * (slider.width - 20.0);
    CHECK(preview.OnPointer(Pointer(Platform::PointerEvent::Type::Down, knob, y)));
    CHECK(preview.State().slider == InteractionState::Pressed);
    CHECK(preview.OnPointer(Pointer(Platform::PointerEvent::Type::Move, knob - 60.0, y)));
    CHECK(preview.State().amount < GlassTintAmountDefault);
    CHECK(preview.OnPointer(Pointer(Platform::PointerEvent::Type::Up, knob - 60.0, y)));
    CHECK(preview.State().slider != InteractionState::Pressed);
    const Rect copy = layout.buttons.hits[2].frame;
    CHECK(preview.OnPointer(Pointer(Platform::PointerEvent::Type::Move, copy.x + copy.width / 2.0, copy.y + copy.height / 2.0)));
    CHECK(preview.State().buttons[2] == InteractionState::Rollover);
    CHECK(preview.State().buttons[0] == InteractionState::Idle);
}

TEST_CASE("liquid glass preview: a layout after others is the one a new preview makes") {
    App::LiquidGlassPreview kept(std::make_shared<FixedMeasure>());
    const Rect copy = LayoutOf(kept).buttons.hits[2].frame;
    const auto same = [&](Appearance appearance, double scale, double scroll, bool hover, double amount, double top) {
        App::LiquidGlassPreview fresh(std::make_shared<FixedMeasure>());
        LayoutOf(fresh);
        App::LiquidGlassLayout made[2];
        App::LiquidGlassPreview* const previews[2] = {&kept, &fresh};
        for (int i = 0; i < 2; ++i) {
            previews[i]->SetScroll(scroll);
            previews[i]->SetAmount(amount);
            previews[i]->OnPointer(Pointer(Platform::PointerEvent::Type::Move, hover ? copy.x + copy.width / 2.0 : -50.0, copy.y + copy.height / 2.0));
            previews[i]->SetPlacement({top, true});
            made[i] = LayoutOf(*previews[i], appearance, scale);
        }
        const auto frame = [](const Rect& a, const Rect& b) { return a.x == b.x && a.y == b.y && a.width == b.width && a.height == b.height; };
        CHECK(made[0].scrollOffset == made[1].scrollOffset);
        CHECK(made[0].contentHeight == made[1].contentHeight);
        CHECK(made[0].seams == made[1].seams);
        REQUIRE(made[0].texts.size() == made[1].texts.size());
        for (std::size_t i = 0; i < made[0].texts.size(); ++i) {
            CHECK(made[0].texts[i].text == made[1].texts[i].text);
            CHECK(frame(made[0].texts[i].frame, made[1].texts[i].frame));
        }
        REQUIRE(made[0].images.size() == made[1].images.size());
        for (std::size_t i = 0; i < made[0].images.size(); ++i) CHECK(frame(made[0].images[i].frame, made[1].images[i].frame));
        REQUIRE(made[0].buttons.hits.size() == made[1].buttons.hits.size());
        for (std::size_t i = 0; i < made[0].buttons.hits.size(); ++i) CHECK(frame(made[0].buttons.hits[i].frame, made[1].buttons.hits[i].frame));
        REQUIRE(made[0].toolbarList.size() == made[1].toolbarList.size());
        int buttons = 0;
        for (std::size_t i = 0; i < made[0].toolbarList.size(); ++i) {
            if (made[0].toolbarList[i].kind != GlassButtonKind || !made[0].toolbarList[i].payload) continue;
            const auto& a = *static_cast<const GlassButtonDrawing*>(made[0].toolbarList[i].payload.get());
            const auto& b = *static_cast<const GlassButtonDrawing*>(made[1].toolbarList[i].payload.get());
            ++buttons;
            CHECK(a.interaction == b.interaction);
            CHECK(a.appearance == b.appearance);
            CHECK(a.diffusion == b.diffusion);
        }
        CHECK(buttons >= 3);
        CHECK(frame(made[0].searchText.frame, made[1].searchText.frame));
    };
    same(Appearance::Light, 1.0, 40.0, false, 0.5, App::kLiquidGlassTop);
    same(Appearance::Light, 1.0, 90.0, false, 0.5, App::kLiquidGlassTop);
    same(Appearance::Light, 1.0, 90.0, true, 0.5, App::kLiquidGlassTop);
    same(Appearance::Light, 1.0, 90.0, false, 0.2, App::kLiquidGlassTop);
    same(Appearance::Dark, 1.0, 90.0, false, 0.2, App::kLiquidGlassTop);
    same(Appearance::Dark, 1.5, 90.0, false, 0.2, App::kLiquidGlassTop);
    same(Appearance::Dark, 1.5, 0.0, false, 0.2, App::kLiquidGlassTop - 13.0);
}
