#include <doctest/doctest.h>

#include <Glassier/Components/TvPlayerControls.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("TvPlayerControls: the size of a view and what its description holds") {
    CHECK(TvControlsSize({149.0, 400.0}) == 0);
    CHECK(TvControlsSize({249.0, 400.0}) == 1);
    CHECK(TvControlsSize({400.0, 239.0}) == 2);
    CHECK(TvControlsSize({499.0, 400.0}) == 3);
    CHECK(TvControlsSize({500.0, 320.0}) == 4);
    CHECK_FALSE(TvControlsDescriptionOf(1).skip.has_value());
    CHECK_FALSE(TvControlsDescriptionOf(1).upperPadding.has_value());
    CHECK(TvControlsDescriptionOf(2).platterHeight == 28.0);
    CHECK_FALSE(TvControlsDescriptionOf(2).volumeSlider);
}

TEST_CASE("TvPlayerControls: a platter no wider than its height is a circle") {
    CHECK(TvPlatterSize(26.0, 36.0).width == 36.0);
    CHECK(TvPlatterSize(60.0, 36.0).width == 74.0);
}

TEST_CASE("TvPlayerControls: the time labels") {
    CHECK(TvTimeString(39.9) == "00:39");
    CHECK(TvTimeString(3723.0) == "01:02:03");
    CHECK(TvRemainingString(4.0, 60.0) == "\xE2\x80\x8E-00:56");
    CHECK(TvRemainingString(60.0, 60.0) == "--:--");
}

TEST_CASE("TvPlayerControls: the zones of a large view") {
    TvControlsModel model;
    model.top = 32.0, model.sound = true, model.value = 0.5;
    const TvControlsLayout layout = LayoutTvControls({1280.0, 720.0}, model, 30.0, 34.0, 20.0, 22.0, 20.0);
    CHECK(layout.size == 4);
    CHECK(layout.play.width == 96.0);
    CHECK(layout.play.x + 48.0 == doctest::Approx(640.0));
    CHECK(layout.play.y + 48.0 == doctest::Approx(376.0));
    CHECK(layout.play.x - (layout.skipBack.x + 64.0) == doctest::Approx(56.0));
    CHECK(layout.displayMode.width == 36.0);
    CHECK(layout.displayMode.x == 16.0);
    CHECK(layout.displayMode.y == doctest::Approx(40.0));
    CHECK(layout.volume.x + layout.volume.width == doctest::Approx(1264.0));
    CHECK(layout.volume.width == doctest::Approx(15.0 + 22.0 + 10.0 + 120.0 + 10.0));
    CHECK(layout.timeline.y + layout.timeline.height == doctest::Approx(692.0));
    CHECK(layout.timeline.height == doctest::Approx(33.0));
    CHECK(layout.thumb.x + layout.thumb.width * 0.5 == doctest::Approx(layout.bar.x + layout.bar.width * 0.5));
    CHECK(TvSliderValue(layout.bar, layout.thumb.x + 4.0, 4.0) == doctest::Approx(0.5));
}

TEST_CASE("TvPlayerControls: the controls hide after two seconds only while the film plays") {
    TvControlsVisibility visibility;
    visibility.PointerMoved({10.0, 10.0}, 0.0, true);
    CHECK_FALSE(visibility.Shown());   // the first point is only kept
    visibility.PointerMoved({12.0, 10.0}, 0.1, true);
    CHECK_FALSE(visibility.Shown());   // not more than 3 points
    visibility.PointerMoved({20.0, 10.0}, 0.2, true);
    CHECK(visibility.Shown());
    visibility.Advance(2.1);
    CHECK(visibility.Shown());
    visibility.Advance(2.2);
    CHECK_FALSE(visibility.Shown());
    visibility.PointerMoved({40.0, 10.0}, 3.0, false);
    visibility.Advance(60.0);
    CHECK(visibility.Shown());         // paused: no timer
    visibility.SetPlaying(true, 60.0);
    visibility.SetHeld(true, 60.5);
    visibility.Advance(70.0);
    CHECK(visibility.Shown());         // held
    visibility.SetHeld(false, 70.0);
    visibility.Advance(72.0);
    CHECK_FALSE(visibility.Shown());
}

TEST_CASE("TvPlayerControls: the auxiliary platter is a circle over the timeline's end, and a speed's title keeps one fraction digit") {
    TvControlsModel model;
    model.length = 100.0;
    const TvControlsLayout layout = LayoutTvControls({1280.0, 720.0}, model, 30.0, 34.0, 20.0, 22.0, 20.0);
    CHECK(layout.auxiliary.width == doctest::Approx(36.0));
    CHECK(layout.auxiliary.x + layout.auxiliary.width == doctest::Approx(layout.timeline.x + layout.timeline.width));
    CHECK(layout.auxiliary.y + layout.auxiliary.height == doctest::Approx(layout.timeline.y - 15.0));
    // Under the size that shows the first row there is none.
    CHECK(LayoutTvControls({340.0, 230.0}, model, 30.0, 34.0, 20.0, 22.0, 20.0).auxiliary.width == 0.0);
    CHECK(TvItemHoverFrame({10.0, 5.0, 26.0, 26.0}, 36.0).width == doctest::Approx(36.0));
    CHECK(TvItemHoverFrame({10.0, 5.0, 50.0, 26.0}, 36.0).width == doctest::Approx(64.0));
    CHECK(TvSpeedTitle(1.0) == "1.0\xC3\x97");
    CHECK(TvSpeedTitle(1.25) == "1.25\xC3\x97");
    const MenuRequest compact = TvMoreMenu({"English", "Portuguese"}, 1, 1.5, layout.auxiliary, [](std::size_t) {}, [](double) {});
    REQUIRE(compact.items.size() == 2);
    CHECK(compact.items[0].submenu[1].checked);
    CHECK(compact.items[1].submenu.size() == 5);
    CHECK(compact.items[1].submenu[3].checked);
    // With sound tracks the audio item stands before the speed one, 9 between them, in one platter 7 wider at each side.
    model.tracks = true;
    const TvControlsLayout two = LayoutTvControls({1280.0, 720.0}, model, 30.0, 34.0, 20.0, 22.0, 20.0, 18.0);
    CHECK(two.auxiliary.width == doctest::Approx(26.0 + 9.0 + 26.0 + 14.0));
    CHECK(two.speedItem.x - (two.audioItem.x + two.audioItem.width) == doctest::Approx(9.0));
    // With chapters their item leads the platter.
    model.chapters = true;
    const TvControlsLayout three = LayoutTvControls({1280.0, 720.0}, model, 30.0, 34.0, 20.0, 22.0, 20.0, 18.0, {}, 19.0);
    CHECK(three.auxiliary.width == doctest::Approx(26.0 * 3.0 + 9.0 * 2.0 + 14.0));
    CHECK(three.audioItem.x - (three.chaptersItem.x + three.chaptersItem.width) == doctest::Approx(9.0));
    CHECK(three.speedItem.x - (three.audioItem.x + three.audioItem.width) == doctest::Approx(9.0));
    // With subtitles their item stands between the chapters' and the audio's.
    model.subtitles = true;
    const TvControlsLayout four = LayoutTvControls({1280.0, 720.0}, model, 30.0, 34.0, 20.0, 22.0, 20.0, 18.0, {}, 19.0, 21.0);
    CHECK(four.auxiliary.width == doctest::Approx(26.0 * 4.0 + 9.0 * 3.0 + 14.0));
    CHECK(four.subtitlesItem.x - (four.chaptersItem.x + four.chaptersItem.width) == doctest::Approx(9.0));
    CHECK(four.audioItem.x - (four.subtitlesItem.x + four.subtitlesItem.width) == doctest::Approx(9.0));
    const MenuRequest more = TvMoreMenu({"English"}, 0, 1.0, four.auxiliary, [](std::size_t) {}, [](double) {}, {{"English"}, 0, 0}, [](std::optional<std::size_t>) {});
    REQUIRE(more.items.size() == 3);
    CHECK(more.items[0].submenu.size() == 5);
    CHECK_FALSE(more.items[0].submenu[0].enabled);
}

TEST_CASE("TvPlayerControls: the chapters popover's size and rows") {
    struct Fixed final : LabelMeasure {
        Size Measure(const std::string& text, double, double, std::vector<std::string>&) const override { return {7.0 * static_cast<double>(text.size()), 14.0}; }
    };
    const Fixed measure;
    CHECK(TvChapterTime(65.0) == "1:05");
    CHECK(TvChapterTime(3725.0) == "1:02:05");
    const std::vector<TvChapter> three = {{"Opening", 0.0}, {"The long road north", 600.0}, {"End", 4000.0}};
    const TvChaptersLayout layout = LayoutTvChapters(three, measure, 1.0);
    // The widest column is 19 letters: 133 + 79.11 is over 200.
    CHECK(layout.list.width == doctest::Approx(133.0 + 40.0 * 16.0 / 9.0 + 8.0));
    CHECK(layout.list.height == doctest::Approx(3.0 * 48.0 + 2.0));
    CHECK(layout.content.width == doctest::Approx(layout.list.width + 16.0));
    CHECK(layout.content.height == doctest::Approx(layout.list.height + 16.0));
    CHECK(TvChapterAt(layout, 3, {20.0, 8.0 + 2.0}, 0.0) == -1);     // the first row's inset
    CHECK(TvChapterAt(layout, 3, {20.0, 8.0 + 20.0}, 0.0) == 0);
    CHECK(TvChapterAt(layout, 3, {20.0, 8.0 + 49.0 + 20.0}, 0.0) == 1);
    CHECK(TvChapterAt(layout, 3, {2.0, 8.0 + 20.0}, 0.0) == -1);     // the padding
    // A short title keeps the least width; ten chapters scroll in 384.
    std::vector<TvChapter> ten(10, TvChapter{"One", 0.0});
    const TvChaptersLayout tall = LayoutTvChapters(ten, measure, 1.0);
    CHECK(tall.list.width == 200.0);
    CHECK(tall.list.height == 384.0);
    CHECK(TvChapterAt(tall, 10, {20.0, 8.0 + 20.0}, 49.0) == 1);
    // Two rows and a divider between them, the pointer's row filled first.
    const std::vector<TvChapter> two = {{"A", 0.0}, {"B", 60.0}};
    const std::vector<ControlOverlay> parts = TvChaptersParts(two, LayoutTvChapters(two, measure, 1.0), {13.0, 13.0}, 0.0, 1, Appearance::Dark, measure, 1.0);
    REQUIRE(parts.size() == 6);
    CHECK(parts[0].text == "A");
    CHECK(parts[1].text == "0:00");
    CHECK(parts[2].frame.height == 1.0);
    CHECK(parts[2].frame.y == doctest::Approx(13.0 + 8.0 + 48.0));
    CHECK(parts[3].text.empty());
    CHECK(parts[3].frame.height == 40.0);
    CHECK(parts[4].text == "B");
}

TEST_CASE("LayoutTvControls: a long title takes two lines, no more, and pushes nothing below it") {
    struct Fixed final : LabelMeasure {
        Size Measure(const std::string& utf8, double pointSize, double, std::vector<std::string>&) const override {
            return {static_cast<double>(utf8.size()) * pointSize * 0.5, pointSize * 1.25};
        }
    } measure;
    TvControlsModel model;
    const auto with = [&](std::string title) {
        model.title = std::move(title);
        return LayoutTvControls({1280.0, 720.0}, model, 30.0, 34.0, 20.0, 22.0, 20.0, 18.0, {&measure, 1.0});
    };
    const TvControlsLayout one = with("Up"), two = with("A title that is far too long to stand on a single line of the column"), cut = with(std::string(60, 'a') + " " + std::string(60, 'b') + " and then more of it");
    CHECK(one.titleLines.size() == 1);
    CHECK(two.titleLines.size() == 2);
    CHECK(cut.titleLines.size() == 2);
    CHECK(two.title.width <= 480.0);
    CHECK(two.title.height == doctest::Approx(one.title.height * 2.0));
    CHECK(two.timeline.y == doctest::Approx(one.timeline.y));
}
