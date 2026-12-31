#include <Glassier/Components/TvPlayerControls.h>

#include <Glassier/Components/GlassFlexGeometry.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Slider.h>
#include <Glassier/Components/SliderScene.h>
#include <Glassier/Components/SliderMetrics.h>
#include <Glassier/Components/ViewTree.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <memory>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

constexpr Color White{1.0f, 1.0f, 1.0f, 1.0f};
constexpr double PlatterInset = 7.0;
constexpr double TimelineSide = 16.0;
constexpr double TimelineSpacing = 8.0;
constexpr double LabelSize = 10.0, LabelLine = 13.0;   // Font.caption on the Mac
constexpr double VolumeLeading = 15.0, VolumeTrailing = 10.0, VolumeSpacing = 10.0;
constexpr double DimOpacity = 0.4;
constexpr double TopRowSpacing = 15.0;   // the lower HUD's spacer between its rows
constexpr double TitleMaxWidth = 480.0;

//@own: the clear glass of a capsule at a frame in points, dark
GlassShape ClearGlass(const Rect& frame, double scale) {
    namespace R = Material::Recipe;
    GlassShape shape;
    shape.configuration.Variant = R::GlassVariant::Clear;
    shape.configuration.Appearance = R::GlassAppearance::Dark;
    shape.configuration.Width = frame.width;
    shape.configuration.Height = frame.height;
    shape.configuration.CornerRadius = std::min(frame.width, frame.height) * 0.5;
    // Every glass of the controls is .size(.medium): the recipe resolves at that size's metrics, whatever the shape's own.
    shape.configuration.Metrics = R::GlassSizeMedium;
    shape.x = frame.x * scale, shape.y = frame.y * scale, shape.scale = scale;
    return shape;
}

//@own: a frame scaled about its middle
Rect Scaled(const Rect& r, double by) {
    return {r.x + r.width * (1.0 - by) * 0.5, r.y + r.height * (1.0 - by) * 0.5, r.width * by, r.height * by};
}

//@own: the system slider's knob at the regular size, along the axis and across it
Size Knob() {
    return {SliderKnobLength(MacSizeClass::Medium, false), SliderBreadth(MacSizeClass::Medium, false)};
}

//@own: the knob's frame in a slider's frame, about the frame's middle line
Rect KnobIn(const Rect& slider, double value) {
    const Size knob = Knob();
    return {slider.x + SliderKnobCenter(std::clamp(value, 0.0, 1.0), slider.width, knob.width) - knob.width * 0.5, slider.y + (slider.height - knob.height) * 0.5, knob.width,
            knob.height};
}

//@own: the system slider in a frame, its tint white: the track and the fill as overlays, the knob by its pose (glass while held)
std::optional<ControlGlass> AppendSlider(std::vector<ControlOverlay>& out, const Rect& frame, double value, double opacity, bool pressed, const SliderKnobPose& pose,
                                         double scale, const std::vector<DropShadow>& shadow) {
    SliderDrawing drawing;
    drawing.value = std::clamp(value, 0.0, 1.0);
    drawing.appearance = Appearance::Dark;
    drawing.interaction = pressed ? InteractionState::Pressed : InteractionState::Idle;
    const Size size{frame.width, Knob().height};
    const double y = frame.y + (frame.height - size.height) * 0.5;
    int fill = 0;
    for (const SliderPart& part : SliderParts(drawing, size)) {
        if (part.kind != SliderPart::Kind::Track && part.kind != SliderPart::Kind::Fill) continue;
        // The fill's first and third layers are the tint: white here (tint(Color.white)).
        const bool tint = part.kind == SliderPart::Kind::Fill && fill++ % 2 == 0;
        if (!part.color || part.opacity <= 0.0) continue;
        ControlOverlay overlay;
        overlay.frame = {frame.x + part.frame.x, y + part.frame.y, part.frame.width, part.frame.height};
        overlay.cornerRadius = part.cornerRadius, overlay.continuous = true;
        overlay.color = tint ? Color{1.0f, 1.0f, 1.0f, part.color->a} : *part.color;
        overlay.opacity = part.opacity * opacity;
        // The view's shadow falls from what it draws opaque: the fill's first layer and the knob.
        if (tint && fill == 1) overlay.shadows = shadow;
        if (overlay.color.a > 0.0f) out.push_back(std::move(overlay));
    }
    // The knob (GenericKnob): the white capsule at rest, the glass grown by 1.25 while held.
    SliderKnob knob;
    knob.input = TvKnobInput(KnobIn(frame, value), pressed);
    knob.rest = Knob(), knob.appearance = Appearance::Dark;
    SliderKnobLook look = SliderKnobLookOf(knob, pose, scale);
    if (look.opaque) {
        look.opaque->opacity *= opacity;
        look.opaque->shadows.insert(look.opaque->shadows.end(), shadow.begin(), shadow.end());
        out.push_back(std::move(*look.opaque));
    }
    if (look.glass) {
        look.glass->opacity = opacity;
        if (look.glass->over) look.glass->over->opacity *= opacity;
    }
    return look.glass;
}

//@own: the scrim's picture, a column of black: the flat stop at rest, the ramp while the timeline is scrubbed
std::shared_ptr<const Image> Scrim(int step, int steps) {
    // PlayerControlsGradient (sub_2B605F7C0), top to bottom: one stop of black at 0.4; scrubbed, clear at 0, clear at 0.6, black
    // at 0.4 at 1. Between the two the stops are taken to move (the flat one as three alike).
    constexpr int Rows = 256;
    const double t = static_cast<double>(step) / steps, upper = DimOpacity * (1.0 - t);
    auto image = std::make_shared<Image>(Image::Make(1, Rows));
    for (int row = 0; row < Rows; ++row) {
        const double at = (row + 0.5) / Rows;
        const double alpha = at <= 0.6 ? upper : upper + (DimOpacity - upper) * (at - 0.6) / 0.4;
        image->rgba[static_cast<std::size_t>(row) * 4 + 3] = static_cast<float>(alpha);
    }
    return image;
}

} // namespace

//@re D _SwiftMedia_SwiftUI sub_2B5FDCE20
int TvControlsSize(Size view) {
    if (view.width < 150.0 || view.height < 80.0) return 0;
    if (view.width < 250.0 || view.height < 170.0) return 1;
    if (view.width < 360.0 || view.height < 240.0) return 2;
    if (view.height < 320.0 || view.width < 500.0) return 3;
    return 4;
}

//@re D _SwiftMedia_SwiftUI sub_2B6087DB4
TvControlsDescription TvControlsDescriptionOf(int size) {
    TvControlsDescription d;
    switch (size) {
    case 1:
        d.play = {60.0, 24.0}, d.gap = 16.0;
        break;
    case 2:
        d.upperPadding = 8.0, d.lowerPadding = 8.0, d.lowerBottom = 16.0;
        d.skip = {40.0, 15.0}, d.play = {60.0, 24.0}, d.gap = 16.0;
        d.timelineVertical = 8.0, d.volume = true;
        d.itemFontSize = 11.0, d.platterHeight = 28.0, d.itemSide = 20.0, d.innerMargin = 5.0;
        break;
    case 3:
        d.upperPadding = 12.0, d.lowerPadding = 12.0, d.lowerBottom = 20.0;
        d.skip = {48.0, 17.0}, d.play = {80.0, 28.0}, d.gap = 48.0;
        d.timelineVertical = 10.0, d.volume = true, d.volumeSlider = true;
        d.itemFontSize = 13.0;
        d.topRow = true, d.auxiliary = true;
        break;
    case 4:
        d.upperPadding = 16.0, d.lowerPadding = 16.0, d.lowerBottom = 28.0;
        d.skip = {64.0, 22.0}, d.play = {96.0, 36.0}, d.gap = 56.0;
        d.timelineVertical = 10.0, d.volume = true, d.volumeSlider = true;
        d.topRow = true, d.auxiliary = true, d.auxiliaryFull = true;
        d.titleFontSize = 26.0;   // title.font: largeTitle (26 on the Mac), semibold
        break;
    default:
        break;
    }
    return d;
}

//@re D _SwiftMedia_SwiftUI sub_2B5F990F8
Size TvPlatterSize(double contentWidth, double height) {
    return {contentWidth <= height ? height : contentWidth + PlatterInset * 2.0, height};
}

//@re D _SwiftMedia_SwiftUI sub_2B5F98780
Rect TvItemHoverFrame(const Rect& item, double platterHeight) {
    const double width = item.width > platterHeight ? item.width + PlatterInset * 2.0 : platterHeight;
    return {item.x + (item.width - width) * 0.5, item.y + (item.height - platterHeight) * 0.5, width, platterHeight};
}

//@re D SwiftMedia PlaybackSpeed.defaultSpeeds
const std::vector<double>& TvDefaultSpeeds() {
    static const std::vector<double> speeds = {0.5, 1.0, 1.25, 1.5, 2.0};
    return speeds;
}

//@re D _SwiftMedia_SwiftUI sub_2B5F9233C
std::string TvSpeedTitle(double rate) {
    // NSNumberFormatter, decimal, one fraction digit at least and two at most.
    char text[32];
    std::snprintf(text, sizeof text, "%.2f", rate);
    std::string title = text;
    if (title.back() == '0') title.pop_back();
    return title + "\xC3\x97";
}

//@own: the speeds as menu rows, the active one checked (a Toggle that is on), the others buttons
std::vector<MenuItem> SpeedRows(double active, std::function<void(double)> choose) {
    std::vector<MenuItem> rows;
    for (const double rate : TvDefaultSpeeds()) {
        MenuItem item;
        item.title = TvSpeedTitle(rate);
        item.checked = rate == active;
        item.action = [choose, rate] { choose(rate); };
        rows.push_back(std::move(item));
    }
    return rows;
}

//@own: the sound tracks as menu rows, the one heard checked
std::vector<MenuItem> TrackRows(const std::vector<std::string>& tracks, std::size_t heard, std::function<void(std::size_t)> choose) {
    std::vector<MenuItem> rows;
    for (std::size_t i = 0; i < tracks.size(); ++i) {
        MenuItem item;
        item.title = tracks[i];
        item.checked = i == heard;
        item.action = [choose, i] { choose(i); };
        rows.push_back(std::move(item));
    }
    return rows;
}

//@own: a pull-down menu's request under a button
MenuRequest Under(const Rect& button, std::vector<MenuItem> items) {
    MenuRequest request;
    request.items = std::move(items);
    request.below = button;
    request.at = {button.x, button.y + button.height};
    return request;
}

//@re D _SwiftMedia_SwiftUI sub_2B5F917B4
MenuRequest TvSpeedMenu(double active, const Rect& button, std::function<void(double)> choose) {
    return Under(button, SpeedRows(active, std::move(choose)));
}

//@re D _SwiftMedia_SwiftUI sub_2B60B0BE4
MenuRequest TvAudioMenu(const std::vector<std::string>& tracks, std::size_t heard, const Rect& button, std::function<void(std::size_t)> choose) {
    // A flat ForEach over audioOptions: no section, no Off.
    return Under(button, TrackRows(tracks, heard, std::move(choose)));
}

//@re D _SwiftMedia_SwiftUI sub_2B609D6FC
std::vector<MenuItem> LegibleRows(const SubtitleChoices& choices, std::function<void(std::optional<std::size_t>)> choose) {
    // The menu's title, a Text among its rows, then the rows AVKit's menu has.
    std::vector<MenuItem> rows = SubtitleRows(choices, std::move(choose));
    MenuItem title;
    title.title = "Subtitles"_localized, title.enabled = false;
    rows.insert(rows.begin(), std::move(title));
    return rows;
}

//@re D _SwiftMedia_SwiftUI sub_2B609D6FC
MenuRequest TvSubtitlesMenu(const SubtitleChoices& choices, const Rect& button, std::function<void(std::optional<std::size_t>)> choose) {
    return Under(button, LegibleRows(choices, std::move(choose)));
}

//@re D _SwiftMedia_SwiftUI sub_2B60B2D94
MenuRequest TvMoreMenu(const std::vector<std::string>& tracks, std::size_t heard, double active, const Rect& button, std::function<void(std::size_t)> chooseTrack,
                       std::function<void(double)> chooseSpeed, const SubtitleChoices& subtitles, std::function<void(std::optional<std::size_t>)> chooseSubtitles) {
    // Chapters, Subtitles, Audio, Playback Speed: the ones with content, each of the last three a submenu.
    std::vector<MenuItem> items;
    if (!subtitles.tracks.empty()) {
        MenuItem legible;
        legible.title = "Subtitles"_localized;
        legible.submenu = LegibleRows(subtitles, std::move(chooseSubtitles));
        items.push_back(std::move(legible));
    }
    if (!tracks.empty()) {
        MenuItem audio;
        audio.title = "Audio"_localized;
        audio.submenu = TrackRows(tracks, heard, std::move(chooseTrack));
        items.push_back(std::move(audio));
    }
    MenuItem speed;
    speed.title = "Playback Speed"_localized;
    speed.submenu = SpeedRows(active, std::move(chooseSpeed));
    items.push_back(std::move(speed));
    return Under(button, std::move(items));
}

//@re D _SwiftMedia_SwiftUI sub_2B60AA7E8
std::string TvTimeString(double seconds) {
    // NSDateComponentsFormatter, positional, padded with zeros: minutes and seconds under 3600 s, hours before them from it.
    const unsigned long long whole = static_cast<unsigned long long>(std::max(seconds, 0.0));
    char text[40];
    if (whole >= 3600) std::snprintf(text, sizeof text, "%02llu:%02llu:%02llu", whole / 3600, whole % 3600 / 60, whole % 60);
    else std::snprintf(text, sizeof text, "%02llu:%02llu", whole / 60, whole % 60);
    return text;
}

//@re D _SwiftMedia_SwiftUI sub_2B60AAB2C
std::string TvRemainingString(double elapsed, double duration) {
    const double remaining = duration >= elapsed && duration > 0.0 ? duration - elapsed : 0.0;
    if (remaining == 0.0) return "--:--";
    return "\xE2\x80\x8E-" + TvTimeString(remaining);
}

//@own: the knob's flexInteraction as the system slider sets it (MacLinearSliderKnob.body), on a knob's frame
SliderKnobInput TvKnobInput(const Rect& knob, bool pressed) {
    SliderKnobInput input;
    input.pressed = pressed, input.view = knob;
    input.flex.settings = GlassFlexSettingsOf(GlassFlexVariant::LiquidLens, {knob.width, knob.height});
    input.flex.activation = pressed ? FlexActivation::AlwaysActive : FlexActivation::Inactive;
    input.flex.movementSource = pressed;
    return input;
}

//@own: the drag's position solved for the value, the thumb's middle between its half-lengths (SliderKnobCenter)
double TvSliderValue(const Rect& bar, double x, double grab) {
    const double run = bar.width - Knob().width;
    return run > 0.0 ? std::clamp((x - grab - bar.x) / run, 0.0, 1.0) : 0.0;
}

namespace {

using Runtime::Alignment;
using Runtime::Element;
using Runtime::HStack;
using Runtime::VStack;

constexpr double Endless = std::numeric_limits<double>::infinity();

// MediaToolbarPlatterLayout: its content in the middle of the platter's size.
class PlatterLayout final : public Runtime::LayoutSpec {
public:
    explicit PlatterLayout(double height) : height_(height) {}
    //@re D _SwiftMedia_SwiftUI sub_2B5F990F8
    Size SizeThatFits(const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        return TvPlatterSize(children.front()->SizeThatFits({}).width, height_);
    }
    //@own: the content in the middle
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children,
                                          const Runtime::LayoutContext&) const override {
        const Size size = children.front()->SizeThatFits({});
        return {{{bounds.x + (bounds.width - size.width) * 0.5, bounds.y + (bounds.height - size.height) * 0.5, size.width, size.height}, {}}};
    }

private:
    double height_;
};

//@own: room of a size, for what is drawn there
Element Room(std::optional<double> width, std::optional<double> height) { return HStack({}, std::vector<Element>{}).Frame(width, height); }

//@own: all of the height from a least one on, the content at an end of it
Element Block(Element content, double least, Alignment alignment) {
    Runtime::FlexFrameOptions frame;
    frame.maxWidth = frame.maxHeight = Endless, frame.minHeight = least, frame.alignment = alignment;
    return std::move(content).Frame(frame);
}

//@own: a toolbar item, its symbol in the least of a side
Element Item(double symbol, double side, const char* id) {
    Runtime::FlexFrameOptions least;
    least.minWidth = side, least.minHeight = side;
    return Room(symbol, side).Frame(least).Id(id);
}

//@own: a platter around its items
Element Platter(Element items, double height, const char* id) {
    return Runtime::CustomLayout(std::make_shared<PlatterLayout>(height), {std::move(items)}).Id(id);
}

// What the texts and the symbols of the controls measure.
struct TvWidths {
    double elapsed, remaining, fullScreen, volume, speed, audio, chapters, subtitles;
    bool operator==(const TvWidths&) const = default;
};

// Where the views are, and the title's lines.
struct TvPlaces {
    std::map<std::string, Rect> frames;
    std::vector<ControlOverlay> title;
};

// UpperHUD: HStack { DisplayModeControls; Spacer; VolumeControl }, half of its padding over it.
//@re D _SwiftMedia_SwiftUI sub_2B60AEBD0
Element UpperHud(const TvControlsDescription& d, const TvControlsModel& model, const TvWidths& widths) {
    std::vector<Element> row;
    if (widths.fullScreen > 0.0) row.push_back(Platter(Item(widths.fullScreen, d.itemSide, "fullScreen"), d.platterHeight, "displayMode"));
    row.push_back(Runtime::Spacer());
    if (d.volume && model.sound && widths.volume > 0.0) {
        // VolumeControl (sub_2B5FA37FC): full, the slider and the mute button 10 after it, in a capsule with 15 before and 10 after; compact, the
        // button alone in a circle.
        if (d.volumeSlider)
            row.push_back(HStack({.spacing = VolumeSpacing}, Room(TvVolumeSliderWidth, TvSliderHeight).Id("volumeSlider"), Room(widths.volume, d.platterHeight).Id("volumeSymbol"))
                              .Padding({0.0, VolumeLeading, 0.0, VolumeTrailing})
                              .Frame(std::nullopt, d.platterHeight)
                              .Id("volume"));
        else row.push_back(Room(d.platterHeight, d.platterHeight).Id("volumeSymbol").Frame(d.platterHeight, d.platterHeight).Id("volume"));
    }
    const double p = *d.upperPadding;
    return Block(HStack({}, std::move(row)).Padding({p * 0.5, p, 0.0, p}), 36.0, Alignment::Top());
}

// PlaybackControls: the buttons in a row.
//@re D _SwiftMedia_SwiftUI sub_2B6038838
Element Transport(const TvControlsDescription& d) {
    std::vector<Element> row;
    if (d.skip) row.push_back(Room(d.skip->side, d.skip->side).Id("skipBack"));
    if (d.play) row.push_back(Room(d.play->side, d.play->side).Id("play"));
    if (d.skip) row.push_back(Room(d.skip->side, d.skip->side).Id("skipForward"));
    return Block(HStack({.spacing = d.gap}, std::move(row)), 80.0, {});
}

// The first row: HStack(.bottom, 0) { the title's column; HStack { Spacer; AuxiliaryControls } }. The items in sub_2B60B1EB4's order: chapters,
// subtitles, audio, speed; a hidden one is out of the stack. The title no wider than 480, on two lines at the most (sub_2B608A6E4).
//@re D _SwiftMedia_SwiftUI sub_2B6089240
Element FirstRow(const TvControlsDescription& d, const TvControlsModel& model, const TvWidths& widths, bool titled) {
    std::vector<Element> items;
    if (d.auxiliaryFull && model.chapters && widths.chapters > 0.0) items.push_back(Item(widths.chapters, d.itemSide, "chapters"));
    if (d.auxiliaryFull && model.subtitles && widths.subtitles > 0.0) items.push_back(Item(widths.subtitles, d.itemSide, "subtitles"));
    if (d.auxiliaryFull && model.tracks && widths.audio > 0.0) items.push_back(Item(widths.audio, d.itemSide, "audio"));
    items.push_back(Item(widths.speed, d.itemSide, "speed"));
    std::vector<Element> row;
    if (d.titleFontSize > 0.0 && titled && !model.title.empty()) {
        ControlOverlay text;
        text.text = model.title, text.pointSize = d.titleFontSize, text.color = White, text.semibold = true;
        Runtime::FlexFrameOptions most;
        most.maxWidth = TitleMaxWidth, most.alignment = Alignment::Leading();
        row.push_back(VStack({Runtime::HorizontalAlignment::Leading, std::nullopt}, Room(std::nullopt, 8.0), TextBlock(std::move(text), {.limit = 2}).Id("title").Frame(most)));
    }
    row.push_back(HStack({}, Runtime::Spacer(), Platter(HStack({.spacing = d.innerMargin}, std::move(items)), d.platterHeight, "auxiliary")));
    return HStack({Runtime::VerticalAlignment::Bottom, 0.0}, std::move(row));
}

// LowerHUD: VStack(spacing 0) { the first row; 15; the timeline }, at the bottom. The timeline: the elapsed label, the bar and the remaining one,
// 8 between them, in a capsule padded by timeline.glassPadding (sub_2B5FEB4F0).
//@re D _SwiftMedia_SwiftUI sub_2B6088E14
Element LowerHud(const TvControlsDescription& d, const TvControlsModel& model, const TvWidths& widths, bool titled) {
    std::vector<Element> column;
    if (d.topRow && d.auxiliary && widths.speed > 0.0) column.push_back(FirstRow(d, model, widths, titled));
    column.push_back(Room(0.0, TopRowSpacing));
    Runtime::FlexFrameOptions wide;
    wide.maxWidth = Endless;
    std::vector<Element> line;
    if (widths.elapsed > 0.0) line.push_back(Room(widths.elapsed, LabelLine).Id("elapsed"));
    line.push_back(Room(std::nullopt, TvSliderHeight).Frame(wide).Id("bar"));
    if (widths.remaining > 0.0) line.push_back(Room(widths.remaining, LabelLine).Id("remaining"));
    column.push_back(HStack({.spacing = TimelineSpacing}, std::move(line)).Padding({d.timelineVertical, TimelineSide, d.timelineVertical, TimelineSide}).Id("timeline"));
    const double p = *d.lowerPadding;
    return Block(VStack({.spacing = 0.0}, std::move(column)).Padding({0.0, p, d.lowerBottom, p}), 36.0, Alignment::Bottom());
}

// PlayerControls_macOS: VStack { UpperHUD; PlaybackControls; LowerHUD } in all of the view under the safe area's top.
//@re D _SwiftMedia_SwiftUI sub_2B60515C0
TvPlaces PlacesOf(Size body, const TvControlsDescription& d, const TvControlsModel& model, const TvWidths& widths, const TvTextMeasure& text) {
    std::vector<Element> blocks;
    if (d.upperPadding) blocks.push_back(UpperHud(d, model, widths));
    blocks.push_back(Transport(d));
    if (d.lowerPadding) blocks.push_back(LowerHud(d, model, widths, text.measure != nullptr));
    HostingEnvironment environment;
    environment.appearance = Appearance::Dark, environment.displayScale = text.scale;
    // The view goes before the measure does.
    environment.measure = std::shared_ptr<const LabelMeasure>(std::shared_ptr<const void>{}, text.measure);
    const PartsView view(Block(VStack({}, std::move(blocks)), 0.0, {}).Padding({model.top, 0.0, 0.0, 0.0}), body, environment);
    TvPlaces places{view.Frames(), {}};
    // The title's lines are all that is drawn of the tree.
    std::vector<ControlGlass> glasses;
    view.Append({}, text.scale, places.title, glasses);
    return places;
}

} // namespace

// The controls are drawn each frame while they show, and their places change only with what is compared here: the last ones are kept.
//@re D _SwiftMedia_SwiftUI sub_2B6051A10
TvControlsLayout LayoutTvControls(Size body, const TvControlsModel& model, double elapsedWidth, double remainingWidth, double fullScreenWidth, double volumeSymbolWidth,
                                  double speedWidth, double audioWidth, TvTextMeasure text, double chaptersWidth, double subtitlesWidth) {
    struct Kept {
        double width, height, top;
        bool sound, tracks, chapters, subtitles;
        TvWidths widths;
        std::string title;
        const LabelMeasure* measure;
        double scale;
        bool operator==(const Kept&) const = default;
    };
    thread_local std::optional<std::pair<Kept, TvPlaces>> last;
    TvControlsLayout layout;
    layout.size = TvControlsSize(body);
    layout.description = TvControlsDescriptionOf(layout.size);
    const TvControlsDescription& d = layout.description;
    const TvWidths widths{elapsedWidth, remainingWidth, fullScreenWidth, volumeSymbolWidth, speedWidth, audioWidth, chaptersWidth, subtitlesWidth};
    const Kept now{body.width, body.height, model.top, model.sound, model.tracks, model.chapters, model.subtitles, widths, model.title, text.measure, text.scale};
    if (!last || !(last->first == now)) last.emplace(now, PlacesOf(body, d, model, widths, text));
    const std::map<std::string, Rect>& frames = last->second.frames;
    layout.titleLines = last->second.title;
    const std::pair<const char*, Rect*> places[] = {
        {"skipBack", &layout.skipBack},         {"play", &layout.play},           {"skipForward", &layout.skipForward}, {"displayMode", &layout.displayMode},
        {"fullScreen", &layout.fullScreen},     {"volume", &layout.volume},       {"volumeSymbol", &layout.volumeSymbol}, {"volumeSlider", &layout.volumeSlider},
        {"auxiliary", &layout.auxiliary},       {"audio", &layout.audioItem},     {"speed", &layout.speedItem},         {"chapters", &layout.chaptersItem},
        {"subtitles", &layout.subtitlesItem},   {"title", &layout.title},         {"timeline", &layout.timeline},       {"elapsed", &layout.elapsed},
        {"remaining", &layout.remaining},       {"bar", &layout.bar}};
    for (const auto& [id, place] : places)
        if (const auto found = frames.find(id); found != frames.end()) *place = found->second;
    if (layout.volumeSlider.width > 0.0) layout.volumeThumb = KnobIn(layout.volumeSlider, model.muted ? 0.0 : model.volume);
    if (d.lowerPadding) layout.thumb = KnobIn(layout.bar, model.value);
    return layout;
}

//@re D _SwiftMedia_SwiftUI sub_2B5F9E294
TvControlsScene MakeTvControls(const TvControlsModel& model, Size body, double scale, const LabelMeasure* measure) {
    TvControlsScene scene;
    constexpr Appearance appearance = Appearance::Dark;
    constexpr std::uint8_t MonospacedDigits = 1;
    const TvControlsDescription d = TvControlsDescriptionOf(TvControlsSize(body));

    std::string elapsedText, remainingText;
    Size elapsedSize, remainingSize;
    double fullScreenWidth = 0.0, volumeSymbolWidth = 0.0, speedWidth = 0.0, audioWidth = 0.0, chaptersWidth = 0.0, subtitlesWidth = 0.0;
    // AuxiliaryControls: full, the items' symbols; compact, the More menu's.
    const char* const speedSymbol = d.auxiliaryFull ? "speedometer"_symbol : "ellipsis"_symbol;
    if (measure != nullptr) {
        std::vector<std::string> seams;
        if (model.length > 0.0) {
            const double played = model.value * model.length;
            elapsedText = TvTimeString(played), remainingText = TvRemainingString(played, model.length);
            elapsedSize = measure->MeasureDigits(elapsedText, LabelSize, scale, MonospacedDigits, seams);
            remainingSize = measure->MeasureDigits(remainingText, LabelSize, scale, MonospacedDigits, seams);
        }
        // A toolbar item's symbol: the system font at the description's size, medium (its rounded design is not drawn).
        if (const std::optional<Size> size = measure->MeasureSymbolAt("arrow.up.left.and.arrow.down.right"_symbol, d.itemFontSize, scale, Symbol::MediumMediumScalars))
            fullScreenWidth = size->width;
        if (const std::optional<Size> size = measure->MeasureSymbolAt("speaker.wave.3.fill"_symbol, d.itemFontSize, scale, Symbol::MediumMediumScalars))
            volumeSymbolWidth = size->width;
        if (d.auxiliary) {
            if (const std::optional<Size> size = measure->MeasureSymbolAt(speedSymbol, d.itemFontSize, scale, Symbol::MediumMediumScalars)) speedWidth = size->width;
            if (const std::optional<Size> size = measure->MeasureSymbolAt("waveform"_symbol, d.itemFontSize, scale, Symbol::MediumMediumScalars)) audioWidth = size->width;
            if (const std::optional<Size> size = measure->MeasureSymbolAt("list.bullet"_symbol, d.itemFontSize, scale, Symbol::MediumMediumScalars)) chaptersWidth = size->width;
            if (const std::optional<Size> size = measure->MeasureSymbolAt("captions.bubble"_symbol, d.itemFontSize, scale, Symbol::MediumMediumScalars)) subtitlesWidth = size->width;
        }
    }
    scene.layout = LayoutTvControls(body, model, elapsedSize.width, remainingSize.width, fullScreenWidth, volumeSymbolWidth, speedWidth, audioWidth, {measure, scale}, chaptersWidth, subtitlesWidth);
    const TvControlsLayout& layout = scene.layout;
    if (model.opacity <= 0.0) return scene;

    // PlayerControlsGradient (sub_2B605F7C0), over the whole film.
    constexpr int ScrimSteps = 20;
    const int step = static_cast<int>(std::lround(std::clamp(model.scrubbing, 0.0, 1.0) * ScrimSteps));
    ControlOverlay dim;
    dim.frame = {0.0, 0.0, body.width, body.height};
    dim.opacity = model.opacity;
    dim.picture = Scrim(step, ScrimSteps), dim.pictureKey = "TvScrim" + std::to_string(step);
    scene.parts.push_back(dim);

    // An interactive glass at rest in `rest`, its shape scaled about its middle: it flexes, with its glow over it, and what it holds goes
    // with its flex.
    const auto interactive = [&](int index, const Rect& rest, double shape, double opacity) {
        const GlassFlexMatrix way = GlassFlexPathMatrix(model.flex[index], rest);
        const Rect frame = GlassFlexApplyToRect(Scaled(rest, shape), way);
        ControlGlass glass;
        glass.shape = ClearGlass(frame, scale);
        glass.opacity = opacity;
        scene.glasses.push_back(std::move(glass));
        Material::Glow::GlowValues glow = model.glow[index];
        glow.bigOpacity *= opacity, glow.littleOpacity *= opacity;
        if (glow.bigOpacity > 0.0 || glow.littleOpacity > 0.0) scene.glows.push_back({frame, std::min(frame.width, frame.height) * 0.5, glow});
        return way;
    };
    const auto hold = [&](ControlOverlay part, const GlassFlexMatrix& way) {
        const Rect frame = GlassFlexApplyToRect(part.frame, way);
        if (part.symbol.empty()) {
            const double grown = part.frame.height > 0.0 ? frame.height / part.frame.height : 1.0;
            part.frame = frame, part.cornerRadius *= grown;
        } else {
            part.frame.x = frame.x + (frame.width - part.frame.width) * 0.5, part.frame.y = frame.y + (frame.height - part.frame.height) * 0.5;
            part.zoom = std::min(way.a, way.d);
        }
        scene.symbols.push_back(std::move(part));
    };

    // The transport buttons (CircularGlassButtonModifier): the symbol white, at the large scale, the skips medium and the play semibold.
    const auto button = [&](int index, const Rect& rest, const char* symbol, double fontSize, const Symbol::GlyphScalars& weight) {
        if (rest.width <= 0.0) return;
        const GlassFlexMatrix way = interactive(index, rest, 1.0 + (TvPressedScale - 1.0) * model.pressedScale[index], model.opacity);
        ControlOverlay glyph;
        glyph.frame = rest;
        glyph.color = White, glyph.opacity = model.opacity;
        glyph.symbol = symbol, glyph.pointSize = fontSize, glyph.weight = weight;
        hold(std::move(glyph), way);
    };
    if (d.skip) button(0, layout.skipBack, "10.arrow.trianglehead.counterclockwise"_symbol, d.skip->fontSize, Symbol::LargeMediumScalars);
    if (d.play) button(1, layout.play, model.playing ? "pause.fill"_symbol : "play.fill"_symbol, d.play->fontSize, Symbol::LargeSemiboldScalars);
    if (d.skip) button(2, layout.skipForward, "10.arrow.trianglehead.clockwise"_symbol, d.skip->fontSize, Symbol::LargeMediumScalars);

    // The upper HUD and the lower one's first row fade away while the timeline is scrubbed (sub_2B5F9E294).
    const double upper = model.opacity * (1.0 - std::clamp(model.scrubbing, 0.0, 1.0));
    const auto item = [&](const Rect& frame, const char* symbol, double opacity) {
        ControlOverlay glyph;
        glyph.frame = frame;
        glyph.color = White, glyph.opacity = opacity;
        glyph.symbol = symbol, glyph.pointSize = d.itemFontSize, glyph.weight = Symbol::MediumMediumScalars;
        return glyph;
    };
    // A toolbar item's fill (MediaToolbarItemButtonStyle): white in MediaToolbarHoverShape, under the symbol.
    const auto fill = [&](const Rect& frame, double white) {
        // Only the upper HUD's and the first row's items carry it.
        ControlOverlay part;
        part.frame = TvItemHoverFrame(frame, d.platterHeight), part.cornerRadius = d.platterHeight * 0.5;
        part.color = White, part.opacity = std::clamp(white, 0.0, TvItemPressedFill) * upper;
        return part;
    };

    if (layout.displayMode.width > 0.0) {
        const GlassFlexMatrix way = interactive(3, layout.displayMode, 1.0, upper);
        if (model.itemFill[0] > 0.0) hold(fill(layout.fullScreen, model.itemFill[0]), way);
        hold(item(layout.fullScreen, model.fullScreen ? "arrow.down.right.and.arrow.up.left"_symbol : "arrow.up.left.and.arrow.down.right"_symbol, upper), way);
    }
    if (layout.auxiliary.width > 0.0) {
        const GlassFlexMatrix way = interactive(4, layout.auxiliary, 1.0, upper);
        // ChaptersMenuButton: Image(systemName: "list.bullet") alone.
        if (layout.chaptersItem.width > 0.0) {
            if (model.itemFill[3] > 0.0) hold(fill(layout.chaptersItem, model.itemFill[3]), way);
            hold(item(layout.chaptersItem, "list.bullet"_symbol, upper), way);
        }
        if (layout.subtitlesItem.width > 0.0) {
            if (model.itemFill[4] > 0.0) hold(fill(layout.subtitlesItem, model.itemFill[4]), way);
            hold(item(layout.subtitlesItem, "captions.bubble"_symbol, upper), way);
        }
        if (layout.audioItem.width > 0.0) {
            if (model.itemFill[1] > 0.0) hold(fill(layout.audioItem, model.itemFill[1]), way);
            hold(item(layout.audioItem, "waveform"_symbol, upper), way);
        }
        if (model.itemFill[2] > 0.0) hold(fill(layout.speedItem, model.itemFill[2]), way);
        hold(item(layout.speedItem, speedSymbol, upper), way);
    }
    // The title: white, semibold, over the scrim.
    for (ControlOverlay line : layout.titleLines) {
        line.opacity = upper;
        scene.parts.push_back(std::move(line));
    }
    if (layout.volume.width > 0.0) {
        ControlGlass glass;
        glass.shape = ClearGlass(layout.volume, scale);
        glass.opacity = upper;
        glass.above = {item(layout.volumeSymbol, model.muted || model.volume <= 0.0 ? "speaker.slash.fill"_symbol : "speaker.wave.3.fill"_symbol, upper)};
        // The system Slider over 0 to 1 (sub_2B5FA598C), white.
        // Its shadow: black at 0.1, radius 2, 2 right and 2 up.
        std::optional<ControlGlass> knob;
        if (layout.volumeSlider.width > 0.0)
            knob = AppendSlider(glass.above, layout.volumeSlider, model.muted ? 0.0 : model.volume, upper, model.knobPressed[1], model.knobPose[1], scale,
                                {DropShadow{{0.0f, 0.0f, 0.0f, 0.1f}, 2.0, 2.0, -2.0}});
        scene.glasses.push_back(std::move(glass));
        if (knob) scene.glasses.push_back(std::move(*knob));
    }
    if (layout.timeline.width > 0.0) {
        ControlGlass glass;
        glass.shape = ClearGlass(layout.timeline, scale);
        glass.opacity = model.opacity;
        // The system Slider (sub_2B5FE4B8C), white.
        std::optional<ControlGlass> knob = AppendSlider(glass.above, layout.bar, model.value, model.opacity, model.knobPressed[0], model.knobPose[0], scale, {});
        // The labels: Font.caption, bold, the secondary style, monospaced digits.
        const auto label = [&](const std::string& text, const Rect& frame, Size size) {
            if (text.empty()) return;
            ControlOverlay part;
            part.frame = {frame.x, frame.y + (frame.height - size.height) * 0.5, size.width, size.height};
            part.color = HierarchicalColor(HierarchicalLevel::Secondary, appearance), part.opacity = model.opacity;
            part.text = text, part.pointSize = LabelSize, part.digits = MonospacedDigits, part.bold = true;
            glass.above.push_back(std::move(part));
        };
        label(elapsedText, layout.elapsed, elapsedSize);
        label(remainingText, layout.remaining, remainingSize);
        scene.glasses.push_back(std::move(glass));
        if (knob) scene.glasses.push_back(std::move(*knob));
    }
    return scene;
}

//@re D _SwiftMedia_SwiftUI sub_2B6033F74
void TvControlsVisibility::PointerMoved(Point at, double now, bool playing) {
    playing_ = playing;
    // The first point is only kept; after it, a move of more than 3 points shows the controls.
    if (!last_) {
        last_ = at;
        return;
    }
    if (std::hypot(at.x - last_->x, at.y - last_->y) <= TvPointerMoveThreshold) return;
    last_ = at;
    shown_ = true;
    Arm(now);
}

//@re D _SwiftMedia_SwiftUI sub_2B60342E8
void TvControlsVisibility::PointerExited() {
    last_.reset();
    deadline_.reset();
    if (!held_) shown_ = false;
}

//@own: sub_2B5FB4EAC from a key: shown, the timer armed
void TvControlsVisibility::Show(double now, bool playing) {
    playing_ = playing;
    shown_ = true;
    Arm(now);
}

//@own: the film's playing as the timer needs it
void TvControlsVisibility::SetPlaying(bool playing, double now) {
    if (playing == playing_) return;
    playing_ = playing;
    if (shown_) Arm(now);
}

//@own: a scrub or a menu holding the controls
void TvControlsVisibility::SetHeld(bool held, double now) {
    if (held == held_) return;
    held_ = held;
    if (held_) shown_ = true;
    Arm(now);
}

//@re D _SwiftMedia_SwiftUI sub_2B5FB4EAC
void TvControlsVisibility::Arm(double now) {
    // The task that hides them starts only while the film plays, and not while they are held.
    deadline_ = playing_ && !held_ ? std::optional<double>(now + TvControlsHideDelay) : std::nullopt;
}

//@own: the timer's expiry, if the time has passed it
void TvControlsVisibility::Advance(double now) {
    if (!deadline_ || now < *deadline_) return;
    deadline_.reset();
    shown_ = false;
}

} // namespace Glassier::Components
