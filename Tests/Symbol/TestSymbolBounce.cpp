#include <Glassier/Components/SymbolBounce.h>

#include <doctest/doctest.h>

using namespace Glassier::Components;

TEST_CASE("SymbolBounce: the up bounce peaks at 1.25, dips to 0.909 and rests at 1 at 0.7 s") {
    CHECK(SymbolBounceScale(0.0) == 1.0);
    CHECK(SymbolBounceScale(0.2167 - 1e-9) == doctest::Approx(1.25).epsilon(0.001));
    CHECK(SymbolBounceScale(0.4334 - 1e-9) == doctest::Approx(0.909).epsilon(0.001));
    CHECK(SymbolBounceScale(0.1) > 1.0);
    CHECK(SymbolBounceScale(0.5) < 1.0);
    CHECK(SymbolBounceScale(0.7) == 1.0);
    SymbolBounce bounce;
    CHECK_FALSE(bounce.Animating(5.0));
    bounce.Start(5.0);
    CHECK(bounce.Animating(5.3));
    CHECK(bounce.Scale(5.3) < 1.25);
    CHECK_FALSE(bounce.Animating(5.71));
}
