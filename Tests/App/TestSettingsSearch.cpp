// System Settings' sidebar search: the list's state (SettingsSidebarListState._searchState) and the panes a query lists.
#include <GlassierApp/SettingsSurface.h>

#include <doctest/doctest.h>

using namespace Glassier::App;

TEST_CASE("SettingsSearch: the state follows presentation, text and matches") {
    CHECK(SettingsSearchStateOf(false, "", 2) == SettingsSearchState::Idle);
    CHECK(SettingsSearchStateOf(false, "bac", 1) == SettingsSearchState::Idle);
    CHECK(SettingsSearchStateOf(true, "", 2) == SettingsSearchState::Empty);
    CHECK(SettingsSearchStateOf(true, "bac", 1) == SettingsSearchState::Results);
    CHECK(SettingsSearchStateOf(true, "bacz", 0) == SettingsSearchState::NoResults);
}

TEST_CASE("SettingsSearch: a query lists the panes whose title holds it, case ignored") {
    CHECK(SettingsSearchMatches("") == std::vector<int>{0, 1});
    CHECK(SettingsSearchMatches("WALL") == std::vector<int>{1});
    CHECK(SettingsSearchMatches("a") == std::vector<int>{0, 1});
    CHECK(SettingsSearchMatches("zz").empty());
}

TEST_CASE("SettingsHistory: back and forward stop at the ends, and a visit after going back forgets what was ahead") {
    SettingsHistory history(0);
    CHECK_FALSE(history.CanGoBack());
    CHECK_FALSE(history.Back().has_value());
    history.Visit(0);
    CHECK_FALSE(history.CanGoBack());
    history.Visit(1), history.Visit(2);
    CHECK_FALSE(history.CanGoForward());
    CHECK(history.Back() == 1);
    CHECK(history.Back() == 0);
    CHECK_FALSE(history.Back().has_value());
    CHECK(history.Forward() == 1);
    history.Visit(3);
    CHECK_FALSE(history.Forward().has_value());
    CHECK(history.Back() == 1);
    CHECK(history.Back() == 0);
}
