// Texts whose parts have looks of their own (Components/AttributedString.h): the text itself, the editor's styles through its history, the lines they
// make, and both controls through the Runtime.
#include <Glassier/Components/AttributedString.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextEditor.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/TextEditor.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <vector>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::StyleSpans;

namespace {

const TextAttributes kLined{.underline = true};

struct Root {
    Runtime::State<AttributedString> text = AttributedString("aa bb");
    Runtime::State<AttributedTextSelection> selection = AttributedTextSelection{};
    std::shared_ptr<Root>* seen = nullptr;
    Runtime::Element body() {
        if (seen) *seen = std::make_shared<Root>(*this);
        return TextEditor(text, {.background = false, .selection = selection});
    }
};

struct Rig {
    std::shared_ptr<Root> root;
    std::shared_ptr<std::string> board = std::make_shared<std::string>();
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    Rig() : graph(Runtime::Element(Root{.seen = &root}).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())
                      .Environment<ClipboardKey>(std::make_shared<Clipboard>(Clipboard{[b = board] { return *b; }, [b = board](const std::string& t) { return *b = t, true; }}))) {
        Frame();
        router.FocusText(), Frame();
    }
    void Frame() {
        for (int i = 0; i < 3; ++i) graph.Update(), graph.Layout({200, 60});
        list = graph.Draw();
        router.SetList(list, {0.0, 0.0});
    }
    void Press(Runtime::Key key, Runtime::KeyModifiers modifiers = {}) { router.KeyEvent(key, Runtime::KeyPhase::Down, modifiers), Frame(); }
    void Type(const std::string& text) { router.Text(text), Frame(); }
};

} // namespace

TEST_CASE("AttributedString: runs join when they are alike, and are cut where a part changes") {
    AttributedString text("one ");
    text += AttributedString("two", kLined);
    CHECK(text.String() == "one two");
    REQUIRE(text.Runs().size() == 2);
    text.Change(2, 5, [](TextAttributes& a) { a.underline = !a.underline; });
    REQUIRE(text.Runs().size() == 4);
    CHECK(text.Runs()[1] == AttributedString::Run{2, 4, kLined});
    text.Change(0, 7, [](TextAttributes& a) { a = {}; });
    CHECK(text == AttributedString("one two"));
    text.Replace(3, 4, AttributedString("--", kLined));
    CHECK(text.String() == "one--two");
    CHECK(text.At(4) == kLined);
    CHECK(text.Part(2, 4).Runs().size() == 2);
    text += text;
    CHECK(text.Size() == 16);
    CHECK(text.At(12) == kLined);
}

TEST_CASE("TextEditor: what is typed has the style before it, and the history goes over styles") {
    Runtime::TextEditor e;
    e.SetMultiline(true);
    e.SetText("abcd", {{2, 1}, {4, 0}});
    e.PlaceCaret(2, false);
    e.Insert("x"), e.Insert("y");
    CHECK(e.Styles() == StyleSpans{{4, 1}, {6, 0}});
    CHECK(e.Undo());
    CHECK(e.Styles() == StyleSpans{{2, 1}, {4, 0}});
    CHECK(e.Redo());
    CHECK(e.Styles() == StyleSpans{{4, 1}, {6, 0}});

    e.PlaceCaret(1, false), e.PlaceCaret(5, true);
    e.Restyle([](std::uint32_t) { return 7u; });
    CHECK(e.Styles() == StyleSpans{{1, 1}, {5, 7}, {6, 0}});
    CHECK(e.Undo());
    CHECK(e.Text() == "abxycd");
    CHECK(e.Styles() == StyleSpans{{4, 1}, {6, 0}});
    CHECK(e.Selected() == "bxyc");
    CHECK(e.Redo());
    CHECK(e.Styles() == StyleSpans{{1, 1}, {5, 7}, {6, 0}});

    // A style for what is typed next goes when the caret does.
    e.PlaceCaret(6, false);
    e.Restyle([](std::uint32_t) { return 3u; });
    CHECK(e.TypingStyle() == 3);
    e.Insert("z");
    CHECK(e.Styles().back() == Runtime::StyleSpan{7, 3});
    CHECK(e.Delete(Runtime::TextEditor::Step::Character, false));
    CHECK(e.Styles().back() == Runtime::StyleSpan{6, 0});
}

TEST_CASE("TextEditor: a composition takes the style of its place and gives back what it covered") {
    Runtime::TextEditor e;
    e.SetText("abcd", {{2, 1}, {4, 2}});
    e.PlaceCaret(1, false), e.PlaceCaret(3, true);
    e.Compose("nihon", 5);
    CHECK(e.Text() == "anihond");
    CHECK(e.Styles() == StyleSpans{{6, 1}, {7, 2}});
    e.Compose("", 0);
    CHECK(e.Text() == "abcd");
    CHECK(e.Styles() == StyleSpans{{2, 1}, {4, 2}});
}

TEST_CASE("TextLines: a line is as high as the highest in it, and the next begins under it") {
    TextLines lines;
    const std::string text = "aabb\ncc";
    lines.Lay(text, {{2, 13.0}, {4, 26.0, {}, 1}, {7, 13.0}}, WideMeasure{}, 1.0, 1000.0);
    REQUIRE(lines.Count() == 2);
    const TextLines::Line first = lines.At(0), second = lines.At(1);
    REQUIRE(first.runs.size() == 2);
    CHECK(first.runs[1].x == doctest::Approx(first.runs[0].offsets.back()));
    CHECK(first.height >= first.runs[1].height);
    CHECK(second.top == doctest::Approx(first.height));
    CHECK(lines.RowAt(first.height - 0.5) == 0);
    CHECK(lines.RowAt(first.height + 0.5) == 1);
    CHECK(lines.Height() == doctest::Approx(first.height + second.height));
}

TEST_CASE("TextEditor of an AttributedString: the keys of a look, its undoing, and the copy that keeps it") {
    Rig rig;
    const Runtime::KeyModifiers control{.control = true};
    rig.root->selection = AttributedTextSelection{0, 2};
    rig.Frame();
    rig.Press(Runtime::Key::B, control);
    AttributedString text = *rig.root->text;
    REQUIRE(text.Runs().size() == 2);
    CHECK(HasTrait(text.At(0), TextTrait::Bold));
    CHECK_FALSE(HasTrait(text.At(2), TextTrait::Bold));
    CHECK(*rig.root->selection == AttributedTextSelection{0, 2});

    rig.Press(Runtime::Key::C, control);
    rig.Press(Runtime::Key::End, control);
    rig.Press(Runtime::Key::V, control);
    CHECK((*rig.root->text).String() == "aa bbaa");
    CHECK(HasTrait((*rig.root->text).At(6), TextTrait::Bold));
    rig.Press(Runtime::Key::Z, control);
    rig.Press(Runtime::Key::Z, control);
    CHECK(*rig.root->text == AttributedString("aa bb"));

    // Nothing selected: what is typed next.
    rig.Press(Runtime::Key::End, control);
    rig.Press(Runtime::Key::U, control);
    REQUIRE((*rig.root->selection).typing);
    CHECK((*rig.root->selection).typing->underline);
    rig.Type("c");
    CHECK((*rig.root->text).At(5).underline);
    CHECK_FALSE((*rig.root->text).At(4).underline);
}

TEST_CASE("AttributedTextSelection: a program's change to what is selected is undone by the editor") {
    Rig rig;
    AttributedTextSelection selection{3, 5};
    rig.root->selection = selection, rig.Frame();
    AttributedString text = *rig.root->text;
    selection.Transform(text, [](TextAttributes& a) { SetTrait(a, TextTrait::Strikethrough, true); });
    rig.root->text = text, rig.Frame();
    CHECK((*rig.root->text).At(3).strikethrough);
    CHECK(*rig.root->selection == AttributedTextSelection{3, 5});
    rig.Press(Runtime::Key::Z, {.control = true});
    CHECK(*rig.root->text == AttributedString("aa bb"));
}

TEST_CASE("Text of an AttributedString: broken, cut with an ellipsis, and pressed only on its links") {
    AttributedString text("aa bb cc ");
    text += AttributedString("dd", {.link = "https://example.com"});
    const auto laid = [&](double width, std::optional<int> limit) {
        Runtime::Graph graph(Runtime::Element(Components::Text(text)).LineLimit(limit).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>()).Frame(width, std::nullopt));
        graph.Update(), graph.Layout({500, 500});
        const Runtime::DrawList list = graph.Draw();
        std::vector<ControlOverlay> parts;
        AppendDrawn(list, {0.0, 0.0}, std::nullopt, 1.0, parts);
        return std::pair{list, parts};
    };
    const auto [whole, one] = laid(400.0, std::nullopt);
    REQUIRE(one.size() == 2);
    CHECK(one[0].text == "aa bb cc ");
    CHECK(one[1].text == "dd");
    const Runtime::DrawItem* item = nullptr;
    for (const Runtime::DrawItem& i : whole)
        if (i.kind == DrawnKind) item = &i;
    REQUIRE(item);
    REQUIRE(item->input);
    CHECK_FALSE(item->input->Contains({2.0, 2.0}, item->settled));
    CHECK(item->input->Contains({item->settled.width - 2.0, 2.0}, item->settled));

    const double narrow = item->settled.width * 0.6;
    CHECK(laid(narrow, std::nullopt).second.back().frame.y > 0.0);
    const auto cut = laid(narrow, 1).second;
    CHECK(cut.back().text == "\u2026");
    CHECK(cut.back().frame.y == 0.0);
    CHECK(cut.back().frame.x + cut.back().frame.width <= narrow + 0.5);
}

namespace {

// A view of letters 10 wide whose links are kept in the place of being opened.
struct Pressed {
    std::shared_ptr<std::vector<std::string>> opened = std::make_shared<std::vector<std::string>>();
    std::shared_ptr<std::string> board = std::make_shared<std::string>();
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    explicit Pressed(Runtime::Element view)
        : graph(std::move(view).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>()).Environment<OpenURLKey>(OpenURLAction::Handling([o = opened](const std::string& address) { return o->push_back(address), true; }))
                    .Environment<ClipboardKey>(std::make_shared<Clipboard>(Clipboard{[b = board] { return *b; }, [b = board](const std::string& t) { return *b = t, true; }}))) {
        Frame();
    }
    void Frame() {
        for (int i = 0; i < 3; ++i) graph.Update(), graph.Layout({200, 60});
        list = graph.Draw(), router.SetList(list, {0.0, 0.0});
    }
    void Drag(Point from, Point to, int clicks = 1) {
        using Phase = Runtime::PointerPhase;
        router.Pointer(Phase::Down, from, clicks, {}), Frame();
        if (from.x != to.x || from.y != to.y) router.Pointer(Phase::Drag, to, clicks, {}), Frame();
        router.Pointer(Phase::Up, to, clicks, {}), Frame();
    }
    std::string Copied() {
        board->clear(), router.KeyEvent(Runtime::Key::C, Runtime::KeyPhase::Down, {.control = true});
        return *board;
    }
};

AttributedString Linked() { return AttributedString("aa ") + AttributedString("bb", {.link = "https://example.com"}) + AttributedString(" cc"); }

} // namespace

TEST_CASE("TextEditor: a click on a link opens it, and a drag, a second click or a press beside it does not") {
    Pressed rig(Components::TextEditor(Linked(), [](AttributedString) {}, {.background = false}));
    const auto at = [](double x) { return Point{TextEditorLinePadding + x, 8.0}; };
    rig.Drag(at(35.0), at(35.0));
    CHECK(*rig.opened == std::vector<std::string>{"https://example.com"});
    rig.Drag(at(35.0), at(35.0), 2);
    CHECK(rig.opened->size() == 1);
    CHECK(rig.Copied() == "bb");
    rig.Drag(at(35.0), at(35.0));   // what is selected is not a link's press
    CHECK(rig.opened->size() == 1);
    rig.Drag(at(31.0), at(48.0));
    CHECK(rig.opened->size() == 1);
    rig.Drag(at(5.0), at(5.0));
    CHECK(rig.opened->size() == 1);
}

TEST_CASE("Text of an AttributedString: under textSelection its words are selected and its links still open") {
    Pressed rig(Runtime::Element(Components::Text(Linked())).TextSelection());
    const Runtime::DrawItem* item = nullptr;
    for (const Runtime::DrawItem& i : rig.list)
        if (i.kind == DrawnKind) item = &i;
    REQUIRE(item);
    const Rect frame = item->frame;
    const auto at = [&](double x) { return Point{frame.x + x, frame.y + 8.0}; };
    rig.Drag(at(11.0), at(62.0));
    CHECK(rig.Copied() == "a bb ");
    std::vector<ControlOverlay> parts;
    AppendDrawn(rig.list, {0.0, 0.0}, std::nullopt, 1.0, parts);
    REQUIRE(!parts.empty());
    CHECK(parts.front().text.empty());
    CHECK(parts.front().frame.x == frame.x + 10.0);
    CHECK(rig.opened->empty());
    rig.Drag(at(5.0), at(5.0)), rig.Drag(at(35.0), at(35.0));
    CHECK(rig.opened->size() == 1);
    CHECK(rig.Copied().empty());
}
