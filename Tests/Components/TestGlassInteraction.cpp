// What a press does to one interactive glass: Components::GlassInteraction, the piece every glass control draws its flex and its glow by.

#include <Glassier/Components/GlassInteraction.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::PointerPhase;

namespace {

constexpr Rect kFrame{100.0, 50.0, 80.0, 28.0};   // the glass in the body
constexpr Point kOwner{90.0, 40.0};               // its owner there
constexpr Rect kInOwner{10.0, 10.0, 80.0, 28.0};
constexpr Point kCentre{50.0, 24.0};

struct Glass {
    GlassInteraction interaction;
    std::optional<GlassFlexSettings> settings = GlassFlexSettingsOf(GlassFlexVariant::Automatic, {kFrame.width, kFrame.height});
    double time = 0.0;

    void Step() { interaction.Step(settings, kFrame, kOwner, time); }
    void Run(double seconds) {
        for (const double end = time + seconds; time < end;) time += 1.0 / 60.0, Step();
    }
    bool AtRest() const {
        const GlassFlexTransform flex = interaction.Flex();
        return flex.scaleX == 1.0 && flex.scaleY == 1.0 && flex.translateX == 0.0 && flex.translateY == 0.0 && interaction.Glow().bigOpacity == 0.0 &&
               interaction.Glow().littleOpacity == 0.0;
    }
};

} // namespace

TEST_CASE("GlassInteraction: a press lifts the glass and lights it under the pointer, the release puts both out and asks for no more frames") {
    Glass glass;
    glass.Step();
    CHECK(glass.AtRest());
    CHECK_FALSE(glass.interaction.NeedsFrame());

    glass.interaction.Pointer(PointerPhase::Down, kCentre, kInOwner);
    glass.Step();
    CHECK(glass.interaction.NeedsFrame());
    glass.Run(1.0);
    CHECK(glass.interaction.Flex().scaleX > 1.0);
    CHECK(glass.interaction.Flex().scaleY > 1.0);
    CHECK(glass.interaction.Glow().bigOpacity > 0.0);
    // The glow is in the glass's own space: the pointer less the glass's place in its owner.
    CHECK(glass.interaction.Glow().x == doctest::Approx(kCentre.x - kInOwner.x));
    CHECK(glass.interaction.Glow().y == doctest::Approx(kCentre.y - kInOwner.y));

    glass.interaction.Pointer(PointerPhase::Up, kCentre, kInOwner);
    glass.Run(4.0);
    CHECK(glass.AtRest());
    CHECK_FALSE(glass.interaction.NeedsFrame());
}

TEST_CASE("GlassInteraction: a held glass follows the pointer that pulls it, and a cancelled press lets go") {
    Glass glass;
    glass.Step();
    glass.interaction.Pointer(PointerPhase::Down, kCentre, kInOwner);
    glass.Run(0.5);
    glass.interaction.Pointer(PointerPhase::Move, {kCentre.x + 60.0, kCentre.y}, kInOwner);
    glass.Run(0.5);
    CHECK(glass.interaction.Flex().translateX > 0.0);
    CHECK(glass.interaction.Flex().translateY == doctest::Approx(0.0));
    glass.interaction.Pointer(PointerPhase::Cancel, {}, kInOwner);
    glass.Run(4.0);
    CHECK(glass.AtRest());
}

TEST_CASE("GlassInteraction: a glass that is not interactive takes no press, and one that stops being so is at rest at once") {
    Glass glass;
    const std::optional<GlassFlexSettings> interactive = glass.settings;
    glass.settings.reset();
    glass.Step();
    glass.interaction.Pointer(PointerPhase::Down, kCentre, kInOwner);
    glass.Run(0.2);
    CHECK(glass.AtRest());

    glass.settings = interactive;
    glass.Step();
    glass.interaction.Pointer(PointerPhase::Down, kCentre, kInOwner);
    glass.Run(0.2);
    CHECK_FALSE(glass.AtRest());
    glass.settings.reset();
    glass.Step();
    CHECK(glass.AtRest());
    CHECK_FALSE(glass.interaction.NeedsFrame());
}
