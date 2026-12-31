#include <doctest/doctest.h>

#include <Glassier/Components/ComboBox.h>

using namespace Glassier::Components;
using Glassier::Rect;

TEST_CASE("ComboBox: completion takes the first longer item with the typed prefix") {
    const std::vector<std::string> items{"Apple", "Apricot", "Banana"};
    CHECK(ComboCompletion(items, "Ap") == "Apple");
    CHECK(ComboCompletion(items, "Apr") == "Apricot");
    CHECK_FALSE(ComboCompletion(items, "Apple").has_value());
    CHECK_FALSE(ComboCompletion(items, "ap").has_value());
    CHECK(ComboCompletion(items, "") == "Apple");
}

TEST_CASE("ComboBox: commands with the list closed only open it on Down") {
    CHECK(ComboHandleCommand(ComboCommand::MoveDown, false).result == ComboCommandResult::Open);
    CHECK(ComboHandleCommand(ComboCommand::MoveUp, false).result == ComboCommandResult::NotTaken);
    CHECK(ComboHandleCommand(ComboCommand::InsertNewline, false).result == ComboCommandResult::NotTaken);
}

TEST_CASE("ComboBox: commands with the list open move, accept, dismiss or are consumed") {
    auto o = ComboHandleCommand(ComboCommand::MoveToBeginningOfParagraph, true);
    CHECK(o.result == ComboCommandResult::SelectRow);
    CHECK(o.up);
    CHECK(o.jump);
    o = ComboHandleCommand(ComboCommand::MoveToEndOfParagraph, true);
    CHECK_FALSE(o.up);
    CHECK(o.jump);
    CHECK(ComboHandleCommand(ComboCommand::MoveForward, true).result == ComboCommandResult::Consumed);
    CHECK(ComboHandleCommand(ComboCommand::InsertLineBreak, true).result == ComboCommandResult::Accept);
    CHECK(ComboHandleCommand(ComboCommand::InsertNewlineIgnoringFieldEditor, true).result == ComboCommandResult::NotTaken);
    CHECK(ComboHandleCommand(ComboCommand::CancelOperation, true).result == ComboCommandResult::Dismiss);

    TableSelectionRules rules{.rowCount = 5};
    const TableSelection s{{2}, 2};
    CHECK(ComboSelectRow(s, ComboHandleCommand(ComboCommand::MoveDown, true), rules).rows == std::set<int>{3});
    CHECK(ComboSelectRow(s, o, rules).rows == std::set<int>{4});
}

TEST_CASE("ComboBox: the list's rows, height and span") {
    CHECK(ComboListRows(5, 0) == 1);
    CHECK(ComboListRows(5, 12) == 5);
    CHECK(ComboListHeight(3, 16.0, 2.0, 5.0, 5.0, 0.0) == 64.0);

    auto span = ComboListWidth(10.0, 12.0, 100.0, 15.0, false, 0.0);
    CHECK(span.x == 10.0);
    CHECK(span.width == 117.0);
    span = ComboListWidth(10.0, 12.0, 100.0, 15.0, true, 110.0);
    CHECK(span.x == 110.0);
    CHECK(span.width == 115.0);
    CHECK(ComboListWidth(0.0, 0.0, 1.0, 15.0, false, 0.0).width == 35.0);

    const auto snapped = ComboListSnap({10.3, 100.2}, 5.0, 5.0);
    CHECK(snapped.x == 5.0);
    CHECK(snapped.width == 111.0);
    CHECK(ComboListSnap({10.05, 100.05}, 5.0, 5.0).x == 5.0);
    CHECK(ComboListSnap({10.05, 100.05}, 5.0, 5.0).width == 110.0);
}

TEST_CASE("ComboBox: the list goes below, above when it does not fit and there is more room, clamped") {
    const Rect visible{0.0, 0.0, 1000.0, 800.0};
    // Room under the cell: below, its top 1 over the cell's bottom.
    auto p = ComboListPlacement({100.0, 500.0, 200.0, 24.0}, 120.0, 0.0, std::nullopt, visible);
    CHECK(p.below);
    CHECK(p.y == 381.0);
    CHECK(p.height == 120.0);
    // Near the bottom with more room above: above, its bottom 1 under the cell's top.
    p = ComboListPlacement({100.0, 50.0, 200.0, 24.0}, 120.0, 0.0, std::nullopt, visible);
    CHECK_FALSE(p.below);
    CHECK(p.y == 73.0);
    // Near the bottom with more room under than over: below, clamped at the visible bottom.
    p = ComboListPlacement({100.0, 60.0, 200.0, 760.0}, 120.0, 0.0, std::nullopt, visible);
    CHECK(p.below);
    CHECK(p.y == 0.0);
    CHECK(p.height == 61.0);
    // Above and past the top: the height loses the overflow and 1.
    p = ComboListPlacement({100.0, 50.0, 200.0, 24.0}, 800.0, 0.0, std::nullopt, visible);
    CHECK_FALSE(p.below);
    CHECK(p.height == 800.0 - (73.0 + 800.0 - 800.0 + 1.0));
    // A reopening keeps the side of the old list's centre.
    p = ComboListPlacement({100.0, 500.0, 200.0, 24.0}, 120.0, 0.0, Rect{100.0, 525.0, 200.0, 120.0}, visible);
    CHECK_FALSE(p.below);
}

TEST_CASE("ComboBox: a change completes when typed at the end, not when deleting or typing inside") {
    CHECK(ComboShouldComplete(2, 0, 2, 3));      // "Ap" -> "App", caret at the end
    CHECK(ComboShouldComplete(2, 3, 5, 3));      // "Ap|ple|" selected suffix replaced by a character
    CHECK_FALSE(ComboShouldComplete(2, 3, 5, 2)); // the suffix deleted
    CHECK_FALSE(ComboShouldComplete(1, 0, 3, 4)); // typed inside the text
}

TEST_CASE("ComboBox: the chosen row's flash, off for OutDelay after InDelay, the list gone after a second InDelay") {
    using namespace Glassier::Components;
    ComboListFlash flash;
    flash.Start(10.0, true);
    CHECK(flash.RowSelected(10.05));
    CHECK_FALSE(flash.RowSelected(10.07));
    CHECK(flash.RowSelected(10.102));
    CHECK_FALSE(flash.Dismissed(10.16));
    CHECK(flash.Dismissed(10.1681));
    CHECK(flash.NextStep(10.0).value() == doctest::Approx(0.067));
    CHECK(flash.NextStep(10.08).value() == doctest::Approx(0.021));
    CHECK_FALSE(flash.NextStep(10.2).has_value());
    ComboListFlash none;
    none.Start(3.0, false);
    CHECK(none.Dismissed(3.0));
}
