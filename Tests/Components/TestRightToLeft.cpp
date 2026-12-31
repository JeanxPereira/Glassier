// Views written from right to left (Runtime::LayoutDirectionKey, Notes\SwiftUICore\RightToLeft26B131.md, Notes\AppKit\RightToLeftControls26B131.md):
// where they are drawn, scrolled and hit, their keys, and the parts of a control in the mirror.
#include <Glassier/Asset/Strings.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/SliderControl.h>
#include <Glassier/Components/ToolTip.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Window/Metrics.h>

#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
namespace C = Glassier::Components;
namespace R = Glassier::Runtime;

namespace {

C::HostingEnvironment Mirrored() {
    C::HostingEnvironment environment;
    environment.rightToLeft = true;
    return environment;
}

struct Recorder : R::InputHandler {
    bool text = false;
    std::vector<Point> points;
    std::vector<R::Key> keys;
    explicit Recorder(bool takesText = false) : text(takesText) {}
    void OnPointer(R::PointerPhase, Point point, Size, int, R::KeyModifiers) override { points.push_back(point); }
    bool OnKey(R::Key key, R::KeyPhase, R::KeyModifiers) override { return keys.push_back(key), key != R::Key::Tab; }
    bool TakesText() const override { return text; }
    bool Focusable() const override { return true; }
    bool FocusOnPress() const override { return true; }
    std::optional<Rect> Caret(Size) const override { return Rect{5.0, 0.0, 1.0, 10.0}; }
};

R::Element Box(const std::string& id, double width, double height, std::shared_ptr<R::InputHandler> input = {}) {
    R::LeafOptions leaf;
    leaf.kind = "Box";
    leaf.sizing = [=](const R::ProposedSize&) { return Size{width, height}; };
    leaf.input = std::move(input);
    return R::Element(R::Leaf(std::move(leaf))).Id(id);
}

} // namespace

TEST_CASE("Right to left: a view smaller than its host begins at the right, and its scroll goes left") {
    C::HostingView narrow(R::HStack({.spacing = 5.0}, Box("a", 20.0, 10.0), Box("b", 30.0, 10.0)));
    narrow.Layout({100.0, 50.0}, Mirrored());
    CHECK(narrow.Frames().at("a").x == 80.0);
    CHECK(narrow.Frames().at("b").x == 45.0);

    const auto model = std::make_shared<C::ScrollModel>();
    std::set<std::size_t> described;
    const auto cell = [&](std::size_t i) { return described.insert(i), Box("c" + std::to_string(i), 40.0, 50.0); };
    C::ViewTree tree(R::Element(C::ScrollContainer{{.model = model, .horizontal = true, .vertical = false}, R::LazyHStack({.spacing = 10.0}, {{.count = 500, .row = cell}})}));
    tree.Layout({100.0, 60.0}, Mirrored());
    CHECK(tree.Graph().Frames().at("c0").x == 60.0);
    CHECK(tree.Graph().Frames().at("c1").x == 10.0);
    CHECK(described == std::set<std::size_t>{0, 1, 2});
    model->SetOffset(5000.0, R::Axis::Horizontal), tree.Graph().FollowScroll();
    CHECK(tree.Graph().Frames().at("c100").x == 50.0);   // left to right it begins at 10
    CHECK(described.size() < 10);
}

TEST_CASE("Right to left: a wheel to the right goes back, a scroll's knobs are at the left and the bottom") {
    C::ScrollModel model;
    model.SetAxes(true, true), model.SetDirection(R::LayoutDirection::RightToLeft);
    model.SetGeometry({100.0, 100.0}, {400.0, 400.0}, {});
    model.SetOffset(100.0, R::Axis::Horizontal);
    R::ScrollEvent event;
    event.phase = R::ScrollPhase::Began, model.OnScroll(event, 1.0);
    event.phase = R::ScrollPhase::Changed, event.pointsX = 30.0, model.OnScroll(event, 1.01);
    CHECK(model.Offset(R::Axis::Horizontal) == doctest::Approx(130.0));
    const std::optional<C::ControlOverlay> down = model.Knob({0.0, 0.0}, 1.2, Appearance::Light, R::Axis::Vertical);
    REQUIRE(down.has_value());
    CHECK(down->frame.x + down->frame.width < 20.0);
}

TEST_CASE("Right to left: a control has its points from its right edge, its arrows swapped, and a text its own") {
    const auto control = std::make_shared<Recorder>(), line = std::make_shared<Recorder>(true);
    C::HostingView view(R::HStack({.spacing = 0.0}, Box("control", 50.0, 20.0, control), Box("line", 50.0, 20.0, line)));
    view.Layout({100.0, 20.0}, Mirrored());
    view.OnPointer(R::PointerPhase::Down, {90.0, 5.0}), view.OnPointer(R::PointerPhase::Up, {90.0, 5.0});
    REQUIRE(control->points.size() == 2);
    CHECK(control->points[0].x == 10.0);
    CHECK(control->points[0].y == 5.0);
    view.OnKey(R::Key::Left, R::KeyPhase::Down, {}), view.OnKey(R::Key::Right, R::KeyPhase::Down, {}), view.OnKey(R::Key::Up, R::KeyPhase::Down, {});
    CHECK(control->keys == std::vector{R::Key::Right, R::Key::Left, R::Key::Up});
    view.OnPointer(R::PointerPhase::Down, {10.0, 5.0}), view.OnPointer(R::PointerPhase::Up, {10.0, 5.0});
    view.OnKey(R::Key::Left, R::KeyPhase::Down, {});
    CHECK(line->keys == std::vector{R::Key::Left});
    // The caret 5 in from the line's right edge.
    CHECK(view.Input().Caret()->x == 44.0);
}

TEST_CASE("Right to left: Tab goes from the right") {
    const auto first = std::make_shared<Recorder>(), second = std::make_shared<Recorder>(), below = std::make_shared<Recorder>();
    C::HostingView view(R::VStack({.spacing = 0.0}, R::HStack({.spacing = 0.0}, Box("first", 30.0, 20.0, first), Box("second", 50.0, 20.0, second)), Box("below", 80.0, 20.0, below)));
    C::HostingEnvironment environment = Mirrored();
    environment.fullKeyboardAccess = true;
    view.Layout({80.0, 40.0}, environment);
    REQUIRE(view.Input().EnterKeyLoop(false));
    for (const auto& stop : {first, second, below}) {
        view.OnKey(R::Key::Up, R::KeyPhase::Down, {}), view.OnKey(R::Key::Tab, R::KeyPhase::Down, {});
        CHECK(stop->keys == std::vector{R::Key::Up, R::Key::Tab});
    }
}

TEST_CASE("Right to left: a slider's least is at the right") {
    auto told = std::make_shared<double>(0.5);
    C::HostingView view(R::Element(C::Slider(R::Binding<double>([told] { return *told; }, [told](double value) { *told = value; }))).Frame({.width = 200.0}));
    view.Layout({200.0, 40.0}, Mirrored());
    view.OnPointer(R::PointerPhase::Down, {180.0, view.List()[0].frame.y + view.List()[0].frame.height * 0.5});
    CHECK(*told < 0.3);
}

TEST_CASE("Right to left: a turn goes the other way about the anchor's other side") {
    R::Graph graph(Box("a", 40.0, 20.0).RotationEffect(90.0, R::UnitPoint::TopLeading()).Environment<R::LayoutDirectionKey>(R::LayoutDirection::RightToLeft));
    graph.Update(), graph.Layout({40.0, 20.0});
    const R::DrawList list = graph.Draw();
    REQUIRE(list.size() == 1);
    REQUIRE(list[0].transform.has_value());
    // The top right corner stays, the top left one goes down from it.
    const Point corner = (*list[0].transform)({40.0, 0.0}), other = (*list[0].transform)({0.0, 0.0});
    CHECK(corner.x == doctest::Approx(40.0));
    CHECK(corner.y == doctest::Approx(0.0).epsilon(1e-9));
    CHECK(other.x == doctest::Approx(40.0));
    CHECK(other.y == doctest::Approx(40.0));
}

TEST_CASE("Right to left: a part and its mirror twice is the part") {
    C::ControlOverlay part;
    part.frame = {10.0, 0.0, 20.0, 10.0}, part.clip = Rect{12.0, 0.0, 5.0, 10.0}, part.clipCorners = 1, part.rotation = 0.5;
    const C::ControlOverlay was = part;
    C::MirrorPart(part, 100.0);
    CHECK(part.frame.x == 70.0);
    CHECK(part.clip->x == 83.0);
    CHECK(part.clipCorners == 2);
    CHECK(part.rotation == -0.5);
    CHECK(part.mirrored);
    C::MirrorPart(part, 100.0);
    CHECK(part.frame.x == was.frame.x);
    CHECK(part.clip->x == was.clip->x);
    CHECK(part.clipCorners == was.clipCorners);
    CHECK_FALSE(part.mirrored);
}

TEST_CASE("Right to left: a menu hangs from its right corner, and a tip is before the pointer") {
    C::MenuRequest request;
    request.items.resize(2), request.items[0].title = "One", request.items[1].title = "Second";
    request.at = {300.0, 50.0}, request.rightToLeft = true;
    const Rect frame = C::Menu(request, WideMeasure{}, 2.0).Place({0.0, 0.0, 1000.0, 1000.0});
    CHECK(frame.x + frame.width == 300.0);
    CHECK(C::PlaceToolTip({300.0, 50.0}, {60.0, 20.0}, {0.0, 0.0, 1000.0, 1000.0}, true).x == 240.0);
}

TEST_CASE("Right to left: the window's buttons begin at its right edge") {
    Window::TitlebarToolbar toolbar;
    const auto left = Window::TrafficLightFrames(toolbar);
    toolbar.mirroredIn = 500.0;
    const auto right = Window::TrafficLightFrames(toolbar);
    for (std::size_t i = 0; i < 3; ++i) CHECK(right[i].x + right[i].width == 500.0 - left[i].x);
    CHECK(right[0].x > right[2].x);
}
