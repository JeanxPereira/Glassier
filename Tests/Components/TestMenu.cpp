// The menu (Components/Menu.h) against Notes\AppKit\ContextMenu.md: its sizes, its place over a pop-up button, the pointer, the keys; and
// the pop-up button (Components/PopUpButton.h) through the Runtime.
#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/PopUpButton.h>

#include <doctest/doctest.h>

#include <cmath>
#include <memory>
#include <string>
#include "../Support.h"

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::Key;
using Runtime::KeyPhase;
using Runtime::PointerPhase;

namespace {

MenuRequest Three(bool marked) {
    MenuRequest request;
    for (const char* title : {"One", "Second", "Three"}) {
        MenuItem item;
        item.title = title;
        request.items.push_back(item);
    }
    if (marked) request.items[1].checked = true;
    return request;
}

} // namespace

TEST_CASE("Menu: the chosen item's title over the button's, and the frame kept on the screen") {
    MenuRequest request = Three(true);
    request.positioned = 1, request.at = {100.0, 200.0};
    const Menu menu(request, WideMeasure{}, 2.0);
    const Rect frame = menu.Place({-500.0, -500.0, 2000.0, 2000.0});
    CHECK(frame.x + menu.TitleX() == 100.0);
    CHECK(frame.y + menu.Rows()[1].y + 12.0 == 200.0);
    CHECK(menu.Highlighted() == 1);
    const Rect held = menu.Place({90.0, 190.0, 2000.0, 60.0});
    CHECK(held.x == 90.0);
    CHECK(held.y == 190.0);
    const Rect right = menu.Place({0.0, 0.0, 150.0, 1000.0});
    CHECK(right.x + right.width == 150.0);
}

TEST_CASE("PopUpButton: a press asks for a menu with the choice over the title, and the choice comes back") {
    auto chosen = std::make_shared<int>(-1);
    HostingView view(PopUpButton({"One", "Second", "Three"}, 1, [chosen](int i) { *chosen = i; }), [](Size) { return Rect{50.0, 30.0, 400.0, 300.0}; });
    HostingEnvironment environment;
    environment.measure = std::make_shared<WideMeasure>();
    view.Layout({500.0, 400.0}, environment);
    REQUIRE(view.List().size() == 1);
    const Rect button = view.List()[0].frame;
    CHECK(button.width == 60.0 + 2 * 12.0 + 20.0 + 3.5);
    CHECK(button.height == 24.0);
    CHECK_FALSE(view.TakeMenu().has_value());
    view.OnPointer(PointerPhase::Down, {50.0 + button.x + 5.0, 30.0 + button.y + 5.0});
    std::optional<MenuRequest> request = view.TakeMenu();
    REQUIRE(request.has_value());
    CHECK(request->items.size() == 3);
    CHECK(request->items[1].checked);
    CHECK(request->positioned == 1);
    CHECK(request->at.x == 50.0 + button.x + 12.0);
    CHECK(request->at.y == 30.0 + button.y + 12.0);
    CHECK_FALSE(view.Input().Pressing());
    view.Layout({500.0, 400.0}, environment);
    CHECK(static_cast<const PopUpButtonDrawing*>(view.List()[0].payload.get())->interaction == InteractionState::Pressed);
    request->items[2].action();
    request->closed();
    CHECK(*chosen == 2);
    view.Layout({500.0, 400.0}, environment);
    CHECK(static_cast<const PopUpButtonDrawing*>(view.List()[0].payload.get())->interaction == InteractionState::Idle);
}

TEST_CASE("Context menu: the other button's press asks for the innermost view's menu, at the pointer, its items made then") {
    int made = 0;
    HostingView view(Runtime::Element(PopUpButton({"One", "Two"}, 0, [](int) {}))
                         .ContextMenu([&made] {
                             ++made;
                             MenuItem item;
                             item.title = "Inner";
                             return std::vector{item};
                         })
                         .Padding(20.0)
                         .ContentShape()
                         .ContextMenu(std::vector<MenuItem>(2)),
                     [](Size) { return Rect{50.0, 30.0, 400.0, 300.0}; });
    HostingEnvironment environment;
    environment.measure = std::make_shared<WideMeasure>();
    view.Layout({500.0, 400.0}, environment);
    CHECK(made == 0);
    const auto button = std::ranges::find(view.List(), std::string(PopUpButtonKind), [](const Runtime::DrawItem& item) { return std::string(item.kind); });
    REQUIRE(button != view.List().end());
    const Point in{50.0 + button->frame.x + 3.0, 30.0 + button->frame.y + 4.0};
    CHECK(view.OnSecondaryPress(in));
    std::optional<MenuRequest> request = view.TakeMenu();
    REQUIRE(request.has_value());
    CHECK(made == 1);
    REQUIRE(request->items.size() == 1);
    CHECK(request->items[0].title == "Inner");
    CHECK(request->at.x == in.x);
    CHECK(request->at.y == in.y);
    CHECK_FALSE(request->positioned.has_value());
    CHECK(view.OnSecondaryPress({in.x - 10.0, in.y}));
    request = view.TakeMenu();
    REQUIRE(request.has_value());
    CHECK(request->items.size() == 2);
    CHECK_FALSE(view.OnSecondaryPress({440.0, 320.0}));
}

TEST_CASE("Menu: the image column is the widest symbol's, and a section's other titles follow it only where symbols are the most") {
    // A symbol is as wide as its name is long, 12 high.
    class Symbols final : public LabelMeasure {
    public:
        Size Measure(const std::string& utf8, double, double, std::vector<std::string>&) const override { return {10.0 * static_cast<double>(utf8.size()), 16.0}; }
        std::optional<Size> MeasureSymbolAt(const std::string& name, double, double, const Symbol::GlyphScalars&) const override {
            return Size{static_cast<double>(name.size()), 12.0};
        }
    };
    const auto item = [](const char* title, const char* symbol) {
        MenuItem made;
        made.title = title, made.symbol = symbol;
        return made;
    };
    MenuRequest request;
    request.items = {item("Play", "play"), item("Mute", "speaker.slash"), item("Speed", ""), MenuItem::Separator(), item("Style", ""), item("About", ""), item("Settings", "gear")};
    const Menu menu(request, Symbols{}, 1.0);
    const double base = menu.TitleX(), column = 13.0 + 6.0;   // "speaker.slash" is the widest
    CHECK(menu.TitleX(0) == base + column);
    CHECK(menu.TitleX(1) == base + column);
    CHECK(menu.TitleX(2) == base + column);   // two of the section's three have a symbol
    CHECK(menu.TitleX(4) == base);            // one of this section's three
    CHECK(menu.TitleX(6) == base + column);
    // The widest row: "Settings" after the column.
    CHECK(menu.Extent().width == std::ceil(base + column + 80.0) + MenuOuterPadding(ControlSize::Regular));
    // The image's view: a point past the offset, the shared width, the symbol in the title's colour.
    bool found = false;
    for (const ControlOverlay& part : menu.Parts(Appearance::Light))
        if (part.symbol == "gear") {
            found = true;
            CHECK(part.frame.x == base + 1.0);
            CHECK(part.frame.width == 13.0);
        }
    CHECK(found);
    // No image, no column.
    const Menu plain(Three(false), Symbols{}, 1.0);
    CHECK(plain.TitleX(1) == plain.TitleX());
}

TEST_CASE("Menu: a palette's items stand side by side, each its own, and are one step up or down") {
    MenuRequest request = Three(false);
    MenuItem cell;
    cell.palette = true, cell.symbol = "rectangle.inset.filled";
    MenuItem other = cell;
    other.alternate = true, other.modifiers.option = true;
    request.items.insert(request.items.begin() + 1, {cell, other, cell, other, cell, other, cell, other});
    Menu menu(request, WideMeasure{}, 2.0);
    menu.Open({0.0, 0.0, 1000.0, 1000.0});
    const std::vector<Rect>& rows = menu.Rows();
    CHECK(rows[1].y == rows[7].y);
    CHECK(rows[3].x == rows[1].x + rows[1].width);
    CHECK(rows[2].x == rows[1].x);
    CHECK(rows[9].y == rows[1].y + 44.0);
    CHECK(menu.Extent().width == 198.0);
    CHECK(rows[7].x + rows[7].width == 193.0);
    const auto middle = [&](std::size_t i) { return Point{rows[i].x + rows[i].width * 0.5, rows[i].y + 22.0}; };
    CHECK(menu.ItemAt(middle(5)) == 5);
    menu.Hold({.option = true});
    CHECK(menu.ItemAt(middle(5)) == 6);
    menu.Hold({});
    menu.Step(true), menu.Step(true);
    CHECK(menu.Highlighted() == 1);
    CHECK(menu.StepAcross(true));
    CHECK(menu.Highlighted() == 3);
    menu.Step(true);
    CHECK(menu.Highlighted() == 9);
    CHECK_FALSE(menu.StepAcross(true));
    menu.Step(false);
    CHECK(menu.Highlighted() == 1);
}
