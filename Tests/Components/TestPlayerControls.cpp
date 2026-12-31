#include <doctest/doctest.h>

#include <Glassier/Components/PlayerControls.h>

using namespace Glassier;
using namespace Glassier::Components;

TEST_CASE("PlayerControls: the presentation size compares strictly below 960 by 640") {
    CHECK(PlayerPresentationSize({240.0, 400.0}) == 0);
    CHECK(PlayerPresentationSize({400.0, 180.0}) == 0);
    CHECK(PlayerPresentationSize({241.0, 181.0}) == 1);
    CHECK(PlayerPresentationSize({320.0, 400.0}) == 1);
    CHECK(PlayerPresentationSize({321.0, 241.0}) == 2);
    CHECK(PlayerPresentationSize({480.0, 400.0}) == 2);
    CHECK(PlayerPresentationSize({481.0, 321.0}) == 3);
    CHECK(PlayerPresentationSize({959.0, 700.0}) == 3);
    CHECK(PlayerPresentationSize({960.0, 639.0}) == 3);
    CHECK(PlayerPresentationSize({960.0, 640.0}) == 4);
}

TEST_CASE("PlayerControls: the skips go at size 0 and for a film that cannot seek, and the spacing with them") {
    CHECK(PlayerTransportMetricsOf(0, true).skips == false);
    CHECK(PlayerTransportMetricsOf(0, true).spacing == 0.0);
    CHECK(PlayerTransportMetricsOf(2, false).skips == false);
    CHECK(PlayerTransportMetricsOf(2, false).spacing == 0.0);
    CHECK(PlayerTransportMetricsOf(2, true).skips == true);
    CHECK(PlayerTransportMetricsOf(4, true).play == PlayerTransportMetricsOf(3, true).play);
}

TEST_CASE("PlayerControls: the buttons stand in the view's middle and the bar hides where it would meet them") {
    const PlayerControlsLayout wide = LayoutPlayerControls({1280.0, 720.0}, true, 0.0, 0.0, 0.0);
    CHECK(wide.barShown);
    CHECK(wide.play.x + wide.play.width * 0.5 == doctest::Approx(640.0));
    CHECK(wide.play.y + wide.play.height * 0.5 == doctest::Approx(360.0));
    CHECK(wide.skipBack.y + wide.skipBack.height * 0.5 == doctest::Approx(360.0));
    CHECK(wide.skipForward.x - (wide.play.x + wide.play.width) == doctest::Approx(wide.transport.spacing));
    CHECK(wide.bar.y + wide.bar.height == doctest::Approx(720.0 - PlayerControlsMargin));
    // 150 high: the play button's bottom is at 99, the bar's top at 97 and, grown by 8, at 89.
    const PlayerControlsLayout low = LayoutPlayerControls({400.0, 150.0}, true, 0.0, 0.0, 0.0);
    CHECK_FALSE(low.barShown);
    const PlayerControlsLayout clear = LayoutPlayerControls({400.0, 170.0}, true, 0.0, 0.0, 0.0);
    CHECK(clear.barShown);
}

TEST_CASE("PlayerControls: the knob runs the bar's width less its own, and a held knob gives its value back") {
    const Rect bounds{10.0, 0.0, 220.0, 18.0};
    CHECK(PlayerScrubberKnob(bounds, 0.0).x == doctest::Approx(10.0));
    CHECK(PlayerScrubberKnob(bounds, 1.0).x == doctest::Approx(210.0));
    const Rect knob = PlayerScrubberKnob(bounds, 0.25);
    CHECK(PlayerScrubberValue(bounds, knob.x + 7.0, 7.0) == doctest::Approx(0.25));
    CHECK(PlayerScrubberValue(bounds, 5000.0, 7.0) == 1.0);
}

TEST_CASE("PlayerControls: a time's fields are the film's, the hours from one hour, and the remaining time rounds a half up") {
    using Style = PlayerTimeStyle;
    CHECK(PlayerTimeString(5.0, 30.0, Style::Elapsed) == "00:05");
    CHECK(PlayerTimeString(5.0, 4000.0, Style::Elapsed) == "00:00:05");
    CHECK(PlayerTimeString(3725.0, 4000.0, Style::Length) == "01:02:05");
    CHECK(PlayerTimeString(1.5, 30.0, Style::Elapsed) == "00:01");
    CHECK(PlayerTimeString(1.6, 30.0, Style::Elapsed) == "00:02");
    CHECK(PlayerTimeString(1.5, 30.0, Style::Remaining) == "\xE2\x88\x92" "00:02");
    CHECK(PlayerTimeString(-3.0, 30.0, Style::Remaining) == "+00:03");
}

TEST_CASE("PlayerControls: the top bar's zones show where they fit, and the volume's symbol follows its quarters") {
    PlayerControlsLayout layout = LayoutPlayerControls({960.0, 540.0}, true, 0.0, 30.0, 40.0);
    LayoutPlayerTopBar(layout, {960.0, 540.0}, {.top = 32.0, .fullScreenWidth = 22.0, .volumeButtonWidth = 20.0, .volume = 0.5});
    CHECK(layout.displayModeShown);
    CHECK(layout.volumeShown);
    CHECK(layout.displayMode.width == doctest::Approx(41.0));
    CHECK(layout.displayMode.y == doctest::Approx(48.0));
    CHECK(layout.volume.width == doctest::Approx(199.0));
    CHECK(layout.volume.x + layout.volume.width == doctest::Approx(944.0));
    CHECK(layout.volumeKnob.x == doctest::Approx(layout.volumeSlider.x + 54.0));
    CHECK(PlayerVolumeValue(layout.volumeSlider, layout.volumeKnob.x + 5.0, 5.0) == doctest::Approx(0.5));
    // Too narrow: the volume has no room across and, as it still stands there, the group meets it. Too low for either.
    PlayerControlsLayout narrow = LayoutPlayerControls({250.0, 400.0}, true, 0.0, 0.0, 0.0);
    LayoutPlayerTopBar(narrow, {250.0, 400.0}, {.fullScreenWidth = 22.0, .volumeButtonWidth = 20.0});
    CHECK_FALSE(narrow.displayModeShown);
    CHECK_FALSE(narrow.volumeShown);
    PlayerControlsLayout alone = LayoutPlayerControls({250.0, 400.0}, true, 0.0, 0.0, 0.0);
    LayoutPlayerTopBar(alone, {250.0, 400.0}, {.fullScreenWidth = 22.0});
    CHECK(alone.displayModeShown);
    PlayerControlsLayout low = LayoutPlayerControls({960.0, 89.0}, true, 0.0, 0.0, 0.0);
    LayoutPlayerTopBar(low, {960.0, 89.0}, {.fullScreenWidth = 22.0, .volumeButtonWidth = 20.0});
    CHECK_FALSE(low.displayModeShown);
    CHECK_FALSE(low.volumeShown);
    // No sound, no button: nothing.
    PlayerControlsLayout bare = LayoutPlayerControls({960.0, 540.0}, true, 0.0, 0.0, 0.0);
    LayoutPlayerTopBar(bare, {960.0, 540.0}, {});
    CHECK_FALSE(bare.displayModeShown);
    CHECK_FALSE(bare.volumeShown);

    CHECK(std::string(PlayerVolumeSymbol(0.6, true)) == "speaker.slash.fill");
    CHECK(std::string(PlayerVolumeSymbol(0.0, false)) == "speaker.slash.fill");
    CHECK(std::string(PlayerVolumeSymbol(0.25, false)) == "speaker.fill");
    CHECK(std::string(PlayerVolumeSymbol(0.5, false)) == "speaker.wave.1.fill");
    CHECK(std::string(PlayerVolumeSymbol(0.75, false)) == "speaker.wave.2.fill");
    CHECK(std::string(PlayerVolumeSymbol(0.76, false)) == "speaker.wave.3.fill");
}

TEST_CASE("PlayerControls: the speed menu checks the active speed, and shows one outside the list last and not to be chosen") {
    CHECK(PlayerSpeedTitle(1.25) == "1.25\xC3\x97");
    CHECK(PlayerSpeedTitle(2.0) == "2\xC3\x97");
    CHECK(PlayerSpeedTitle(0.5) == "0.5\xC3\x97");
    double chosen = 0.0;
    const MenuRequest listed = PlayerSpeedMenu(1.5, {}, [&](double rate) { chosen = rate; });
    REQUIRE(listed.items.size() == 5);
    CHECK(listed.positioned == 1);
    CHECK(listed.items[1].checked);
    CHECK_FALSE(listed.items[3].checked);
    listed.items[4].action();
    CHECK(chosen == 0.5);
    const MenuRequest other = PlayerSpeedMenu(0.75, {}, [](double) {});
    REQUIRE(other.items.size() == 6);
    CHECK(other.positioned == 5);
    CHECK(other.items[5].checked);
    CHECK_FALSE(other.items[5].enabled);
}

TEST_CASE("PlayerControls: the subtitles button stands before the speed's and takes its room from the timeline") {
    const PlayerControlsLayout without = LayoutPlayerControls({1280.0, 720.0}, true, 0.0, 30.0, 40.0);
    const PlayerControlsLayout with = LayoutPlayerControls({1280.0, 720.0}, true, 0.0, 30.0, 40.0, 24.0);
    CHECK(without.subtitles.width == 0.0);
    CHECK(with.speed.x == doctest::Approx(without.speed.x));
    CHECK(with.speed.x - (with.subtitles.x + with.subtitles.width) == doctest::Approx(PlayerAuxiliarySpacing));
    CHECK(without.scrubber.width - with.scrubber.width == doctest::Approx(24.0 + PlayerAuxiliarySpacing));
}

TEST_CASE("PlayerControls: the subtitles menu's On brings the last track back, and is not to be chosen with none to bring") {
    std::optional<std::size_t> chosen = 9;
    const auto choose = [&](std::optional<std::size_t> track) { chosen = track; };
    const MenuRequest off = PlayerSubtitlesMenu({{"English", "Portuguese"}, std::nullopt, 1}, {}, choose);
    REQUIRE(off.items.size() == 4);
    CHECK_FALSE(off.items[0].checked);
    CHECK(off.items[1].checked);
    CHECK(off.items[2].separator);
    REQUIRE(off.items[3].submenu.size() == 2);
    CHECK_FALSE(off.items[3].submenu[1].checked);
    off.items[0].action();
    CHECK(chosen == 1);
    const MenuRequest on = PlayerSubtitlesMenu({{"English", "Portuguese"}, 0, 0}, {}, choose);
    CHECK(on.items[0].checked);
    CHECK(on.items[3].submenu[0].checked);
    on.items[3].submenu[1].action();
    CHECK(chosen == 1);
    on.items[1].action();
    CHECK_FALSE(chosen.has_value());
    CHECK_FALSE(PlayerSubtitlesMenu({}, {}, choose).items[0].enabled);
}

TEST_CASE("PlayerControls: the subtitles menu's Style holds the profiles, the active one checked, and its settings when there are any") {
    std::size_t taken = 9;
    SubtitleChoices choices{{"English"}, 0, 0, {"Classic", "Large Text"}, 1, [&](std::size_t style) { taken = style; }};
    const std::vector<MenuItem> rows = SubtitleRows(choices, [](std::optional<std::size_t>) {});
    REQUIRE(rows.size() == 5);
    REQUIRE(rows[4].submenu.size() == 2);
    CHECK_FALSE(rows[4].submenu[0].checked);
    CHECK(rows[4].submenu[1].checked);
    rows[4].submenu[0].action();
    CHECK(taken == 0);
    choices.manageStyles = [] {};
    const std::vector<MenuItem> managed = SubtitleRows(choices, [](std::optional<std::size_t>) {});
    REQUIRE(managed[4].submenu.size() == 4);
    CHECK(managed[4].submenu[2].separator);
}

TEST_CASE("PlayerControls: the pointer shows the controls for three seconds, each move starting them again") {
    PlayerControlsVisibility visibility;
    CHECK_FALSE(visibility.Shown());
    visibility.PointerMoved(10.0);
    CHECK(visibility.Shown());
    visibility.Advance(12.9);
    CHECK(visibility.Shown());
    visibility.PointerMoved(12.9);
    visibility.Advance(13.5);
    CHECK(visibility.Shown());
    visibility.Advance(15.9);
    CHECK_FALSE(visibility.Shown());
    CHECK_FALSE(visibility.Deadline().has_value());
}

TEST_CASE("PlayerControls: the pointer over the controls or a scrub holds them past the timer, the pointer leaving hides them") {
    PlayerControlsVisibility visibility;
    visibility.PointerMoved(0.0);
    visibility.SetPointerOverControls(true);
    visibility.Advance(10.0);
    CHECK(visibility.Shown());
    visibility.SetPointerOverControls(false);
    CHECK_FALSE(visibility.Shown());
    visibility.PointerMoved(20.0);
    visibility.SetScrubbing(true);
    visibility.PointerExited();
    CHECK(visibility.Shown());
    visibility.SetScrubbing(false);
    CHECK_FALSE(visibility.Shown());
}

TEST_CASE("PlayerControls: a pressed button shrinks its own symbol and no other") {
    // The model's order: skip back, play, skip forward, full screen, the volume's button, the playback speed.
    struct Fixed final : LabelMeasure {
        Size Measure(const std::string&, double, double, std::vector<std::string>&) const override { return {40.0, 16.0}; }
        std::optional<Size> MeasureSymbolAt(const std::string&, double, double, const Symbol::GlyphScalars&) const override { return Size{20.0, 16.0}; }
    };
    const Fixed measure;
    const char* const symbols[6] = {"gobackward.15", "pause.fill", "goforward.15", "arrow.up.left.and.arrow.down.right", "speaker.wave.3.fill", "speedometer"};
    PlayerControlsModel model;
    model.playing = model.seekable = model.fullScreenButton = model.sound = model.speeds = true;
    model.length = 100.0, model.opacity = model.transport = model.volume = 1.0;
    const auto size = [&](const char* symbol) {
        const PlayerControlsScene scene = MakePlayerControls(model, {1280.0, 720.0}, 1.0, &measure);
        for (const ControlOverlay& over : scene.symbols)
            if (over.symbol == symbol) return over.pointSize;
        for (const ControlGlass& glass : scene.glasses)
            for (const ControlOverlay& over : glass.above)
                if (over.symbol == symbol) return over.pointSize;
        return 0.0;
    };
    double rest[6];
    for (int i = 0; i < 6; ++i) {
        rest[i] = size(symbols[i]);
        CAPTURE(std::string(symbols[i]));
        REQUIRE(rest[i] > 0.0);
    }
    for (int held = 0; held < 6; ++held) {
        model.pressed[held] = 1.0;
        for (int i = 0; i < 6; ++i) CHECK(size(symbols[i]) == doctest::Approx(rest[i] * (i == held ? 0.75 : 1.0)));
        model.pressed[held] = 0.0;
    }
}
