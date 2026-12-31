#include <Glassier/Components/ColorPanelOwners.h>

#include <doctest/doctest.h>

#include <string>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("ColorPanelOwners: a well that takes the panel alone makes the others resign, and one that joins them does not") {
    ColorPanelOwners owners;
    std::string log;
    const auto owner = [&log](char name, bool opacity = true) {
        return ColorPanelOwner{[&log, name](Color c) { log += name, log += c.a == 1.0f ? '1' : '.'; }, [&log, name] { log += name, log += '-'; }, opacity};
    };
    const std::uint64_t a = owners.Add(owner('a'), true);
    owners.Add(owner('b'), false);
    owners.Tell({0.0f, 0.0f, 0.0f, 0.5f});
    CHECK(log == "a.b.");
    CHECK(owners.Opacity());

    // One of them takes no opacity: the panel hides it, and its colour is opaque.
    log.clear();
    const std::uint64_t c = owners.Add(owner('c', false), false);
    CHECK_FALSE(owners.Opacity());
    owners.Tell({0.0f, 0.0f, 0.0f, 0.5f});
    CHECK(log == "a.b.c1");

    // A second click on it: it goes untold, and the others stay.
    log.clear();
    owners.Remove(c);
    CHECK(owners.Opacity());
    owners.Add(owner('d'), true);
    CHECK(log == "a-b-");
    CHECK_FALSE(owners.Has(a));

    log.clear();
    owners.ResignAll();
    CHECK(log == "d-");
    CHECK(owners.Opacity());
}

TEST_CASE("ColorPanelOwners: an owner may ask for the panel again as it resigns") {
    ColorPanelOwners owners;
    bool again = false;
    owners.Add({{}, [&] { again = owners.Add({}, false) != 0; }}, true);
    owners.Add({}, true);
    CHECK(again);
}
