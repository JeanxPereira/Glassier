#include "Window/AccessibleText.h"

#include <doctest/doctest.h>

using namespace Glassier::Platform;

TEST_CASE("AccessibleText: characters and bytes") {
    const std::string text = "a\xC3\xA9\xE4\xBD\xA0\xF0\x9F\x91\x8B!";   // a, e acute, a Chinese character, an emoji, !
    CHECK(CharacterCount(text) == 5);
    CHECK(ByteOfCharacter(text, 3) == 6);
    CHECK(CharacterOfByte(text, 6) == 3);
    CHECK(ByteOfCharacter(text, 9) == text.size());
    CHECK(CharacterAt(text, 1) == 0xE9);
    CHECK(CharacterAt(text, 2) == 0x4F60);
    CHECK(CharacterAt(text, 3) == 0x1F44B);
    CHECK(CharacterAt(text, 5) == 0);
    CHECK(CharactersOf(text, 1, 3) == "\xC3\xA9\xE4\xBD\xA0");
    CHECK(CharactersOf(text, 4, -1) == "!");
    CHECK(CharactersOf(text, 3, 1).empty());
}

TEST_CASE("AccessibleText: the piece a character is in goes on to the next one") {
    const std::string text = "One two. Three\nfour\n";
    const auto piece = [&](int at, TextUnit unit) { return PieceAt(text, at, unit).text; };
    CHECK(piece(5, TextUnit::Word) == "two. ");
    CHECK(piece(3, TextUnit::Word) == "One ");
    CHECK(piece(5, TextUnit::Character) == "w");
    CHECK(piece(2, TextUnit::Sentence) == "One two. ");
    CHECK(piece(10, TextUnit::Sentence) == "Three\n");
    CHECK(piece(3, TextUnit::Line) == "One two. Three\n");
    CHECK(PieceAt(text, 16, TextUnit::Line).from == 15);
    CHECK(piece(20, TextUnit::Line).empty());
    CHECK(PieceAt("one", 3, TextUnit::Line).text == "one");
    CHECK(PieceAt("", 0, TextUnit::Word).text.empty());
}

TEST_CASE("AccessibleText: a change is what is between what stayed, whole characters") {
    const auto change = [](const std::string& before, const std::string& now) { return ChangeBetween(before, now).value_or(TextChange{-1, {}, {}}); };
    CHECK(change("same", "same").at == -1);
    CHECK((change("abc", "abXc").at == 2 && change("abc", "abXc").gone.empty() && change("abc", "abXc").come == "X"));
    CHECK((change("aaa", "aa").gone == "a" && change("aaa", "aa").come.empty()));
    // Two letters that share their first byte, and two that share their last.
    CHECK((change("x\xC3\xA9", "x\xC3\xA3").at == 1 && change("x\xC3\xA9", "x\xC3\xA3").gone == "\xC3\xA9" && change("x\xC3\xA9", "x\xC3\xA3").come == "\xC3\xA3"));
    CHECK((change("\xC3\xA9", "\xC4\xA9").gone == "\xC3\xA9" && change("\xC3\xA9", "\xC4\xA9").come == "\xC4\xA9"));
}
