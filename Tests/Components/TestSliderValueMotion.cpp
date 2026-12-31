#include <Glassier/Components/Slider.h>

#include <doctest/doctest.h>

using namespace Glassier::Components;

TEST_CASE("SliderValueMotion: a press's value moves on the spring, a drag's at once") {
    SliderValueMotion motion;
    CHECK(motion.Step(0.2, 0.0) == 0.2);
    motion.Press(0.8);
    CHECK(motion.Step(0.8, 0.0) == 0.2);
    const double mid = motion.Step(0.8, 0.1);
    CHECK(mid > 0.2);
    CHECK(mid < 0.8);
    CHECK(motion.NeedsFrame());
    motion.Drag();
    CHECK(motion.Step(0.6, 0.12) == 0.6);
    CHECK_FALSE(motion.NeedsFrame());
    CHECK(motion.Step(0.5, 0.13) == 0.5);
}
