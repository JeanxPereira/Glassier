// The scroll indicator (Components/ScrollIndicator): the overlay scroller's knob in the track the content margins leave, and the
// fade it shows and hides with, headless.
#include <Glassier/Components/ScrollIndicator.h>

#include <doctest/doctest.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("scroll indicator: the track is what the margins leave less 3 at each end, the knob's length the share of the content in view") {
    // The card: 180 tall, the indicator's margins 52 above and 16 below (GlassStylePreviewView), 600 of content: the scroller is
    // 112 tall, its track 106 (trackEndInset 3 and knobEndInset 0 at each end under Liquid Glass).
    const ScrollIndicatorKnob top = ScrollIndicatorOf({180.0, 600.0, 0.0, 52.0, 16.0});
    REQUIRE(top.visible);
    CHECK(top.length == doctest::Approx(106.0 * 180.0 / 600.0));
    CHECK(top.y == 55.0);
    CHECK(top.width == 6.0);
    CHECK(top.rightInset == 3.0);
    const ScrollIndicatorKnob end = ScrollIndicatorOf({180.0, 600.0, 420.0, 52.0, 16.0});
    CHECK(end.y + end.length == doctest::Approx(180.0 - 16.0 - 3.0));
    const ScrollIndicatorKnob middle = ScrollIndicatorOf({180.0, 600.0, 210.0, 52.0, 16.0});
    CHECK(middle.y == doctest::Approx(55.0 + (106.0 - middle.length) / 2.0));
}

TEST_CASE("scroll indicator: a knob is never shorter than 26 points") {
    const ScrollIndicatorKnob tall = ScrollIndicatorOf({180.0, 60000.0, 0.0, 52.0, 16.0});
    CHECK(tall.length == 26.0);
    const ScrollIndicatorKnob end = ScrollIndicatorOf({180.0, 60000.0, 59820.0, 52.0, 16.0});
    CHECK(end.y + end.length == doctest::Approx(161.0));
}

TEST_CASE("scroll indicator: nothing to scroll shows no knob, and an offset past the ends is held to them") {
    CHECK(!ScrollIndicatorOf({180.0, 180.0, 0.0, 52.0, 16.0}).visible);
    CHECK(!ScrollIndicatorOf({180.0, 100.0, 0.0, 52.0, 16.0}).visible);
    const ScrollIndicatorKnob past = ScrollIndicatorOf({180.0, 600.0, 9999.0, 52.0, 16.0});
    CHECK(past.y + past.length == doctest::Approx(161.0));
    CHECK(ScrollIndicatorOf({180.0, 600.0, -50.0, 52.0, 16.0}).y == 55.0);
}

TEST_CASE("scroll indicator fade: shown at once by a scroll, held 0.5 s, then gone over 0.25 s") {
    ScrollIndicatorFade fade;
    CHECK(fade.Alpha(0.0) == 1.0); // before any scroll the knob is shown (seam ScrollIndicatorFlash)
    fade.Scrolled(10.0);
    CHECK(fade.Alpha(10.0) == 1.0);
    CHECK(fade.Alpha(10.4) == 1.0);
    CHECK(fade.Alpha(10.5) == 1.0);
    CHECK(fade.Alpha(10.625) == doctest::Approx(0.5));
    CHECK(fade.Alpha(10.75) == 0.0);
    CHECK(fade.Alpha(20.0) == 0.0);
    // Another scroll while it fades brings it back at once and restarts the wait.
    fade.Scrolled(10.6);
    CHECK(fade.Alpha(10.6) == 1.0);
    CHECK(fade.Alpha(11.0) == 1.0);
    CHECK(fade.Animating(10.7));
    CHECK_FALSE(fade.Animating(20.0));
}

TEST_CASE("scroll indicator fade: held while the fingers are down, and 0.5 s after they lift") {
    ScrollIndicatorFade fade;
    fade.Scrolled(0.0);
    fade.SetGesture(true, 0.0);
    CHECK(fade.Alpha(5.0) == 1.0);
    fade.SetGesture(false, 5.0);
    CHECK(fade.Alpha(5.4) == 1.0);
    CHECK(fade.Alpha(5.75) == 0.0);
}

TEST_CASE("scroll indicator fade: while the hide waits nothing changes, and its time is known") {
    ScrollIndicatorFade fade;
    CHECK_FALSE(fade.HideIn(0.0));
    fade.Scrolled(10.0);
    CHECK_FALSE(fade.Fading(10.2));
    CHECK(*fade.HideIn(10.2) == doctest::Approx(0.3));
    CHECK(fade.Fading(10.6));
    CHECK_FALSE(fade.HideIn(10.6));
    CHECK_FALSE(fade.Fading(10.8));
    fade.SetGesture(true, 11.0);
    CHECK_FALSE(fade.Fading(11.6));
    CHECK_FALSE(fade.HideIn(11.6));
}
