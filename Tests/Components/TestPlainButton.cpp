// The plain button (Components/PlainButton.h): what its label's opacity says, and that a press on any of its label is its own.
#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Button.h>
#include <Glassier/Components/PlainButton.h>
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

struct Rig {
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    explicit Rig(Runtime::Element view) : graph(std::move(view).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())) { Frame(); }
    void Frame() {
        graph.Update();
        graph.Layout({200, 100});
        list = graph.Draw();
        router.SetList(list, {0.0, 0.0});
    }
    const Runtime::DrawItem* Label() const {
        for (const Runtime::DrawItem& item : list)
            if (item.kind == TextKind) return &item;
        return nullptr;
    }
    // The label's alpha as drawn: its opacity by its own colour's, against the enabled text's.
    double Shown() const {
        const ControlOverlay part = TextPart(*Label(), {});
        return part.opacity * part.color.a / HierarchicalColor(HierarchicalLevel::Primary, Appearance::Light).a;
    }
    void Send(PointerPhase phase, Point at) { router.Pointer(phase, at), Frame(); }
};

} // namespace

TEST_CASE("PlainButton: 0.75 while the press is inside, whole again outside, the action on a release inside") {
    auto fired = std::make_shared<int>(0);
    Rig rig(ActionButton("Show", [fired] { ++*fired; }).ButtonStyle(ButtonStyle::Plain()));
    REQUIRE(rig.Label() != nullptr);
    CHECK(rig.list[0].kind != GlassButtonKind);
    const Rect frame = rig.Label()->frame;
    const Point in{frame.x + 5.0, frame.y + 5.0}, out{frame.x + frame.width + 5.0, frame.y + 5.0};
    CHECK(rig.Shown() == doctest::Approx(1.0));
    rig.Send(PointerPhase::Move, in);
    CHECK(rig.Shown() == doctest::Approx(1.0));
    rig.Send(PointerPhase::Down, in);
    CHECK(rig.Shown() == doctest::Approx(0.75));
    rig.Send(PointerPhase::Drag, out);
    CHECK(rig.Shown() == doctest::Approx(1.0));
    rig.Send(PointerPhase::Up, out);
    CHECK(*fired == 0);
    rig.Send(PointerPhase::Down, in);
    rig.Send(PointerPhase::Up, in);
    CHECK(*fired == 1);
    CHECK(rig.Shown() == doctest::Approx(1.0));
}

TEST_CASE("PlainButton: disabled is half once, whatever its label does when it is disabled, and does not act") {
    auto fired = std::make_shared<int>(0);
    Rig rig(PlainButton(Components::Text("Show"), [fired] { ++*fired; }).Disabled());
    REQUIRE(rig.Label() != nullptr);
    CHECK(rig.Shown() == doctest::Approx(0.5));
    const Rect frame = rig.Label()->frame;
    rig.Send(PointerPhase::Down, {frame.x + 5.0, frame.y + 5.0});
    CHECK(rig.Shown() == doctest::Approx(0.5));
    rig.Send(PointerPhase::Up, {frame.x + 5.0, frame.y + 5.0});
    CHECK(*fired == 0);
}
