// The glass container over time, headless, on the host's clock at 60 Hz: a toggle that starts a morph, a morph reversed half way, and a
// union with a moving member. Each frame's numbers are those of the container's spring (Spring(duration: 0.5, bounce: 0.3)) run alone from
// the same start to the same target; the geometry is AppearanceFrame's and RectUnion's, judged in TestGlassContainer. A retarget keeps the
// position and the velocity (FluidSpringAnimation.shouldMerge). What a retarget of the Appearance does is not read: an insertion removed half
// way is put on adjustMatchedEntry's removal start, and only that start and its target are asserted.

#include <Glassier/Components/GlassContainer.h>
#include <Glassier/Components/GlassContainerPlan.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Runtime/Transition.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <optional>
#include <string>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using GlassContainer::FrameElement;
using GlassContainer::Item;
using Runtime::GlassEffectIdentity;
using Runtime::NamespaceID;

namespace {

constexpr double Interval = 1.0 / 60.0;

Item GlassItem(std::uint64_t implicit, Rect frame) {
    Item item;
    item.implicitID = implicit;
    item.frame = frame;
    item.glass.configuration.Variant = Material::Recipe::GlassVariant::Regular;
    return item;
}

Runtime::Transaction Default() {
    Runtime::Transaction t;
    t.animation = Runtime::Animation::Default();
    return t;
}

struct Event {
    double time = 0.0;
    std::vector<Item> items;
    Runtime::Transaction transaction;
};

struct Script {
    GlassContainer::ContainerSettings settings;
    std::vector<Item> items;     // the first update's, made without animation
    std::vector<Event> events;   // in time order
    double duration = 1.0;
};

struct Moment {
    GlassContainer::ContainerFrame frame;
    std::vector<GlassContainer::Entry> entries;
    std::vector<GlassContainerEffect> effects;
};

// The clock's view: nothing to draw.
struct ClockRoot {
    Runtime::Element body() { return Runtime::Leaf({"clock", [](const Runtime::ProposedSize&) { return Size{0.0, 0.0}; }, {}, nullptr}); }
    bool operator==(const ClockRoot&) const { return true; }
};

// The container at every frame of the script, its delayed runs on the Graph's clock.
std::vector<Moment> Run(const Script& script) {
    Runtime::Graph graph{Runtime::Element(ClockRoot{})};
    graph.Update();
    GlassContainer::Container container(script.settings, [&graph](double delay, std::function<void()> action) { return graph.Schedule(delay, std::move(action)); });
    container.Update(script.items, Runtime::Transaction{});
    std::vector<Moment> frames;
    std::size_t next = 0;
    const int count = static_cast<int>(script.duration / Interval + 1e-9) + 1;
    for (int k = 0; k < count; ++k) {
        if (k > 0) {
            container.Advance(Interval);
            graph.Advance(Interval);
        }
        for (; next < script.events.size() && script.events[next].time <= k * Interval + 1e-9; ++next)
            container.Update(script.events[next].items, script.events[next].transaction);
        frames.push_back({container.Frame(), container.Current().entries, GlassContainerEffectsOf(container.Frame())});
    }
    return frames;
}

int FrameAtOrAfter(double time) {
    return static_cast<int>(std::ceil(time / Interval - 1e-9));
}

// A spring of `animation` at rest on `from` for `history` frames, moved to `to`, sampled once per frame from that frame on.
std::vector<double> SpringOf(const Runtime::Animation& animation, double from, double to, int samples, int history = 0) {
    Runtime::Spring spring(animation.Parameters(), from);
    for (int k = 0; k < history; ++k) spring.Advance(Interval);
    spring.SetTarget(to);
    std::vector<double> out;
    for (int k = 0; k < samples; ++k) {
        if (k > 0) spring.Advance(Interval);
        out.push_back(spring.Value());
    }
    return out;
}

const Runtime::Animation& ContainerSpring() {
    static const Runtime::Animation a = GlassContainer::ContainerAnimation(Default());
    return a;
}

const FrameElement* Drawn(const Moment& f, std::uint64_t implicit) {
    for (const FrameElement& e : f.frame.elements)
        if (e.id.kind == GlassContainer::ModelID::Case::Item && e.id.implicitID == implicit) return &e;
    return nullptr;
}

// The demo's container (Main\Demo\DemoTransitions.h): GlassEffectContainer(spacing: 24), 400 x 60 points; "a" a circle, "b" a
// capsule beside it, both glassEffectID'd in one namespace.
GlassContainer::ContainerSettings DemoSettings() {
    return {24.0, {400.0, 60.0}, 1.0};
}

Item DemoA() {
    Item a = GlassItem(1, {63.0, 8.0, 44.0, 44.0});
    a.explicitID = GlassEffectIdentity{"a", NamespaceID{5}};
    return a;
}

Item DemoB() {
    Item b = GlassItem(2, {127.0, 8.0, 120.0, 44.0});
    b.explicitID = GlassEffectIdentity{"b", NamespaceID{5}};
    return b;
}

} // namespace

TEST_CASE("GlassContainer over time: the Morph toggle matches \"b\" to \"a\": its Appearance held for the start delay, then on the container's "
          "spring from a fifth of its size, the smoothness still") {
    // Inputs: the demo's "a" alone; at t = 0.25 the toggle adds "b" with Animation.default (withAnimation(.default)).
    Script script;
    script.settings = DemoSettings();
    script.items = {DemoA()};
    script.events = {{0.25, {DemoA(), DemoB()}, Default()}};
    script.duration = 2.0;
    const std::vector<Moment> frames = Run(script);

    const int toggle = FrameAtOrAfter(0.25);
    const FrameElement* b0 = Drawn(frames[toggle], 2);
    REQUIRE(b0 != nullptr);
    REQUIRE(b0->startDelay.has_value());
    CHECK(b0->transition == FrameElement::Transition::Matched);
    // adjustMatchedEntry's start for an insertion: pending nil, so factor 1, opacity 0, blur 10, settings (0.2, 16, 16, 10).
    const GlassContainer::AppearanceSettings settings = GlassContainer::MatchedAppearanceSettings();
    GlassContainer::Appearance start = GlassContainer::AppearanceInit();
    start.pending.reset();
    start.factor = 1.0, start.opacity = 0.0, start.blurRadius = settings.blurRadius, start.settings = settings;
    GlassContainer::Appearance end = start;
    GlassContainer::AdvanceAppearance(end, Runtime::TransitionPhase::WillAppear, std::nullopt);
    const Rect bFrame = DemoB().frame;
    // The start delay fires on the Graph's clock (Graph::Schedule) at the first frame at or after the toggle + delay.
    const int fire = FrameAtOrAfter(0.25 + *b0->startDelay);
    const int samples = static_cast<int>(frames.size()) - fire;
    const std::vector<double> factor = SpringOf(ContainerSpring(), start.factor, end.factor, samples, fire - toggle);
    const std::vector<double> opacity = SpringOf(ContainerSpring(), start.opacity, end.opacity, samples, fire - toggle);
    const std::vector<double> blur = SpringOf(ContainerSpring(), start.blurRadius, end.blurRadius, samples, fire - toggle);
    for (int k = 0; k < static_cast<int>(frames.size()); ++k) {
        const Moment& f = frames[k];
        INFO("frame " << k);
        CHECK(f.frame.smoothness.value == 24.0);
        // One Effect: "b" is still glass (no start glass), so it shares the Effect of "a".
        CHECK(f.effects.size() == 1);
        const FrameElement* a = Drawn(f, 1);
        REQUIRE(a != nullptr);
        const FrameElement* b = Drawn(f, 2);
        if (k < toggle) {
            CHECK(b == nullptr);
            CHECK(f.entries.size() == 1);
            CHECK(a->frame.x == 63.0);
            CHECK(a->frame.width == 44.0);
            continue;
        }
        REQUIRE(b != nullptr);
        CHECK(f.entries.size() == 2);
        const double expectedFactor = k <= fire ? start.factor : factor[k - fire];
        CHECK(b->scaleFactor == expectedFactor);
        CHECK(b->contentOpacity == (k <= fire ? start.opacity : opacity[k - fire]));
        // The pulse of two of like areas adds its own blur.
        CHECK(b->contentBlurRadius >= (k <= fire ? start.blurRadius : blur[k - fire]));
        // The pulse makes it larger than its Appearance's scale by a fifth at most, and passes its size a little on its way back.
        const Rect expected = GlassContainer::AppearanceFrame(bFrame, expectedFactor, settings);
        if (expected.width > 1.0) CHECK(b->frame.width / expected.width <= 1.2);
    }
    CHECK(Drawn(frames.back(), 1)->frame.x == 63.0);
    CHECK(Drawn(frames.back(), 1)->frame.width == 44.0);
    // A fifth of its size at the start, its own at the end.
    CHECK(Drawn(frames[toggle], 2)->frame.width == doctest::Approx(120.0 * 0.2));
    CHECK(Drawn(frames.back(), 2)->frame.width == 120.0);
    CHECK(Drawn(frames.back(), 2)->transition == FrameElement::Transition::None);
}

TEST_CASE("GlassContainer over time: a glass that comes out of another makes both pulse and kicks both the way it goes; the source pulses about the "
          "side of the container it is on") {
    // Inputs: two circles 60 points apart, centre to centre, in a room of 400 x 60; the source is on its left.
    Script script;
    script.settings = DemoSettings();
    Item b = DemoB();
    b.frame = {123.0, 8.0, 44.0, 44.0};
    script.items = {DemoA()};
    script.events = {{0.25, {DemoA(), b}, Default()}};
    script.duration = 3.0;
    const std::vector<Moment> frames = Run(script);
    const int toggle = FrameAtOrAfter(0.25);
    CHECK(Drawn(frames[toggle], 1)->frame.x == doctest::Approx(63.0));
    CHECK(Drawn(frames[toggle], 1)->frame.width == doctest::Approx(44.0));
    double widest = 0.0, farthest = 0.0, blurred = 0.0;
    for (int k = toggle; k < static_cast<int>(frames.size()); ++k) {
        const FrameElement* a = Drawn(frames[k], 1);
        REQUIRE(a != nullptr);
        INFO("frame " << k);
        // About its left edge, which only the kick moves: a sixth of the way to the other at most.
        if (k - toggle < 3) CHECK(a->frame.x == doctest::Approx(63.0));
        widest = std::max(widest, a->frame.width), farthest = std::max(farthest, a->frame.x - 63.0), blurred = std::max(blurred, a->contentBlurRadius);
    }
    // min((44 + 16) / 44, 1.2) of its size at the top, were the fall not to begin before it; it passes 1 on the way.
    CHECK(widest > 44.0 * 1.03);
    CHECK(widest <= 44.0 * 1.2);
    CHECK(farthest > 1.0);
    CHECK(farthest < 60.0 / 6.0);
    CHECK(blurred > 1.0);
    CHECK(Drawn(frames.back(), 1)->frame.x == 63.0);
    CHECK(Drawn(frames.back(), 1)->contentBlurRadius == 0.0);
    CHECK(Drawn(frames.back(), 2)->frame.x == 123.0);
}

TEST_CASE("GlassContainer over time: a morph reversed mid-way retargets the moving frame, its position and velocity carried "
          "(FluidSpringAnimation.shouldMerge)") {
    // Inputs: spacing 60, a 300 x 100 container; "a" in namespace 7 at (0, 0, 44, 44) is replaced at t = 0.1 by "b" at
    // (100, 0, 44, 44) and "a" comes back at t = 0.3, both with Animation.default. Each is the other's closest, so each update
    // reuses the drawn entry (migrateID, reuseEntry): one element, one stable id, its frame on the container's spring.
    Script script;
    script.settings = {60.0, {300, 100}, 1.0};
    Item a = GlassItem(1, {0, 0, 44, 44});
    a.explicitID = GlassEffectIdentity{"a", NamespaceID{7}};
    Item b = GlassItem(2, {100, 0, 44, 44});
    b.explicitID = GlassEffectIdentity{"b", NamespaceID{7}};
    script.items = {a};
    script.events = {{0.1, {b}, Default()}, {0.3, {a}, Default()}};
    script.duration = 2.0;
    const std::vector<Moment> frames = Run(script);

    const int morph = FrameAtOrAfter(0.1), reverse = FrameAtOrAfter(0.3);
    const std::uint64_t stable = frames.front().frame.elements.at(0).stableID;
    // The reference: the container's spring at rest on 0, moved to 100 at the morph, retargeted to 0 at the reversal.
    Runtime::Spring spring(ContainerSpring().Parameters(), 0.0);
    std::vector<double> expected, velocity;
    for (int k = 0; k < static_cast<int>(frames.size()); ++k) {
        if (k > 0) spring.Advance(Interval);
        if (k == morph) spring.SetTarget(100.0);
        if (k == reverse) spring.SetTarget(0.0);
        expected.push_back(spring.Value());
        velocity.push_back(spring.Velocity());
    }
    for (int k = 0; k < static_cast<int>(frames.size()); ++k) {
        const Moment& f = frames[k];
        INFO("frame " << k);
        REQUIRE(f.frame.elements.size() == 1);
        const FrameElement& e = f.frame.elements[0];
        CHECK(e.stableID == stable);
        CHECK(e.transition == FrameElement::Transition::None);
        CHECK(e.frame.x == expected[k]);
        CHECK(e.frame.width == 44.0);
        CHECK(e.contentOpacity == 1.0);
        CHECK(f.entries.size() == 1);
    }
    // At the reversal the frame is moving towards 100 at speed; the retarget keeps that velocity, so the frame goes on
    // towards 100 for some frames before it turns, unlike a spring started at rest from the same place.
    CHECK(velocity[reverse] > 100.0);
    Runtime::Spring fresh(ContainerSpring().Parameters(), expected[reverse]);
    fresh.SetTarget(0.0);
    fresh.Advance(Interval);
    CHECK(frames[reverse + 1].frame.elements[0].frame.x > frames[reverse].frame.elements[0].frame.x);
    CHECK(fresh.Value() < expected[reverse]);
    double peak = 0.0;
    for (const Moment& f : frames) peak = std::max(peak, f.frame.elements[0].frame.x);
    CHECK(peak < 100.0);
    CHECK(frames.back().frame.elements[0].frame.x == 0.0);
}

TEST_CASE("GlassContainer over time: the Morph toggle reversed mid-morph: \"b\" leaves matched to \"a\", its frame kept, its Appearance put on "
          "adjustMatchedEntry's removal start and moved to the didDisappear target (seam AppearanceRetarget)") {
    // Inputs: the demo's "a"; "b" added at t = 0.25 and removed at t = 0.55 (mid-morph: its start delay fired at 0.47 s), both with Animation.default.
    Script script;
    script.settings = DemoSettings();
    script.items = {DemoA()};
    script.events = {{0.25, {DemoA(), DemoB()}, Default()}, {0.55, {DemoA()}, Default()}};
    script.duration = 3.0;
    const std::vector<Moment> frames = Run(script);

    const int out = FrameAtOrAfter(0.55);
    const FrameElement* before = Drawn(frames[out - 1], 2);
    const FrameElement* reversed = Drawn(frames[out], 2);
    REQUIRE(before != nullptr);
    REQUIRE(reversed != nullptr);
    // The same entry (its stable id), now leaving, matched again.
    CHECK(reversed->stableID == before->stableID);
    CHECK(reversed->leaving);
    CHECK(reversed->transition == FrameElement::Transition::Matched);
    // adjustMatchedEntry's start for a removal (read): pending nil, so factor 0, opacity 1, blur 0; the frame mid-morph was
    // elsewhere (seam AppearanceRetarget: Glassier puts the Appearance there at once).
    CHECK(before->scaleFactor > 0.0);
    CHECK(before->scaleFactor < 1.0);
    const GlassContainer::AppearanceSettings settings = GlassContainer::MatchedAppearanceSettings();
    GlassContainer::Appearance start = GlassContainer::AppearanceInit();
    start.pending.reset();
    start.factor = 0.0, start.opacity = 1.0, start.blurRadius = 0.0, start.settings = settings;
    GlassContainer::Appearance end = start;
    GlassContainer::AdvanceAppearance(end, Runtime::TransitionPhase::DidDisappear, std::nullopt);
    CHECK(reversed->scaleFactor == start.factor);
    CHECK(reversed->contentOpacity == start.opacity);
    CHECK(reversed->contentBlurRadius >= start.blurRadius);
    for (int k = out; k < static_cast<int>(frames.size()); ++k) {
        const FrameElement* b = Drawn(frames[k], 2);
        if (b == nullptr) break;
        INFO("frame " << k);
        CHECK(b->leaving);
    }
    // It reaches the didDisappear target and is dropped once its springs settle.
    double last = -1.0;
    int dropped = -1;
    for (int k = out; k < static_cast<int>(frames.size()); ++k) {
        const FrameElement* b = Drawn(frames[k], 2);
        if (b == nullptr) {
            dropped = k;
            break;
        }
        last = b->scaleFactor;
    }
    REQUIRE(dropped > out);
    CHECK(last == doctest::Approx(end.factor).epsilon(0.02));
    CHECK(frames.back().frame.elements.size() == 1);
}

TEST_CASE("GlassContainer over time: a union of two shapes is one entry of two items and one element whose frame is CGRectUnion of theirs, "
          "on the frame's spring") {
    // Inputs: "a" and "b" of the union "u" in namespace 3 at (63, 8, 44, 44) and (127, 8, 44, 44) (the demo's row); at t = 0.1
    // "b" moves to (171, 8, 44, 44) with Animation.default. The storage matches (the move keeps it): Animation.default moves it.
    Script script;
    script.settings = DemoSettings();
    Item a = GlassItem(1, {63.0, 8.0, 44.0, 44.0});
    a.unionID = GlassEffectIdentity{"u", NamespaceID{3}};
    Item b = GlassItem(2, {127.0, 8.0, 44.0, 44.0});
    b.unionID = GlassEffectIdentity{"u", NamespaceID{3}};
    Item moved = b;
    moved.frame = {171.0, 8.0, 44.0, 44.0};
    script.items = {a, b};
    script.events = {{0.1, {a, moved}, Default()}};
    script.duration = 2.0;
    const std::vector<Moment> frames = Run(script);

    const Rect before = GlassContainer::RectUnion(a.frame, b.frame);
    const Rect after = GlassContainer::RectUnion(a.frame, moved.frame);
    const int move = FrameAtOrAfter(0.1);
    const std::vector<double> width =
        SpringOf(Runtime::Animation::Default(), before.width, after.width, static_cast<int>(frames.size()) - move, move);
    for (int k = 0; k < static_cast<int>(frames.size()); ++k) {
        const Moment& f = frames[k];
        INFO("frame " << k);
        REQUIRE(f.entries.size() == 1);
        CHECK(f.entries[0].items.size() == 2);
        REQUIRE(f.frame.elements.size() == 1);
        CHECK(f.effects.size() == 1);
        const FrameElement& e = f.frame.elements[0];
        CHECK(e.frame.x == before.x);
        CHECK(e.frame.width == (k < move ? before.width : width[k - move]));
        CHECK(f.frame.smoothness.value == 24.0);
    }
    CHECK(frames.back().frame.elements[0].frame.width == after.width);
}
