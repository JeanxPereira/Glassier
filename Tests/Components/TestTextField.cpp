// The edited search field (Components/TextField.h): its caret's blink against Notes\AppKit\TextEditing.md, its keys, its pointer and the
// clipboard through the Runtime, the line kept under its caret.
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/TextField.h>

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

namespace {

// The same, but the bytes from 3 to 7 are two letters of two bytes written from right to left.
class BackMeasure final : public WideMeasure {
public:
    LinePlaces Places(const std::string&, double, const Text::TextFace&) const override {
        return {{{0, 1, 0, 10}, {1, 2, 10, 20}, {2, 3, 20, 30}, {5, 7, 30, 50, true}, {3, 5, 50, 70, true}}, 70.0, false};
    }
};

struct Root {
    std::shared_ptr<std::string> told;
    Runtime::State<std::string> query = std::string();
    Runtime::Element body() {
        auto state = std::make_shared<Runtime::State<std::string>>(query);
        return EditedSearchField("Search", *query, [state, told = told](std::string text) { *told = text, *state = std::move(text); });
    }
};

struct Rig {
    std::shared_ptr<std::string> told = std::make_shared<std::string>(), board = std::make_shared<std::string>();
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    Rig()
        : graph(Runtime::Element(Root{told})
                    .Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())
                    .Environment<ClipboardKey>(std::make_shared<Clipboard>(Clipboard{[b = board] { return *b; }, [b = board](const std::string& t) { return *b = t, true; }}))) {
        Frame();
    }
    void Frame() {
        graph.Update();
        graph.Layout({200, 100});
        list = graph.Draw();
        router.SetList(list, {0.0, 0.0});
    }
    const TextFieldLook& Look() { return static_cast<const TextFieldInput&>(*list[0].input).Look(); }
    Runtime::TextEditor& Editor() { return Look().model->editor; }
    void Type(const std::string& text) { router.Text(text), Frame(); }
    void Press(Key key, KeyModifiers modifiers = {}) { router.KeyEvent(key, KeyPhase::Down, modifiers), Frame(); }
    void Click(double x, int clicks = 1) {
        router.Pointer(PointerPhase::Down, {x, 18.0}, clicks), Frame();
        router.Pointer(PointerPhase::Up, {x, 18.0}, clicks), Frame();
    }
};

constexpr KeyModifiers kShift{true, false, false}, kControl{false, true, false}, kControlShift{true, true, false}, kAltGr{false, true, true};
constexpr double kLine = 32.0;   // the line's start: 3 points and the 29 of the search button

} // namespace

TEST_CASE("CaretOpacity: solid 0.65 s, then off for 0.35 and on for 0.65, in quarters of 37.5 ms") {
    CHECK(CaretOpacity(0.0) == 1.0);
    CHECK(CaretOpacity(0.64) == 1.0);
    CHECK(CaretOpacity(0.65 + 0.04) == 0.75);
    CHECK(CaretOpacity(0.65 + 0.08) == 0.5);
    CHECK(CaretOpacity(0.65 + 0.2) == 0.0);
    CHECK(CaretOpacity(1.0 + 0.01) == 0.0);
    CHECK(CaretOpacity(1.0 + 0.04) == 0.25);
    CHECK(CaretOpacity(1.0 + 0.2) == 1.0);
    CHECK(CaretOpacity(1.65 + 0.2) == 0.0);
    // Stepping by CaretNextChange meets every change and nothing else: eight a period.
    double t = 0.0, shown = 1.0;
    int changes = 0;
    while (t < 5.14) {   // the fortieth change is at 5.15
        const double next = CaretNextChange(t);
        REQUIRE(next > 0.0);
        for (const double part : {0.25, 0.75}) CHECK(CaretOpacity(t + next * part) == shown);
        t += next + 1e-7;
        if (CaretOpacity(t) != shown) ++changes;
        shown = CaretOpacity(t);
    }
    CHECK(changes == 40);
}

TEST_CASE("EditedSearchField: a click focuses it, typing reaches the caller, the keys move and delete") {
    Rig rig;
    CHECK_FALSE(rig.router.Text("x"));   // nothing is focused
    rig.Click(60.0);
    CHECK(rig.Look().focused);
    CHECK(rig.router.FocusTakesText());
    rig.Type("ol");
    rig.Type("\xC3\xA1");
    CHECK(*rig.told == "ol\xC3\xA1");
    CHECK_FALSE(rig.router.KeyEvent(Key::Space, KeyPhase::Down));   // it comes as text
    rig.Type(" eu");
    rig.Press(Key::Left);
    rig.Press(Key::Left, kControl);
    CHECK(rig.Editor().Caret() == 5);
    rig.Press(Key::Backspace);
    rig.Press(Key::Backspace);
    CHECK(*rig.told == "oleu");
    rig.Press(Key::Home);
    rig.Press(Key::Delete);
    CHECK(*rig.told == "leu");
    rig.Press(Key::Z, kControl);
    CHECK(*rig.told == "oleu");
    rig.Press(Key::Z, kControlShift);
    CHECK(*rig.told == "leu");
    rig.Press(Key::Escape);
    CHECK(rig.told->empty());
}

TEST_CASE("EditedSearchField: the pointer selects, the clipboard takes and gives, the cancel button empties") {
    Rig rig;
    rig.Click(60.0);
    rig.Type("um dois");
    rig.Click(kLine + 44.0, 2);
    CHECK(rig.Editor().Selected() == "dois");
    rig.Press(Key::C, kControl);
    CHECK(*rig.board == "dois");
    rig.Press(Key::X, kControl);
    CHECK(*rig.told == "um ");
    rig.Press(Key::V, kControl);
    rig.Press(Key::V, kControl);
    CHECK(*rig.told == "um doisdois");
    rig.Click(kLine + 12.0);
    CHECK(rig.Editor().Caret() == 1);
    rig.router.Pointer(PointerPhase::Down, {kLine + 12.0, 18.0});
    rig.router.Pointer(PointerPhase::Move, {kLine + 31.0, 18.0});
    rig.Frame();
    CHECK(rig.Editor().Selected() == "m ");
    rig.router.Pointer(PointerPhase::Up, {kLine + 31.0, 18.0});
    rig.Press(Key::End, kShift);
    CHECK(rig.Editor().Selected() == "m doisdois");
    rig.Click(60.0, 3);
    CHECK(rig.Editor().Selected() == "um doisdois");
    const Rect field = rig.list[0].frame;
    rig.Click(field.width - 10.0);
    CHECK(rig.told->empty());
}

TEST_CASE("EditedSearchField: AltGr's keys are left to the text, and a cut the clipboard refuses keeps the line") {
    Rig rig;
    rig.Click(60.0);
    rig.Type("um dois");
    rig.Press(Key::A, kControl);
    // AltGr with these letters types a character on some keyboards: none of them is a command.
    for (const Key key : {Key::A, Key::C, Key::V, Key::X, Key::Z}) CHECK_FALSE(rig.router.KeyEvent(key, KeyPhase::Down, kAltGr));
    CHECK(rig.board->empty());
    CHECK(rig.Editor().Text() == "um dois");
    rig.router.Text("\xE2\x82\xAC"), rig.Frame();
    CHECK(*rig.told == "\xE2\x82\xAC");

    Runtime::TextEditor editor;
    editor.SetText("kept"), editor.SelectAll();
    const Clipboard busy{[] { return std::string(); }, [](const std::string&) { return false; }};
    CHECK(EditLine(editor, Key::X, kControl, &busy) == LineEdit::Taken);
    CHECK(editor.Text() == "kept");
}

TEST_CASE("EditedSearchField: the caret an input method's window follows is where the line's caret is") {
    Rig rig;
    CHECK_FALSE(rig.router.Caret());
    rig.Click(60.0);
    rig.Type("abc");
    REQUIRE(rig.router.Caret());
    CHECK(rig.router.Caret()->x == rig.list[0].frame.x + kLine + 30.0);
    rig.Press(Key::Home);
    CHECK(rig.router.Caret()->x == rig.list[0].frame.x + kLine);
}

TEST_CASE("EditedSearchField: a line longer than the field is moved under its caret and clipped") {
    Rig rig;
    rig.Click(60.0);
    rig.Type(std::string(40, 'a'));
    const Rect field = rig.list[0].frame;
    std::vector<ControlOverlay> parts;
    AppendTextField(rig.Look(), field, 1.0, parts);
    REQUIRE(parts.size() == 2);
    REQUIRE(parts[0].clip.has_value());
    const Rect clip = *parts[0].clip;
    CHECK(parts[0].frame.x < 0.0);
    CHECK(parts[1].frame.width == 2.0);
    CHECK(parts[1].frame.x + 2.0 <= clip.x + clip.width);
    CHECK(parts[1].frame.x > clip.x + clip.width - 6.0);
    rig.Press(Key::Home);
    parts.clear();
    AppendTextField(rig.Look(), field, 1.0, parts);
    CHECK(parts[0].frame.x == field.x + kLine);
    CHECK(parts[1].frame.x == field.x + kLine - 1.0);
    rig.Press(Key::Right, kShift);
    parts.clear();
    AppendTextField(rig.Look(), field, 1.0, parts);
    REQUIRE(parts.size() == 2);          // the selection and the text: no caret
    CHECK(parts[0].frame.width == 10.0);
}

TEST_CASE("EditedSearchField: a composition shows underlined and reaches the caller when committed") {
    Rig rig;
    rig.Click(60.0);
    rig.Type("a");
    rig.router.Composition("\xE3\x81\x8B", 3);
    rig.Frame();
    CHECK(*rig.told == "a");
    std::vector<ControlOverlay> parts;
    AppendTextField(rig.Look(), rig.list[0].frame, 1.0, parts);
    REQUIRE(parts.size() == 3);
    CHECK(parts[1].frame.height == 1.0);
    CHECK(parts[1].frame.width == 30.0);
    rig.router.Composition("", 0);
    rig.Type("\xE4\xBB\xAE");
    CHECK(*rig.told == "a\xE4\xBB\xAE");
}

namespace {

struct PlainRoot {
    std::shared_ptr<int> sent;
    bool submits = true, enabled = true, bordered = false;
    Runtime::State<std::string> name = std::string();
    Runtime::Element body() {
        TextFieldOptions options;
        if (submits) options.submit = [sent = sent] { ++*sent; };
        return (bordered ? TextField("Name", name, std::move(options)) : PlainTextField("Name", name, std::move(options))).Disabled(!enabled);
    }
};

struct PlainRig {
    std::shared_ptr<int> sent = std::make_shared<int>(0);
    Runtime::Graph graph;
    Runtime::InputRouter router;
    Runtime::DrawList list;
    explicit PlainRig(bool submits = true, bool enabled = true, bool bordered = false)
        : graph(Runtime::Element(PlainRoot{sent, submits, enabled, bordered}).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())) {
        Frame();
    }
    void Frame() {
        graph.Update();
        graph.Layout({200, 100});
        list = graph.Draw();
        router.SetList(list, {0.0, 0.0});
    }
    std::vector<ControlOverlay> Parts() {
        std::vector<ControlOverlay> parts;
        AppendTextField(static_cast<const TextFieldInput&>(*list[0].input).Look(), list[0].frame, 1.0, parts);
        return parts;
    }
    void Click(double x) {
        const double y = list[0].frame.y + 8.0;
        router.Pointer(PointerPhase::Down, {x, y}), Frame();
        router.Pointer(PointerPhase::Up, {x, y}), Frame();
    }
};

} // namespace

TEST_CASE("PlainTextField: its line's height and the width it is proposed, the placeholder until something is typed, no ring") {
    PlainRig rig;
    REQUIRE(rig.list.size() == 1);
    CHECK(rig.list[0].frame.width == 200.0);
    CHECK(rig.list[0].frame.height == 16.0);
    std::vector<ControlOverlay> parts = rig.Parts();
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].text == "Name");
    CHECK(parts[0].color == TextFieldPlaceholderColor(Appearance::Light));

    rig.Click(5.0);
    CHECK(rig.router.FocusTakesText());
    CHECK_FALSE(rig.router.FocusRing().has_value());
    parts = rig.Parts();
    REQUIRE(parts.size() == 2);   // the placeholder and the caret
    CHECK(parts[0].color == TextFieldPlaceholderColor(Appearance::Light, true));

    rig.router.Text("ab"), rig.Frame();
    parts = rig.Parts();
    REQUIRE(parts.size() == 2);
    CHECK(parts[0].text == "ab");
    CHECK(parts[0].color == TextFieldTextColor(Appearance::Light, true));
}

TEST_CASE("PlainTextField: a line that does not fit follows its caret while it is edited, and shows its start after") {
    PlainRig rig;
    rig.Click(5.0);
    rig.router.Text(std::string(40, 'a')), rig.Frame();
    CHECK(rig.Parts()[0].frame.x < rig.list[0].frame.x - 100.0);
    rig.router.Focus(std::nullopt), rig.Frame();
    CHECK(rig.Parts()[0].frame.x == rig.list[0].frame.x);
}

TEST_CASE("TextField in a grouped Form: no bezel, the title before it, the line at the trailing edge and clicked there") {
    struct FormRoot {
        Runtime::State<std::string> name = std::string("abcd");
        Runtime::Element body() { return GroupedFormView({FormSection(std::nullopt, {FormCellRow(TextField("Name", name))})}); }
    };
    Runtime::Graph graph(Runtime::Element(FormRoot{}).Environment<LabelMeasureKey>(std::make_shared<WideMeasure>()));
    Runtime::InputRouter router;
    Runtime::DrawList list;
    const auto frame = [&] { graph.Update(), graph.Layout({400, 200}), list = graph.Draw(), router.SetList(list, {0.0, 0.0}); };
    const auto field = [&]() -> const Runtime::DrawItem& {
        return *std::ranges::find_if(list, [](const Runtime::DrawItem& item) { return dynamic_cast<const TextFieldInput*>(item.input.get()) != nullptr; });
    };
    frame();
    const Rect at = field().frame;
    CHECK(field().kind == PlainTextFieldKind);
    CHECK(at.x + at.width == 370.0);         // 20 to the box, 10 to the cell's content
    CHECK(at.x == 30.0 + 40.0 + 8.0);        // the title and the stack's spacing
    const TextFieldLook& look = static_cast<const TextFieldInput&>(*field().input).Look();
    CHECK(look.placeholder.empty());
    std::vector<ControlOverlay> parts;
    AppendTextField(look, at, 1.0, parts);
    REQUIRE(parts.size() == 1);
    CHECK(parts[0].frame.x == 330.0);
    router.Pointer(PointerPhase::Down, {351.0, at.y + 8.0}), frame();
    router.Pointer(PointerPhase::Up, {351.0, at.y + 8.0}), frame();
    CHECK(static_cast<const TextFieldInput&>(*field().input).Look().model->editor.Caret() == 2);
}

TEST_CASE("PlainTextField: Return submits, and with nobody to tell it is the window's") {
    PlainRig told, untold(false);
    told.Click(5.0), untold.Click(5.0);
    CHECK(told.router.KeyEvent(Key::Return, KeyPhase::Down));
    CHECK(*told.sent == 1);
    CHECK_FALSE(untold.router.KeyEvent(Key::Return, KeyPhase::Down));
}

TEST_CASE("PlainTextField: disabled takes no text") {
    PlainRig rig(true, false);
    rig.Click(5.0);
    CHECK_FALSE(rig.router.FocusTakesText());
    CHECK_FALSE(rig.router.Text("a"));
}

TEST_CASE("TextField: its line in the bezel's paddings, the click counted from them, the ring around the bezel") {
    PlainRig rig(true, true, true);
    REQUIRE(rig.list.size() == 1);
    CHECK(rig.list[0].frame.width == 200.0);
    CHECK(rig.list[0].frame.height == 24.0);
    std::vector<ControlOverlay> bezel;
    AppendTextFieldBezels(rig.list, {0.0, 0.0}, bezel);
    CHECK(bezel.size() == 2);   // the fill and the stroke

    rig.Click(20.0);
    const auto ring = rig.router.FocusRing();
    REQUIRE(ring.has_value());
    CHECK(ring->frame.height == 24.0);
    rig.router.Text("abcd"), rig.Frame();
    rig.Click(6.0 + 21.0);
    CHECK(static_cast<const TextFieldInput&>(*rig.list[0].input).Look().model->editor.Caret() == 2);
    CHECK(rig.router.KeyEvent(Key::Return, KeyPhase::Down));
    CHECK(*rig.sent == 1);
}

TEST_CASE("TextField: a line with letters written from right to left has its caret, its clicks and its selection where they are drawn") {
    const LinePlaces line = BackMeasure().Places("", 13.0, {});
    CHECK(CaretPlace(line, 2) == 20.0);
    CHECK(CaretPlace(line, 3) == 70.0);   // before the first of them: on their right
    CHECK(CaretPlace(line, 5) == 50.0);
    CHECK(CaretPlace(line, 7) == 70.0);   // the end of a line that began from left to right
    CHECK(IndexAtPlace(line, 4.0) == 0);
    CHECK(IndexAtPlace(line, 66.0) == 3);
    CHECK(IndexAtPlace(line, 52.0) == 5);
    CHECK(IndexAtPlace(line, 32.0) == 7);
    CHECK(IndexAtPlace(line, -5.0) == 0);
    // "c" and the first letter back: two stretches.
    CHECK(PlacesOf(line, 2, 5) == std::vector<std::pair<double, double>>{{20.0, 30.0}, {50.0, 70.0}});
    CHECK(PlacesOf(line, 0, 7) == std::vector<std::pair<double, double>>{{0.0, 70.0}});
    LinePlaces back = line;
    back.rightToLeft = true;
    CHECK(CaretPlace(back, 7) == 0.0);
}

namespace {

struct SecretRoot {
    std::shared_ptr<std::string> told;
    Runtime::State<std::string> word = std::string();
    Runtime::Element body() {
        auto state = std::make_shared<Runtime::State<std::string>>(word);
        return SecureField("Password", *word, [state, told = told](std::string text) { *told = text, *state = std::move(text); });
    }
};

} // namespace

TEST_CASE("SecureField: it draws bullets, gives its text to nobody but the program, and moves by characters") {
    const auto told = std::make_shared<std::string>(), board = std::make_shared<std::string>("kept");
    Runtime::Graph graph(Runtime::Element(SecretRoot{told})
                             .Environment<LabelMeasureKey>(std::make_shared<WideMeasure>())
                             .Environment<ClipboardKey>(std::make_shared<Clipboard>(Clipboard{[=] { return *board; }, [=](const std::string& t) { return *board = t, true; }})));
    Runtime::InputRouter router;
    Runtime::DrawList list;
    const auto frame = [&] { graph.Update(), graph.Layout({200, 100}), list = graph.Draw(), router.SetList(list, {0.0, 0.0}); };
    const auto look = [&]() -> const TextFieldLook& { return static_cast<const TextFieldInput&>(*list[0].input).Look(); };
    const auto press = [&](Key key, KeyModifiers modifiers = {}) { router.KeyEvent(key, KeyPhase::Down, modifiers), frame(); };
    const auto click = [&](int clicks) { router.Pointer(PointerPhase::Down, {30.0, list[0].frame.y + 8.0}, clicks), router.Pointer(PointerPhase::Up, {30.0, list[0].frame.y + 8.0}, clicks), frame(); };
    frame(), click(1);
    router.Text("um d\xC3\xB3is"), frame();
    CHECK(*told == "um d\xC3\xB3is");

    std::vector<ControlOverlay> parts;
    AppendTextField(look(), list[0].frame, 1.0, parts);
    REQUIRE(parts.size() == 2);
    CHECK(parts[0].text == SecureBullets("1234567", "\xEF\x9E\x9A"));
    CHECK(look().offsets.size() == told->size() + 1);
    CHECK(look().offsets[6] == doctest::Approx(look().offsets[1] * 5.0));   // after the letter of two bytes

    press(Key::Left, kControl);
    CHECK(look().model->editor.Caret() == told->size() - 1);
    press(Key::Backspace, kControl);
    CHECK(*told == "um d\xC3\xB3s");
    click(2);
    CHECK(look().model->editor.Selected() == *told);
    press(Key::C, kControl), press(Key::X, kControl);
    CHECK(*board == "kept");
    CHECK(*told == "um d\xC3\xB3s");

    Runtime::AccessibilityNode node;
    list[0].describe(list[0], node);
    CHECK(node.secret);
    CHECK(node.value == SecureBullets("123456", "\xE2\x80\xA2"));
    CHECK(node.selection == Runtime::AccessibilityNode::Selection{0, 18});
    node.selectText({12, 15}), frame();
    CHECK(look().model->editor.Selected() == "\xC3\xB3");
    press(Key::V, kControl);
    CHECK(*told == "um dkepts");
}

TEST_CASE("SecureBullets: one for each UTF-16 unit") {
    CHECK(SecureBullets("", "*").empty());
    CHECK(SecureBullets("a\xC3\xA9\xE4\xBB\xAE", "*") == "***");
    CHECK(SecureBullets("\xF0\x9F\x98\x80", "*") == "**");
}
