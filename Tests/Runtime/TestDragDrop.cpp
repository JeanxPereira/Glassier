// The drags out of views and their destinations (Notes\\SwiftUI\\ContextMenuDragDrop26B131.md).

#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <filesystem>
#include <string>
#include <vector>

#ifdef _WIN32
#include "Window/Windows/DragData.h"
#endif

using namespace Glassier;
using namespace Glassier::Runtime;

namespace {

struct Card {
    int number = 0;
};

//@own: a view of a size that draws something
Element Tile(double width, double height, std::shared_ptr<InputHandler> input = {}) {
    LeafOptions leaf;
    leaf.kind = "Tile", leaf.input = std::move(input);
    leaf.sizing = [=](const ProposedSize&) { return Size{width, height}; };
    return Leaf(std::move(leaf));
}

struct Pressed final : InputHandler {
    std::string told;
    void OnPointer(PointerPhase phase, Point, Size, int, KeyModifiers) override { told += phase == PointerPhase::Down ? "d" : phase == PointerPhase::Up ? "u" : phase == PointerPhase::Cancel ? "c" : phase == PointerPhase::Drag ? "m" : ""; }
};

struct Rig {
    Graph graph;
    InputRouter router;
    explicit Rig(Element root) : graph(std::move(root)) { Lay(); }
    void Lay() { graph.Update(), graph.Layout({400.0, 200.0}), router.SetList(graph.Draw(), {}); }
};

} // namespace

TEST_CASE("Drag: a press that moves a point lifts the view with what it carries, and a tap stays one") {
    int taps = 0;
    Rig rig(Tile(40.0, 40.0).OnTapGesture([&] { ++taps; }).Draggable("words"));
    const Rect at = rig.graph.Draw().front().frame;
    const Point in{at.x + 10.0, at.y + 10.0};
    rig.router.Pointer(PointerPhase::Down, in), rig.router.Pointer(PointerPhase::Move, {in.x + 0.5, in.y});
    CHECK_FALSE(rig.router.TakeLift().has_value());
    rig.router.Pointer(PointerPhase::Up, in);
    CHECK(taps == 1);
    rig.router.Pointer(PointerPhase::Down, in), rig.router.Pointer(PointerPhase::Move, {in.x + 1.0, in.y});
    const std::optional<DragLift> lift = rig.router.TakeLift();
    REQUIRE(lift.has_value());
    CHECK(lift->carries().text == "words");
    CHECK(lift->frame.x == at.x);
    CHECK(lift->pressed.x == in.x);
    CHECK_FALSE(rig.router.TakeLift().has_value());
    rig.router.Pointer(PointerPhase::Cancel, in);
    CHECK(taps == 1);
}

TEST_CASE("Drag: it takes the press from a control in the view, and the innermost view goes") {
    const auto control = std::make_shared<Pressed>();
    Rig rig(Tile(40.0, 40.0, control).Draggable("in").Padding(10.0).Draggable("out"));
    const Rect at = rig.graph.Draw().front().frame;
    const Point in{at.x + 10.0, at.y + 10.0};
    rig.router.Pointer(PointerPhase::Down, in), rig.router.Pointer(PointerPhase::Move, {in.x + 3.0, in.y});
    const std::optional<DragLift> lift = rig.router.TakeLift();
    REQUIRE(lift.has_value());
    CHECK(lift->carries().text == "in");
    CHECK(control->told == "dc");
}

TEST_CASE("Drop: over the whole frame of the innermost destination that takes it, told while the drag is there") {
    std::string told;
    std::vector<int> got;
    Point where{};
    const auto cards = [&](const std::vector<Card>& all, Point p) {
        for (const Card& card : all) got.push_back(card.number);
        where = p;
        return true;
    };
    Rig rig(Tile(40.0, 40.0)
                .DropDestination<std::string>([&](const std::vector<std::string>&, Point) { return false; }, [&](bool on) { told += on ? "+s" : "-s"; })
                .Padding(20.0)
                .DropDestination<Card>(cards, [&](bool on) { told += on ? "+c" : "-c"; }));
    Rect outer{};
    for (const DrawItem& item : rig.graph.Draw())
        if (item.kind == "DropDestination") { outer = item.frame; break; }
    CHECK(outer.width == 80.0);
    const Transfer card = Carrying(Card{7}), text = Carrying(std::string("t"));
    const Point middle{outer.x + 40.0, outer.y + 40.0}, edge{outer.x + 5.0, outer.y + 6.0};
    CHECK(rig.router.Drop(DropPhase::Enter, middle, card) == DropOperation::Copy);
    CHECK(rig.router.Drop(DropPhase::Over, edge, card) == DropOperation::Copy);
    CHECK(told == "+c");
    CHECK(rig.router.Drop(DropPhase::Over, {outer.x - 5.0, outer.y}, card) == DropOperation::None);
    CHECK(told == "+c-c");
    CHECK(rig.router.Drop(DropPhase::Over, edge, text) == DropOperation::None);
    CHECK(rig.router.Drop(DropPhase::Over, middle, text) == DropOperation::Copy);
    CHECK(rig.router.Drop(DropPhase::Drop, middle, text) == DropOperation::None);
    CHECK(told == "+c-c+s-s");
    CHECK(rig.router.Drop(DropPhase::Drop, edge, card) == DropOperation::Copy);
    CHECK(got == std::vector<int>{7});
    CHECK(where.x == 5.0);
    CHECK(where.y == 6.0);
    // Nothing but drags meets the room around what is drawn.
    CHECK_FALSE(rig.router.Takes(edge));
}

#ifdef _WIN32
TEST_CASE("Drag: files and texts through the system's data, and the program's own value inside it alone") {
    Transfer out = Carrying(Card{3});
    out.text = "olá, mundo", out.files = {"C:/Uma pasta/ação.txt", "C:/b.png"};
    auto* const data = new Platform::DragData(out);
    CHECK(Carries<Card>(Platform::TransferOf(data)));
    // As another program has it: without the format of this one's.
    const auto text = [&](UINT which) {
        FORMATETC format = Platform::MemoryFormat(which);
        return data->QueryGetData(&format) == S_OK;
    };
    CHECK(text(CF_HDROP));
    CHECK(text(CF_UNICODETEXT));
    CHECK_FALSE(text(CF_BITMAP));
    Platform::OwnDrag::transfer.reset();
    const Transfer in = Platform::TransferOf(data);
    CHECK(in.text == out.text);
    CHECK(in.files == out.files);
    CHECK_FALSE(in.value.has_value());
    CHECK(Carried<std::filesystem::path>(in).size() == 2);
    data->Release();
}
#endif
