#pragma once

// AVPlayerView's glass playback controls on macOS (26B131; Notes: AVKit\PlayerControls26B131.md, PlayerControlsOpen26B131.md,
// PlayerTopBar26B131.md): AVControlsContainerViewController's zones over AVDesktopGlassPlaybackControlsViewController. In 26B131
// AVKitGlobalSettings leaves nativeModernGlassInlineControlsEnabled off, so AVPlayerView does not build this controller by itself. The transport buttons stand in the middle of the picture, each a clear
// glass circle; the timeline is a bar of regular glass at the bottom. What the size of the view decides (the presentation size), where
// each zone stands, the scrubber's bar and knob, and when the controls show.
//
// The container's view takes NSAppearanceNameVibrantDark (loadView, with no dimming layer), so the controls are dark whatever the window.
//
// The top bar holds the display-mode group at the left (the full screen button here; picture in picture, the route picker and
// sharing are not) and the volume at the right: a slider and, after it, the button that mutes.
//
// The pointer over a transport button changes nothing: its glass goes to the rollover state and, held, to the pressed one, and neither
// the clear nor the regular recipe reads that state (DesignLibrary\GlassInteractionState26B131.md). A press is the glass's flex and
// glow and the symbol's shrinking.
//
// Not here, each unread or without a consumer yet: an AVDesktopButton's own size (taken as its symbol's), the volume button's
// baseline (4 under the control's middle; its symbol is centred here), the rounded design of an auxiliary symbol's font, the
// volume's scroll (0.01 a line), the accessories, the playback speed button's
// scale (with none in its configuration it is taken at the medium one, which is not read), where its menu stands against the
// button (avkit_popUpMenuPositioningItem:atLocation:inView:), which flex variant an interactive NSGlassEffectView
// takes (the automatic one here, SwiftUI's default), a zone glass's corner where 20 is more than half its height (taken as half:
// a capsule), the click's toggle, the knob's shadow (an NSShadow of blur 5, black at 0.2: how
// that blur is a layer's radius is not read), the bar's and the knob's backing alignment (options 0x3003), the buffered ranges,
// minimumWidth's hiding of the bar, the time font's features past its monospaced digits, the left-to-right mark before a sign.
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Material/Glow.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Types.h>

#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Components {

// AVControlsPresentationContext's presentationSize of a view's bounds: 0 to 4.
int PlayerPresentationSize(Size bounds);

// The three transport buttons at a presentation size: each a square of its side, `spacing` between them. Without the skips (size 0,
// or a film that cannot seek) the play button stands alone.
struct PlayerTransportMetrics {
    double skip = 0.0;
    double play = 0.0;
    double spacing = 0.0;
    bool skips = false;
};
PlayerTransportMetrics PlayerTransportMetricsOf(int presentationSize, bool seekable);

// The controls content view's margin in the container, on its four sides, and its height.
inline constexpr double PlayerControlsMargin = 16.0;
inline constexpr double PlayerControlsBarHeight = 37.0;
// The zone glass's corner radius (cornerRadiusStyle 1).
inline constexpr double PlayerControlsBarRadius = 20.0;
// The timeline row's padding at its two ends and the spacing between its views.
inline constexpr double PlayerTimelinePadding = 9.0;
inline constexpr double PlayerTimelineSpacing = 9.0;
// A transport button's content inset from its glass, on each side.
inline constexpr double PlayerTransportPadding = 8.0;

// The auxiliary bar that shares the timeline's row (transport mode 1): its width with the speed button alone, and its distance from
// the timeline.
inline constexpr double PlayerAuxiliaryWidth = 26.0;
inline constexpr double PlayerAuxiliarySpacing = 9.0;
// The time labels' font size (monospacedTimeFontOfSize:), the skips' symbol size (the Title1 text style at the L category) and the
// play symbol's.
inline constexpr double PlayerTimeFontSize = 12.0;
inline constexpr double PlayerSkipSymbolSize = 22.0;
inline constexpr double PlayerPlaySymbolSize = 38.0;
// An auxiliary control's symbol (solariumControlsConfigurator): 20 points at the medium weight, labelColor.
inline constexpr double PlayerAuxiliarySymbolSize = 20.0;

// AVTimeFormatter's text of a time, full width, as the timeline's labels ask: the elapsed time, the remaining time (a minus before
// it) and the film's length. `length` is the film's, which decides the fields: minutes and seconds, the hours before them from one
// hour. The separator is the locale's pattern's, not the formatter's: the colon here.
enum class PlayerTimeStyle : std::uint8_t { Length = 0, Elapsed = 1, Remaining = 2 };
std::string PlayerTimeString(double seconds, double length, PlayerTimeStyle style);

// Where the zones stand in a view of `body` (points, the top-left the origin).
struct PlayerControlsLayout {
    int presentationSize = 0;
    PlayerTransportMetrics transport;
    Rect skipBack, play, skipForward;   // the glass circles; the skips empty without them
    Rect bar;                           // the timeline's glass
    bool barShown = false;              // not when it would meet the transport buttons
    Rect elapsed, remaining;            // the labels' frames, empty at a width of 0
    Rect auxiliary;                     // the auxiliary bar's place in the row
    Rect subtitles, speed;              // its controls, in their order; the subtitles one empty without them
    Rect scrubber;                      // AVDesktopScrubber's frame
    Rect track;                         // the scrubber's bar
    Rect knob;
    // The top bar: the display-mode group's glass and its button, the volume's glass, its slider, bar, knob and button.
    Rect displayMode, fullScreen;
    bool displayModeShown = false;
    Rect volume, volumeSlider, volumeTrack, volumeKnob, volumeButton;
    bool volumeShown = false;
};
// The top bar's inputs: the safe area's top (the title bar's height in a window, 0 in full screen), the full screen button's
// width when it is included (0: not), the volume button's width when the film has sound that is heard (0: none), the volume shown.
struct PlayerTopBar {
    double top = 0.0;
    double fullScreenWidth = 0.0;
    double volumeButtonWidth = 0.0;
    double volume = 1.0;
};
// The top bar's zones into `layout`, whose timeline bar is already placed.
void LayoutPlayerTopBar(PlayerControlsLayout& layout, Size body, const PlayerTopBar& top);
// The volume slider's knob in a view of `bounds` at a value, and the value a pointer at `x` gives a knob held `grab` from its left.
Rect PlayerVolumeKnob(const Rect& bounds, double value);
double PlayerVolumeValue(const Rect& bounds, double x, double grab);
// The volume button's symbol: the slashed speaker when muted or at 0, then the speaker with none to three waves by quarters.
const char* PlayerVolumeSymbol(double volume, bool muted);
// What a volume key moves the volume by (increaseVolume:, decreaseVolume:), in 0 to 1.
inline constexpr double PlayerVolumeStep = 0.0625;
// The top bar's height, the volume symbol's size (the Body text style) and the slider's width.
inline constexpr double PlayerTopBarHeight = 36.0;
inline constexpr double PlayerVolumeSymbolSize = 13.0;
inline constexpr double PlayerVolumeSliderWidth = 128.0;
// `value` the played part, 0 to 1; the labels' widths as their texts measure (0: none); the subtitles button's as its symbol does (0:
// the film has none).
PlayerControlsLayout LayoutPlayerControls(Size body, bool seekable, double value, double elapsedWidth, double remainingWidth, double subtitlesWidth = 0.0);

// The scrubber's bar in a view of `bounds` and its knob at a value.
Rect PlayerScrubberBar(const Rect& bounds);
Rect PlayerScrubberKnob(const Rect& bounds, double value);
// The value a pointer at `x` gives a knob held `grab` from its left edge; a press on the bar outside the knob holds it by its middle.
double PlayerScrubberValue(const Rect& bounds, double x, double grab);

// What is drawn: the parts under the glass (none), the glasses with what stands over each.
struct PlayerControlsModel {
    bool playing = false;
    bool seekable = true;
    bool speeds = true;      // the film can play at other speeds: the playback speed button is in the row
    bool subtitles = false;  // the film has subtitles to choose from: their button stands before the speed's
    double value = 0.0;      // the played part, 0 to 1
    double length = 0.0;     // the film's, in seconds
    double opacity = 1.0;    // the whole fading in or away
    double transport = 1.0;  // the transport buttons' own opacity: they fade away while the scrubber is held
    double top = 0.0;        // the safe area's top
    bool fullScreenButton = false;   // showsFullScreenToggleButton
    bool fullScreen = false;         // the window is in full screen: the button shows its alternate symbol
    bool sound = false;              // the film has sound that is heard: the volume is in the top bar
    double volume = 1.0;
    bool muted = false;
    // showsDimmingLayer, off in AVKit unless a program sets it: the film under the controls is black at 0.4, and the bars' glass is the
    // avplayer variant, which does not adapt. The appearance stays dark here, where AVKit then takes the window's.
    bool dimmed = false;
    // The transport buttons' glasses are interactive (effectIsInteractive): each one's flex and glow now, in the order skip back,
    // play, skip forward.
    GlassFlexTransform flex[3] = {};
    Material::Glow::GlowValues glow[3] = {};
    // How far each prominent button is pressed, 0 to 1 (AVDesktopButton's isDepressed, its symbol scaled towards
    // PlayerPressedScale): skip back, play, skip forward, full screen, the volume's button, the playback speed, the subtitles.
    double pressed[7] = {};
};
// A prominent button's symbol while pressed: 0.75 of its size about its middle, reached and left in 0.1 s on easeOut.
inline constexpr double PlayerPressedScale = 0.75;
inline constexpr double PlayerPressDuration = 0.1;
struct PlayerControlsScene {
    PlayerControlsLayout layout;
    std::vector<ControlOverlay> parts;
    std::vector<ControlGlass> glasses;
    // The glows over the transport buttons' glasses, and the buttons' symbols over the glows.
    struct Glow {
        Rect frame;
        double cornerRadius = 0.0;
        Material::Glow::GlowValues values;
    };
    std::vector<Glow> glows;
    std::vector<ControlOverlay> symbols;
};
// `measure` sizes the time labels; without one they are not drawn.
PlayerControlsScene MakePlayerControls(const PlayerControlsModel& model, Size body, double scale, const LabelMeasure* measure);

// The controls' fade in and away: 0.25 s, NSAnimationContext's duration with none set. No timing function is set on the group
// (linear); whether the view's default animation takes kCAMediaTimingFunctionDefault is not read.
inline constexpr double PlayerControlsFadeDuration = 0.25;

// The transport buttons' fade while the scrubber is held and after: 0.25 s on easeInEaseOut (ProgressIndicator.h's points).
inline constexpr double PlayerScrubFadeDuration = 0.25;
// The seconds a skip button moves the film by.
inline constexpr double PlayerSkipSeconds = 15.0;

// A playback speed and its numeric name ("1.5\xC3\x97": the rate in decimal style with at most two fraction digits, then the sign).
struct PlayerSpeed {
    double rate = 1.0;
    std::string title;
};
std::string PlayerSpeedTitle(double rate);
// The system's speeds, in the menu's order: 2, 1.5, 1.25, 1, 0.5.
const std::vector<PlayerSpeed>& PlayerSystemSpeeds();
// The speed button's menu: the system's speeds, the active one checked and placed over the button; an active speed that is not one
// of them is shown last, checked and not to be chosen. `choose` is called with the speed taken.
MenuRequest PlayerSpeedMenu(double active, const Rect& button, std::function<void(double)> choose);

// What a subtitles menu is made of: the tracks by the names shown, the one shown (none: off), and the one "On" brings back.
struct SubtitleChoices {
    std::vector<std::string> tracks;
    std::optional<std::size_t> shown, restored;
    // The system's caption profiles by the names shown, and the active one; `chooseStyle` is called with the one taken.
    std::vector<std::string> styles = {};
    std::size_t style = 0;
    std::function<void(std::size_t)> chooseStyle = {};
    std::function<void()> manageStyles = {};
};
// The menu's rows (AVKit's and the TV app's hold the same ones): On, Off, a separator and "Language", a submenu of the tracks, and with
// styles "Style", a submenu of them, a separator and "Manage Styles" (the system's settings on macOS; left out with nothing to open).
// `choose` is called with the track taken, none for Off.
std::vector<MenuItem> SubtitleRows(const SubtitleChoices& choices, std::function<void(std::optional<std::size_t>)> choose);
// The subtitles button's menu.
MenuRequest PlayerSubtitlesMenu(const SubtitleChoices& choices, const Rect& button, std::function<void(std::optional<std::size_t>)> choose);

// When the controls show (AVDesktopPlayerViewContentView, the policy that hides them): the pointer moving inside shows them for
// 3 seconds, the pointer over them or a scrub holds them, the pointer leaving hides them. The click's toggle is not here (its
// count and temporary timer are read in part only).
class PlayerControlsVisibility {
public:
    // The pointer came in or moved inside, at `now` (seconds).
    void PointerMoved(double now);
    void PointerExited();
    void SetPointerOverControls(bool over) { overControls_ = over; }
    void SetScrubbing(bool scrubbing) { scrubbing_ = scrubbing; }
    // The timer's expiry, if `now` has passed it.
    void Advance(double now);
    bool Shown() const { return moving_ || overControls_ || scrubbing_; }
    // When Advance next changes something, if ever.
    std::optional<double> Deadline() const { return deadline_; }

private:
    bool moving_ = false, overControls_ = false, scrubbing_ = false;
    std::optional<double> deadline_;
};

} // namespace Glassier::Components
