#include "Window/WatchedChanges.h"

#include <doctest/doctest.h>

using Glassier::Platform::WatchedChanges;
using Glassier::Render::Bounds;

namespace {

bool Same(const std::optional<Bounds>& a, const Bounds& b) { return a && a->x == b.x && a->y == b.y && a->w == b.w && a->h == b.h; }

} // namespace

TEST_CASE("WatchedChanges: the first picture is answered whole, whatever is watched") {
    WatchedChanges changes;
    changes.Watch(Bounds{0, 0, 100, 10});
    CHECK_FALSE(changes.Take());
    changes.Add({0, 0, 100, 100});
    CHECK(Same(changes.Take(), {0, 0, 100, 100}));
    CHECK_FALSE(changes.Take());
}

TEST_CASE("WatchedChanges: a change is cut to the part, and what is past it is answered once the part reaches it") {
    WatchedChanges changes;
    changes.Add({0, 0, 100, 100});
    changes.Take();
    changes.Watch(Bounds{0, 0, 100, 10});
    changes.Add({20, 5, 30, 40});
    CHECK(Same(changes.Take(), {20, 5, 30, 5}));
    changes.Add({60, 50, 10, 10});
    CHECK_FALSE(changes.Take());
    // Narrower owes no answer; wider gives all that was past the part.
    changes.Watch(Bounds{0, 0, 50, 10});
    CHECK_FALSE(changes.Take());
    changes.Watch(std::nullopt);
    CHECK(Same(changes.Take(), {20, 5, 50, 55}));
    CHECK_FALSE(changes.Take());
}

TEST_CASE("WatchedChanges: two changes on either side of the part are none of it") {
    WatchedChanges changes;
    changes.Add({0, 0, 100, 100});
    changes.Take();
    changes.Watch(Bounds{0, 40, 100, 10});
    changes.Add({0, 0, 10, 10}), changes.Add({0, 90, 10, 10});
    CHECK_FALSE(changes.Take());
}

TEST_CASE("WatchedChanges: a part that reaches only some of what is owed leaves the rest owed") {
    WatchedChanges changes;
    changes.Add({0, 0, 100, 100});
    changes.Take();
    changes.Watch(Bounds{0, 0, 100, 10});
    changes.Add({0, 0, 100, 100});
    CHECK(Same(changes.Take(), {0, 0, 100, 10}));
    changes.Watch(Bounds{0, 0, 100, 20});
    CHECK(Same(changes.Take(), {0, 0, 100, 20}));
    changes.Watch(Bounds{0, 50, 10, 10});
    CHECK(Same(changes.Take(), {0, 50, 10, 10}));
}

TEST_CASE("watched changes: all of them at once, past the part too, and nothing is owed after") {
    WatchedChanges changes;
    changes.Watch(Bounds{0, 90, 100, 10});
    changes.Add({0, 0, 100, 100});
    CHECK_FALSE(changes.TakeAll().has_value());   // the first answer is Take's
    REQUIRE(changes.Take().has_value());
    changes.Add({10, 10, 20, 20});
    CHECK_FALSE(changes.Take().has_value());
    const std::optional<Bounds> all = changes.TakeAll();
    REQUIRE(all.has_value());
    CHECK(WatchedChanges::Holds(*all, {10, 10, 20, 20}));
    CHECK_FALSE(changes.TakeAll().has_value());
    changes.Watch(std::nullopt);
    CHECK_FALSE(changes.Take().has_value());
}
