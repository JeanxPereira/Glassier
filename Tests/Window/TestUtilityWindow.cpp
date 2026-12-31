#include <doctest/doctest.h>

#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/Title.h>

using namespace Glassier;
using namespace Glassier::Window;

TEST_CASE("UtilityWindow: the title is centred in the bar, held right of the buttons") {
    TitlebarToolbar utility;
    utility.utility = true;
    const TitleCell cell{11.0, 3.0, 14.0};
    const Rect centred = LayoutCenteredTitle({276.0, 400.0}, 40.0, cell, utility);
    CHECK(centred.x == 118.0);
    CHECK(centred.y == 5.0);
    CHECK(centred.width == 40.0);
    const Rect narrow = LayoutCenteredTitle({100.0, 400.0}, 40.0, cell, utility);
    CHECK(narrow.x == 59.0);
    CHECK(narrow.width == 34.0);   // cut at 100 - 7
}
