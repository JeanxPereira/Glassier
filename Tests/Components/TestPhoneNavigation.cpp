#include "Components/Phone/PhoneNavigation.h"

#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Runtime/View.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Runtime;

namespace {
// A finger that goes `points` in `lasts`, a sample each 8 ms and a little sooner or later.
bool Goes(double points, double lasts, double width = 393.0) {
    BackSwipe swipe;
    swipe.Begin(1.0);
    double at = 0.0;
    for (int i = 1; at < lasts; ++i) {
        const double next = std::min(i * 0.008 + (i % 3) * 0.0015, lasts);
        swipe.Move(points * (next - at) / lasts, width, 1.0 + next);
        at = next;
    }
    return swipe.Completes(width);
}

// How often the window is told of a page's title or items.
int ToldWindow(InterfaceIdiom idiom) {
    Graph graph{Element(NavigationStack{.root = VStack({}, std::vector<Element>{}).NavigationTitle("Library").WindowToolbar({})}).Environment<InterfaceIdiomKey>(idiom)};
    graph.Update();
    graph.Layout({393.0, 500.0});
    const auto drawn = graph.Draw();
    return static_cast<int>(std::ranges::count_if(drawn, [](const DrawItem& item) { return item.kind == "NavigationTitle" || item.kind == "WindowToolbarItems"; }));
}
} // namespace

TEST_CASE("Navigation bar: a scroll let go with the large title in part rests with it whole or away") {
    CHECK(LargeTitleRest(-30.0) == -30.0);
    CHECK(LargeTitleRest(10.0) == 0.0);
    CHECK(LargeTitleRest(25.9) == 0.0);
    CHECK(LargeTitleRest(26.1) == PhoneLargeTitle);
    CHECK(LargeTitleRest(300.0) == 300.0);
}

TEST_CASE("Navigation bar: a pull makes the large title grow by a tenth at most, and never wider than its room") {
    CHECK(LargeTitleScale(-20.0, 3.0, 800.0, 100.0, 361.0) == 1.0);
    CHECK(LargeTitleScale(80.0, 3.0, 800.0, 100.0, 361.0) == doctest::Approx(1.0 + 80.0 / 1584.0));
    CHECK(LargeTitleScale(900.0, 3.0, 800.0, 100.0, 361.0) == doctest::Approx(1.1));
    CHECK(LargeTitleScale(900.0, 3.0, 800.0, 350.0, 361.0) == doctest::Approx(361.0 / 350.0));
}

TEST_CASE("Navigation: a finger that goes far or fast goes back, and a short slow one does not") {
    CHECK(Goes(300.0, 1.0));
    CHECK(Goes(80.0, 0.08));
    CHECK_FALSE(Goes(60.0, 1.0));
    CHECK_FALSE(Goes(20.0, 0.5));
}

TEST_CASE("Navigation: an iPhone's pages say their titles to their own bar, not to the window") {
    CHECK(ToldWindow(InterfaceIdiom::Phone) == 0);
    CHECK(ToldWindow(InterfaceIdiom::Mac) == 2);
}
