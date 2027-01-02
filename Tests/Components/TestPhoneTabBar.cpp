#include "Components/Phone/PhoneTabBar.h"

#include <doctest/doctest.h>

#include <vector>

using namespace Glassier;
using namespace Glassier::Components;
using Runtime::ScrollMotion;

namespace {
Runtime::ScrollGeometry At(double offset, double content = 2000.0) { return {{0.0, offset}, {393.0, content}, {393.0, 700.0}, {}}; }
double End(const Rect& r) { return r.x + r.width; }
} // namespace

TEST_CASE("TabBar: up to three tabs leave the bar as wide as they ask, in the middle") {
    const TabBarPlaces places = TabBarLayout(std::vector<double>{20.0, 30.0, 25.0}, 393.0, false);
    CHECK(places.platter.width == doctest::Approx(3.0 * 54.0 + 2.0 * 32.0 + 48.0));
    CHECK(places.platter.x + places.platter.width * 0.5 == doctest::Approx(393.0 * 0.5));
    CHECK(places.tabs[0].x == doctest::Approx(places.platter.x + 4.0));
    CHECK(End(places.tabs[2]) == doctest::Approx(End(places.platter) - 4.0));
}

TEST_CASE("TabBar: four and more fill it, each pill 4 from the bar's edge") {
    for (const std::vector<double>& natural : {std::vector<double>{20.0, 30.0, 40.0, 25.0}, std::vector<double>{30.0, 60.0, 40.0, 25.0, 48.0}, std::vector<double>{120.0, 90.0, 130.0, 110.0, 95.0}}) {
        const TabBarPlaces places = TabBarLayout(natural, 393.0, false);
        CHECK(places.platter.width == doctest::Approx(351.0));
        CHECK(places.tabs.front().x == doctest::Approx(25.0));
        CHECK(End(places.tabs.back()) == doctest::Approx(368.0));
        for (std::size_t i = 1; i < places.tabs.size(); ++i) CHECK(places.tabs[i].x > places.tabs[i - 1].x);
    }
}

TEST_CASE("TabBar: a finger takes the pill along, and the tab it is over is chosen as it lifts") {
    const TabBarPlaces places = TabBarLayout(std::vector<double>{20.0, 30.0, 40.0, 25.0}, 393.0, false);
    const auto middle = [&](int i) { return places.tabs[static_cast<std::size_t>(i)].x + places.tabs[static_cast<std::size_t>(i)].width * 0.5; };
    TabBarModel model;
    model.Down({middle(2), 30.0}, places, 0);
    CHECK(model.Up() == 2);
    model.Down({middle(0), 30.0}, places, 0);
    CHECK(model.Center() == doctest::Approx(middle(0)));
    model.Move({middle(1) + 5.0, 30.0});
    CHECK(model.Center() == doctest::Approx(middle(1) + 5.0));
    model.Move({1000.0, 30.0});
    CHECK(model.Center() == doctest::Approx(middle(3)));
    CHECK(model.Up() == 3);
    model.Down({middle(1), 30.0}, places, 0);
    model.Cancel();
    CHECK(model.Up() == -1);
}

TEST_CASE("TabBar: 64 points down make it small, fewer do not, and a way back opens it") {
    TabBarScrollAway away;
    CHECK_FALSE(away.Tell(At(0.0), ScrollMotion::Idle));
    CHECK_FALSE(away.Tell(At(40.0), ScrollMotion::Interacting));
    CHECK(away.Progress() == doctest::Approx(40.0 / 64.0));
    CHECK(away.Tell(At(40.0), ScrollMotion::Idle) == false);
    CHECK(away.Progress() == 0.0);
    CHECK(away.Tell(At(110.0), ScrollMotion::Interacting) == true);
    CHECK_FALSE(away.Tell(At(300.0), ScrollMotion::Decelerating));
    CHECK_FALSE(away.Tell(At(280.0), ScrollMotion::Interacting));
    CHECK(away.Tell(At(280.0), ScrollMotion::Idle) == false);
}

TEST_CASE("TabBar: an end of the content opens it, and a short page never makes it small") {
    TabBarScrollAway away;
    away.Tell(At(0.0), ScrollMotion::Idle);
    CHECK(away.Tell(At(100.0), ScrollMotion::Interacting) == true);
    CHECK(away.Tell(At(1300.0), ScrollMotion::Decelerating) == false);
    TabBarScrollAway shortPage;
    shortPage.Tell(At(0.0, 790.0), ScrollMotion::Idle);
    CHECK_FALSE(shortPage.Tell(At(80.0, 790.0), ScrollMotion::Interacting));
    CHECK(shortPage.Progress() == 0.0);
}
