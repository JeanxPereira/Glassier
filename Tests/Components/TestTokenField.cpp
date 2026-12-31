#include <Glassier/Components/TokenField.h>

#include <doctest/doctest.h>

#include <algorithm>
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
using Words = std::vector<std::string>;

namespace {

// A token's character for a title of one letter.
std::string Made(const std::string& title) { return std::string("\xF3\xB0\x80") + static_cast<char>(0x80 + title[0] - 'a'); }

struct Root {
    std::shared_ptr<int> submitted;
    Runtime::State<Words> words = Words{"ab", "c"};
    Runtime::Element body() { return TokenField("To", words, {.submit = [submitted = submitted] { ++*submitted; }}); }
};

struct Rig {
    std::shared_ptr<int> submitted = std::make_shared<int>(0);
    std::shared_ptr<std::string> board = std::make_shared<std::string>();
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    Rig()
        : graph(Runtime::Element(Root{submitted})
                    .Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())
                    .Environment<ClipboardKey>(std::make_shared<Clipboard>(Clipboard{[b = board] { return *b; }, [b = board](const std::string& t) { return *b = t, true; }}))) {
        Frame();
    }
    void Frame() {
        graph.Update();
        graph.Layout({400, 100});
        list = graph.Draw();
        router.SetList(list, {0.0, 0.0});
    }
    const TextFieldLook& Look() { return static_cast<const TextFieldInput&>(*list[0].input).Look(); }
    Runtime::TextEditor& Editor() { return Look().model->editor; }
    Words Told() { return static_cast<const TokenFieldModel&>(*Look().model).tokens; }
    void Type(const std::string& text) { router.Text(text), Frame(); }
    void Press(Key key, KeyModifiers modifiers = {}) { router.KeyEvent(key, KeyPhase::Down, modifiers), Frame(); }
    // At an x of the line, which starts at the field's inset.
    void Click(double x, int clicks = 1, KeyModifiers modifiers = {}) {
        const Rect frame = list[0].frame;
        const Point at{frame.x + TextFieldHorizontalPadding + x, frame.y + frame.height * 0.5};
        router.Pointer(PointerPhase::Down, at, clicks, modifiers), router.Pointer(PointerPhase::Up, at, clicks, modifiers);
        Frame();
    }
};

} // namespace

TEST_CASE("TokenField: what is before a comma becomes a token, and the caret stays after what it was after") {
    const std::string a = Made("a"), b = Made("b");
    TokenLine line = Tokenized({"a, b,cd", 6}, false, Made);
    CHECK(line.text == a + b + "cd");
    CHECK(line.caret == a.size() + b.size() + 1);
    line = Tokenized({a + " b ", 4}, true, Made);
    CHECK(line.text == a + b);
    CHECK(line.caret == 4);
    line = Tokenized({" , ,", 4}, true, Made);
    CHECK(line.text.empty());
    CHECK(line.caret == 0);
    CHECK(Tokenized({"cd", 1}, false, Made).text == "cd");
}

TEST_CASE("TokenField: a comma, Return and the focus leaving make a token of what is typed") {
    Rig rig;
    rig.Click(300);
    rig.Type("de");
    CHECK(rig.Told() == Words{"ab", "c"});
    rig.Type(",");
    CHECK(rig.Told() == Words{"ab", "c", "de"});
    rig.Type("f");
    rig.Press(Key::Return);
    CHECK(rig.Told() == Words{"ab", "c", "de", "f"});
    CHECK(*rig.submitted == 0);
    rig.Press(Key::Return);
    CHECK(*rig.submitted == 1);
    rig.Type("g");
    rig.router.Focus(std::nullopt), rig.Frame();
    CHECK(rig.Told() == Words{"ab", "c", "de", "f", "g"});
}

TEST_CASE("TokenField: a click chooses a token, Shift goes on to another, two open it, and one key deletes it") {
    Rig rig;
    const double second = rig.Look().offsets[4];
    rig.Click(second + 10);
    CHECK(rig.Editor().SelectionStart() == 4);
    CHECK(rig.Editor().SelectionEnd() == 8);
    rig.Click(10, 1, {.shift = true});
    CHECK(rig.Editor().SelectionStart() == 0);
    rig.Click(10);
    rig.Press(Key::Backspace);
    CHECK(rig.Told() == Words{"c"});
    rig.Press(Key::Z, {.control = true});
    CHECK(rig.Told() == Words{"ab", "c"});
    rig.Click(10, 2);
    CHECK(rig.Told() == Words{"c"});
    CHECK(rig.Editor().Selected() == "ab");
    rig.Press(Key::Return);
    CHECK(rig.Told() == Words{"ab", "c"});
}

TEST_CASE("TokenField: a press on one of several chosen tokens leaves them for a drag, which has their words, and its release chooses that one") {
    Rig rig;
    const Rect frame = rig.list[0].frame;
    const Point at{frame.x + TextFieldHorizontalPadding + 10.0, frame.y + frame.height * 0.5};
    rig.Press(Key::A, {.control = true});
    rig.Click(10), rig.Press(Key::A, {.control = true});
    rig.router.Pointer(PointerPhase::Down, at, 1, {}), rig.Frame();
    CHECK(rig.Editor().Selected().size() == 8);
    rig.router.Pointer(PointerPhase::Drag, {at.x + 4.0, at.y}, 1, {});
    const auto lift = rig.router.TakeLift();
    REQUIRE(lift.has_value());
    CHECK(lift->carries().text == "ab, c");
    rig.router.Pointer(PointerPhase::Up, at, 1, {}), rig.Frame();
    CHECK(rig.Editor().Selected().size() == 8);
    rig.Click(10);
    CHECK(rig.Editor().Selected().size() == 4);
    // Off the tokens a press that moves chooses text, and takes nothing.
    rig.router.Pointer(PointerPhase::Down, {frame.x + frame.width - 10.0, at.y}, 1, {}), rig.router.Pointer(PointerPhase::Drag, at, 1, {});
    CHECK_FALSE(rig.router.TakeLift().has_value());
}

TEST_CASE("TokenField: the clipboard has words, and words with commas come from it as tokens") {
    Rig rig;
    rig.Click(300);
    rig.Press(Key::A, {.control = true});
    rig.Press(Key::C, {.control = true});
    CHECK(*rig.board == "ab, c");
    *rig.board = "x, y," + Made("a");
    rig.Press(Key::V, {.control = true});
    CHECK(rig.Told() == Words{"x", "y"});
}

namespace {

struct Completed {
    Runtime::State<Words> words = Words{"ab"};
    Runtime::Element body() {
        return TokenField("To", words, {.completions = [](const std::string& typed) {
            Words found;
            for (const char* const word : {"lima", "lisbon", "london"})
                if (std::string_view(word).starts_with(typed)) found.push_back(word);
            return found;
        }});
    }
};

struct CompletedRig {
    Runtime::Graph graph{Runtime::Element(Completed{}).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())};
    Runtime::InputRouter router;
    Runtime::DrawList list;
    // The field, which stands over the list that it presents.
    const Runtime::DrawItem& Field() { return *std::ranges::find_if(list, [](const Runtime::DrawItem& item) { return item.input != nullptr; }); }
    CompletedRig() {
        Frame();
        const Rect frame = Field().frame;
        const Point end{frame.x + frame.width - 10.0, frame.y + frame.height * 0.5};
        router.Pointer(PointerPhase::Down, end, 1, {}), router.Pointer(PointerPhase::Up, end, 1, {});
        Frame();
        Press(Key::End);
    }
    void Frame() { graph.Update(), graph.Layout({400, 100}), list = graph.Draw(), router.SetList(list, {0.0, 0.0}); }
    TokenFieldModel& Model() { return static_cast<TokenFieldModel&>(*static_cast<const TextFieldInput&>(*Field().input).Look().model); }
    std::string Selected() { return std::string(Model().editor.Text().substr(Model().editor.SelectionStart(), Model().editor.SelectionEnd() - Model().editor.SelectionStart())); }
    std::string After() { return std::string(Model().editor.Text().substr(Made("a").size())); }
    void Type(const std::string& text) { router.Text(text), Frame(); }
    void Press(Key key) { router.KeyEvent(key, KeyPhase::Down, {}), Frame(); }
};

} // namespace

TEST_CASE("TokenField: the first completion is written as one types, what it adds selected") {
    CompletedRig rig;
    rig.Type("l");
    CHECK(rig.After() == "lima");
    CHECK(rig.Selected() == "ima");
    rig.Type("i"), rig.Type("s");
    CHECK(rig.After() == "lisbon");
    CHECK(rig.Selected() == "bon");
    rig.Type("x");
    CHECK(rig.After() == "lisx");
    CHECK_FALSE(rig.Model().completing.has_value());
}

TEST_CASE("TokenField: the arrows go through the completions without turning, and Escape brings back what was typed") {
    CompletedRig rig;
    rig.Type("l"), rig.Press(Key::Down);
    CHECK(rig.After() == "lisbon");
    CHECK(rig.Selected() == "isbon");
    rig.Press(Key::Down), rig.Press(Key::Down);
    CHECK(rig.After() == "london");
    rig.Press(Key::Up);
    CHECK(rig.After() == "lisbon");
    rig.Press(Key::Escape);
    CHECK(rig.After() == "l");
}

TEST_CASE("TokenField: Return makes a token of the completion, Right keeps it as text and Delete takes what it added") {
    CompletedRig rig;
    rig.Type("l"), rig.Press(Key::Return);
    CHECK(rig.Model().tokens == Words{"ab", "lima"});
    CompletedRig kept;
    kept.Type("l"), kept.Press(Key::Right);
    CHECK(kept.After() == "lima");
    CHECK(kept.Selected().empty());
    CompletedRig cut;
    cut.Type("l"), cut.Press(Key::Backspace);
    CHECK(cut.After() == "l");
}
