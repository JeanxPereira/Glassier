#include <Glassier/Components/SplitView.h>

#include <doctest/doctest.h>

using namespace Glassier::Components;
using Glassier::Rect;

TEST_CASE("Split view: the plain column takes a window's resize, then the list, then the sidebar") {
    SplitColumn detail = SplitItem(SplitBehavior::Plain);
    detail.minimum = 300.0;
    SplitViewModel split({NavigationColumn(SplitBehavior::Sidebar, std::nullopt, 200.0, 300.0), NavigationColumn(SplitBehavior::ContentList, std::nullopt, 260.0, std::nullopt), detail});
    split.SetWidth(1000.0);
    CHECK(split.Frame(0, 1.0).width == 200.0);
    CHECK(split.Frame(1, 1.0).width == 260.0);
    CHECK(split.Frame(2, 1.0).width == 539.0);
    split.SetWidth(720.0);   // the detail at 300, the list gives 40 and the line
    CHECK(split.Frame(1, 1.0).width == 219.0);
    CHECK(split.Frame(2, 1.0).width == 300.0);
    split.SetWidth(660.0);   // the list at 200, the sidebar gives 40 and the line
    CHECK(split.Frame(0, 1.0).width == 159.0);
    split.SetWidth(1000.0);   // and each goes back to what it prefers
    CHECK(split.Frame(0, 1.0).width == 200.0);
    CHECK(split.Frame(1, 1.0).width == 260.0);
}

TEST_CASE("Split view: columns of one priority share by what they prefer, up to their automatic maximum") {
    SplitColumn a = SplitItem(SplitBehavior::Plain), b = a;
    a.ideal = 100.0, b.ideal = 300.0;
    SplitViewModel split({a, b});
    split.SetWidth(801.0);   // the line between them has the point
    CHECK(split.Frame(0, 1.0).width == 200.0);
    CHECK(split.Frame(1, 1.0).width == 600.0);
    b.automaticMaximum = 400.0;
    SplitViewModel capped({a, b});
    capped.SetWidth(801.0);
    CHECK(capped.Frame(1, 1.0).width == 400.0);
    CHECK(capped.Frame(0, 1.0).width == 400.0);
}

TEST_CASE("Split view: a divider is held at the columns' bounds, and past the middle of the least width the sidebar collapses") {
    SplitViewModel split({NavigationColumn(SplitBehavior::Sidebar, 180.0, 220.0, 300.0), SplitItem(SplitBehavior::Plain)});
    split.SetWidth(900.0);
    REQUIRE(split.DividerAt(221.0) == 0);
    CHECK_FALSE(split.DividerAt(224.0).has_value());
    split.BeginDrag(0, 221.0);
    split.DragTo(251.0);
    CHECK(split.Frame(0, 1.0).width == 250.0);
    split.DragTo(700.0);
    CHECK(split.Frame(0, 1.0).width == 300.0);
    split.DragTo(100.0);   // 99, over the middle of 180
    CHECK(split.Frame(0, 1.0).width == 180.0);
    CHECK_FALSE(split.Collapsed(0));
    split.DragTo(80.0);
    CHECK(split.Collapsed(0));
    split.DragTo(201.0);
    CHECK_FALSE(split.Collapsed(0));
    split.EndDrag();
    split.Advance(1.0);
    CHECK(split.Frame(0, 1.0).width == 200.0);
    split.SetWidth(1000.0);   // a drag is what the column prefers
    CHECK(split.Frame(0, 1.0).width == 200.0);
}

TEST_CASE("Split view: a collapse slides the content at its width, and mirrors from right to left") {
    SplitViewModel split({NavigationColumn(SplitBehavior::Sidebar, 200.0), SplitItem(SplitBehavior::Plain)});
    split.SetWidth(800.0);
    split.ToggleSidebar();
    split.Advance(0.125);
    CHECK(split.Moving());
    const Rect column = split.Frame(0, 1.0), content = split.ContentFrame(0, 1.0);
    CHECK(column.width == doctest::Approx(100.0));
    CHECK(content.width == 200.0);
    CHECK(content.x == doctest::Approx(-100.0));
    CHECK(split.Frame(1, 1.0).x == doctest::Approx(100.0));
    CHECK(split.Frame(1, 1.0).width == doctest::Approx(700.0));
    split.Advance(1.0);
    CHECK(split.Frame(1, 1.0).width == 800.0);
    split.ToggleSidebar();
    split.Advance(1.0);
    CHECK(split.Frame(0, 1.0, Glassier::Runtime::LayoutDirection::RightToLeft).x == 600.0);
}

TEST_CASE("Split view: a sidebar goes when the window is too narrow and comes back when it fits") {
    SplitColumn detail = SplitItem(SplitBehavior::Plain);
    detail.minimum = 400.0;
    SplitViewModel split({NavigationColumn(SplitBehavior::Sidebar), detail});
    split.SetWidth(700.0);
    split.SetWidth(500.0);
    split.Advance(1.0);
    CHECK(split.Collapsed(0));
    CHECK(split.Frame(1, 1.0).width == 500.0);
    split.SetWidth(560.0);
    split.Advance(1.0);
    CHECK_FALSE(split.Collapsed(0));
    CHECK(split.Frame(0, 1.0).width == 140.0);
}

TEST_CASE("Split view: a sidebar lies over a neighbour that adjusts its safe area, at any width, and its divider goes with it") {
    SplitViewModel split({NavigationColumn(SplitBehavior::Sidebar, 200.0), NavigationColumn(SplitBehavior::Plain)});
    split.SetWidth(800.0);
    CHECK(split.Overlaid(0));
    CHECK(split.Extent(1, 1.0).x == 0.0);
    CHECK(split.Extent(1, 1.0).width == 800.0);
    CHECK(split.SafeArea(1).leading == 200.0);
    CHECK(split.GlassDivider(0, 1.0)->x == 199.5);
    split.ToggleSidebar();
    split.Advance(0.125);
    CHECK(split.Extent(1, 1.0).width == 800.0);
    CHECK(split.SafeArea(1).leading == doctest::Approx(100.0));
    split.Advance(1.0);
    CHECK_FALSE(split.Overlaid(0));
    CHECK_FALSE(split.GlassDivider(0, 1.0).has_value());

    SplitViewModel beside({SplitItem(SplitBehavior::Sidebar), SplitItem(SplitBehavior::Plain)});
    beside.SetWidth(800.0);
    CHECK_FALSE(beside.Overlaid(0));
    CHECK(beside.Extent(1, 1.0).x == 144.0);
}

namespace {

SplitViewModel SidebarAndDetail() {
    SplitColumn detail = NavigationColumn(SplitBehavior::Plain);
    detail.minimum = 500.0;
    return SplitViewModel({NavigationColumn(SplitBehavior::Sidebar, 200.0), detail});
}

} // namespace

TEST_CASE("Split view: a window too narrow for the sidebar grows for it where the screen has room, the detail standing still") {
    SplitViewModel split = SidebarAndDetail();
    split.SetWidth(600.0);
    split.Advance(1.0);
    REQUIRE(split.Collapsed(0));
    CHECK(split.GrowthToShow(0, {-300.0, 1000.0}) == SplitGrowth{800.0, true});
    CHECK(split.GrowthToShow(0, {-100.0, 1000.0}) == SplitGrowth{800.0, false});
    CHECK_FALSE(split.GrowthToShow(0, {-100.0, 700.0}).has_value());
    CHECK(split.GrowthToShow(0, {-300.0, 1000.0}, Glassier::Runtime::LayoutDirection::RightToLeft) == SplitGrowth{800.0, false});

    REQUIRE(split.ToggleSidebar(SplitScreen{-300.0, 1000.0}) == SplitGrowth{800.0, true});
    CHECK(split.Frame(0, 1.0).width == 0.0);
    split.SetWidth(650.0);
    split.Advance(0.05);
    CHECK(split.Frame(0, 1.0).width == doctest::Approx(50.0));
    CHECK(split.Frame(1, 1.0).width == doctest::Approx(600.0));
    CHECK(split.Moving());
    split.SetWidth(800.0);
    CHECK_FALSE(split.Moving());
    CHECK(split.Frame(0, 1.0).width == 200.0);
    CHECK(split.Frame(1, 1.0).width == 600.0);
    // One with room for both opens as it is.
    split.ToggleSidebar();
    split.Advance(1.0);
    CHECK_FALSE(split.ToggleSidebar(SplitScreen{-300.0, 1000.0}).has_value());
}

TEST_CASE("Split view: a window that does not grow leaves the sidebar open all the same") {
    SplitViewModel split = SidebarAndDetail();
    split.SetWidth(600.0);
    split.Advance(1.0);
    REQUIRE(split.ToggleSidebar(SplitScreen{-300.0, 1000.0}).has_value());
    split.Advance(0.6);
    split.Advance(0.3);
    CHECK_FALSE(split.Moving());
    CHECK(split.Frame(0, 1.0).width == 200.0);
}

TEST_CASE("Split view: in full screen the sidebar comes out after half a second at the edge, and goes with the pointer or a key") {
    SplitViewModel split = SidebarAndDetail();
    split.SetWidth(1000.0);
    split.ToggleSidebar();
    split.Advance(1.0);
    split.PointAt(1.0);
    CHECK_FALSE(split.Moving());   // not in full screen
    split.SetFullScreen(true);
    split.PointAt(1.0);
    split.Advance(0.4);
    split.PointAt(20.0);   // left before its time
    split.Advance(0.4);
    CHECK(split.Collapsed(0));
    split.PointAt(4.0);
    split.Advance(0.3), split.PointAt(2.0), split.Advance(0.3);
    CHECK_FALSE(split.Collapsed(0));
    CHECK(split.Transient());
    split.Advance(1.0);
    split.PointAt(203.0);
    CHECK_FALSE(split.Collapsed(0));
    split.PointAt(204.0);
    CHECK(split.Collapsed(0));
    CHECK_FALSE(split.Transient());

    split.PointAt(1.0), split.Advance(0.5), split.Advance(1.0);
    split.Typed();
    CHECK(split.Collapsed(0));
    // One the user shows stays.
    split.Advance(1.0);
    split.ToggleSidebar();
    split.Advance(1.0);
    split.PointAt(600.0), split.Typed();
    CHECK_FALSE(split.Collapsed(0));
}

TEST_CASE("Split view: a point is the line's between a list and a detail, none beside a sidebar or an inspector") {
    SplitViewModel split({NavigationColumn(SplitBehavior::Sidebar, 200.0), NavigationColumn(SplitBehavior::ContentList, 250.0), NavigationColumn(SplitBehavior::Plain), NavigationColumn(SplitBehavior::Inspector)});
    split.SetWidth(1200.0);
    CHECK_FALSE(split.ThinDivider(0, 10.0));
    CHECK(split.ThinDivider(1, 10.0) == Rect{450.0, 0.0, 1.0, 10.0});
    CHECK_FALSE(split.ThinDivider(2, 10.0));
    CHECK_FALSE(split.GlassDivider(1, 10.0));
    CHECK(split.Frame(2, 1.0) == Rect{451.0, 0.0, 479.0, 1.0});
    CHECK(split.Frame(3, 1.0) == Rect{930.0, 0.0, 270.0, 1.0});
    CHECK(split.GlassDivider(2, 10.0)->x == 929.5);
    CHECK(split.DividerAt(450.5) == 1);
}

TEST_CASE("Split view: an inspector goes and comes back at the window's trailing edge, the detail with its room") {
    SplitColumn detail = NavigationColumn(SplitBehavior::Plain);
    detail.minimum = 300.0;
    SplitViewModel split({detail, NavigationColumn(SplitBehavior::Inspector)});
    split.SetWidth(700.0);
    CHECK_FALSE(split.Toggle(1));
    split.Advance(SplitCollapseDuration * 0.5);
    CHECK(split.ContentFrame(1, 1.0).width == 270.0);          // its content is not laid out narrower
    CHECK(split.ContentFrame(1, 1.0).x == split.Frame(1, 1.0).x);
    split.Advance(SplitCollapseDuration);
    CHECK(split.Frame(0, 1.0).width == 700.0);
    CHECK_FALSE(split.GlassDivider(0, 1.0));
    split.SetWidth(500.0);
    CHECK(split.Toggle(1, SplitScreen{-100.0, 1500.0}) == SplitGrowth{770.0, false});   // the window grows to its right
}
