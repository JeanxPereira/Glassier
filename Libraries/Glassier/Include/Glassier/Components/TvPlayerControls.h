#pragma once

// The macOS TV app's player controls (26B131; Notes: AVKit\TvPlayer26B131.md, TvPlayerControls26B131.md): SwiftMedia's
// PlayerControls_macOS over a film, not AVPlayerView's. A VStack of the upper HUD (the display-mode platter at the left, the
// volume at the right), the transport buttons in the middle and the lower HUD (the auxiliary platter over the timeline in a glass
// capsule). Every glass is
// the avplayer variant, which resolves to the clear recipe; the whole film is dimmed black at 0.4 under the controls. The sizes
// come from a description chosen by the view's size (MediaControlsLayout).
//
// Not here, each unread or without a consumer yet: the previous and next buttons (shown by a condition taken to be a queue), the
// picture in picture and route items, the title's second line (it is drawn on one, cut at its width without an ellipsis) and the
// subtitle over it (a film's iTunes subtitle tag), the symbols
// beside the titles of the More menu, the order the speed menu shows its speeds in (taken as the list's), the 1 pt borders the system slider leaves undrawn, the volume symbol's variable value and its hierarchical
// second colour (drawn whole and white), how the scrim goes from its flat stop to its ramp (taken as the stops moving), the
// pointer hidden with the controls in full screen, which of the button's two states drives the scale and which the tint (taken
// in their order),
//
// Both sliders are the system's Slider tinted white (the timeline's of the three bodies by feature flag, taken as the one for
// glass controls and SidecarQFA, both FeatureComplete in the build's lists; what the flags answer at run time is not read).
// the colour scheme the glass resolves in (taken dark), what the glass's medium size changes, the live film's parts.
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/PlayerControls.h>
#include <Glassier/Components/SliderKnobMotion.h>
#include <Glassier/Types.h>

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Components {

// MediaControlsLayoutSize of a view's size: 0 to 4.
int TvControlsSize(Size view);

// The description of a size: none of an optional part where it is absent.
struct TvControlsDescription {
    struct Button {
        double side = 0.0;       // width and height
        double fontSize = 0.0;
    };
    std::optional<double> upperPadding;   // upperHUD.horizontalPadding
    std::optional<double> lowerPadding;   // lowerHUD.horizontalPadding
    double lowerBottom = 0.0;             // lowerHUD.bottomPadding
    std::optional<Button> skip;           // skipButtons, at the medium weight
    std::optional<Button> play;           // playButton, at the semibold weight
    double gap = 0.0;                     // playButton.horizontalSpacing
    double timelineVertical = 0.0;        // timeline.glassPadding's top and bottom; 16 at the sides
    bool volume = false, volumeSlider = false;   // volumeControl: none, compact (the symbol alone), full
    double itemFontSize = 15.0;           // toolbarItem.fontSize
    double platterHeight = 36.0;          // toolbarItem.platterHeight
    double itemSide = 26.0;               // a toolbar item's minimum width and height
    double innerMargin = 9.0;             // toolbarItem.innerMargin, between a platter's items
    double titleFontSize = 0.0;           // title.font's size, semibold; 0 where the title is not shown
    bool topRow = false;                  // lowerHUD.isTopRowVisible
    bool auxiliary = false, auxiliaryFull = false;   // auxiliaryMenu: none, compact (the More menu), full (the items)
};
TvControlsDescription TvControlsDescriptionOf(int size);

// MediaToolbarPlatterLayout: a platter around content of a width. No wider than its height it is a circle; else 7 at each side.
Size TvPlatterSize(double contentWidth, double height);

// MediaToolbarHoverShape: the capsule a toolbar item fills when the pointer is over it or presses it, the platter's height and,
// about the item's middle, that width or the item's and 7 at each side if the item is wider.
Rect TvItemHoverFrame(const Rect& item, double platterHeight);
// The white of that fill (MediaToolbarItemButtonStyle), each change on easeInOut.
inline constexpr double TvItemHoverFill = 0.1, TvItemPressedFill = 0.2;
inline constexpr double TvItemFillDuration = 0.15;

// PlaybackSpeed.defaultSpeeds, and a speed's title: a decimal of one or two fraction digits, then the multiplication sign.
const std::vector<double>& TvDefaultSpeeds();
std::string TvSpeedTitle(double rate);
// The playback speed menu under its button: the speeds, the active one checked.
MenuRequest TvSpeedMenu(double active, const Rect& button, std::function<void(double)> choose);
// The audio menu under its button: one row for each sound track by its name, the one heard checked.
MenuRequest TvAudioMenu(const std::vector<std::string>& tracks, std::size_t heard, const Rect& button, std::function<void(std::size_t)> choose);
// The subtitles menu under its button: its title and SubtitleRows.
MenuRequest TvSubtitlesMenu(const SubtitleChoices& choices, const Rect& button, std::function<void(std::optional<std::size_t>)> choose);
// The More menu of the compact size under its button: "Subtitles" (with subtitles), "Audio" (with sound tracks) and "Playback Speed",
// each a submenu.
MenuRequest TvMoreMenu(const std::vector<std::string>& tracks, std::size_t heard, double active, const Rect& button, std::function<void(std::size_t)> chooseTrack,
                       std::function<void(double)> chooseSpeed, const SubtitleChoices& subtitles = {}, std::function<void(std::optional<std::size_t>)> chooseSubtitles = {});

// The timeline's labels: the elapsed time and the remaining one (a left-to-right mark, a hyphen, the time; "--:--" at none),
// minutes and seconds under an hour, hours before them from it, each field of two digits.
std::string TvTimeString(double seconds);
std::string TvRemainingString(double elapsed, double duration);

inline constexpr double TvSkipSeconds = 10.0;
// The controls' fade (easeInOut) and the delay that hides them while the film plays.
inline constexpr double TvControlsFadeDuration = 0.25;
inline constexpr double TvControlsHideDelay = 2.0;
// A pointer shows the controls once it has moved by more than this from where it was last seen.
inline constexpr double TvPointerMoveThreshold = 3.0;
// The scale of a transport button's glass while pressed (CircularGlassButtonConstants), under the glass's flex: the press on a spring
// of duration 0.4 and no bounce, the release on 0.7 with a bounce of 0.4. The white over the glass and the scale of its symbol are
// only where the glass does not flex (SwiftUI's flexiGlassMacOS off).
inline constexpr double TvPressedScale = 0.9;
inline constexpr double TvPressDuration = 0.4, TvReleaseDuration = 0.7, TvReleaseBounce = 0.4;
// The volume slider's and the timeline bar's frame; the slider in it is the system's, at the regular size.
inline constexpr double TvVolumeSliderWidth = 120.0;
inline constexpr double TvSliderHeight = 13.0;
// While the timeline is scrubbed the upper HUD and the lower one's first row fade away, on easeInOut.
inline constexpr double TvScrubFadeDuration = 0.5;

struct TvControlsLayout {
    int size = 0;
    TvControlsDescription description;
    Rect skipBack, play, skipForward;     // the glass circles, empty where absent
    Rect displayMode, fullScreen;         // the platter and its item
    Rect volume, volumeSymbol, volumeSlider, volumeThumb;
    // The lower HUD's first row: the platter and its items, the audio one (with sound tracks) before the speed one; compact, More
    // alone, in the speed item's place.
    Rect auxiliary, audioItem, speedItem;
    Rect chaptersItem;                    // list.bullet, the platter's first item, with chapters and the full items only
    Rect subtitlesItem;                   // captions.bubble, after it, with subtitles and the full items only
    Rect title;                           // the film's title, leading that row at the largest size
    std::vector<ControlOverlay> titleLines;   // its lines, two at the most, opaque
    Rect timeline;                        // the capsule
    Rect elapsed, remaining;              // the labels
    Rect bar, thumb;                      // the slider's frame and its knob
};
struct TvControlsModel {
    bool playing = false;
    double value = 0.0;      // the played part, 0 to 1
    double length = 0.0;     // the film's, in seconds
    double opacity = 1.0;    // the whole fading in or away
    double scrubbing = 0.0;  // the timeline being scrubbed, 0 to 1
    // The sliders' knobs, the timeline's then the volume's: held, and the pose its motion gives (SliderKnobMotion).
    bool knobPressed[2] = {};
    SliderKnobPose knobPose[2] = {};
    double top = 0.0;        // the safe area's top
    bool fullScreen = false;
    bool sound = false;
    double volume = 1.0;
    bool muted = false;
    // How far each transport button's glass is pressed, 0 to 1, in the order skip back, play, skip forward.
    double pressedScale[3] = {};
    // The interactive glasses' flex and glow now (GlassInteraction over each one's frame): the transport buttons' in that order, the
    // full screen item's platter, the auxiliary items'.
    GlassFlexTransform flex[5] = {};
    Material::Glow::GlowValues glow[5] = {};
    // The white over a toolbar item, 0 to TvItemPressedFill: the full screen item, the audio one, the speed one (or More).
    // The fourth is the chapters item's, the fifth the subtitles one's.
    double itemFill[5] = {};
    bool chapters = false;    // the film has chapters (the chapter collection is not empty)
    bool subtitles = false;   // the film has subtitles to choose from (subtitleLanguageOptions is not empty)
    bool tracks = false;      // the film has sound tracks to choose from (audioOptions is not empty)
    std::string title;        // the film's title tag, empty without one
};
struct TvControlsScene {
    TvControlsLayout layout;
    std::vector<ControlOverlay> parts;     // the scrim, under the glasses
    std::vector<ControlGlass> glasses;
    // The glows over the interactive glasses, and what those glasses hold over the glows.
    std::vector<PlayerControlsScene::Glow> glows;
    std::vector<ControlOverlay> symbols;
};
// What the title is broken into lines with; without a measure there is no title.
struct TvTextMeasure {
    const LabelMeasure* measure = nullptr;
    double scale = 1.0;
};
TvControlsLayout LayoutTvControls(Size body, const TvControlsModel& model, double elapsedWidth, double remainingWidth, double fullScreenWidth, double volumeSymbolWidth,
                                  double speedWidth, double audioWidth = 0.0, TvTextMeasure text = {}, double chaptersWidth = 0.0, double subtitlesWidth = 0.0);
TvControlsScene MakeTvControls(const TvControlsModel& model, Size body, double scale, const LabelMeasure* measure);

// ChaptersPopover and ChapterMenuRow (AVKit\TvPlayerChapters26B131.md 1): a plain list of the chapters in a popover that points at the
// chapters item's top middle, each row a 16:9 thumbnail's frame (empty without a picture), the title in the subheadline semibold over
// its start in the subheadline, secondary; a divider under every row but the last, from the text's leading; the row under the pointer
// filled with the accent colour. A click seeks to the chapter's start and closes the popover.
struct TvChapter {
    std::string title;
    double start = 0.0;   // seconds
    // Chapter.image, stretched over the thumbnail's frame; nothing is drawn there without one. `imageKey` names the picture.
    std::shared_ptr<const Image> image = {};
    std::string imageKey = {};
};
// The thumbnail's frame: 40 x 16 / 9 by 40.
inline constexpr Size TvChapterThumbnail{40.0 * 16.0 / 9.0, 40.0};
struct TvChaptersLayout {
    Size content;          // the popover's content: the list's frame and 8 about it
    Rect list;             // the list's frame in the content
    double rowsHeight = 0.0;   // every row and divider; more than the list's height scrolls
    double widest = 0.0;   // the widest text column
};
// Duration.formatted(.time(pattern:)): minuteSecond under an hour, hourMinuteSecond from it.
std::string TvChapterTime(double seconds);
TvChaptersLayout LayoutTvChapters(std::span<const TvChapter> chapters, const LabelMeasure& measure, double scale);
// The row at a point of the content, with the list scrolled by `scroll`; -1 for none.
int TvChapterAt(const TvChaptersLayout& layout, std::size_t count, Point at, double scroll);
// A row's label (the Button's frame: the list's width by 40) in the space `origin` is the content's top-left of.
Rect TvChapterLabelFrame(const TvChaptersLayout& layout, std::size_t row, Point origin, double scroll);
// The parts, in the space `origin` is the content's top-left of, under the popover's scheme.
std::vector<ControlOverlay> TvChaptersParts(std::span<const TvChapter> chapters, const TvChaptersLayout& layout, Point origin, double scroll, int hovered,
                                            Appearance appearance, const LabelMeasure& measure, double scale);

// What a slider's knob motion is stepped with: the knob's frame at rest and whether it is held.
SliderKnobInput TvKnobInput(const Rect& knob, bool pressed);

// The slider's value for a pointer at `x` holding the thumb `grab` from its left edge.
double TvSliderValue(const Rect& bar, double x, double grab);

// When the controls show (PlayerViewModelAVPlayer, MediaPlayerControlsVisibilityModifier): a pointer that moved shows them; they
// hide after the delay only while the film plays and nothing holds them; the pointer leaving hides them.
class TvControlsVisibility {
public:
    void PointerMoved(Point at, double now, bool playing);
    void PointerExited();
    // A key shows them as a pointer's move does.
    void Show(double now, bool playing);
    // The film began or stopped playing, or something began or stopped holding the controls: the timer follows.
    void SetPlaying(bool playing, double now);
    void SetHeld(bool held, double now);
    void Advance(double now);
    bool Shown() const { return shown_; }
    std::optional<double> Deadline() const { return deadline_; }

private:
    void Arm(double now);
    bool shown_ = false, playing_ = false, held_ = false;
    std::optional<Point> last_;
    std::optional<double> deadline_;
};

} // namespace Glassier::Components
