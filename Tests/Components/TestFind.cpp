#include <Glassier/Components/FindNavigator.h>
#include <Glassier/Components/TextEditor.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <string>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::Key;
using Runtime::KeyPhase;

TEST_CASE("Find: case and marks are nothing to it unless they are asked for, and the bytes are the text's") {
    const std::string text = "Caf\u00E9 cafe CAFE\u0301.";
    CHECK(FindIn(text, "caf\u00E9") == FindMatches{{0, 5}, {6, 10}, {11, 17}});
    CHECK(FindIn(text, "cafe", {.ignoreCase = false}) == FindMatches{{6, 10}});
    CHECK(FindIn("aaaa", "aa") == FindMatches{{0, 2}, {2, 4}});
    CHECK(FindIn("abc", "").empty());
}

TEST_CASE("Find: words begin and end where letters meet none") {
    const std::string text = "art, start arts art";
    CHECK(FindIn(text, "art", {.matching = FindMatching::StartsWith}) == FindMatches{{0, 3}, {11, 14}, {16, 19}});
    CHECK(FindIn(text, "art", {.matching = FindMatching::FullWord}) == FindMatches{{0, 3}, {16, 19}});
    CHECK(FindIn("a ab", "ab", {.ignoreCase = false, .matching = FindMatching::FullWord}) == FindMatches{{2, 4}});
}

namespace {

struct Written {
    Runtime::State<std::string> text = std::string("one two one two one");
    Runtime::Element body() { return TextEditor(text); }
};

struct Rig {
    Runtime::Graph graph{Runtime::Element(Written{}).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())};
    Runtime::InputRouter router;
    Runtime::DrawList list;
    Rig() {
        Frame();
        const Rect frame = Text().frame;
        router.Pointer(Runtime::PointerPhase::Down, {frame.x + 6.0, frame.y + 4.0}), router.Pointer(Runtime::PointerPhase::Up, {frame.x + 6.0, frame.y + 4.0});
        Frame();
    }
    const Runtime::DrawItem& Text() { return *std::ranges::find_if(list, [](const Runtime::DrawItem& item) { return item.kind == std::string(TextEditorKind); }); }
    Runtime::TextEditor& Editor() { return static_cast<const TextFieldInput&>(*Text().input).Look().model->editor; }
    void Frame() {
        for (int i = 0; i < 3; ++i) graph.Update(), graph.Layout({500, 200}), list = graph.Draw(), router.SetList(list, {0.0, 0.0});
    }
    void Press(Key key, Runtime::KeyModifiers modifiers = {}) { router.KeyEvent(key, KeyPhase::Down, modifiers), Frame(); }
    void Type(const std::string& text) { router.Text(text), Frame(); }
};

} // namespace

TEST_CASE("Find: the bar takes the keys, goes from match to match and gives the text back with one selected") {
    Rig rig;
    rig.Press(Key::F, {.control = true});
    rig.Type("one");
    CHECK(rig.Editor().Text() == "one two one two one");
    CHECK(rig.Editor().SelectionStart() == 0);
    CHECK(rig.Editor().SelectionEnd() == 3);
    rig.Press(Key::Return);
    CHECK(rig.Editor().SelectionStart() == 8);
    rig.Press(Key::Return), rig.Press(Key::Return);
    CHECK(rig.Editor().SelectionStart() == 0);
    rig.Press(Key::Return, {.shift = true});
    CHECK(rig.Editor().SelectionStart() == 16);
    rig.Press(Key::Escape);
    rig.Type("1");
    CHECK(rig.Editor().Text() == "one two one two 1");
}
