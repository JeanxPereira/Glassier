#include <Glassier/Components/ToolbarCustomization.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace Glassier::Components;

TEST_CASE("ToolbarCustomization: an item goes before the first whose middle is past the pointer, and after the last beyond it") {
    // The one at 1 is under the pointer, taken out.
    const std::vector<ToolbarSlot> slots{{0, 20.0}, {2, 60.0}, {3, 100.0}};
    CHECK(ToolbarSlotAt(slots, 0.0) == 0);
    CHECK(ToolbarSlotAt(slots, 21.0) == 2);
    CHECK(ToolbarSlotAt(slots, 60.0) == 2);
    CHECK(ToolbarSlotAt(slots, 99.0) == 3);
    CHECK(ToolbarSlotAt(slots, 500.0) == 4);
    CHECK(ToolbarSlotAt({}, 500.0) == 0);
}

TEST_CASE("ToolbarCustomization: an item moved takes the place told in the order it left") {
    const std::vector<std::string> shown{"a", "b", "c", "d"};
    CHECK(ToolbarMoved(shown, 1, 1) == shown);
    CHECK(ToolbarMoved(shown, 1, 2) == shown);
    CHECK(ToolbarMoved(shown, 0, 4) == std::vector<std::string>{"b", "c", "d", "a"});
    CHECK(ToolbarMoved(shown, 3, 1) == std::vector<std::string>{"a", "d", "b", "c"});
    CHECK(ToolbarMoved(shown, 9, 0) == shown);
}
