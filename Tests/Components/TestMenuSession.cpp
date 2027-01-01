// An open menu's tracking (Components/MenuSession.h) against Notes\AppKit\MenuTracking.md: the press that opens it, the flash of a choice,
// submenus and the pointer's way to them, the keys, and a menu taller than the screen.
#include <Glassier/Components/MenuSession.h>

#include <doctest/doctest.h>

#include <memory>
#include <string>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::Key;
using Runtime::KeyPhase;
using Runtime::PointerPhase;

namespace {

constexpr Rect kScreen{0.0, 0.0, 1000.0, 800.0};

MenuItem Item(std::string title) {
    MenuItem item;
    item.title = std::move(title);
    return item;
}

// A menu at (100, 100): "One", "More" with a submenu of three, "Last". Rows start at 105, 129 and 153.
struct Rig {
    WideMeasure measure;
    std::shared_ptr<std::string> chosen = std::make_shared<std::string>();
    std::unique_ptr<MenuSession> session;
    explicit Rig(bool pressed = false) {
        MenuRequest request;
        request.items = {Item("One"), Item("More"), Item("Last")};
        for (const char* title : {"Sub A", "Sub B", "Sub C"}) {
            MenuItem item = Item(title);
            item.action = [chosen = chosen, title] { *chosen = title; };
            request.items[1].submenu.push_back(std::move(item));
        }
        request.items[0].action = [chosen = chosen] { *chosen = "One"; };
        request.at = {100.0, 100.0};
        request.pressed = pressed;
        session = std::make_unique<MenuSession>(std::move(request), measure, 2.0, kScreen, 0.0);
    }
    const Menu& At(std::size_t level) { return session->Levels()[level]->menu; }
};

} // namespace

TEST_CASE("MenuSession: the press that opens a menu chooses only after half a second or 10 points") {
    Rig quick(true);
    quick.session->OnPointer(PointerPhase::Up, {120.0, 110.0}, 0.1);
    CHECK_FALSE(quick.session->Next().has_value());
    CHECK_FALSE(quick.session->Ended());
    Rig held(true);
    held.session->OnPointer(PointerPhase::Move, {120.0, 110.0}, 0.1);
    CHECK(held.session->Next() == 0.5);
    held.session->OnPointer(PointerPhase::Up, {120.0, 110.0}, 0.6);
    held.session->Tick(0.8);
    CHECK(held.session->Ended());
    Rig dragged(true);
    dragged.session->OnPointer(PointerPhase::Move, {120.0, 160.0}, 0.05);
    dragged.session->OnPointer(PointerPhase::Move, {120.0, 110.0}, 0.1);
    dragged.session->OnPointer(PointerPhase::Up, {120.0, 110.0}, 0.15);
    CHECK(dragged.session->Next().has_value());
    Rig away(true);
    away.session->OnPointer(PointerPhase::Move, {120.0, 110.0}, 0.05);
    away.session->OnPointer(PointerPhase::Move, {600.0, 600.0}, 0.1);
    away.session->OnPointer(PointerPhase::Up, {600.0, 600.0}, 0.15);
    CHECK(away.session->Ended());
    CHECK_FALSE(static_cast<bool>(away.session->Action()));
}

TEST_CASE("MenuSession: a chosen item goes out for 34 ms, comes back for 67, and then the menu ends with its action") {
    Rig rig;
    rig.session->OnPointer(PointerPhase::Down, {120.0, 110.0}, 1.0);
    CHECK(rig.At(0).Highlighted() == 0);
    rig.session->OnPointer(PointerPhase::Up, {120.0, 110.0}, 1.0);
    CHECK_FALSE(rig.At(0).Highlighted().has_value());
    CHECK(*rig.session->Next() == doctest::Approx(1.034));
    rig.session->Tick(1.04);
    CHECK(rig.At(0).Highlighted() == 0);
    CHECK_FALSE(rig.session->Ended());
    CHECK(*rig.session->Next() == doctest::Approx(1.101));
    rig.session->Tick(1.11);
    REQUIRE(rig.session->Ended());
    rig.session->Action()();
    CHECK(*rig.chosen == "One");
}

TEST_CASE("MenuSession: a submenu opens after 0.2 s beside its item, its first row level with it") {
    Rig rig;
    rig.session->OnPointer(PointerPhase::Move, {120.0, 135.0}, 0.0);
    CHECK(rig.session->Levels().size() == 1);
    CHECK(*rig.session->Next() == doctest::Approx(0.2));
    rig.session->Tick(0.21);
    REQUIRE(rig.session->Levels().size() == 2);
    const Rect parent = rig.At(0).Frame(), child = rig.At(1).Frame();
    CHECK(child.x == parent.x + parent.width - 5.0);
    CHECK(child.y + 5.0 == rig.At(0).RowFrame(1).y);
    CHECK_FALSE(rig.At(1).Highlighted().has_value());
    // A click on the item does not choose it.
    rig.session->OnPointer(PointerPhase::Down, {120.0, 135.0}, 0.3);
    rig.session->OnPointer(PointerPhase::Up, {120.0, 135.0}, 0.3);
    CHECK(rig.session->Levels().size() == 2);
    CHECK_FALSE(rig.session->Ended());
    // Another item at rest closes it.
    rig.session->OnPointer(PointerPhase::Move, {120.0, 110.0}, 0.4);
    rig.session->OnPointer(PointerPhase::Move, {118.0, 110.0}, 0.5);
    CHECK(rig.session->Levels().size() == 1);
    CHECK(rig.At(0).Highlighted() == 0);
}

TEST_CASE("MenuSession: a submenu made when it opens is asked for then, and a header is no choice") {
    WideMeasure measure;
    int made = 0;
    MenuRequest request;
    request.items = {MenuItem::Header("Files"), Item("Folder")};
    request.items[1].opens = [&made] { return ++made, std::vector<MenuItem>{Item("Inside"), Item("Other")}; };
    request.at = {100.0, 100.0}, request.pressed = false;
    MenuSession session(std::move(request), measure, 2.0, kScreen, 0.0);
    const Rect header = session.Levels()[0]->menu.RowFrame(0), folder = session.Levels()[0]->menu.RowFrame(1);
    session.OnPointer(PointerPhase::Move, {120.0, header.y + 5.0}, 0.0);
    CHECK_FALSE(session.Levels()[0]->menu.Highlighted().has_value());
    CHECK(made == 0);
    session.OnPointer(PointerPhase::Move, {120.0, folder.y + 5.0}, 0.1);
    session.Tick(0.4);
    REQUIRE(session.Levels().size() == 2);
    CHECK(made == 1);
}

TEST_CASE("MenuSession: an item is told when the highlight comes to it, and that it goes before the choice is done") {
    WideMeasure measure;
    std::string told;
    MenuRequest request;
    for (const char* title : {"A", "B"}) {
        MenuItem item = Item(title);
        item.highlight = [&told, title](bool on) { told += (on ? "+" : "-") + std::string(title); };
        request.items.push_back(std::move(item));
    }
    request.at = {100.0, 100.0}, request.pressed = false;
    {
        MenuSession session(request, measure, 2.0, kScreen, 0.0);
        session.OnKey(Key::Down, KeyPhase::Down, 0.0);
        session.OnKey(Key::Down, KeyPhase::Down, 0.1);
        CHECK(told == "+A-A+B");
        session.OnKey(Key::Return, KeyPhase::Down, 0.2);
        session.Tick(0.21);
        CHECK(told == "+A-A+B");
        session.Tick(0.5);
        REQUIRE(session.Ended());
        CHECK(told == "+A-A+B-B");
    }
    told.clear();
    {
        MenuSession session(request, measure, 2.0, kScreen, 0.0);
        session.OnKey(Key::Down, KeyPhase::Down, 0.0);
    }
    CHECK(told == "+A-A");
}

TEST_CASE("MenuSession: a submenu goes to the left where the screen ends") {
    Rig rig;
    MenuRequest request;
    request.items = {Item("More")};
    request.items[0].submenu = {Item("Deep")};
    request.at = {990.0, 100.0};
    request.pressed = false;
    MenuSession session(std::move(request), rig.measure, 2.0, kScreen, 0.0);
    session.OnPointer(PointerPhase::Move, {980.0, 110.0}, 0.0);
    session.Tick(0.3);
    REQUIRE(session.Levels().size() == 2);
    const Rect parent = session.Levels()[0]->menu.Frame(), child = session.Levels()[1]->menu.Frame();
    CHECK(parent.x + parent.width == 1000.0);
    CHECK(child.x + child.width == parent.x + 5.0);
}

TEST_CASE("MenuSession: the pointer may cross the next item on its way to the submenu, and not when it rests there") {
    Rig rig;
    rig.session->OnPointer(PointerPhase::Move, {110.0, 140.0}, 0.0);
    rig.session->Tick(0.25);
    REQUIRE(rig.session->Levels().size() == 2);
    rig.session->OnPointer(PointerPhase::Move, {112.0, 145.0}, 0.3);
    rig.session->OnPointer(PointerPhase::Move, {130.0, 156.0}, 0.32);   // over "Last", toward the submenu
    CHECK(rig.session->Levels().size() == 2);
    CHECK(rig.At(0).Highlighted() == 1);
    const Rect child = rig.At(1).Frame();
    rig.session->OnPointer(PointerPhase::Move, {child.x + 20.0, 160.0}, 0.4);
    CHECK(rig.At(1).Highlighted() == 1);
    CHECK(rig.At(0).Highlighted() == 1);
    Rig rests;
    rests.session->OnPointer(PointerPhase::Move, {110.0, 140.0}, 0.0);
    rests.session->Tick(0.25);
    rests.session->OnPointer(PointerPhase::Move, {112.0, 145.0}, 0.3);
    rests.session->OnPointer(PointerPhase::Move, {130.0, 156.0}, 0.32);
    REQUIRE(rests.session->Next().has_value());
    rests.session->Tick(0.9);
    CHECK(rests.At(0).Highlighted() == 2);
    CHECK(rests.session->Levels().size() == 1);
}

TEST_CASE("MenuSession: right opens the submenu on its first item, left closes it, Return chooses") {
    Rig rig;
    rig.session->OnKey(Key::Down, KeyPhase::Down, 0.0);
    rig.session->OnKey(Key::Down, KeyPhase::Down, 0.0);
    CHECK(rig.At(0).Highlighted() == 1);
    rig.session->OnKey(Key::Right, KeyPhase::Down, 0.1);
    REQUIRE(rig.session->Levels().size() == 2);
    CHECK(rig.At(1).Highlighted() == 0);
    rig.session->OnKey(Key::Down, KeyPhase::Down, 0.1);
    CHECK(rig.At(1).Highlighted() == 1);
    CHECK(rig.session->Levels().size() == 2);
    rig.session->OnKey(Key::Left, KeyPhase::Down, 0.1);
    CHECK(rig.session->Levels().size() == 1);
    rig.session->OnKey(Key::Return, KeyPhase::Down, 0.2);
    REQUIRE(rig.session->Levels().size() == 2);
    rig.session->OnKey(Key::Return, KeyPhase::Down, 0.2);
    rig.session->Tick(0.5);
    REQUIRE(rig.session->Ended());
    rig.session->Action()();
    CHECK(*rig.chosen == "Sub A");
}

TEST_CASE("MenuSession: a menu taller than the screen is cut, scrolls by the wheel, the edge and the keys") {
    WideMeasure measure;
    MenuRequest request;
    for (int i = 0; i < 60; ++i) request.items.push_back(Item("Item"));
    request.at = {100.0, 100.0};
    request.pressed = false;
    MenuSession session(std::move(request), measure, 2.0, kScreen, 0.0);
    const Menu& menu = session.Levels()[0]->menu;
    CHECK(menu.Frame().y == 100.0);
    CHECK(menu.Frame().height == 697.0);   // to 3 points of the screen's end
    CHECK_FALSE(menu.HiddenAbove());
    CHECK(menu.HiddenBelow());
    // The wheel takes rows in from below: the window grows upward until it fills the screen.
    session.OnWheel({110.0, 400.0}, -3.0, 0.0);
    CHECK(menu.Frame().y == 28.0);
    session.OnWheel({110.0, 400.0}, -3.0, 0.0);
    CHECK(menu.Frame().y == 3.0);
    CHECK(menu.Frame().height == 794.0);
    CHECK(menu.HiddenAbove());
    // The arrow's line is no item's.
    CHECK_FALSE(menu.ItemAt({10.0, 10.0}).has_value());
    CHECK(menu.ItemAt({10.0, 30.0}).has_value());
    // At the edge it scrolls a line every 60 ms; past it, twice as fast after 0.75 s.
    const double before = menu.RowFrame(0).y;
    session.OnPointer(PointerPhase::Move, {110.0, 790.0}, 1.0);
    session.Tick(1.0);
    CHECK(menu.RowFrame(0).y == before - 24.0);
    session.Tick(1.13);
    CHECK(menu.RowFrame(0).y == before - 72.0);
    session.OnPointer(PointerPhase::Move, {110.0, 400.0}, 1.14);
    CHECK_FALSE(session.Next().has_value());
    session.OnKey(Key::End, KeyPhase::Down, 2.0);
    CHECK(menu.Highlighted() == 59);
    CHECK_FALSE(menu.HiddenBelow());
    CHECK(menu.RowFrame(59).y + 24.0 + 5.0 == doctest::Approx(797.0));
    session.OnKey(Key::Home, KeyPhase::Down, 2.0);
    CHECK(menu.Highlighted() == 0);
    CHECK_FALSE(menu.HiddenAbove());
}

TEST_CASE("MenuSession: an alternate takes the row of the item before it while its modifiers are held, with the highlight and the choice") {
    WideMeasure measure;
    const auto chosen = std::make_shared<std::string>();
    MenuRequest request;
    for (const char* title : {"Hide", "Hide Others", "Quit", "Force Quit"}) {
        MenuItem item = Item(title);
        item.action = [chosen, title] { *chosen = title; };
        item.alternate = item.modifiers.option = request.items.size() % 2 == 1;
        request.items.push_back(std::move(item));
    }
    request.at = {100.0, 100.0}, request.pressed = false;
    MenuSession session(std::move(request), measure, 2.0, kScreen, 0.0);
    const Menu& menu = session.Levels()[0]->menu;
    CHECK(menu.Frame().height == 5.0 + 2.0 * 24.0 + 5.0);
    session.OnPointer(PointerPhase::Move, {120.0, 140.0}, 1.0);
    CHECK(menu.Highlighted() == 2);
    session.Hold({false, false, true});
    CHECK(menu.Highlighted() == 3);
    CHECK(menu.RowFrame(3).y == menu.RowFrame(2).y);
    CHECK_FALSE(menu.Selectable(2));
    session.OnKey(Key::Down, KeyPhase::Down, 1.1);   // around the end, past what does not show
    CHECK(menu.Highlighted() == 1);
    session.Hold({true, false, false});              // Shift alone asks for none of them
    CHECK(menu.Highlighted() == 0);
    session.Hold({true, false, true});
    session.OnPointer(PointerPhase::Down, {120.0, 140.0}, 1.2);
    session.OnPointer(PointerPhase::Up, {120.0, 140.0}, 1.3);
    session.Hold({});                                // let go while the choice flashes
    session.Tick(2.0);
    REQUIRE(session.Ended());
    session.Action()();
    CHECK(*chosen == "Force Quit");
}

TEST_CASE("MenuSession: a menu the pointer's rest opened closes a moment after the pointer leaves it and what it rested on") {
    WideMeasure measure;
    MenuRequest request;
    request.items = {Item("One"), Item("Two")};
    request.at = {100.0, 100.0};
    request.pressed = false;
    request.hovered = Rect{100.0, 70.0, 30.0, 30.0};
    MenuSession session(std::move(request), measure, 2.0, kScreen, 0.0);
    session.OnPointer(PointerPhase::Move, {110.0, 80.0}, 0.1);
    CHECK_FALSE(session.Next().has_value());
    session.OnPointer(PointerPhase::Move, {600.0, 600.0}, 1.0);
    session.OnPointer(PointerPhase::Move, {110.0, 110.0}, 1.1);
    session.Tick(2.0);
    CHECK_FALSE(session.Ended());
    session.OnPointer(PointerPhase::Move, {600.0, 600.0}, 3.0);
    session.OnPointer(PointerPhase::Move, {610.0, 600.0}, 3.15);
    session.Tick(3.21);
    CHECK(session.Ended());
}

TEST_CASE("MenuSession: a screen reader opens a submenu, chooses in it and closes it, and the chosen item keeps the keys") {
    Rig rig;
    const auto tree = [&](double now) { return rig.session->Accessibility(7, now, [&](const std::function<void(MenuSession&)>& run) { run(*rig.session); }); };
    std::vector<Runtime::AccessibilityNode> menus = tree(0.0);
    REQUIRE(menus.size() == 1);
    REQUIRE(menus[0].children.size() == 3);
    CHECK(menus[0].focused);
    CHECK(menus[0].children[1].expanded == false);
    menus[0].children[1].press();
    menus = tree(0.1);
    REQUIRE(menus.size() == 2);
    CHECK(menus[0].children[1].expanded == true);
    CHECK(menus[1].label == "More");
    menus[0].children[1].expand(false);
    CHECK(tree(0.2).size() == 1);
    menus[0].children[1].expand(true);
    menus = tree(0.3);
    REQUIRE(menus.size() == 2);
    menus[1].children[1].focus();
    CHECK(tree(0.3)[1].children[1].focused);
    CHECK_FALSE(tree(0.3)[0].children[1].focused);
    menus[1].children[1].press();
    CHECK(tree(0.31)[1].children[1].focused);
    rig.session->Tick(0.35), rig.session->Tick(0.5);
    REQUIRE(rig.session->Ended());
    rig.session->Action()();
    CHECK(*rig.chosen == "Sub B");
}
