// SwiftUI's gestures as an InputRouter recognizes them (Notes\\SwiftUICore\\Gestures26B131.md).

#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

// A leaf of a size, with a control's handler or without.
Element Tile(double w, double h, std::shared_ptr<InputHandler> input = nullptr) {
    LeafOptions o;
    o.kind = "Tile";
    o.sizing = [w, h](const ProposedSize&) { return Size{w, h}; };
    o.input = std::move(input);
    return Leaf(std::move(o));
}

struct Control final : InputHandler {
    std::vector<PointerPhase> told;
    void OnPointer(PointerPhase phase, Point, Size, int, KeyModifiers) override {
        if (phase != PointerPhase::Move) told.push_back(phase);
    }
};

struct Rig {
    Graph graph;
    InputRouter router;
    explicit Rig(Element root) : graph(std::move(root)) {
        graph.Update(), graph.Layout({200.0, 200.0});
        router.SetList(graph.Draw(), {});
    }
    void At(PointerPhase phase, double x, double y, double time) { router.SetTime(time), router.Pointer(phase, {x, y}); }
    void Tap(double x, double y, double time) { At(PointerPhase::Down, x, y, time), At(PointerPhase::Up, x, y, time + 0.05); }
};

} // namespace

TEST_CASE("Gestures: a tap is told on the release, the innermost view's alone, and none released off its view") {
    std::string told;
    Rig rig(Tile(40.0, 40.0).OnTapGesture([&] { told += "in "; }).Padding(10.0).ContentShape().OnTapGesture([&] { told += "out "; }));
    rig.At(PointerPhase::Down, 30.0, 30.0, 0.0);
    CHECK(told.empty());
    rig.At(PointerPhase::Up, 30.0, 30.0, 0.1);
    CHECK(told == "in ");
    // In the padding, which the content shape makes part of the outer view.
    rig.Tap(5.0, 5.0, 1.0);
    CHECK(told == "in out ");
    rig.At(PointerPhase::Down, 30.0, 30.0, 2.0), rig.At(PointerPhase::Move, 150.0, 150.0, 2.1), rig.At(PointerPhase::Up, 150.0, 150.0, 2.2);
    CHECK(told == "in out ");
}

TEST_CASE("Gestures: a tap waits for a double tap to fail, 0.35 seconds after the first, and is not told when it comes") {
    std::string told;
    Rig rig(Tile(40.0, 40.0).OnTapGesture([&] { told += "two "; }, 2).OnTapGesture([&] { told += "one "; }));
    rig.Tap(10.0, 10.0, 0.0);
    CHECK(told.empty());
    CHECK(rig.router.Step(0.1).value() == doctest::Approx(0.4));
    CHECK_FALSE(rig.router.Step(0.45).has_value());
    CHECK(told == "one ");
    rig.Tap(10.0, 10.0, 1.0), rig.Tap(10.0, 10.0, 1.2);
    CHECK(told == "one two ");
    rig.router.Step(2.0);
    CHECK(told == "one two ");
}

TEST_CASE("Gestures: a long press is told while it is held, and fails when it is released sooner or moves 10") {
    std::string told;
    std::vector<bool> pressing;
    Rig rig(Tile(100.0, 40.0).OnLongPressGesture([&] { told += "held "; }, {}, [&](bool now) { pressing.push_back(now); }).OnTapGesture([&] { told += "tap "; }));
    rig.At(PointerPhase::Down, 10.0, 10.0, 0.0);
    rig.router.Step(0.4);
    CHECK(told.empty());
    rig.router.Step(0.5);
    CHECK(told == "held ");
    CHECK(pressing == std::vector<bool>{true, false});
    rig.At(PointerPhase::Up, 10.0, 10.0, 0.6);
    CHECK(told == "held ");
    rig.Tap(10.0, 10.0, 1.0);
    CHECK(told == "held tap ");
    rig.At(PointerPhase::Down, 10.0, 10.0, 2.0), rig.At(PointerPhase::Move, 22.0, 10.0, 2.1);
    rig.router.Step(3.0);
    CHECK(told == "held tap ");
}

TEST_CASE("Gestures: a drag begins at its least distance, in its view's coordinates, and its state is at rest once it is over") {
    std::vector<double> moves;
    std::optional<DragValue> last;
    int rests = 0;
    auto drag = DragGesture(10.0).OnChanged([&](const DragValue& v) { moves.push_back(v.Translation().x); }).OnEnded([&](const DragValue& v) { last = v; });
    drag.updating = [&](const DragValue* v) { rests += v == nullptr; };
    Rig rig(Tile(40.0, 40.0).Gesture(std::move(drag)).Padding(20.0));
    rig.At(PointerPhase::Down, 30.0, 30.0, 0.0), rig.At(PointerPhase::Move, 36.0, 30.0, 0.1);
    CHECK(moves.empty());
    rig.At(PointerPhase::Move, 50.0, 30.0, 0.2), rig.At(PointerPhase::Move, 32.0, 30.0, 0.3);
    CHECK(moves == std::vector<double>{20.0, 2.0});
    CHECK(rests == 0);
    rig.At(PointerPhase::Up, 180.0, 30.0, 0.4);
    REQUIRE(last.has_value());
    CHECK(last->start.x == 10.0);
    CHECK(last->location.x == 160.0);
    CHECK(rests == 1);
}

TEST_CASE("Gestures: a control has its press before the views around it, but for a gesture of high priority or a simultaneous one") {
    const auto control = std::make_shared<Control>();
    int around = 0, along = 0, first = 0;
    {
        Rig rig(Tile(40.0, 40.0, control).OnTapGesture([&] { ++around; }).SimultaneousGesture(TapGesture().OnEnded([&](const DragValue&) { ++along; })));
        rig.Tap(10.0, 10.0, 0.0);
        CHECK(control->told == std::vector{PointerPhase::Down, PointerPhase::Up});
        CHECK(around == 0);
        CHECK(along == 1);
    }
    control->told.clear();
    Rig rig(Tile(40.0, 40.0, control).HighPriorityGesture(TapGesture().OnEnded([&](const DragValue&) { ++first; })));
    rig.Tap(10.0, 10.0, 0.0);
    CHECK(control->told == std::vector{PointerPhase::Down, PointerPhase::Cancel});
    CHECK(first == 1);
}

TEST_CASE("Gestures: a control behind has the press along with a simultaneous gesture or a drag out of the view in front, and not with another") {
    const auto control = std::make_shared<Control>();
    int along = 0;
    const auto behind = [&](Element front) {
        control->told.clear();
        Rig rig(ZStack(Alignment::TopLeading(), Tile(40.0, 40.0, control), std::move(front)));
        rig.Tap(10.0, 10.0, 0.0);
        return control->told;
    };
    const std::vector both{PointerPhase::Down, PointerPhase::Up};
    CHECK(behind(Tile(40.0, 40.0).ContentShape().SimultaneousGesture(TapGesture(1).OnEnded([&](const DragValue&) { ++along; }))) == both);
    CHECK(along == 1);
    CHECK(behind(Tile(40.0, 40.0).ContentShape().Draggable([] { return Transfer{}; })) == both);
    CHECK(behind(Tile(40.0, 40.0).ContentShape().OnTapGesture([&] { ++along; })).empty());
    CHECK(along == 2);
}

TEST_CASE("Gestures: the hover is told as it changes to every view around, and a view the pointer does not meet lets it through") {
    std::string told;
    int behind = 0;
    Rig rig(ZStack(Alignment::TopLeading(), Tile(100.0, 100.0).OnTapGesture([&] { ++behind; }),
                   Tile(40.0, 40.0).OnHover([&](bool in) { told += in ? "+a" : "-a"; }).Padding(10.0).ContentShape().OnHover([&](bool in) { told += in ? "+b" : "-b"; })));
    rig.At(PointerPhase::Move, 30.0, 30.0, 0.0), rig.At(PointerPhase::Move, 31.0, 30.0, 0.1);
    CHECK(told == "+a+b");
    rig.At(PointerPhase::Move, 5.0, 5.0, 0.2);
    CHECK(told == "+a+b-a");
    rig.router.Pointer(PointerPhase::Leave, {});
    CHECK(told == "+a+b-a-b");
    Rig through(ZStack(Alignment::TopLeading(), Tile(100.0, 100.0).OnTapGesture([&] { ++behind; }), Tile(40.0, 40.0).OnTapGesture([&] { behind += 10; }).AllowsHitTesting(false)));
    through.Tap(10.0, 10.0, 0.0);
    CHECK(behind == 1);
}

TEST_CASE("Gestures: a view scaled or turned is met where it is drawn, its points its own, and its layout is the same") {
    std::vector<Point> at;
    const auto tap = [&] { return TapGesture().OnEnded([&](const DragValue& v) { at.push_back(v.location); }); };
    {
        // 40 by 40 twice as large about its middle: from 60 to 140.
        Rig rig(Tile(40.0, 40.0).Gesture(tap()).ScaleEffect(2.0).Id("tile").Padding(80.0));
        CHECK(rig.graph.Frames().at("tile").width == 40.0);
        rig.Tap(62.0, 100.0, 0.0);
        REQUIRE(at.size() == 1);
        CHECK(at[0].x == doctest::Approx(1.0));
        CHECK(at[0].y == doctest::Approx(20.0));
        rig.Tap(58.0, 100.0, 1.0);
        CHECK(at.size() == 1);
    }
    at.clear();
    // 80 by 20 turned a quarter clockwise about its middle, at 100, 100: its leading end is at the top.
    Rig rig(Tile(80.0, 20.0).Gesture(tap()).RotationEffect(90.0).Padding(60.0));
    const auto frame = [&] { return rig.graph.Draw().front(); }();
    REQUIRE(frame.transform.has_value());
    const Point middle{frame.frame.x + 40.0, frame.frame.y + 10.0};
    rig.Tap(middle.x + 1.0, middle.y - 38.0, 0.0);
    REQUIRE(at.size() == 1);
    CHECK(at[0].x == doctest::Approx(2.0));
    CHECK(at[0].y == doctest::Approx(9.0));
    rig.Tap(middle.x - 38.0, middle.y, 1.0);
    CHECK(at.size() == 1);
}

TEST_CASE("Gestures: scales and turns in one another go on from the inside, and a control in them has its points") {
    struct Where final : InputHandler {
        std::vector<Point> at;
        void OnPointer(PointerPhase phase, Point p, Size, int, KeyModifiers) override {
            if (phase == PointerPhase::Down) at.push_back(p);
        }
    };
    const auto where = std::make_shared<Where>();
    // Turned about its top leading corner at 100, 100, then all of it twice as large about the same point.
    Rig rig(Tile(30.0, 10.0, where).RotationEffect(90.0, UnitPoint::TopLeading()).ScaleEffect(2.0, UnitPoint::TopLeading()).Padding(100.0));
    const DrawItem item = rig.graph.Draw().front();
    rig.Tap(item.frame.x - 4.0, item.frame.y + 40.0, 0.0);
    REQUIRE(where->at.size() == 1);
    CHECK(where->at[0].x == doctest::Approx(20.0));
    CHECK(where->at[0].y == doctest::Approx(2.0));
}

TEST_CASE("Gestures: two fingers turn and magnify once past the least change, each told the whole way since they began") {
    std::vector<double> scales, turns;
    double ended = 0.0;
    Point start{};
    Rig rig(Tile(100.0, 100.0)
                .Gesture(MagnifyGesture(0.1).OnChanged([&](const TransformValue& v) { scales.push_back(v.magnification), start = v.startLocation; }).OnEnded([&](const TransformValue& v) { ended = v.magnification; }))
                .Gesture(RotateGesture(10.0).OnChanged([&](const TransformValue& v) { turns.push_back(v.rotation); }))
                .Padding(10.0));
    const auto at = [&](TouchPhase phase, double scale, double turn) { return rig.router.Transform({phase, {30.0, 40.0}, scale, turn}); };
    CHECK(at(TouchPhase::Began, 1.0, 0.0));
    at(TouchPhase::Moved, 1.05, 0.1);
    CHECK((scales.empty() && turns.empty()));
    at(TouchPhase::Moved, 1.2, 0.1);
    at(TouchPhase::Moved, 1.02, 0.3);   // back under the least change: it goes on
    CHECK(scales == std::vector<double>{1.2, 1.02});
    REQUIRE(turns.size() == 1);
    CHECK(turns[0] == doctest::Approx(0.3 * 180.0 / 3.14159265358979));
    CHECK((start.x == 20.0 && start.y == 30.0));
    at(TouchPhase::Ended, 1.5, 0.3);
    CHECK(ended == 1.5);
    CHECK_FALSE(rig.router.Transform({TouchPhase::Began, {5.0, 5.0}, 1.0, 0.0}));
}
