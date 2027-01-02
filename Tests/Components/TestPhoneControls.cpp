#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/Idiom.h>

#include <doctest/doctest.h>

#include <vector>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("PhoneSwitch: a tap turns it over, a drag turns it as it goes and keeps what it shows") {
    PhoneSwitchModel model;
    model.Down(50.0, true);
    CHECK_FALSE(model.Up());

    model.Down(50.0, true);
    model.Move(26.0);
    CHECK(model.Shown(true));
    model.Move(24.0);
    CHECK_FALSE(model.Shown(true));
    model.Move(48.0);   // 24 from where it turned
    CHECK_FALSE(model.Shown(true));
    CHECK_FALSE(model.Up());

    model.Down(50.0, true);
    model.Move(20.0), model.Move(50.0);
    CHECK(model.Up());

    model.Down(50.0, true);
    model.Move(0.0), model.Cancel();
    CHECK(model.Shown(true));
}

TEST_CASE("PhoneSwitch: the knob goes with the finger and is held at the ends") {
    PhoneSwitchModel model;
    model.Down(50.0, true);
    model.Move(40.0);
    CHECK(model.KnobCenter(false) == doctest::Approx(32.5));
    model.Move(-500.0);
    CHECK(model.KnobCenter(false) < 20.5);
    CHECK(model.KnobCenter(false) > 20.5 - 12.0);
    CHECK(model.KnobCenter(true) == 20.5);
}

TEST_CASE("PhoneSlider: only the thumb is taken, and it goes as far as the finger does") {
    const Size size{237.0, 34.0};
    CHECK(PhoneSliderModel::Hits({118.5, 17.0}, size, 0.5));
    CHECK(PhoneSliderModel::Hits({118.5 + 24.0, 17.0}, size, 0.5));
    CHECK_FALSE(PhoneSliderModel::Hits({118.5 + 25.0, 17.0}, size, 0.5));

    PhoneSliderModel model;
    model.Down(130.0, 0.5, 0.0);
    CHECK(model.Move(153.7, 237.0, 1.0) == doctest::Approx(0.6));
    CHECK(model.Move(1000.0, 237.0, 2.0) == 1.0);
    // What went past the end comes back before the value does.
    CHECK(model.Move(900.0, 237.0, 3.0) == 1.0);
}

TEST_CASE("PhoneSlider: let go slowly it stays, let go fast it goes on") {
    PhoneSliderModel slow;
    slow.Down(0.0, 0.2, 0.0);
    for (int i = 1; i <= 5; ++i) slow.Move(i, 200.0, i * 0.1);
    CHECK(slow.Up(200.0) == doctest::Approx(0.225));

    PhoneSliderModel fast;
    fast.Down(0.0, 0.2, 0.0);
    for (int i = 1; i <= 5; ++i) fast.Move(i * 10.0, 200.0, i * 0.01);
    CHECK(fast.Up(200.0) == doctest::Approx(0.45 + 1000.0 / 200.0 * 0.099));
}

TEST_CASE("PhoneStepper: a press is one step, a hold many and faster") {
    PhoneStepperModel model;
    model.Down(2);
    CHECK(model.Due(0.0) == 0);
    CHECK(model.Up() == 1);

    model.Down(1);
    model.Move(0);
    CHECK(model.Up() == 0);

    model.Down(1);
    std::vector<double> times;
    for (double now = 0.0; now < 5.0; now = *model.Next())
        if (model.Due(now) != 0) times.push_back(now);
    REQUIRE(times.size() > 25);
    CHECK(times[0] == doctest::Approx(0.5));
    CHECK(times[4] - times[3] == doctest::Approx(0.5));
    CHECK(times[5] - times[4] == doctest::Approx(0.1));
    CHECK(times[19] - times[18] == doctest::Approx(0.1));
    CHECK(times[20] - times[19] == doctest::Approx(0.05));
    CHECK(model.Up() == 0);
}

TEST_CASE("PhoneSegmented: the selection is dragged, another segment is picked where the finger leaves") {
    PhoneSegmentedModel model;
    model.Down(10.0, 3, 300.0, 0);
    CHECK(model.Lifted());
    model.Move(150.0, true);
    CHECK(model.Shown(0) == 1);
    model.Move(900.0, false);
    CHECK(model.Up() == 2);

    model.Down(250.0, 3, 300.0, 0);
    CHECK_FALSE(model.Lifted());
    CHECK(model.Shown(0) == 0);
    model.Move(150.0, true);
    CHECK(model.Up() == 1);

    model.Down(250.0, 3, 300.0, 0);
    model.Move(900.0, false);
    CHECK(model.Up() == -1);
}

TEST_CASE("TextStyleSize: a phone's text and a Mac's each follow the person's size") {
    CHECK(TextStyleSize(TextStyle::Body, InterfaceIdiom::Phone) == 17.0);
    CHECK(TextStyleSize(TextStyle::Body, InterfaceIdiom::Phone, DynamicTypeSize::Accessibility5) == 53.0);
    CHECK(TextStyleSize(TextStyle::Body, InterfaceIdiom::Mac) == 13.0);
    CHECK(TextStyleSize(TextStyle::Body, InterfaceIdiom::Mac, DynamicTypeSize::Accessibility5) == 42.0);
}
