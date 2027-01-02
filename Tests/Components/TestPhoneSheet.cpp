#include "Components/Phone/PhoneSheet.h"
#include "Components/Phone/PhoneStage.h"

#include <Glassier/Components/PhoneScreen.h>
#include <Glassier/Components/Presentation.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {
const SheetScreen kScreen{{402.0, 874.0}, {62.0, 0.0, 34.0, 0.0}, 62.0};
const std::vector<SheetStop> kBoth = SheetStops({PresentationDetent::Medium(), PresentationDetent::Large()}, kScreen);

// A page that presents, and how often it was told that what it presented is gone.
struct Page {
    State<bool> sheet = false, over = false;
    bool disabled = false;
    std::shared_ptr<int> gone = std::make_shared<int>(0);
    Element body() {
        auto inner = Shape(ShapeKind::Rectangle, Color{}).Sheet(over, Shape(ShapeKind::Rectangle, Color{}));
        return Shape(ShapeKind::Rectangle, Color{})
            .Sheet(sheet, std::move(inner).PresentationDetents({PresentationDetent::Medium(), PresentationDetent::Large()}).InteractiveDismissDisabled(disabled), [gone = gone] { ++*gone; });
    }
};
struct Phone {
    Graph graph;
    explicit Phone(Element page) : graph(Element(PhoneScreen{std::move(page), kScreen.safeArea, kScreen.cornerRadius})) { Settle(); }
    void Settle() {
        for (int i = 0; i < 8; ++i) graph.Update(), graph.Layout({402.0, 874.0});
        for (int i = 0; i < 60; ++i) graph.Advance(0.05), graph.Update();
        graph.Layout({402.0, 874.0});
    }
    // The sheets on the screen, the one on top last.
    std::vector<DrawItem> Sheets() {
        std::vector<DrawItem> out;
        for (const DrawItem& item : graph.Draw())
            if (item.input && item.input->PansDown() && !item.leaving) out.push_back(item);
        return out;
    }
    // A finger down the top sheet by `points` in a second.
    void Drag(double points) {
        const auto sheets = Sheets();
        REQUIRE_FALSE(sheets.empty());
        const std::shared_ptr<InputHandler> input = sheets.back().input;
        ScrollEvent event;
        event.phase = ScrollPhase::Began, event.points = points / 20.0;
        REQUIRE(input->OnPan(event, 1.0));
        event.phase = ScrollPhase::Changed;
        for (int i = 1; i < 20; ++i) input->OnPan(event, 1.0 + i * 0.05);
        event.phase = ScrollPhase::Ended, event.points = 0.0;
        input->OnPan(event, 2.0);
        Settle();
    }
};
} // namespace

TEST_CASE("Phone sheet: its heights are those of its detents, the tallest first and each once") {
    REQUIRE(kBoth.size() == 2);
    CHECK(kBoth[0].height == doctest::Approx(874.0 - 62.0));
    CHECK(kBoth[1].height == doctest::Approx(778.0 * 0.56 + 34.0));
    // One no higher than a capsule is over the home indicator; one higher than the screen is the large one.
    CHECK(SheetStops({PresentationDetent::Height(80.0)}, kScreen).front().height == 80.0);
    CHECK(SheetStops({PresentationDetent::Height(2000.0), PresentationDetent::Large()}, kScreen).size() == 1);
}

TEST_CASE("Phone sheet: let go it rests at the nearest height to where its speed takes it") {
    const double tall = kBoth[0].height, half = kBoth[1].height;
    CHECK(ReleaseSheet(half + 40.0, 0.0, kBoth, true).stop == 1);
    CHECK(ReleaseSheet(tall - 40.0, 0.0, kBoth, true).stop == 0);
    CHECK(ReleaseSheet(half * 0.4, 0.0, kBoth, true).stop == 2);
    CHECK(ReleaseSheet(half * 0.4, 0.0, kBoth, false).stop == 1);
    // A throw goes on to the next one even from near, and on the spring of a throw.
    CHECK(ReleaseSheet(half + 10.0, -1100.0, kBoth, true).stop == 0);
    CHECK(ReleaseSheet(half + 10.0, -1100.0, kBoth, true).fast);
    CHECK(ReleaseSheet(half - 10.0, 1100.0, kBoth, true).stop == 2);
    CHECK_FALSE(ReleaseSheet(half + 10.0, -900.0, kBoth, true).fast);
}

TEST_CASE("Phone sheet: a pull past the tallest is held back, and under the shortest where it cannot go away") {
    const double half = kBoth[1].height;
    CHECK(SheetPulled(half - 100.0, kBoth, true, kScreen) == doctest::Approx(half - 100.0));
    const double held = SheetPulled(half - 100.0, kBoth, false, kScreen);
    CHECK(held < half);
    CHECK(held > half - 55.0);
    CHECK(SheetPulled(kBoth[0].height + 50.0, kBoth, true, kScreen) == doctest::Approx(kBoth[0].height));
}

TEST_CASE("Phone sheet: one of half the screen has eight points around it, the large one none") {
    const auto sides = [](double height, const std::vector<SheetStop>& stops) {
        const SheetPlace p = PlaceSheetAt(height, stops, stops.size(), std::nullopt, 0.0, kScreen);
        const double across = p.frame.width * (1.0 - p.scale) * 0.5, foot = kScreen.size.height - (p.frame.y + p.down + p.frame.height * (1.0 + p.scale) * 0.5);
        return std::vector{across, foot};
    };
    CHECK(sides(kBoth[1].height, kBoth)[0] == doctest::Approx(8.0));
    CHECK(sides(kBoth[1].height, kBoth)[1] == doctest::Approx(8.0));
    CHECK(sides(kBoth[0].height, kBoth)[0] == doctest::Approx(0.0));
    CHECK(sides(kBoth[0].height, kBoth)[1] == doctest::Approx(0.0));
    const auto low = SheetStops({PresentationDetent::Height(80.0)}, kScreen);
    CHECK(sides(80.0, low)[0] == doctest::Approx(28.0));
    CHECK(sides(80.0, low)[1] == doctest::Approx(28.0));
}

TEST_CASE("Phone sheet: what is behind it is not dimmed up to the height that leaves it live") {
    CHECK(PlaceSheetAt(kBoth[1].height, kBoth, 2, std::nullopt, 0.0, kScreen).dimming == 1.0);
    CHECK(PlaceSheetAt(kBoth[1].height, kBoth, 1, std::nullopt, 0.0, kScreen).dimming == 0.0);
    CHECK(PlaceSheetAt(kBoth[0].height, kBoth, 1, std::nullopt, 0.0, kScreen).dimming == 1.0);
    CHECK(PlaceSheetAt(kBoth[0].height, kBoth, 0, std::nullopt, 0.0, kScreen).dimming == 0.0);
}

TEST_CASE("Phone: a menu is over what it is presented from and inside the screen") {
    const EdgeInsets margins{62.0, 16.0, 34.0, 16.0};
    const Size screen{402.0, 874.0};
    const Rect middle = PlaceActionMenu({240.0, 200.0}, {150.0, 300.0, 100.0, 40.0}, screen, margins);
    CHECK(middle.x == doctest::Approx(80.0));
    CHECK(middle.y == doctest::Approx(300.0));
    CHECK(PlaceActionMenu({240.0, 200.0}, {0.0, 300.0, 40.0, 40.0}, screen, margins).x == doctest::Approx(16.0));
    CHECK(PlaceActionMenu({240.0, 200.0}, {150.0, 780.0, 100.0, 40.0}, screen, margins).y == doctest::Approx(620.0));
}

TEST_CASE("Phone screen: a sheet comes at its lowest height, and a finger takes it up, down and away") {
    Page page;
    page.sheet = true;
    Phone phone{Element(page)};
    REQUIRE(phone.Sheets().size() == 1);
    CHECK(phone.Sheets().front().frame.height == doctest::Approx(kBoth[1].height));
    phone.Drag(-250.0);
    CHECK(phone.Sheets().front().frame.height == doctest::Approx(kBoth[0].height));
    phone.Drag(250.0);
    CHECK(phone.Sheets().front().frame.height == doctest::Approx(kBoth[1].height));
    phone.Drag(350.0);
    CHECK(phone.Sheets().empty());
    CHECK(*page.gone == 1);
}

TEST_CASE("Phone screen: a sheet that may not be taken away comes back") {
    Page page;
    page.sheet = true, page.disabled = true;
    Phone phone{Element(page)};
    phone.Drag(600.0);
    REQUIRE(phone.Sheets().size() == 1);
    CHECK(phone.Sheets().front().frame.height == doctest::Approx(kBoth[1].height));
}

TEST_CASE("Phone screen: a sheet of a sheet's is over it, and only it goes") {
    Page page;
    page.sheet = true, page.over = true;
    Phone phone{Element(page)};
    REQUIRE(phone.Sheets().size() == 2);
    phone.Drag(700.0);
    CHECK(phone.Sheets().size() == 1);
    CHECK(*page.gone == 0);
}
