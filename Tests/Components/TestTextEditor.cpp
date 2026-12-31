// The line editor (Runtime/TextEditor.h): characters of more than one code point, words, the selection, compositions and the history.
#include <Glassier/Runtime/TextEditor.h>

#include <doctest/doctest.h>

#include <string>

using namespace Glassier::Runtime;
using Step = TextEditor::Step;

TEST_CASE("NextCharacter: accents, joined emoji, flags and skin tones are one character") {
    const std::string accent = "e\xCC\x81x";                                              // e + U+0301
    CHECK(NextCharacter(accent, 0) == 3);
    CHECK(PreviousCharacter(accent, 3) == 0);
    CHECK(NextCharacter("\xC3\xA3o", 0) == 2);                                            // U+00E3
    const std::string family = "\xF0\x9F\x91\xA8\xE2\x80\x8D\xF0\x9F\x91\xA9!";           // man, joiner, woman
    CHECK(NextCharacter(family, 0) == 11);
    CHECK(PreviousCharacter(family, 11) == 0);
    const std::string flags = "\xF0\x9F\x87\xA7\xF0\x9F\x87\xB7\xF0\x9F\x87\xB5\xF0\x9F\x87\xB9";   // BR, PT
    CHECK(NextCharacter(flags, 0) == 8);
    CHECK(PreviousCharacter(flags, 16) == 8);
    CHECK(NextCharacter("\xF0\x9F\x91\x8D\xF0\x9F\x8F\xBD.", 0) == 8);                    // thumbs up, medium skin
    CHECK(NextCharacter("a\xFF" "b", 1) == 2);                                            // a malformed byte is one
    CHECK(NextCharacter("", 0) == 0);
}

TEST_CASE("TextEditor: typing, deleting and moving by characters and words") {
    TextEditor e;
    CHECK(e.Insert("ol\xC3\xA1 mundo"));
    CHECK(e.Caret() == 10);
    e.Move(Step::Word, false, false);
    CHECK(e.Caret() == 5);
    CHECK(e.Delete(Step::Character, false));
    CHECK(e.Text() == "ol\xC3\xA1mundo");
    CHECK(e.Delete(Step::Character, false));
    CHECK(e.Text() == "olmundo");
    e.Move(Step::Line, true, true);
    CHECK(e.Selected() == "mundo");
    e.Move(Step::Character, false, false);
    CHECK(e.Caret() == 2);
    CHECK_FALSE(e.HasSelection());
    CHECK(e.Delete(Step::Line, true));
    CHECK(e.Text() == "ol");
    CHECK_FALSE(e.Delete(Step::Character, true));
    CHECK_FALSE(e.Insert("\r\n"));
    CHECK(e.Insert("a\r\nb\n"));
    CHECK(e.Text() == "ola b");
}

TEST_CASE("TextEditor: a double click's word, replacing a selection, undo and redo") {
    TextEditor e;
    e.Insert("um dois tres");
    e.SelectWordAt(5);
    CHECK(e.Selected() == "dois");
    e.Insert("2");
    CHECK(e.Text() == "um 2 tres");
    CHECK(e.Undo());
    CHECK(e.Text() == "um dois tres");
    CHECK(e.Selected() == "dois");
    CHECK(e.Redo());
    CHECK(e.Text() == "um 2 tres");
    CHECK(e.Undo());
    CHECK(e.Undo());
    CHECK(e.Text().empty());
    CHECK_FALSE(e.Undo());
    for (const char* c : {"a", "b", "c"}) e.Insert(c);   // a run of typing is one step
    CHECK(e.Undo());
    CHECK(e.Text().empty());
    e.SetText("outside");
    CHECK(e.Caret() == 7);
    CHECK_FALSE(e.Undo());
}

TEST_CASE("TextEditor: a composition stands in the text until it is committed or dropped") {
    TextEditor e;
    e.Insert("ab");
    e.PlaceCaret(1, false);
    e.Compose("\xE3\x81\x8B", 3);
    CHECK(e.Text() == "a\xE3\x81\x8B" "b");
    CHECK(e.Caret() == 4);
    REQUIRE(e.Composition().has_value());
    CHECK(e.Composition()->second == 4);
    e.Compose("\xE3\x81\x8B\xE3\x81\xAA", 3);
    CHECK(e.Text() == "a\xE3\x81\x8B\xE3\x81\xAA" "b");
    CHECK(e.Caret() == 4);
    CHECK(e.Insert("\xE4\xBB\xAE"));
    CHECK(e.Text() == "a\xE4\xBB\xAE" "b");
    CHECK_FALSE(e.Composition().has_value());
    CHECK(e.Undo());
    CHECK(e.Text() == "ab");
    e.SelectAll();
    e.Compose("x", 1);
    CHECK(e.Text() == "x");
    e.Compose("", 0);
    CHECK(e.Text() == "ab");
    CHECK(e.Selected() == "ab");
}

TEST_CASE("TextEditor: typing goes on in one step of the history while it is at its end, whatever is typed; another place begins another") {
    TextEditor e;
    for (const char* c : {"a", " ", "b", "x"}) e.Insert(c);
    e.Delete(Step::Character, false);
    e.Insert("c");
    CHECK(e.Undo());
    CHECK(e.Text().empty());
    CHECK(e.Redo());
    CHECK(e.Text() == "a bc");
    e.PlaceCaret(1, false);
    e.Insert("1");
    e.Delete(Step::Character, false), e.Delete(Step::Character, false);   // back past where it began
    CHECK(e.Text() == " bc");
    CHECK(e.Undo());
    CHECK(e.Text() == "a bc");
    CHECK(e.Caret() == 1);
    CHECK(e.Undo());
    CHECK(e.Text().empty());
}

TEST_CASE("TextEditor: a text of many lines keeps its breaks and tabs, and its ends are the paragraph's") {
    TextEditor e;
    e.SetMultiline(true);
    e.Insert("one\r\ntwo\ta\rthree\x01");
    CHECK(e.Text() == "one\ntwo\ta\nthree");
    e.PlaceCaret(6, false);
    e.Move(Step::Line, false, false);
    CHECK(e.Caret() == 4);
    e.Move(Step::Line, true, false);
    CHECK(e.Caret() == 9);
    e.Move(Step::Character, true, false);
    e.Move(Step::Character, false, false);
    CHECK(e.Caret() == 9);
    e.SelectParagraphAt(5);
    CHECK(e.Selected() == "two\ta\n");
    e.PlaceCaret(0, false);
    e.Move(Step::Line, false, false);
    CHECK(e.Caret() == 0);
}
