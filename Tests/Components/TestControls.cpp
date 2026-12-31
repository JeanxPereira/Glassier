// The controls over MacControlFill: the fills by kind (sub_195E4541C), the push button, the checkbox and the radio button, the segmented
// control, and their presses through the Runtime (Notes\DesignLibrary\PushButton.md, CheckboxAndRadio.md, SegmentedControl.md).
#include <Glassier/Components/Checkbox.h>
#include <Glassier/Components/ControlGroup.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/Components/SliderControl.h>
#include <Glassier/Components/SliderMetrics.h>
#include <Glassier/Components/Stepper.h>
#include <Glassier/Components/TabView.h>
#include <Glassier/Components/Text.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::PointerPhase;

namespace {

// One control, its root at (10, 20), and a router over it.
struct Rig {
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    explicit Rig(Runtime::Element control, bool active = true)
        : graph(std::move(control).Environment<LabelMeasureKey>(std::make_shared<FixedMeasure>()).Environment<AppearsActiveKey>(active)) {
        Frame();
    }
    void Frame() {
        graph.Update();
        graph.Layout({400, 100});
        list = graph.Draw();
        router.SetList(list, {10.0, 20.0});
    }
    void Click(double x, double y = 8.0) {
        router.Pointer(PointerPhase::Down, {10.0 + x, 20.0 + y});
        Frame();
        router.Pointer(PointerPhase::Up, {10.0 + x, 20.0 + y});
        Frame();
    }
};

float Alpha(HierarchicalLevel level) { return HierarchicalColor(level, Appearance::Light).a; }

} // namespace

TEST_CASE("ControlFillLayers: each kind's four fills") {
    const auto plain = ControlFillLayers(ControlFillKind::Plain, InteractionState::Idle, false, Appearance::Light);
    CHECK(plain[0].color.a == Alpha(HierarchicalLevel::Quinary));
    CHECK(plain[1].color.a == doctest::Approx(Alpha(HierarchicalLevel::Primary) * 0.03f));
    CHECK(plain[2].opacity == 0.0);
    CHECK(plain[3].color.a == 0.0f);
    const auto pressed = ControlFillLayers(ControlFillKind::Plain, InteractionState::Pressed, true, Appearance::Light);
    CHECK(pressed[0].color.a == Alpha(HierarchicalLevel::Quaternary));
    CHECK(pressed[2].color.a == Alpha(HierarchicalLevel::Quaternary));
    CHECK(pressed[2].opacity == 1.0);
    const auto faint = ControlFillLayers(ControlFillKind::FaintTint, InteractionState::Disabled, true, Appearance::Light);
    CHECK(faint[0].opacity == 0.05 * 0.5);
    CHECK(faint[1].opacity == 0.2 * 0.5);
    CHECK(faint[2].opacity == 0.0);
    CHECK(PushButtonFillKind(TintProminence::None, true) == ControlFillKind::Plain);
    CHECK(PushButtonFillKind(TintProminence::Standard, true) == ControlFillKind::FaintTint);
    CHECK(PushButtonFillKind(TintProminence::Increased, true) == ControlFillKind::Tint);
    CHECK(PushButtonFillKind(TintProminence::Increased, false) == ControlFillKind::Plain);
}

TEST_CASE("PushButton: the glass button's paddings, the action on a release inside, highlighted only while inside") {
    int pressed = 0;
    Rig rig(PushButton("Done", [&] { ++pressed; }, true));
    CHECK(rig.list[0].frame.width == 28.0 + 24.0);
    CHECK(rig.list[0].frame.height == 24.0);
    const auto drawing = [&] { return *static_cast<const PushButtonDrawing*>(rig.list[0].payload.get()); };
    rig.router.Pointer(PointerPhase::Down, {15, 25});
    rig.Frame();
    CHECK(drawing().interaction == InteractionState::Pressed);
    rig.router.Pointer(PointerPhase::Move, {15, 90});
    rig.Frame();
    CHECK(drawing().interaction == InteractionState::Idle);
    rig.router.Pointer(PointerPhase::Up, {15, 90});
    CHECK(pressed == 0);
    rig.Frame();
    rig.Click(5.0);
    CHECK(pressed == 1);
    std::vector<ControlOverlay> parts;
    AppendPushButtons(rig.list, {10.0, 20.0}, parts);
    CHECK(parts.front().color.b == 1.0f);          // the accent
    CHECK(parts.front().cornerRadius == 6.0);
    CHECK(parts.back().text == "Done");
    CHECK(parts.back().color.r == 1.0f);
    CHECK(parts.back().frame.x == 10.0 + 12.0);
    Rig behind(PushButton("Done", {}, true), false);
    parts.clear();
    AppendPushButtons(behind.list, {0.0, 0.0}, parts);
    CHECK(parts.front().color.b == 0.0f);          // no accent in an inactive window
    CHECK(parts.back().color.r == 0.0f);
}

TEST_CASE("Checkbox and RadioButton: the box, the mark and what a click asks for") {
    std::vector<bool> asked;
    Rig rig(Checkbox("Show", true, [&](bool on) { asked.push_back(on); }));
    CHECK(rig.list[0].frame.width == 16.0 + 3.0 + 28.0);
    CHECK(rig.list[0].frame.height == 16.0);
    rig.Click(30.0);   // on the title
    CHECK(asked == std::vector<bool>{false});
    std::vector<ControlOverlay> parts;
    AppendCheckboxes(rig.list, {10.0, 20.0}, parts);
    REQUIRE(parts.size() == 5);                     // three fills, the mark, the title
    CHECK(parts[0].cornerRadius == 5.5);
    CHECK(parts[3].symbol == "checkmark");
    CHECK(parts[3].pointSize == 10.5);
    CHECK(parts[3].weight.black == Symbol::MediumHeavyScalars.black);
    CHECK(parts[4].frame.x == 10.0 + 19.0);
    int picked = 0;
    Rig radio(RadioButton("", true, [&] { ++picked; }));
    parts.clear();
    AppendCheckboxes(radio.list, {0.0, 0.0}, parts);
    REQUIRE(parts.size() == 4);
    CHECK(parts[0].cornerRadius == 8.0);
    CHECK(parts[3].frame.width == 5.0);
    CHECK(parts[3].frame.x == 5.5);
    radio.Click(4.0);
    CHECK(picked == 1);
    Rig off(std::move(Checkbox("", true)).Environment<IsEnabledKey>(false));
    parts.clear();
    AppendCheckboxes(off.list, {0.0, 0.0}, parts);
    CHECK(parts[0].color.b == 0.0f);                // a disabled box is not tinted
    CHECK(parts[0].opacity == 0.5);
}

TEST_CASE("SegmentedControl: in navigation the tab glass follows the tracked segment on the spring and settles") {
    Rig rig(SegmentedControl({"Day", "W", "Month", "Year"}, 0, {}, SegmentedControlMorphology::Navigation));
    std::vector<ControlOverlay> parts;
    std::vector<ControlGlass> glasses;
    CHECK_FALSE(AppendSegmentedControls(rig.list, {0.0, 0.0}, 1.0, 0.0, parts, glasses));
    CHECK(parts.empty());
    REQUIRE(glasses.size() == 2);                   // the background, then the selection with the labels over it
    CHECK(glasses[1].shape.configuration.Variant == Glassier::Material::Recipe::GlassVariant::Tab);
    CHECK(glasses[1].shape.x == 0.0);
    CHECK(glasses[1].above.size() == 4 + 2);
    rig.router.Pointer(PointerPhase::Down, {10.0 + 80.0, 28.0});
    rig.Frame();
    glasses.clear();
    CHECK(AppendSegmentedControls(rig.list, {0.0, 0.0}, 1.0, 0.0, parts, glasses));
    glasses.clear();
    AppendSegmentedControls(rig.list, {0.0, 0.0}, 1.0, 0.1, parts, glasses);
    CHECK(glasses[1].shape.x > 0.0);
    CHECK(glasses[1].shape.x < 76.0);
    bool moving = true;
    for (double t = 0.1 + 1.0 / 60.0; t < 3.0; t += 1.0 / 60.0) {
        glasses.clear();
        moving = AppendSegmentedControls(rig.list, {0.0, 0.0}, 1.0, t, parts, glasses);
    }
    CHECK_FALSE(moving);
    CHECK(glasses[1].shape.x == doctest::Approx(76.0));
    CHECK(glasses[1].shape.configuration.Width == doctest::Approx(59.0));
    CHECK(SegmentShownIndex(0, -1) == 0);
    // Lifted while tracked: the selection over the labels, until the lift spring is back at 0 after the release.
    CHECK(glasses[0].above.size() == 4 + 2);
    CHECK(glasses[1].above.empty());
    rig.router.Pointer(PointerPhase::Up, {10.0 + 80.0, 28.0});
    rig.Frame();
    glasses.clear();
    CHECK(AppendSegmentedControls(rig.list, {0.0, 0.0}, 1.0, 3.0, parts, glasses));
    CHECK(glasses[1].above.empty());
    for (double t = 3.0 + 1.0 / 60.0; t < 5.0; t += 1.0 / 60.0) {
        glasses.clear();
        moving = AppendSegmentedControls(rig.list, {0.0, 0.0}, 1.0, t, parts, glasses);
    }
    CHECK_FALSE(moving);
    CHECK(glasses[0].above.empty());
    CHECK(glasses[1].above.size() == 4 + 2);
}

TEST_CASE("SegmentedControl: widths, the selection, the separators and the pick") {
    std::vector<int> picked;
    Rig rig(SegmentedControl({"Day", "W", "Month", "Year"}, 0, [&](int i) { picked.push_back(i); }));
    const auto& drawing = *static_cast<const SegmentedDrawing*>(rig.list[0].payload.get());
    CHECK(drawing.widths == std::vector<double>{45.0, 31.0, 59.0, 52.0});
    CHECK(rig.list[0].frame.width == 187.0);
    CHECK(rig.list[0].frame.height == 24.0);
    CHECK(SegmentAt(drawing.widths, 44.9) == 0);
    CHECK(SegmentAt(drawing.widths, 45.0) == 1);
    CHECK(SegmentAt(drawing.widths, 187.0) == -1);
    std::vector<ControlOverlay> parts;
    std::vector<ControlGlass> glasses;
    AppendSegmentedControls(rig.list, {10.0, 20.0}, 1.0, std::nullopt, parts, glasses);
    int separators = 0;
    for (const ControlOverlay& part : parts) separators += part.frame.width == 1.0;
    CHECK(separators == 2);                         // none beside the selection
    rig.Click(100.0);
    rig.Click(10.0);                                // the selected one
    CHECK(picked == std::vector<int>{2});
    rig.router.Pointer(PointerPhase::Down, {10.0 + 100.0, 28.0});
    rig.router.Pointer(PointerPhase::Move, {10.0 + 150.0, 28.0});
    rig.Frame();
    CHECK(static_cast<const SegmentedDrawing*>(rig.list[0].payload.get())->pressed == 3);
    rig.router.Pointer(PointerPhase::Up, {10.0 + 150.0, 28.0});
    CHECK(picked.back() == 3);
    rig.router.SetFullKeyboardAccess(true);
    rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down);
    CHECK(rig.router.FocusRing()->frame == Rect{10.0, 20.0, 45.0, 24.0});   // the selected segment is the key one
    const auto press = [&](Runtime::Key key) { rig.router.KeyEvent(key, Runtime::KeyPhase::Down), rig.Frame(); };
    picked.clear();
    press(Runtime::Key::Right);
    CHECK(rig.router.FocusRing()->frame == Rect{55.0, 20.0, 31.0, 24.0});
    CHECK(picked.empty());
    press(Runtime::Key::Space);
    CHECK(picked == std::vector<int>{1});
    press(Runtime::Key::Left), press(Runtime::Key::Left);                    // around the end
    CHECK(rig.router.FocusRing()->frame.x == 10.0 + 135.0);
}

TEST_CASE("Slider: an arrow is a twentieth of the whole, a page key an end, and the ring is the knob's") {
    double value = 0.5;
    const auto make = [&] { return SliderControl(value, [&](double v) { value = v; }); };
    const auto press = [&](Runtime::Key key) {
        Rig rig(make());
        rig.router.SetFullKeyboardAccess(true);
        rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down);
        const Rect ring = rig.router.FocusRing()->frame;
        CHECK(ring.x + ring.width * 0.5 == doctest::Approx(10.0 + SliderKnobCenter(value, rig.list[0].frame.width, ring.width)));
        rig.router.KeyEvent(key, Runtime::KeyPhase::Down);
    };
    press(Runtime::Key::Right), press(Runtime::Key::Up);
    CHECK(value == doctest::Approx(0.6));
    press(Runtime::Key::Down);
    CHECK(value == doctest::Approx(0.55));
    press(Runtime::Key::PageUp);
    CHECK(value == 1.0);
    press(Runtime::Key::Right);
    CHECK(value == 1.0);
    press(Runtime::Key::PageDown);
    CHECK(value == 0.0);
}

TEST_CASE("Stepper: a key steps and holds its arrow highlighted a tenth of a second") {
    std::vector<double> values;
    Rig rig(Stepper({.value = 3.0}, [&](double v) { values.push_back(v); }));
    rig.router.SetFullKeyboardAccess(true);
    rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down);
    CHECK(rig.router.KeyEvent(Runtime::Key::Up, Runtime::KeyPhase::Down));
    rig.Frame();
    CHECK(values == std::vector<double>{4.0});
    const auto up = [&] { return static_cast<const StepperDrawing*>(rig.list[0].payload.get())->up; };
    CHECK(up() == InteractionState::Pressed);
    CHECK(rig.list[0].input->Wake(7.0) == std::optional<double>(7.0 + StepperKeyHighlight));
    CHECK(rig.list[0].input->Wake(7.2) == std::nullopt);
    rig.Frame();
    CHECK(up() == InteractionState::Idle);
    CHECK(values.size() == 1);
}

TEST_CASE("PopUpButton: what is typed picks the first title it begins, after a second of quiet and while the focus stays") {
    std::vector<int> picked;
    Rig rig(PopUpButton({"Lisbon", "New Delhi", "New York", "\xC3\x89vora"}, 0, [&](int i) { picked.push_back(i); }));
    rig.router.SetFullKeyboardAccess(true);
    rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down);
    const auto input = rig.list[0].input;
    CHECK_FALSE(rig.router.Text(" "));
    CHECK(rig.router.Text("n"));
    CHECK(input->Wake(1.0) == std::optional<double>(2.0));
    rig.router.Text("ew");
    CHECK(rig.router.KeyEvent(Runtime::Key::Space, Runtime::KeyPhase::Down));   // a character of the search, not the menu
    rig.router.Text(" "), rig.router.Text("Y");
    CHECK(input->Wake(1.9) == std::optional<double>(2.9));
    CHECK(picked.empty());
    CHECK_FALSE(input->Wake(2.9));
    CHECK(picked == std::vector<int>{2});
    rig.router.Text("\xC3\xA9");
    input->Wake(4.0), input->Wake(5.0);
    CHECK(picked.back() == 3);
    rig.router.Text("l");
    rig.router.Focus(std::nullopt);
    CHECK_FALSE(input->Wake(9.0));
    CHECK(picked.size() == 2);
}

TEST_CASE("TabView: the ring goes around the key segment the arrows move, its four corners at the navigation radius") {
    Rig rig(TabView({"One", "Two", "Three"}, 0, {}, Components::Text("Body")));
    rig.router.SetFullKeyboardAccess(true);
    rig.router.KeyEvent(Runtime::Key::Tab, Runtime::KeyPhase::Down);
    CHECK_FALSE(rig.router.FocusRing());                         // no key segment before an arrow
    rig.router.KeyEvent(Runtime::Key::Right, Runtime::KeyPhase::Down);
    rig.Frame();
    const Runtime::DrawItem* box = nullptr;
    const Runtime::DrawItem* header = nullptr;
    for (const Runtime::DrawItem& item : rig.list) {
        if (item.kind == std::string(TabPaneKind)) box = &item;
        if (item.kind == std::string(SegmentedControlKind)) header = &item;
    }
    REQUIRE(box != nullptr);
    REQUIRE(header != nullptr);
    const auto& segments = static_cast<const SegmentedDrawing*>(header->payload.get())->widths;
    const auto ring = rig.router.FocusRing();
    REQUIRE(ring);
    CHECK(ring->frame.x == doctest::Approx(10.0 + header->frame.x + segments[0]));
    CHECK(ring->frame.y == doctest::Approx(20.0 + header->frame.y));
    CHECK(ring->frame.width == doctest::Approx(segments[1]));
    CHECK(ring->frame.height == doctest::Approx(header->frame.height));
    CHECK(ring->cornerRadius == doctest::Approx(SegmentFocusRadius(GlassButtonBorderShape(ControlSize::Regular), ControlSize::Regular,
                                                                   MacSizeClass::Medium, true, ring->frame)));
    CHECK(SegmentFocusRadius(BorderShape::RoundedRectangle, ControlSize::Regular, MacSizeClass::Medium, true, {}) == 4.0);
    CHECK(SegmentFocusRadius(BorderShape::RoundedRectangle, ControlSize::Small, MacSizeClass::Small, true, {}) == 3.0);
    CHECK(SegmentFocusRadius(BorderShape::Capsule, ControlSize::Regular, MacSizeClass::Medium, true, {0, 0, 40, 24}) == 12.0);
}

TEST_CASE("ControlGroup: a click acts, a toggle turns over, a menu alone opens at the press and one beside an action when it is held") {
    int acted = 0;
    bool on = false;
    std::vector<MenuRequest> opened;
    const std::vector<MenuItem> menu{{.title = "Later"}};
    const auto present = std::make_shared<const std::function<void(MenuRequest)>>([&](MenuRequest request) { opened.push_back(std::move(request)); });
    // Four letters are 28 wide: each segment is 52.
    Rig rig(ControlGroup({{.title = "Send", .action = [&] { ++acted; }, .menu = menu, .menuIndicator = false},
                          {.title = "Bold", .on = Runtime::Binding<bool>([&] { return on; }, [&](bool value) { on = value; })},
                          {.title = "More", .menu = menu},
                          {.title = "Gone", .action = [&] { ++acted; }, .enabled = false}})
                .Environment<MenuPresenterKey>(present));
    CHECK(rig.list[0].frame.width == 4.0 * 52.0);
    rig.Click(10.0);
    CHECK(acted == 1);
    rig.Click(60.0);
    CHECK(on);
    rig.Click(170.0);
    CHECK(acted == 1);
    CHECK(opened.empty());
    rig.router.Pointer(PointerPhase::Down, {10.0 + 110.0, 28.0});
    REQUIRE(opened.size() == 1);
    CHECK(opened[0].at.x == 104.0 - 1.0);
    CHECK(opened[0].at.y == 24.0 + 2.0);
    opened[0].closed();
    rig.Frame();
    rig.router.Pointer(PointerPhase::Up, {10.0 + 110.0, 28.0});
    rig.Frame();
    // Held: the menu, and no action after it.
    rig.router.Pointer(PointerPhase::Down, {20.0, 28.0});
    rig.Frame();
    rig.list[0].input->Wake(5.0);
    rig.list[0].input->Wake(5.0 + SegmentMenuDelay * 0.5);
    CHECK(opened.size() == 1);
    rig.list[0].input->Wake(5.0 + SegmentMenuDelay);
    REQUIRE(opened.size() == 2);
    CHECK(opened[1].at.x == 2.0);
    rig.Frame();
    rig.router.Pointer(PointerPhase::Up, {20.0, 28.0});
    CHECK(acted == 1);
}

TEST_CASE("ComboButton: the arrow's half is as wide as it is with its insets, and has no action to click when there is none") {
    std::vector<MenuRequest> opened;
    const auto present = std::make_shared<const std::function<void(MenuRequest)>>([&](MenuRequest request) { opened.push_back(std::move(request)); });
    Rig rig(ComboButton("Send", {}, {{.title = "Later"}}).Environment<MenuPresenterKey>(present));
    CHECK(rig.list[0].frame.width == 52.0 + 17.0 + 10.0);
    rig.router.Pointer(PointerPhase::Down, {20.0, 28.0});
    CHECK(opened.empty());
    rig.router.Pointer(PointerPhase::Up, {20.0, 28.0});
    rig.router.Pointer(PointerPhase::Down, {10.0 + 60.0, 28.0});
    CHECK(opened.size() == 1);
}
