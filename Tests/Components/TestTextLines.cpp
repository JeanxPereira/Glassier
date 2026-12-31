// The editor of many lines (Components/TextEditor.h): where its lines break, its keys and its pointer through the Runtime, and what it scrolls to.
#include <Glassier/Components/TextEditor.h>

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

std::vector<std::string> LinesOf(const std::string& text, double width) {
    TextLines lines;
    lines.Lay(text, WideMeasure{}, 13.0, 1.0, width);
    std::vector<std::string> out;
    for (std::size_t i = 0; i < lines.Count(); ++i) out.push_back(text.substr(lines.At(i).from, lines.At(i).to - lines.At(i).from));
    return out;
}

struct Root {
    Runtime::State<std::string> text = std::string("aa bb cc\ndd");
    Runtime::Element body() { return TextEditor(text, {.background = false}); }
};

// 60 points of text across, 3 lines and a quarter.
struct Rig {
    std::shared_ptr<std::string> board = std::make_shared<std::string>();
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    Rig() : graph(Runtime::Element(Root{}).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())
                      .Environment<ClipboardKey>(std::make_shared<Clipboard>(Clipboard{[b = board] { return *b; }, [b = board](const std::string& t) { return *b = t, true; }}))) {
        Frame();
    }
    void Frame() {
        for (int i = 0; i < 2; ++i) graph.Update(), graph.Layout({70, 52});
        list = graph.Draw();
        router.SetList(list, {0.0, 0.0});
    }
    const Runtime::DrawItem& Item() {
        for (const Runtime::DrawItem& item : list)
            if (item.kind == TextEditorKind) return item;
        FAIL("no editor");
        return list[0];
    }
    const TextFieldInput& Input() { return static_cast<const TextFieldInput&>(*Item().input); }
    Runtime::TextEditor& Editor() { return Input().Look().model->editor; }
    Rect Caret() { return Input().CaretIn(Item().frame); }
    void Press(Key key, KeyModifiers modifiers = {}) { router.KeyEvent(key, KeyPhase::Down, modifiers), Frame(); }
    void Click(Point at, int clicks = 1) {
        router.Pointer(PointerPhase::Down, at, clicks), Frame();
        router.Pointer(PointerPhase::Up, at, clicks), Frame();
    }
};

} // namespace

TEST_CASE("Text lines: a line breaks after the last space that fits, a long word at its last character, and spaces hang over the end") {
    CHECK(LinesOf("aa bb cc", 60.0) == std::vector<std::string>{"aa bb ", "cc"});
    CHECK(LinesOf("aa bbb cc", 60.0) == std::vector<std::string>{"aa bbb ", "cc"});
    CHECK(LinesOf("a bbbbbbbb", 40.0) == std::vector<std::string>{"a ", "bbbb", "bbbb"});
    CHECK(LinesOf("a\n\nb\n", 40.0) == std::vector<std::string>{"a", "", "b", ""});
    CHECK(LinesOf("", 40.0) == std::vector<std::string>{""});
    CHECK(LinesOf("a", 0.0) == std::vector<std::string>{"a"});
}

TEST_CASE("Text lines: a tab goes to the next stop, and a changed paragraph alone is broken again with the same result") {
    TextLines lines;
    lines.Lay("a\tb\none\ntwo", WideMeasure{}, 13.0, 1.0, 200.0);
    const TextLines::Line line = lines.At(0);
    CHECK(lines.X(line, 1) == 10.0);
    CHECK(lines.X(line, 2) == 28.0);
    CHECK(lines.X(line, 3) == 38.0);
    lines.Lay("a\tb\none and more\ntwo", WideMeasure{}, 13.0, 1.0, 200.0);
    CHECK(lines.Count() == 3);
    CHECK(lines.At(2).from == 17);
    CHECK(lines.LineOf({17}) == 2);
    CHECK(lines.Nearest({1000.0, 1000.0}).at == 20);
}

TEST_CASE("Text editor: the arrows keep their place across, and the ends of a line are the line's") {
    Rig rig;   // "aa bb ", "cc", "dd"
    rig.Click({5.0 + 41.0, 8.0});
    CHECK(rig.Editor().Caret() == 4);
    rig.Press(Key::Down);
    CHECK(rig.Editor().Caret() == 8);   // the end of "cc", shorter
    rig.Press(Key::Up);
    CHECK(rig.Editor().Caret() == 4);   // back at the x it began at
    rig.Press(Key::End);
    CHECK(rig.Editor().Caret() == 6);
    CHECK(rig.Caret().y == 0.0);        // at the end of the first line, not at the start of the second
    rig.Press(Key::Home);
    CHECK(rig.Editor().Caret() == 0);
    rig.Press(Key::End, {.control = true});
    CHECK(rig.Editor().Caret() == 11);
    rig.Press(Key::Down);
    CHECK(rig.Editor().Caret() == 11);
    rig.Press(Key::Up, {.shift = true});
    CHECK(rig.Editor().Selected() == "\ndd");
}

TEST_CASE("Text editor: Return and Tab type, the caret stays in sight, and a triple click takes the paragraph") {
    Rig rig;
    rig.Click({30.0, 50.0});
    CHECK(rig.Editor().Caret() == 11);
    rig.Press(Key::Return), rig.Press(Key::Return), rig.Press(Key::Tab);
    CHECK(rig.Editor().Text() == "aa bb cc\ndd\n\n\t");
    CHECK(rig.Caret().y + rig.Caret().height == 52.0);   // five lines of 16 in 52 points: the last one at the bottom
    rig.Press(Key::Home, {.control = true});
    CHECK(rig.Caret().y == 0.0);
    rig.Click({20.0, 8.0}, 1), rig.Click({20.0, 8.0}, 2), rig.Click({20.0, 8.0}, 3);
    CHECK(rig.Editor().Selected() == "aa bb cc\n");
    rig.Press(Key::C, {.control = true}), rig.Press(Key::End, {.control = true}), rig.Press(Key::V, {.control = true});
    CHECK(rig.Editor().Text() == "aa bb cc\ndd\n\n\taa bb cc\n");
}
