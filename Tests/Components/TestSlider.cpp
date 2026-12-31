// The glass Slider on the Runtime, headless: its frame and parts against the read metrics and colours (DesignLibrary's
// MacLinearSlider, 26B131), its pressed glass knob, and its drag tracker.

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Slider.h>

#include <doctest/doctest.h>

#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {

std::vector<DrawItem> Sliders(const DrawList& list) {
    std::vector<DrawItem> out;
    for (const DrawItem& item : list)
        if (item.kind == SliderKind) out.push_back(item);
    return out;
}

const SliderDrawing& DrawingOf(const DrawItem& item) {
    return *static_cast<const SliderDrawing*>(item.payload.get());
}

std::vector<SliderPart> OfKind(const std::vector<SliderPart>& parts, SliderPart::Kind kind) {
    std::vector<SliderPart> out;
    for (const SliderPart& part : parts)
        if (part.kind == kind) out.push_back(part);
    return out;
}

bool SameColor(const Color& a, const Color& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

} // namespace

TEST_CASE("Slider: a regular slider takes the proposed width and the read breadth") {
    Graph graph(Slider(0.5));
    graph.Update();
    graph.Layout({200, 100});
    const std::vector<DrawItem> sliders = Sliders(graph.Draw());
    REQUIRE(sliders.size() == 1);
    CHECK(sliders[0].frame.width == 200.0);
    CHECK(sliders[0].frame.height == 16.0);
    CHECK(DrawingOf(sliders[0]).sizeClass == MacSizeClass::Medium);

    Graph large(std::move(Element(Slider(0.5))).Environment<ControlSizeKey>(ControlSize::Large));
    large.Update();
    large.Layout({200, 100});
    CHECK(Sliders(large.Draw())[0].frame.height == 20.0);
}

TEST_CASE("Slider: the track, the fill and the knob of a regular slider at rest") {
    SliderDrawing drawing;
    drawing.value = 0.5;
    drawing.appearsActive = false; // the fill's kind 3 (hierarchical); an active window gives kind 1, below
    const std::vector<SliderPart> parts = SliderParts(drawing, {200.0, 16.0});

    // The track: four MacControlFill layers over the whole width, 6 thick, centred; quaternaryLabelColor then nothing visible.
    const std::vector<SliderPart> track = OfKind(parts, SliderPart::Kind::Track);
    REQUIRE(track.size() == 4);
    CHECK(track[0].frame.x == 0.0);
    CHECK(track[0].frame.y == 5.0);
    CHECK(track[0].frame.width == 200.0);
    CHECK(track[0].frame.height == 6.0);
    CHECK(track[0].cornerRadius == 3.0);
    CHECK(SameColor(*track[0].color, HierarchicalColor(HierarchicalLevel::Quaternary, Appearance::Light)));
    CHECK(track[0].opacity == 1.0);
    CHECK(track[1].opacity == 0.0);
    CHECK(track[2].opacity == 0.0);
    CHECK(track[3].color->a == 0.0f);

    // The fill: from 0 to the knob's centre, quaternary with quinary over it.
    const std::vector<SliderPart> fill = OfKind(parts, SliderPart::Kind::Fill);
    REQUIRE(fill.size() == 4);
    CHECK(fill[0].frame.x == 0.0);
    CHECK(fill[0].frame.width == 100.0);
    CHECK(fill[0].frame.height == 6.0);
    CHECK(SameColor(*fill[1].color, HierarchicalColor(HierarchicalLevel::Quinary, Appearance::Light)));
    CHECK(fill[1].opacity == 1.0);
    CHECK(fill[2].opacity == 0.0);

    // The knob: 20 x 16 centred on the value, an opaque white capsule with its two drop shadows; the glass hidden.
    const std::vector<SliderPart> knob = OfKind(parts, SliderPart::Kind::KnobFill);
    REQUIRE(knob.size() == 1);
    CHECK(knob[0].frame.x == 90.0);
    CHECK(knob[0].frame.y == 0.0);
    CHECK(knob[0].frame.width == 20.0);
    CHECK(knob[0].frame.height == 16.0);
    CHECK(knob[0].cornerRadius == 8.0);
    CHECK(SameColor(*knob[0].color, Color{1.0f, 1.0f, 1.0f, 1.0f}));
    CHECK(knob[0].opacity == 1.0);
    REQUIRE(knob[0].shadows.size() == 2);
    CHECK(knob[0].shadows[0].radius == 2.0);
    CHECK(knob[0].shadows[0].y == 1.0);
    CHECK(knob[0].shadows[0].color.a == doctest::Approx(0.1));
    CHECK(knob[0].shadows[1].radius == 12.0);
    CHECK(knob[0].shadows[1].y == 3.0);
    const std::vector<SliderPart> glass = OfKind(parts, SliderPart::Kind::KnobGlass);
    REQUIRE(glass.size() == 1);
    CHECK(glass[0].opacity == 0.0);
    REQUIRE(glass[0].flex);
    CHECK(glass[0].flex->activation == FlexActivation::Inactive);
    CHECK_FALSE(glass[0].flex->movementSource);
}

TEST_CASE("Slider: pressed, the knob grows by 1.25 and turns to glass; the fill takes the pressed layer") {
    SliderDrawing drawing;
    drawing.value = 0.5;
    drawing.interaction = InteractionState::Pressed;
    drawing.appearance = Appearance::Dark;
    drawing.appearsActive = false;
    const std::vector<SliderPart> parts = SliderParts(drawing, {200.0, 16.0});
    const std::vector<SliderPart> knob = OfKind(parts, SliderPart::Kind::KnobFill);
    REQUIRE(knob.size() == 1);
    CHECK(knob[0].opacity == 0.0);
    CHECK(knob[0].frame.width == 25.0);
    CHECK(knob[0].frame.height == 20.0);
    CHECK(knob[0].frame.x == 87.5);
    CHECK(knob[0].frame.y == -2.0);
    const std::vector<SliderPart> glass = OfKind(parts, SliderPart::Kind::KnobGlass);
    REQUIRE(glass.size() == 1);
    CHECK(glass[0].opacity == 1.0);
    REQUIRE(glass[0].glass);
    CHECK(glass[0].glass->size.width == 25.0);
    CHECK(glass[0].glass->appearance == Appearance::Dark);
    REQUIRE(glass[0].flex);
    CHECK(glass[0].flex->activation == FlexActivation::AlwaysActive);
    CHECK(glass[0].flex->movementSource);
    CHECK(glass[0].flex->settings.touch.movementScalePoints == 10.0);
    const std::vector<SliderPart> fill = OfKind(parts, SliderPart::Kind::Fill);
    CHECK(fill[2].opacity == 1.0);
    CHECK(SameColor(*fill[2].color, HierarchicalColor(HierarchicalLevel::Quaternary, Appearance::Dark)));
}

TEST_CASE("Slider: disabled, the fill is at half opacity") {
    SliderDrawing drawing;
    drawing.value = 0.25;
    drawing.interaction = InteractionState::Disabled;
    drawing.appearsActive = false;
    const std::vector<SliderPart> parts = SliderParts(drawing, {200.0, 16.0});
    for (const SliderPart& part : OfKind(parts, SliderPart::Kind::Fill)) CHECK(part.opacity <= 0.5);
    CHECK(OfKind(parts, SliderPart::Kind::Track)[0].opacity == 1.0);
}

TEST_CASE("Slider: in an active window the fill is MacControlFill's kind 1, the tint: the accent, quaternary, 0.75 of the accent") {
    // MacLinearSliderTrack's second Environment is appearsActive (key path pattern 0x195f9afe0, getter sub_195DB0CEC); the fill's
    // kind is 1 when it holds (sub_195E1670C), and sub_195E4541C's kind 1 gives: the tint, .quaternary at the filled opacity,
    // the tint at 0.75 (0x3F400000), the pressed layer. The unfilled track stays kind 3.
    SliderDrawing drawing;
    drawing.value = 0.5;
    CHECK(drawing.appearsActive);
    const std::vector<SliderPart> parts = SliderParts(drawing, {200.0, 16.0});
    const Color accent = AccentColor(Appearance::Light);
    const std::vector<SliderPart> fill = OfKind(parts, SliderPart::Kind::Fill);
    REQUIRE(fill.size() == 4);
    CHECK(SameColor(*fill[0].color, accent));
    CHECK(fill[0].opacity == 1.0);
    CHECK(SameColor(*fill[1].color, HierarchicalColor(HierarchicalLevel::Quaternary, Appearance::Light)));
    CHECK(fill[1].opacity == 1.0);
    CHECK(SameColor(*fill[2].color, accent));
    CHECK(fill[2].opacity == 0.75);
    CHECK(fill[3].opacity == 0.0);
    const std::vector<SliderPart> track = OfKind(parts, SliderPart::Kind::Track);
    CHECK(SameColor(*track[0].color, HierarchicalColor(HierarchicalLevel::Quaternary, Appearance::Light)));

    drawing.interaction = InteractionState::Pressed;
    const std::vector<SliderPart> pressed = OfKind(SliderParts(drawing, {200.0, 16.0}), SliderPart::Kind::Fill);
    CHECK(pressed[3].opacity == 1.0);
    CHECK(SameColor(*pressed[3].color, HierarchicalColor(HierarchicalLevel::Quaternary, Appearance::Light)));
}

TEST_CASE("Slider: the tracker presses, drags and releases with the read value mapping") {
    SliderTracker tracker;
    // On the knob (centre 100 at 0.5): the offset keeps the knob under the pointer.
    std::optional<double> value = tracker.Handle(SliderTracker::Event::Down, {104.0, 8.0}, {200.0, 16.0}, 20.0, 0.5);
    CHECK(tracker.State() == InteractionState::Pressed);
    REQUIRE(value);
    CHECK(*value == 0.5);
    value = tracker.Handle(SliderTracker::Event::Move, {149.0, 8.0}, {200.0, 16.0}, 20.0, 0.5);
    REQUIRE(value);
    CHECK(*value == doctest::Approx(0.75));
    value = tracker.Handle(SliderTracker::Event::Up, {149.0, 8.0}, {200.0, 16.0}, 20.0, 0.75);
    CHECK_FALSE(value);
    CHECK(tracker.State() == InteractionState::Rollover);
    // Away from the knob: the knob jumps to the pointer.
    value = tracker.Handle(SliderTracker::Event::Down, {28.0, 8.0}, {200.0, 16.0}, 20.0, 0.75);
    REQUIRE(value);
    CHECK(*value == doctest::Approx(0.1));
    tracker.Handle(SliderTracker::Event::Up, {28.0, 8.0}, {200.0, 16.0}, 20.0, 0.1);
    tracker.Handle(SliderTracker::Event::Leave, {300.0, 8.0}, {200.0, 16.0}, 20.0, 0.1);
    CHECK(tracker.State() == InteractionState::Idle);
}
