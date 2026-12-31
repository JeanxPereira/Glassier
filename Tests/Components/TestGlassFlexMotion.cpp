// The interactive flex of a glass over time (SwiftUICore 26B131, FlexCoreInteractionModifier.FlexValue): the parameter set the
// pointer picks, the movement gate, the press lift and drag stretch of any parameter set, the movement's range, soft clamp and
// stretch, the velocity integrator of the view's origin, and the state that drives four springs on the host clock. The movement
// range and the soft clamp are checked against Apple's functions run by `re judge`: Glassier-Evidence's
// Tools\Glass\FlexMotionCases.py writes GlassierReferences\SwiftUICore\FlexMotion (gitignored); without it those cases print NOT
// VERIFIED and pass.

#include <Glassier/Components/GlassFlexMotion.h>

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("GlassFlexMotion: movementFlexRange against Apple's function, bit for bit") {
    const auto file = AppleResource("SwiftUICore/FlexMotion/MovementRange.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/FlexMotion/MovementRange.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        GlassFlexParameterSet set{};
        int axis = 0;
        Size size;
        std::string lower, upper;
        fields >> set.movementScalePoints >> set.movementMinScale >> set.movementMaxScale >> axis >> size.width >> size.height >> lower >> upper;
        const GlassFlexRange range = GlassFlexMovementRange(set, axis == 1, size);
        INFO(line);
        CHECK(Bits(range.lower) == std::stoull(lower, nullptr, 16));
        CHECK(Bits(range.upper) == std::stoull(upper, nullptr, 16));
        ++cases;
    }
    CHECK(cases == 60);
}

TEST_CASE("GlassFlexMotion: softClamp against Apple's function, bit for bit") {
    const auto file = AppleResource("SwiftUICore/FlexMotion/SoftClamp.txt");
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: GlassierReferences/SwiftUICore/FlexMotion/SoftClamp.txt is absent\n";
        return;
    }
    std::ifstream in(file);
    std::string line;
    int cases = 0;
    while (std::getline(in, line)) {
        if (line.empty() || line[0] == '#') continue;
        std::istringstream fields(line);
        double value = 0.0, lower = 0.0, upper = 0.0;
        std::string result;
        fields >> value >> lower >> upper >> result;
        INFO(line);
        CHECK(Bits(GlassFlexSoftClamp(value, lower, upper)) == std::stoull(result, nullptr, 16));
        ++cases;
    }
    CHECK(cases == 44);
}

TEST_CASE("GlassFlexMotion: the cursor set for a mouse, the touch set otherwise") {
    const GlassFlexSettings settings = GlassFlexSettingsOf(GlassFlexVariant::Small, {130.0, 30.0});
    CHECK(GlassFlexResolvedSet(settings, FlexPointer::Mouse).associatedDimension == 80.0);
    CHECK(GlassFlexResolvedSet(settings, FlexPointer::Touch).associatedDimension == 44.0);
}

TEST_CASE("GlassFlexMotion: the movement is observed with the flex behaviour and the movement source, by activation") {
    GlassFlexConfiguration configuration; // .all, .automatic, sources .all
    CHECK_FALSE(GlassFlexObserving(configuration, false));
    CHECK(GlassFlexObserving(configuration, true)); // .automatic is .uponInteraction
    configuration.activation = FlexActivation::AlwaysActive;
    CHECK(GlassFlexObserving(configuration, false));
    configuration.activation = FlexActivation::Inactive;
    CHECK_FALSE(GlassFlexObserving(configuration, true));
    configuration.activation = FlexActivation::AlwaysActive;
    configuration.movementSource = false;
    CHECK_FALSE(GlassFlexObserving(configuration, true));
    configuration.movementSource = true;
    configuration.flex = false;
    CHECK_FALSE(GlassFlexObserving(configuration, true));
}

TEST_CASE("GlassFlexMotion: press lifts by the set's points over the longer side; a drag stretches by the set's threshold") {
    // A regular glass button 52 x 24: .automatic below 120 is ultraSmall; its cursor set lifts 2.5 points, threshold 60000.
    const GlassFlexParameterSet set = GlassFlexResolvedSet(GlassFlexSettingsOf(GlassFlexVariant::Automatic, {52.0, 24.0}), FlexPointer::Mouse);
    CHECK(set.liftScalePoints == 2.5);
    CHECK(set.scaleDistanceThreshold == 60000.0);
    const GlassFlexConfiguration configuration;
    const Size size{52.0, 24.0};
    GlassFlexTransform target = GlassFlexApplyInteraction(set, configuration, {0.0, 0.0}, {0.0, 0.0}, size);
    CHECK(target.scaleX == (52.0 + 2.5) / 52.0);
    CHECK(target.scaleY == (52.0 + 2.5) / 52.0);
    CHECK(target.translateX == 0.0);

    // 100 points to the right from x = 40 in the view: 12 inside, 88 beyond the edge.
    target = GlassFlexApplyInteraction(set, configuration, {100.0, 0.0}, {12.0, 0.0}, size);
    const double s = 88.0 / 60000.0 + 12.0 / (4.0 * 60000.0);
    CHECK(target.scaleX == doctest::Approx((52.0 + 2.5) / 52.0 + s));
    CHECK(target.scaleY == doctest::Approx((52.0 + 2.5) / 52.0 - s));
    CHECK(target.translateX == doctest::Approx(52.0 * s));

    // Without the lift behaviour, the press leaves the scale at 1.
    GlassFlexConfiguration noLift;
    noLift.lift = false;
    CHECK(GlassFlexApplyInteraction(set, noLift, {0.0, 0.0}, {0.0, 0.0}, size).scaleX == 1.0);
}

TEST_CASE("GlassFlexMotion: the movement stretches the axis of its acceleration, shifted against its velocity") {
    const GlassFlexParameterSet set = GlassFlexResolvedSet(GlassFlexSettingsOf(GlassFlexVariant::LiquidLens, {20.0, 16.0}), FlexPointer::Mouse);
    CHECK(set.movementNormalizationFactor == 2000.0);
    GlassFlexTransform target;
    GlassFlexApplyMovement(target, set, GlassFlexMovement{{1000.0, 0.0}, {50.0, 0.0}}, {20.0, 16.0});
    // n = 0.5: scaleX 1 + 0.5 (1.1 - 1) = 1.05, the shift 20 (1 - 1.05) / 2 forward; scaleY 1 + 0.5 (0.9 - 1) = 0.95.
    CHECK(target.scaleX == doctest::Approx(1.05));
    CHECK(target.scaleY == doctest::Approx(0.95));
    CHECK(target.translateX == doctest::Approx(-0.5));
    CHECK(target.translateY == 0.0);

    GlassFlexTransform backwards;
    GlassFlexApplyMovement(backwards, set, GlassFlexMovement{{1000.0, 0.0}, {-50.0, 0.0}}, {20.0, 16.0});
    CHECK(backwards.translateX == doctest::Approx(0.5));
}

TEST_CASE("GlassFlexMotion: the velocity integrator filters position, velocity and acceleration with EMA 0.3") {
    FlexVelocityIntegrator integrator;
    integrator.AddSample({0.0, 0.0}, 1.0);
    CHECK(integrator.Velocity().x == 0.0);
    integrator.AddSample({10.0, 0.0}, 1.1);
    // position 0.3 * 10 = 3, velocity 3 / 0.1 = 30, acceleration (30 - 0) / 0.1 = 300 (each filter's first value is its input).
    CHECK(integrator.Velocity().x == doctest::Approx(30.0));
    CHECK(integrator.Acceleration().x == doctest::Approx(300.0));
    integrator.AddSample({20.0, 0.0}, 1.2);
    // position 0.7 * 3 + 0.3 * 20 = 8.1; velocity 5.1 / 0.1 = 51 filtered 36.3; acceleration (36.3 - 30) / 0.1 = 63 filtered 228.9.
    CHECK(integrator.Velocity().x == doctest::Approx(36.3));
    CHECK(integrator.Acceleration().x == doctest::Approx(228.9));
    integrator.AddSample({40.0, 0.0}, 1.203); // closer than 0.005 s to the last: dropped
    CHECK(integrator.Velocity().x == doctest::Approx(36.3));
    // Standing still: velocity 0 filtered 25.41; the raw acceleration (|25.41| - |36.3|) / 0.1 = -108.9, filtered 127.56.
    integrator.AddSample({8.1, 0.0}, 1.3);
    CHECK(integrator.Velocity().x == doctest::Approx(25.41));
    CHECK(integrator.Acceleration().x == doctest::Approx(0.7 * 228.9 + 0.3 * -108.9));
    integrator.Reset();
    CHECK(integrator.Velocity().x == 0.0);
    CHECK(integrator.Acceleration().x == 0.0);
}

TEST_CASE("GlassFlexMotion: a glass button's flex lifts on press, stretches on a drag and springs back on release") {
    const Size size{52.0, 24.0};
    const GlassFlexSettings settings = GlassFlexSettingsOf(GlassFlexVariant::Automatic, size);
    GlassFlexState flex(settings, size, GlassFlexConfiguration{}, FlexPointer::Mouse);
    CHECK_FALSE(flex.NeedsFrame());
    const Rect frame{10.0, 20.0, 52.0, 24.0};
    flex.Begin({36.0, 32.0}, frame);
    CHECK(flex.Target().scaleX == (52.0 + 2.5) / 52.0);
    CHECK(flex.Parameters().response == 0.25);       // ultraSmall's cursor response and damping
    CHECK(flex.Parameters().dampingFraction == 0.629);
    for (int i = 0; i < 120; ++i) {
        flex.Advance(1.0 / 60.0);
        flex.Update({frame.x, frame.y});
    }
    CHECK(flex.Transform().scaleX == doctest::Approx((52.0 + 2.5) / 52.0));
    flex.Drag({136.0, 32.0});
    CHECK(flex.Target().scaleX > (52.0 + 2.5) / 52.0);
    CHECK(flex.Target().translateX > 0.0);
    flex.End();
    CHECK(flex.Target().scaleX == 1.0);
    CHECK(flex.Target().translateX == 0.0);
    double lowest = 2.0;
    for (int i = 0; i < 240; ++i) {
        flex.Advance(1.0 / 60.0);
        flex.Update({frame.x, frame.y});
        lowest = std::min(lowest, flex.Transform().scaleX);
    }
    CHECK(lowest < 1.0); // damping 0.629: the release overshoots the identity
    CHECK(flex.Transform().scaleX == 1.0);
    CHECK_FALSE(flex.NeedsFrame());
    // A view that does not move gives no movement.
    CHECK(flex.Movement().acceleration.x == 0.0);
}

TEST_CASE("GlassFlexMotion: disabled is the identity; reduce motion keeps the target at the identity with 0.5 / 0.5") {
    const Size size{52.0, 24.0};
    GlassFlexState flex(GlassFlexSettingsOf(GlassFlexVariant::Automatic, size), size, GlassFlexConfiguration{}, FlexPointer::Mouse);
    flex.SetReduceMotion(true);
    flex.Begin({36.0, 32.0}, {10.0, 20.0, 52.0, 24.0});
    CHECK(flex.Target().scaleX == 1.0);
    CHECK(flex.Parameters().response == 0.5);
    CHECK(flex.Parameters().dampingFraction == 0.5);
    flex.SetReduceMotion(false);
    CHECK(flex.Target().scaleX > 1.0);
    flex.SetEnabled(false);
    CHECK(flex.Transform().scaleX == 1.0);
    CHECK_FALSE(flex.Held());
}

TEST_CASE("GlassFlexMotion: the slider knob's flex follows the movement of its origin while observed") {
    const Size knob{20.0, 16.0};
    GlassFlexConfiguration configuration;
    configuration.interactionSource = false;
    configuration.movementSource = true;
    configuration.activation = FlexActivation::AlwaysActive;
    GlassFlexState flex(GlassFlexSettingsOf(GlassFlexVariant::LiquidLens, knob), knob, configuration, FlexPointer::Mouse);
    CHECK(flex.Parameters().response == doctest::Approx(0.444));
    CHECK(flex.Parameters().dampingFraction == doctest::Approx(0.56));
    double x = 100.0;
    for (int i = 0; i < 6; ++i) {
        x += 4.0 + 2.0 * i; // speeding up to the right
        flex.Advance(1.0 / 60.0);
        flex.Update({x, 0.0});
    }
    CHECK(flex.Movement().velocity.x > 0.0);
    CHECK(flex.Movement().acceleration.x > 0.0);
    CHECK(flex.Target().scaleX > 1.0);
    CHECK(flex.Target().scaleY < 1.0);
    CHECK(flex.Target().translateX < 0.0);
    // Inactive: no movement observed, the integrator is reset and the target is the identity.
    configuration.activation = FlexActivation::Inactive;
    flex.SetConfiguration(configuration);
    flex.Advance(1.0 / 60.0);
    flex.Update({x + 20.0, 0.0});
    CHECK(flex.Movement().velocity.x == 0.0);
    CHECK(flex.Target().scaleX == 1.0);
}

TEST_CASE("GlassFlexMotion: the press's start and the pointer's location are held for the glow, which reads them in the view's space") {
    const Size size{52.0, 28.0};
    GlassFlexState flex(GlassFlexSettingsOf(GlassFlexVariant::Automatic, size), size, GlassFlexConfiguration{}, FlexPointer::Mouse);
    CHECK(flex.Start().x == 0.0);
    CHECK(flex.Location().y == 0.0);
    flex.Begin({130.0, 70.0}, {120.0, 60.0, 52.0, 28.0});
    CHECK(flex.Start().x == 130.0);
    CHECK(flex.Start().y == 70.0);
    CHECK(flex.Location().x == 130.0);
    flex.Drag({150.0, 90.0});
    CHECK(flex.Start().x == 130.0);
    CHECK(flex.Location().x == 150.0);
    CHECK(flex.Location().y == 90.0);
    // The release keeps both: the glow's released gesture still has the last points.
    flex.End();
    CHECK(flex.Start().x == 130.0);
    CHECK(flex.Location().x == 150.0);
}
