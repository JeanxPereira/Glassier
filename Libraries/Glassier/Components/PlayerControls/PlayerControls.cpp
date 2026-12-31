#include <Glassier/Components/PlayerControls.h>

#include <Glassier/Components/GlassFlexGeometry.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

constexpr double ScrubberHeight = 18.0;     // -[AVDesktopScrubber intrinsicContentSize]: its alignment rectangle's
constexpr double ScrubberInsetTop = 4.5;    // -[AVDesktopScrubber alignmentRectInsets]: top 4.5, left 3, bottom 2, right 3
constexpr double ScrubberInsetLeft = 3.0;
constexpr double ScrubberInsetBottom = 2.0;
constexpr double ScrubberInsetRight = 3.0;
constexpr double BarHeight = 6.0;           // the glass look's
constexpr double KnobWidth = 20.0;
constexpr double KnobHeight = 16.0;
constexpr double HideDelay = 3.0;
constexpr double MeetingInset = 8.0;        // the bar grown by this on each side hides where it meets the transport buttons
constexpr Color White{1.0f, 1.0f, 1.0f, 1.0f};
constexpr double DisplayModePadding = 9.0;        // the display-mode AVPaddingView: left 9, right 9
constexpr double AuxiliaryViewExtra = 1.0;        // -[AVAuxiliaryControlsView intrinsicContentSize]: the widths, 9 between, and 1
constexpr double VolumePaddingLeft = 12.0;        // the volume's AVPaddingView: left 12, right 9
constexpr double VolumePaddingRight = 9.0;
constexpr double VolumeSliderLeading = 12.0;      // -[AVVolumeControlSlider _setupConstraints]
constexpr double VolumeSliderGap = 9.0;
constexpr double VolumeButtonTrailing = 9.0;
constexpr double VolumeWidth = 180.0;             // the volume glass's width at priority 999, which the fit rule compares against
constexpr const char* SubtitlesSymbol = "captions.bubble"_symbol;
constexpr const char* FullScreenEnter = "arrow.up.left.and.arrow.down.right"_symbol;
constexpr const char* FullScreenExit = "arrow.down.right.and.arrow.up.left"_symbol;

//@own: a frame grown by an amount on each side
Rect Grown(const Rect& r, double by) { return {r.x - by, r.y - by, r.width + by * 2.0, r.height + by * 2.0}; }

//@own: whether two frames share any area
bool Meet(const Rect& a, const Rect& b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height;
}

//@own: a place of a layout moved by its zone's origin, empty when the layout has none of that name
Rect At(const std::map<std::string, Rect>& places, const char* name, double x = 0.0, double y = 0.0) {
    const auto it = places.find(name);
    return it == places.end() ? Rect{} : Rect{it->second.x + x, it->second.y + y, it->second.width, it->second.height};
}

//@own: the glass of a variant at a frame in points, its corners of one radius
GlassShape GlassAt(const Rect& frame, double radius, Material::Recipe::GlassVariant variant, double scale) {
    namespace R = Material::Recipe;
    GlassShape shape;
    shape.configuration.Variant = variant;
    shape.configuration.Appearance = R::GlassAppearance::Dark;
    shape.configuration.Width = frame.width;
    shape.configuration.Height = frame.height;
    shape.configuration.CornerRadius = std::min(radius, std::min(frame.width, frame.height) * 0.5);
    shape.x = frame.x * scale, shape.y = frame.y * scale, shape.scale = scale;
    return shape;
}

} // namespace

//@re D AVKit -[AVControlsContainerViewController _updatePresentationContextIfNeeded]
int PlayerPresentationSize(Size bounds) {
    if (!(bounds.width > 240.0 && bounds.height > 180.0)) return 0;
    if (!(bounds.width > 320.0 && bounds.height > 240.0)) return 1;
    if (!(bounds.width > 480.0 && bounds.height > 320.0)) return 2;
    return bounds.width >= 960.0 && bounds.height >= 640.0 ? 4 : 3;
}

//@re D AVKit sub_1DDD98E28
PlayerTransportMetrics PlayerTransportMetricsOf(int presentationSize, bool seekable) {
    // The tables at 0x1dddac198 (skip) and 0x1dddac1b0 (spacing); the play button's side for 0 to 2 is the double whose bits are
    // 0x4048000000000000 + 0x0006000000000000 * size.
    static constexpr double Skip[3]{32.0, 40.0, 48.0}, Play[3]{48.0, 60.0, 80.0}, Spacing[3]{8.0, 16.0, 48.0};
    PlayerTransportMetrics metrics;
    if (presentationSize > 2) {
        metrics.skip = 64.0, metrics.play = 96.0, metrics.spacing = 56.0;
    } else {
        const int size = std::max(presentationSize, 0);
        metrics.skip = Skip[size], metrics.play = Play[size], metrics.spacing = Spacing[size];
    }
    metrics.skips = seekable && presentationSize != 0;
    if (!metrics.skips) metrics.spacing = 0.0;
    return metrics;
}

//@re D AVKit -[AVScrubberSliderCell barRectFlipped:]
Rect PlayerScrubberBar(const Rect& bounds) { return {bounds.x, bounds.y + (bounds.height - BarHeight) * 0.5, bounds.width, BarHeight}; }

//@re D AVKit -[AVScrubberSliderCell knobRectFlipped:]
Rect PlayerScrubberKnob(const Rect& bounds, double value) {
    return {bounds.x + std::clamp(value, 0.0, 1.0) * (bounds.width - KnobWidth), bounds.y + (bounds.height - KnobHeight) * 0.5, KnobWidth, KnobHeight};
}

//@own: knobRectFlipped:'s x solved for the value
double PlayerScrubberValue(const Rect& bounds, double x, double grab) {
    const double run = bounds.width - KnobWidth;
    return run > 0.0 ? std::clamp((x - grab - bounds.x) / run, 0.0, 1.0) : 0.0;
}

//@re D AVKit -[AVControlsContainerViewController _updateMovableViewLayoutContraintsFromOldControlsContentViewController:toNewControlsContentViewController:]
PlayerControlsLayout LayoutPlayerControls(Size body, bool seekable, double value, double elapsedWidth, double remainingWidth, double subtitlesWidth) {
    PlayerControlsLayout layout;
    layout.presentationSize = PlayerPresentationSize(body);
    layout.transport = PlayerTransportMetricsOf(layout.presentationSize, seekable);
    const PlayerTransportMetrics& t = layout.transport;

    // The central group (_setUpCentralAccessoryContainerViewIfNeeded): a horizontal stack of the three, centred vertically, in the middle of
    // the view, not before the margin at the left and the top.
    std::vector<Runtime::Element> central;
    if (t.skips) central.push_back(Runtime::Place("back", t.skip, t.skip));
    central.push_back(Runtime::Place("play", t.play, t.play));
    if (t.skips) central.push_back(Runtime::Place("forward", t.skip, t.skip));
    const std::map<std::string, Rect> transport = Runtime::PlacesOf(Runtime::HStack({.spacing = t.spacing}, std::move(central)).Id("group"), body);
    const Size group{transport.at("group").width, transport.at("group").height};
    const double groupX = std::max((body.width - group.width) * 0.5, PlayerControlsMargin), groupY = std::max((body.height - group.height) * 0.5, PlayerControlsMargin);
    layout.skipBack = At(transport, "back", groupX, groupY), layout.play = At(transport, "play", groupX, groupY), layout.skipForward = At(transport, "forward", groupX, groupY);

    // The controls content view (layoutStyle 0): the margin from the left, the right and the bottom, its intrinsic height.
    layout.bar = {PlayerControlsMargin, body.height - PlayerControlsMargin - PlayerControlsBarHeight, body.width - PlayerControlsMargin * 2.0,
                  PlayerControlsBarHeight};
    // _updateViewVisibilityState: hidden where, grown by 8, it meets the central group.
    const Rect grown{layout.bar.x - MeetingInset, layout.bar.y - MeetingInset, layout.bar.width + MeetingInset * 2.0, layout.bar.height + MeetingInset * 2.0};
    layout.barShown = layout.bar.width > 0.0 && layout.bar.y >= PlayerControlsMargin && !Meet(grown, {groupX, groupY, group.width, group.height});

    // The timeline row (_makeTimelineControl): a horizontal stack of the elapsed label, the scrubber, which takes the room, the remaining label
    // and in transport mode 1 (sub_1DDD935A0) the auxiliary bar, whose controls stand 9 apart: the subtitles button, as wide as its symbol,
    // before the speed (sub_1DDD952C4's order).
    std::vector<Runtime::Element> row, auxiliary;
    if (elapsedWidth > 0.0) row.push_back(Runtime::Place("elapsed", elapsedWidth, std::nullopt));
    row.push_back(Runtime::Place("scrubber", std::nullopt, ScrubberHeight));
    if (remainingWidth > 0.0) row.push_back(Runtime::Place("remaining", remainingWidth, std::nullopt));
    if (subtitlesWidth > 0.0) auxiliary.push_back(Runtime::Place("subtitles", subtitlesWidth, std::nullopt));
    auxiliary.push_back(Runtime::Place("speed", PlayerAuxiliaryWidth, std::nullopt));
    row.push_back(Runtime::HStack({.spacing = PlayerAuxiliarySpacing}, std::move(auxiliary)).Id("auxiliary"));
    const std::map<std::string, Rect> timeline =
        Runtime::PlacesOf(Runtime::HStack({.spacing = PlayerTimelineSpacing}, std::move(row)).Padding(Runtime::EdgeInsets{0.0, PlayerTimelinePadding, 0.0, PlayerTimelinePadding}),
                          {layout.bar.width, layout.bar.height});
    for (const auto& [name, frame] : {std::pair{"elapsed", &layout.elapsed}, std::pair{"remaining", &layout.remaining}, std::pair{"auxiliary", &layout.auxiliary},
                                      std::pair{"subtitles", &layout.subtitles}, std::pair{"speed", &layout.speed}, std::pair{"scrubber", &layout.scrubber}})
        *frame = At(timeline, name, layout.bar.x, layout.bar.y);
    // The stack places the scrubber's alignment rectangle; its frame is larger by the insets.
    layout.scrubber = {layout.scrubber.x - ScrubberInsetLeft, layout.scrubber.y - ScrubberInsetTop, layout.scrubber.width + ScrubberInsetLeft + ScrubberInsetRight,
                       layout.scrubber.height + ScrubberInsetTop + ScrubberInsetBottom};
    layout.track = PlayerScrubberBar(layout.scrubber);
    layout.knob = PlayerScrubberKnob(layout.scrubber, value);
    return layout;
}

//@re D AVKit sub_1DDD79738
Rect PlayerVolumeKnob(const Rect& bounds, double value) {
    return {bounds.x + std::clamp(value, 0.0, 1.0) * (bounds.width - KnobWidth), bounds.y + (bounds.height - KnobHeight) * 0.5, KnobWidth, KnobHeight};
}

//@own: sub_1DDD79738's x solved for the value
double PlayerVolumeValue(const Rect& bounds, double x, double grab) {
    const double run = bounds.width - KnobWidth;
    return run > 0.0 ? std::clamp((x - grab - bounds.x) / run, 0.0, 1.0) : 0.0;
}

//@re D AVKit -[AVVolumeControlSlider _updateVolumeButtonImageIfNeeded]
const char* PlayerVolumeSymbol(double volume, bool muted) {
    if (muted || volume <= 0.0) return "speaker.slash.fill"_symbol;
    if (volume <= 0.25) return "speaker.fill"_symbol;
    if (volume <= 0.5) return "speaker.wave.1.fill"_symbol;
    if (volume <= 0.75) return "speaker.wave.2.fill"_symbol;
    return "speaker.wave.3.fill"_symbol;
}

//@re D AVKit -[AVControlsContainerViewController _volumeControlsContainerViewWillFit]
void LayoutPlayerTopBar(PlayerControlsLayout& layout, Size body, const PlayerTopBar& top) {
    // The top controls container (_setUpTopControlsContainerViewIfNeeded): 36 high, the margin from the safe area's top, left and
    // right; the display-mode glass at its left, the volume glass at its right.
    const double across = body.width - PlayerControlsMargin * 2.0;
    const bool included = top.fullScreenWidth > 0.0, sound = top.volumeButtonWidth > 0.0;
    // The display mode: its one control, the auxiliary view's 1, the padding view's 9 on each side. The volume: the slider's required 128
    // outranks the glass's 180 at priority 999, so the glass is as wide as its content; the slider's own height is not read: it is centred,
    // so its bar and knob stand at the glass's middle whatever it is.
    std::vector<Runtime::Element> zones;
    if (included)
        zones.push_back(Runtime::HStack({.spacing = 0.0}, Runtime::Place("fullScreen", top.fullScreenWidth, std::nullopt))
                            .Padding(Runtime::EdgeInsets{0.0, DisplayModePadding, 0.0, DisplayModePadding + AuxiliaryViewExtra})
                            .Id("displayMode")
                            .Frame(across, std::nullopt, {Runtime::HorizontalAlignment::Leading, Runtime::VerticalAlignment::Center}));
    if (sound)
        zones.push_back(Runtime::HStack({.spacing = VolumeSliderGap}, Runtime::Place("slider", PlayerVolumeSliderWidth, std::nullopt), Runtime::Place("button", top.volumeButtonWidth, std::nullopt))
                            .Padding(Runtime::EdgeInsets{0.0, VolumePaddingLeft + VolumeSliderLeading, 0.0, VolumeButtonTrailing + VolumePaddingRight})
                            .Id("volume")
                            .Frame(across, std::nullopt, {Runtime::HorizontalAlignment::Trailing, Runtime::VerticalAlignment::Center}));
    const std::map<std::string, Rect> places = Runtime::PlacesOf(Runtime::ZStack({}, std::move(zones)), {across, PlayerTopBarHeight});
    const double y = top.top + PlayerControlsMargin;
    layout.displayMode = At(places, "displayMode", PlayerControlsMargin, y), layout.fullScreen = At(places, "fullScreen", PlayerControlsMargin, y);
    layout.volume = At(places, "volume", PlayerControlsMargin, y), layout.volumeSlider = At(places, "slider", PlayerControlsMargin, y);
    layout.volumeButton = At(places, "button", PlayerControlsMargin, y);
    if (sound) {
        layout.volumeTrack = PlayerScrubberBar(layout.volumeSlider);   // barRectFlipped: of the glass volume slider, the same rule
        layout.volumeKnob = PlayerVolumeKnob(layout.volumeSlider, top.volume);
    }
    // Both fit rules: room over the timeline's bar, room across, and no meeting, grown by 8, with the bar or with the other.
    const bool tall = body.height - PlayerControlsBarHeight - PlayerControlsMargin > PlayerTopBarHeight;
    const bool both = included && sound;
    layout.displayModeShown = included && tall && across > layout.displayMode.width && !Meet(Grown(layout.displayMode, MeetingInset), layout.bar) &&
                              !(both && Meet(Grown(layout.displayMode, MeetingInset), layout.volume));
    layout.volumeShown = sound && tall && across - layout.displayMode.width > VolumeWidth && !Meet(Grown(layout.volume, MeetingInset), layout.bar) &&
                         !(both && Meet(Grown(layout.volume, MeetingInset), layout.displayMode));
}

//@re D AVFCore -[AVTimeFormatter stringFromTimeInterval:]
std::string PlayerTimeString(double seconds, double length, PlayerTimeStyle style) {
    // The elapsed time and the length round a half down, the remaining time a half up.
    const auto rounded = [](double t, bool remaining) { return remaining ? std::floor(std::fabs(t) + 0.5) : std::ceil(std::fabs(t) - 0.5); };
    const double value = rounded(seconds, style == PlayerTimeStyle::Remaining);
    const double film = rounded(length, false);
    // The hours show when the time or the film reaches one hour; full width, they and the minutes take two digits.
    const bool hours = std::max(value, film) > 3599.0;
    const bool negative = seconds < 0.0 && value > 0.0;
    // The remaining time carries a minus (U+2212), a plus once past the end; another time a minus when negative.
    const char* sign = style == PlayerTimeStyle::Remaining ? (negative ? "+" : "\xE2\x88\x92") : (negative ? "\xE2\x88\x92" : "");
    if (!(value <= 4294967295.0)) return std::string(sign) + (hours ? "\xE2\x88\x92\xE2\x88\x92:" : "") + "\xE2\x88\x92\xE2\x88\x92:\xE2\x88\x92\xE2\x88\x92";
    const unsigned long long whole = static_cast<unsigned long long>(value);
    char text[48];
    if (hours) std::snprintf(text, sizeof text, "%s%02llu:%02llu:%02llu", sign, whole / 3600, whole % 3600 / 60, whole % 60);
    else std::snprintf(text, sizeof text, "%s%02llu:%02llu", sign, whole / 60, whole % 60);
    return text;
}

//@re D AVKit _makeTimelineControl
PlayerControlsScene MakePlayerControls(const PlayerControlsModel& model, Size body, double scale, const LabelMeasure* measure) {
    PlayerControlsScene scene;
    using Material::Recipe::GlassVariant;
    constexpr Appearance appearance = Appearance::Dark;   // NSAppearanceNameVibrantDark on the container's view
    constexpr std::uint8_t MonospacedDigits = 1;

    // The time labels: the elapsed time at the left; at the right the remaining time, in a container as wide as the wider of it
    // and the film's length (the label a click swaps in).
    std::string elapsedText, remainingText;
    Size elapsedSize, remainingSize;
    double remainingWidth = 0.0;
    if (measure != nullptr && model.length > 0.0) {
        std::vector<std::string> seams;
        const double played = model.value * model.length;
        elapsedText = PlayerTimeString(played, model.length, PlayerTimeStyle::Elapsed);
        remainingText = PlayerTimeString(model.length - played, model.length, PlayerTimeStyle::Remaining);
        elapsedSize = measure->MeasureDigits(elapsedText, PlayerTimeFontSize, scale, MonospacedDigits, seams);
        remainingSize = measure->MeasureDigits(remainingText, PlayerTimeFontSize, scale, MonospacedDigits, seams);
        remainingWidth = std::max(remainingSize.width, measure->MeasureDigits(PlayerTimeString(model.length, model.length, PlayerTimeStyle::Length), PlayerTimeFontSize,
                                                                              scale, MonospacedDigits, seams).width);
    }
    double subtitlesWidth = 0.0;
    if (measure != nullptr && model.subtitles)
        if (const std::optional<Size> size = measure->MeasureSymbolAt(SubtitlesSymbol, PlayerAuxiliarySymbolSize, scale, Symbol::MediumMediumScalars))
            subtitlesWidth = size->width;
    scene.layout = LayoutPlayerControls(body, model.seekable, model.value, elapsedSize.width, remainingWidth, subtitlesWidth);
    // The top bar's two buttons are as wide as their symbols: the full screen one at an auxiliary control's size, the volume one
    // as its three-wave symbol whatever it shows.
    PlayerTopBar top;
    top.top = model.top, top.volume = model.muted ? 0.0 : model.volume;
    if (measure != nullptr) {
        if (model.fullScreenButton)
            if (const std::optional<Size> size = measure->MeasureSymbolAt(FullScreenEnter, PlayerAuxiliarySymbolSize, scale, Symbol::MediumMediumScalars))
                top.fullScreenWidth = size->width;
        if (model.sound)
            if (const std::optional<Size> size = measure->MeasureSymbolAt("speaker.wave.3.fill"_symbol, PlayerVolumeSymbolSize, scale, Symbol::MediumMediumScalars))
                top.volumeButtonWidth = size->width;
    }
    LayoutPlayerTopBar(scene.layout, body, top);
    const PlayerControlsLayout& layout = scene.layout;
    if (model.opacity <= 0.0) return scene;

    // The dimming view (_setUpDimmingViewIfNeeded) is under everything and fades with the container.
    if (model.dimmed) {
        ControlOverlay dim;
        dim.frame = {0.0, 0.0, body.width, body.height};
        dim.color = {0.0f, 0.0f, 0.0f, 0.4f}, dim.opacity = model.opacity;
        scene.parts.push_back(std::move(dim));
    }
    // The bars' glass (_preferredGlassViewVariant): 7 with the dimming layer, avplayer, which resolves to the clear recipe; else 1, the regular
    // glass.
    const GlassVariant zone = model.dimmed ? GlassVariant::Clear : GlassVariant::Regular;

    // The transport buttons (sub_1DDD9591C, sub_1DDD95B44): each an AVGlassButtonView of variant 2, the clear glass, a circle of its
    // side, its symbol at the large scale: the play symbol at 38 points, regular, white; the skips' at 22, medium, white at 0.78
    // (avkit_prominentButtonColor).
    // The glass flexes with the pointer (the entry's path through the flex's matrix) and carries its glow; the symbol, a prominent
    // AVDesktopButton's, shrinks about its middle while pressed, and goes with the flex of the glass it is in.
    const auto pressedScale = [&](int index) { return 1.0 + (PlayerPressedScale - 1.0) * std::clamp(model.pressed[index], 0.0, 1.0); };
    const auto button = [&](int index, const Rect& rest, const char* symbol, double pointSize, const Symbol::GlyphScalars& weight, float alpha) {
        const GlassFlexMatrix way = GlassFlexPathMatrix(model.flex[index], rest);
        const Rect frame = GlassFlexApplyToRect(rest, way);
        ControlGlass glass;
        glass.shape = GlassAt(frame, std::min(frame.width, frame.height) * 0.5, GlassVariant::Clear, scale);
        glass.opacity = model.opacity * model.transport;
        scene.glasses.push_back(std::move(glass));
        Material::Glow::GlowValues glow = model.glow[index];
        glow.bigOpacity *= model.opacity * model.transport, glow.littleOpacity *= model.opacity * model.transport;
        if (glow.bigOpacity > 0.0 || glow.littleOpacity > 0.0) scene.glows.push_back({frame, std::min(frame.width, frame.height) * 0.5, glow});
        ControlOverlay over;
        over.frame = {rest.x + PlayerTransportPadding + frame.x + frame.width * 0.5 - rest.x - rest.width * 0.5,
                      rest.y + PlayerTransportPadding + frame.y + frame.height * 0.5 - rest.y - rest.height * 0.5, rest.width - PlayerTransportPadding * 2.0,
                      rest.height - PlayerTransportPadding * 2.0};
        over.zoom = std::min(way.a, way.d);
        over.color = {1.0f, 1.0f, 1.0f, alpha};
        over.opacity = model.opacity * model.transport;
        over.symbol = symbol;
        over.pointSize = pointSize * pressedScale(index);
        over.weight = weight;
        scene.symbols.push_back(std::move(over));
    };
    if (model.transport > 0.0) {
        if (layout.transport.skips) button(0, layout.skipBack, "gobackward.15"_symbol, PlayerSkipSymbolSize, Symbol::LargeMediumScalars, 0.78f);
        button(1, layout.play, model.playing ? "pause.fill"_symbol : "play.fill"_symbol, PlayerPlaySymbolSize, Symbol::LargeRegularScalars, 1.0f);
        if (layout.transport.skips) button(2, layout.skipForward, "goforward.15"_symbol, PlayerSkipSymbolSize, Symbol::LargeMediumScalars, 0.78f);
    }

    if (layout.barShown) {
        // The bar's glass, its corners of 20.
        ControlGlass glass;
        glass.shape = GlassAt(layout.bar, PlayerControlsBarRadius, zone, scale);
        glass.opacity = model.opacity;
        // The scrubber's bar (drawBarInside:flipped:), a capsule: systemFillColor whole, white from its start to the knob's
        // middle; the knob a white capsule.
        const Rect& track = layout.track;
        ControlOverlay remaining;
        remaining.frame = track, remaining.cornerRadius = track.height * 0.5;
        remaining.color = SystemFillColor(HierarchicalLevel::Primary, appearance), remaining.opacity = model.opacity;
        remaining.clip = Rect{layout.knob.x + layout.knob.width * 0.5, track.y, std::max(track.x + track.width - layout.knob.x - layout.knob.width * 0.5, 0.0), track.height};
        ControlOverlay elapsed;
        elapsed.frame = track, elapsed.cornerRadius = track.height * 0.5;
        elapsed.color = White, elapsed.opacity = model.opacity;
        elapsed.clip = Rect{track.x, track.y, layout.knob.x + layout.knob.width * 0.5 - track.x, track.height};
        ControlOverlay knob;
        knob.frame = layout.knob, knob.cornerRadius = layout.knob.height * 0.5;
        knob.color = White, knob.opacity = model.opacity;
        glass.above = {remaining, elapsed, knob};
        // The labels: secondaryLabelColor, each line at its frame's middle, the remaining time against the right edge.
        const auto label = [&](const std::string& text, Size size, double x) {
            ControlOverlay part;
            part.frame = {x, layout.bar.y + (layout.bar.height - size.height) * 0.5, size.width, size.height};
            part.color = HierarchicalColor(HierarchicalLevel::Secondary, appearance), part.opacity = model.opacity;
            part.text = text, part.pointSize = PlayerTimeFontSize, part.digits = MonospacedDigits;
            glass.above.push_back(std::move(part));
        };
        // The auxiliary bar's controls (configuredSymbolForImageName:): the subtitles' button and the playback speed's
        // (_makePlaybackSpeedButton).
        const auto auxiliary = [&](const Rect& frame, const char* symbol, int index) {
            ControlOverlay part;
            part.frame = frame;
            part.color = HierarchicalColor(HierarchicalLevel::Primary, appearance), part.opacity = model.opacity;
            part.symbol = symbol, part.pointSize = PlayerAuxiliarySymbolSize * pressedScale(index), part.weight = Symbol::MediumMediumScalars;
            glass.above.push_back(std::move(part));
        };
        if (layout.subtitles.width > 0.0) auxiliary(layout.subtitles, SubtitlesSymbol, 6);
        if (model.speeds) auxiliary(layout.speed, "speedometer"_symbol, 5);
        if (!elapsedText.empty()) label(elapsedText, elapsedSize, layout.elapsed.x);
        if (!remainingText.empty()) label(remainingText, remainingSize, layout.remaining.x + layout.remaining.width - remainingSize.width);
        scene.glasses.push_back(std::move(glass));
    }

    // The display-mode group (sub_1DDD92AF4, makeFullScreenButton): the full screen button, its alternate symbol in full screen.
    if (layout.displayModeShown) {
        ControlGlass glass;
        glass.shape = GlassAt(layout.displayMode, PlayerControlsBarRadius, zone, scale);
        glass.opacity = model.opacity;
        ControlOverlay button;
        button.frame = layout.fullScreen;
        button.color = HierarchicalColor(HierarchicalLevel::Primary, appearance), button.opacity = model.opacity;
        button.symbol = model.fullScreen ? FullScreenExit : FullScreenEnter;
        button.pointSize = PlayerAuxiliarySymbolSize * pressedScale(3), button.weight = Symbol::MediumMediumScalars;
        glass.above = {button};
        scene.glasses.push_back(std::move(glass));
    }
    // The volume (makeVolumeControl): the glass slider's bar a capsule of secondarySystemFillColor, white from its start to the
    // value with a flat end (sub_1DDD792D4), its knob a white capsule; the button after it, labelColor.
    if (layout.volumeShown) {
        ControlGlass glass;
        glass.shape = GlassAt(layout.volume, PlayerControlsBarRadius, zone, scale);
        glass.opacity = model.opacity;
        const Rect& track = layout.volumeTrack;
        ControlOverlay whole;
        whole.frame = track, whole.cornerRadius = track.height * 0.5;
        whole.color = SystemFillColor(HierarchicalLevel::Secondary, appearance), whole.opacity = model.opacity;
        ControlOverlay filled;
        filled.frame = track, filled.cornerRadius = track.height * 0.5;
        filled.color = White, filled.opacity = model.opacity;
        filled.clip = Rect{track.x, track.y, track.width * std::clamp(top.volume, 0.0, 1.0), track.height};
        ControlOverlay knob;
        knob.frame = layout.volumeKnob, knob.cornerRadius = layout.volumeKnob.height * 0.5;
        knob.color = White, knob.opacity = model.opacity;
        ControlOverlay button;
        button.frame = layout.volumeButton;
        button.color = HierarchicalColor(HierarchicalLevel::Primary, appearance), button.opacity = model.opacity;
        button.symbol = PlayerVolumeSymbol(model.volume, model.muted);
        button.pointSize = PlayerVolumeSymbolSize * pressedScale(4), button.weight = Symbol::MediumMediumScalars;
        glass.above = {whole, filled, knob, button};
        scene.glasses.push_back(std::move(glass));
    }
    return scene;
}

//@re D AVKitCore +[AVPlaybackSpeed _rateFormattedAsString:locale:]
std::string PlayerSpeedTitle(double rate) {
    // NSNumberFormatterDecimalStyle with at most two fraction digits (the separator is the locale's: the point here), in the
    // format "%@\u00D7" (initWithRate:localizedName:synthesized:).
    char text[32];
    if (rate <= 0.01) std::snprintf(text, sizeof text, "0.01");
    else std::snprintf(text, sizeof text, "%.2f", std::fabs(rate));
    std::string number = text;
    if (number.find('.') != std::string::npos) {
        while (number.back() == '0') number.pop_back();
        if (number.back() == '.') number.pop_back();
    }
    return number + "\xC3\x97";
}

//@re D AVKitCore ___38+[AVPlaybackSpeed systemDefaultSpeeds]_block_invoke
const std::vector<PlayerSpeed>& PlayerSystemSpeeds() {
    static const std::vector<PlayerSpeed> speeds = [] {
        std::vector<PlayerSpeed> list;
        for (const double rate : {2.0, 1.5, 1.25, 1.0, 0.5}) list.push_back({rate, PlayerSpeedTitle(rate)});
        return list;
    }();
    return speeds;
}

//@re D AVKit -[AVDesktopPlaybackRateMenuController _reconstructplaybackSpeedMenu]
MenuRequest PlayerSpeedMenu(double active, const Rect& button, std::function<void(double)> choose) {
    MenuRequest request;
    bool listed = false;
    for (const PlayerSpeed& speed : PlayerSystemSpeeds()) {
        MenuItem item;
        item.title = speed.title;
        item.checked = speed.rate == active;
        item.action = [choose, rate = speed.rate] { choose(rate); };
        if (item.checked) request.positioned = request.items.size(), listed = true;
        request.items.push_back(std::move(item));
    }
    // displaySpeeds: an active speed outside the list is added to it, synthesized: checked, not enabled.
    if (!listed) {
        MenuItem item;
        item.title = PlayerSpeedTitle(active), item.checked = true, item.enabled = false;
        request.positioned = request.items.size();
        request.items.push_back(std::move(item));
    }
    // popUpMenuPositioningItem:button: gives the checked item's place as the button's image's origin; the rest is not read.
    request.at = {button.x, button.y + button.height * 0.5};
    return request;
}

//@re D AVKit sub_1DDD88ED4
static MenuItem StylesItem(const SubtitleChoices& choices) {
    MenuItem styles;
    styles.title = "Style"_localized;
    for (std::size_t i = 0; i < choices.styles.size(); ++i) {
        MenuItem item;
        item.title = choices.styles[i], item.checked = choices.style == i;
        item.action = [choose = choices.chooseStyle, i] { if (choose) choose(i); };
        styles.submenu.push_back(std::move(item));
    }
    if (choices.manageStyles) {
        styles.submenu.push_back(MenuItem::Separator());
        MenuItem manage;
        manage.title = "Manage Styles"_localized, manage.symbol = "gear"_symbol, manage.action = choices.manageStyles;
        styles.submenu.push_back(std::move(manage));
    }
    return styles;
}

//@re D AVKit sub_1DDD88590
std::vector<MenuItem> SubtitleRows(const SubtitleChoices& choices, std::function<void(std::optional<std::size_t>)> choose) {
    std::vector<MenuItem> rows;
    MenuItem on;
    on.title = "On"_localized, on.checked = choices.shown.has_value(), on.enabled = choices.shown || choices.restored;
    on.action = [choose, track = choices.shown ? choices.shown : choices.restored] { choose(track); };
    rows.push_back(std::move(on));
    MenuItem off;
    off.title = "Off"_localized, off.checked = !choices.shown;
    off.action = [choose] { choose(std::nullopt); };
    rows.push_back(std::move(off));
    rows.push_back(MenuItem::Separator());
    MenuItem language;
    language.title = "Language"_localized;
    for (std::size_t i = 0; i < choices.tracks.size(); ++i) {
        MenuItem item;
        item.title = choices.tracks[i], item.checked = choices.shown == i;
        item.action = [choose, i] { choose(i); };
        language.submenu.push_back(std::move(item));
    }
    rows.push_back(std::move(language));
    if (!choices.styles.empty()) rows.push_back(StylesItem(choices));
    return rows;
}

//@re D AVKit sub_1DDD87F64
MenuRequest PlayerSubtitlesMenu(const SubtitleChoices& choices, const Rect& button, std::function<void(std::optional<std::size_t>)> choose) {
    MenuRequest request;
    request.items = SubtitleRows(choices, std::move(choose));
    // popUpMenuPositioningItem:button: with no item: the menu's own corner is at the button's image's origin.
    request.at = {button.x, button.y + button.height * 0.5};
    return request;
}

//@re D AVKit -[AVDesktopPlayerViewContentView mouseMoved:]
void PlayerControlsVisibility::PointerMoved(double now) {
    moving_ = true;
    deadline_ = now + HideDelay;
}

//@re D AVKit -[AVDesktopPlayerViewContentView mouseExited:]
void PlayerControlsVisibility::PointerExited() {
    moving_ = false;
    deadline_.reset();
}

//@re D AVKit -[AVDesktopPlayerViewContentView _hideControlsWithTrigger:]
void PlayerControlsVisibility::Advance(double now) {
    if (!deadline_ || now < *deadline_) return;
    moving_ = false;
    deadline_.reset();
}

} // namespace Glassier::Components
