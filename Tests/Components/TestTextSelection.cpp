// A text whose words are selected (Element::TextSelection): the pointer, the keys and the clipboard over its lines, and where the selection is drawn.
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/Gesture.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::Key;
using Runtime::KeyModifiers;
using Runtime::KeyPhase;
using Runtime::PointerPhase;

namespace {

// A text at the corner of a window as wide as told; each character is 10 wide.
struct Rig {
    std::shared_ptr<std::string> board = std::make_shared<std::string>();
    double width;
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    explicit Rig(std::string text, double wide = 400.0, Runtime::LayoutDirection direction = Runtime::LayoutDirection::LeftToRight)
        : width(wide), graph(Components::Text(std::move(text)).TextSelection().Environment<Runtime::LayoutDirectionKey>(direction).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())
                                 .Environment<ClipboardKey>(std::make_shared<Clipboard>(Clipboard{[b = board] { return *b; }, [b = board](const std::string& t) { return *b = t, true; }}))) {
        Frame();
    }
    void Frame() { graph.Update(), graph.Layout({width, 200.0}), list = graph.Draw(), router.SetList(list, {0.0, 0.0}); }
    Point At(double x, double line = 0.0) const { return {list[0].frame.x + x, list[0].frame.y + 16.0 * line + 8.0}; }
    void Send(PointerPhase phase, Point at, int clicks = 1, KeyModifiers modifiers = {}) { router.Pointer(phase, at, clicks, modifiers), Frame(); }
    void Click(Point at, int clicks = 1, KeyModifiers modifiers = {}) { Send(PointerPhase::Down, at, clicks, modifiers), Send(PointerPhase::Up, at, clicks, modifiers); }
    std::string Copied() {
        board->clear();
        router.KeyEvent(Key::C, KeyPhase::Down, {.control = true});
        return *board;
    }
    // The marked stretches, from the text's corner.
    std::vector<Rect> Marks() {
        std::vector<ControlOverlay> parts;
        AppendText(list[0], {}, parts);
        std::vector<Rect> marks;
        for (const ControlOverlay& part : parts)
            if (part.text.empty()) marks.push_back({part.frame.x - list[0].frame.x, part.frame.y - list[0].frame.y, part.frame.width, part.frame.height});
        return marks;
    }
};

} // namespace

TEST_CASE("TextSelection: a drag takes characters, two clicks a word, three the paragraph, and Copy gives them") {
    Rig rig("one two\nthree");
    CHECK(rig.router.OverText(rig.At(5.0)));
    CHECK_FALSE(rig.router.FocusTakesText());
    rig.Send(PointerPhase::Down, rig.At(11.0)), rig.Send(PointerPhase::Drag, rig.At(52.0)), rig.Send(PointerPhase::Up, rig.At(52.0));
    CHECK(rig.Copied() == "ne t");
    CHECK(rig.Marks() == std::vector<Rect>{{10.0, 0.0, 40.0, 16.0}});
    rig.Click(rig.At(55.0), 2);
    CHECK(rig.Copied() == "two");
    rig.Click(rig.At(5.0, 1.0), 1, {.shift = true});
    CHECK(rig.Copied() == "two\n");
    rig.Click(rig.At(25.0, 1.0), 3);
    CHECK(rig.Copied() == "three");
    rig.router.KeyEvent(Key::A, KeyPhase::Down, {.control = true}), rig.Frame();
    CHECK(rig.Copied() == "one two\nthree");
    CHECK(rig.Marks() == std::vector<Rect>{{0.0, 0.0, 70.0, 16.0}, {0.0, 16.0, 50.0, 16.0}});
    CHECK_FALSE(rig.router.KeyEvent(Key::Right, KeyPhase::Down));   // the window's
    CHECK_FALSE(rig.router.KeyEvent(Key::X, KeyPhase::Down, {.control = true}));
    rig.router.Focus(std::nullopt), rig.Frame();
    CHECK(rig.Marks().empty());
}

TEST_CASE("TextSelection: in lines broken for a width the bytes are the text's") {
    Rig rig("one two three", 75.0);
    REQUIRE(rig.list[0].frame.height == 32.0);
    rig.Click(rig.At(15.0, 1.0)), rig.Click(rig.At(15.0, 1.0), 2);
    CHECK(rig.Copied() == "three");
    CHECK(rig.Marks() == std::vector<Rect>{{0.0, 16.0, 50.0, 16.0}});
    rig.Send(PointerPhase::Down, rig.At(39.0)), rig.Send(PointerPhase::Drag, rig.At(21.0, 1.0));
    CHECK(rig.Copied() == "two th");
}

TEST_CASE("TextSelection: without the modifier a text takes no press") {
    Runtime::Graph graph(Components::Text("plain"));
    graph.Update(), graph.Layout({100.0, 100.0});
    CHECK(graph.Draw()[0].input == nullptr);
}

TEST_CASE("The menu of a text: Copy for one that is shown, all but it and Cut for a password") {
    std::vector<MenuItem> items;
    const auto open = [&](Runtime::Element view) {
        const auto present = std::make_shared<const std::function<void(MenuRequest)>>([&](MenuRequest request) { items = std::move(request.items); });
        Runtime::Graph graph(std::move(view).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>()).Environment<MenuPresenterKey>(present)
                                 .Environment<ClipboardKey>(std::make_shared<Clipboard>(Clipboard{[] { return std::string("x"); }, [](const std::string&) { return true; }})));
        graph.Update(), graph.Layout({200.0, 100.0});
        const Runtime::DrawList list = graph.Draw();
        Runtime::InputRouter router;
        router.SetList(list, {});
        items.clear();
        const Rect& at = list[0].frame;
        router.Pointer(PointerPhase::Down, {at.x + 5.0, at.y + 8.0}, 1), router.KeyEvent(Key::A, KeyPhase::Down, {.control = true});
        CHECK(router.SecondaryPress({at.x + 5.0, at.y + 8.0}));
    };
    const auto enabled = [&] {
        std::string titles;
        for (const MenuItem& item : items) titles += (titles.empty() ? "" : " ") + (item.enabled ? item.title : "(" + item.title + ")");
        return titles;
    };
    open(Components::Text("words").TextSelection());
    CHECK(enabled() == "Copy");
    open(TextField("Name", "words", {}));
    CHECK(enabled() == "Cut Copy Paste");
    open(SecureField("Password", "words", {}));
    CHECK(enabled() == "(Cut) (Copy) Paste Delete Select All");
}
