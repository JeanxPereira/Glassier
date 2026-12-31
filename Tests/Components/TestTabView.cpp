#include <Glassier/Components/TabView.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("TabView: the strip, the content and the box of a regular tab view") {
    const Rect bounds{0.0, 0.0, 400.0, 300.0};
    const Rect content = TabContentRect(bounds, ControlSize::Regular, true);
    CHECK(content.y == 33.0);
    CHECK(content.height == 300.0 - 33.0 - 13.0);
    const Rect box = TabBezelFrame(bounds, ControlSize::Regular, true);
    CHECK(box.x == 7.0);
    CHECK(box.y == 16.0);
    CHECK(box.width == 386.0);
    CHECK(box.height == 274.0);
    CHECK(TabStripHeight(ControlSize::Small) == 25.0);
    CHECK(TabStripHeight(ControlSize::Mini) == 19.0);
    // The header centred in the strip, edge-aligned: 24 tall in 33 at 2x lands on 4.5.
    const Rect header = TabHeaderFrame(bounds, content, {180.0, 24.0}, 2.0);
    CHECK(header.x == 110.0);
    CHECK(header.y == 4.5);
    CHECK(TabHeaderFrame(bounds, content, {500.0, 24.0}, 2.0).width == 378.0);
}

TEST_CASE("TabView: keyboard steps wrap, skip refused items, flip right to left, and select after the delay") {
    const auto enabled = [](int i) { return i != 1; };
    CHECK(TabStep(0, 1, 3, false, enabled) == 2);
    CHECK(TabStep(2, 1, 3, false, enabled) == 0);
    CHECK(TabStep(0, 1, 3, true) == 2);
    CHECK_FALSE(TabStep(0, 1, 1, false).has_value());
    TabKeyboard keyboard;
    TabKeyboardFocus(keyboard, 2, 10.0);
    CHECK_FALSE(TabKeyboardDue(keyboard, 0, 10.4).has_value());
    TabKeyboardFocus(keyboard, 1, 10.4);
    CHECK_FALSE(TabKeyboardDue(keyboard, 0, 10.6).has_value());
    CHECK(TabKeyboardDue(keyboard, 0, 10.9) == 1);
    CHECK_FALSE(TabKeyboardDue(keyboard, 0, 11.0).has_value());
}
