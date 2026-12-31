// The focus of views that are no controls, the bindings that follow it, and the keys a focused view leaves (Element::Focusable, Focused, OnKeyPress).
#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <utility>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

// A leaf of a size, with a control's handler or without.
Element Tile(std::shared_ptr<InputHandler> input = nullptr) {
    LeafOptions o;
    o.kind = "Tile";
    o.sizing = [](const ProposedSize&) { return Size{40.0, 40.0}; };
    o.input = std::move(input);
    return Leaf(std::move(o));
}

// A control that takes the focus of its presses, and one key.
struct Control final : InputHandler {
    bool FocusOnPress() const override { return true; }
    bool Focusable() const override { return true; }
    bool OnKey(Key key, KeyPhase, KeyModifiers) override { return key == Key::A; }
};

struct Rig {
    Graph graph;
    InputRouter router;
    explicit Rig(Element root) : graph(std::move(root)) { Frame(); }
    void Frame() {
        graph.Update(), graph.Layout({200.0, 200.0});
        router.SetList(graph.Draw(), {});
    }
    void Tap(double x, double y) { router.Pointer(PointerPhase::Down, {x, y}), router.Pointer(PointerPhase::Up, {x, y}); }
    bool Press(Key key, KeyPhase phase = KeyPhase::Down) { return router.KeyEvent(key, phase); }
};

} // namespace

TEST_CASE("Focus: a press on a focusable view gives it the focus, and its own gestures and controls have the press all the same") {
    int taps = 0;
    const auto control = std::make_shared<Control>();
    // Two views side by side from the left: 0 to 40 with a tap, 40 to 80 with a control in it.
    Rig rig(HStack(VerticalAlignment::Center, 0.0, Tile().OnTapGesture([&] { ++taps; }).Focusable(), Tile(control).Focusable()));
    CHECK_FALSE(rig.router.Focused().has_value());
    rig.Tap(20.0, 20.0);
    CHECK(taps == 1);
    REQUIRE(rig.router.Focused().has_value());
    CHECK(rig.router.FocusedFrame()->x == 0.0);
    const auto first = rig.router.Focused();
    rig.Tap(60.0, 20.0);
    CHECK(rig.router.Focused() != first);
    // The control's own focus, not the ground's behind it.
    CHECK(rig.Press(Key::A));
}

TEST_CASE("Focus: Tab stops at a focusable view without full keyboard access, and not at one that is not") {
    Rig rig(HStack(VerticalAlignment::Center, 0.0, Tile().Focusable(false), Tile().Focusable(), Tile(std::make_shared<Control>())));
    CHECK(rig.Press(Key::Tab));
    REQUIRE(rig.router.FocusedFrame().has_value());
    CHECK(rig.router.FocusedFrame()->x == 40.0);
}

TEST_CASE("OnKeyPress: what the focused view leaves goes to the views around it, the innermost first, until one takes it") {
    std::string told;
    Rig rig(Tile(std::make_shared<Control>())
                .OnKeyPress([&](const KeyPress& press) { return told += press.phase == KeyPhase::Repeat ? "in* " : "in ", press.key == Key::Space; })
                .Padding(10.0)
                .OnKeyPress(Key::Return, [&] { return told += "return ", true; }));
    CHECK_FALSE(rig.Press(Key::Space));   // nothing has the focus
    CHECK(told.empty());
    rig.Tap(30.0, 30.0);
    CHECK(rig.Press(Key::A));   // the control's own
    CHECK(told.empty());
    CHECK(rig.Press(Key::Space));
    CHECK(rig.Press(Key::Space, KeyPhase::Repeat));
    CHECK_FALSE(rig.Press(Key::Space, KeyPhase::Up));
    CHECK(told == "in in* ");
    CHECK(rig.Press(Key::Return));
    CHECK(told == "in in* in return ");
    CHECK_FALSE(rig.Press(Key::Escape));
}

TEST_CASE("Focused: the binding follows the focus, and the focus the binding") {
    bool first = false, second = false;
    const auto to = [](bool& value) { return Binding<bool>([&value] { return value; }, [&value](bool now) { value = now; }); };
    Rig rig(HStack(VerticalAlignment::Center, 0.0, Tile().Focusable().Focused(to(first)), Tile().Focusable().Focused(to(second))));
    rig.Tap(20.0, 20.0);
    CHECK(first);
    CHECK_FALSE(second);
    rig.Tap(60.0, 20.0);
    CHECK_FALSE(first);
    CHECK(second);
    first = true;
    rig.Frame();
    CHECK(rig.router.FocusedFrame()->x == 0.0);
    CHECK_FALSE(second);
    first = false;
    rig.Frame();
    CHECK_FALSE(rig.router.Focused().has_value());
}

TEST_CASE("Focused: a view whose modifier is around two that take the focus keeps it while the focus moves between them") {
    int changes = 0;
    bool inside = false;
    Rig rig(HStack(VerticalAlignment::Center, 0.0, Tile().Focusable(), Tile().Focusable()).Focused(Binding<bool>([&] { return inside; }, [&](bool now) { inside = now, ++changes; })));
    rig.Tap(20.0, 20.0);
    rig.Tap(60.0, 20.0);
    CHECK(inside);
    CHECK(changes == 1);
}
