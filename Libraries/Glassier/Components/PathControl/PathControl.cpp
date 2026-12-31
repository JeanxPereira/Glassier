#include <Glassier/Components/PathControl.h>

#include "Components/Primitives/PartLooks.h"
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/ColorPalettes.h>
#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ViewTree.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <numeric>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double IconStart = 6.0, IconGap = 4.0, ChevronRoom = 9.0, LastRoom = 4.0, LeastRoom = 15.0, FontSize = 13.0;
constexpr double ChevronWidth = 5.0, ChevronHeight = 7.0, ChevronHides = 14.0;
constexpr double FadeWidth = 10.0, OpenTime = 0.2;

// The heights are of the regular, small and mini sizes, the icons' sides too.
//@re D AppKit sub_18AE1FB30
double HeightOf(ControlSize size) { return size == ControlSize::Mini ? 18.0 : size == ControlSize::Small ? 20.0 : 22.0; }
//@re D AppKit sub_18AE27A9C
double IconOf(ControlSize size) { return size == ControlSize::Mini ? 12.0 : size == ControlSize::Small ? 14.0 : 16.0; }

// The arrow of a path that goes to the left.
//@own: the art's columns the other way round, made once for each art
std::shared_ptr<const Image> Flipped(const std::shared_ptr<const Image>& art) {
    static std::mutex mutex;
    static std::map<const Image*, std::shared_ptr<const Image>> made;
    const std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const Image>& flipped = made[art.get()];
    if (flipped) return flipped;
    auto image = std::make_shared<Image>(*art);
    const auto width = static_cast<std::size_t>(image->width);
    for (std::size_t y = 0; y < static_cast<std::size_t>(image->height); ++y)
        for (std::size_t x = 0; x < width; ++x) std::copy_n(&art->rgba[(y * width + x) * 4], 4, &image->rgba[(y * width + width - 1 - x) * 4]);
    return flipped = std::move(image);
}

// What one place is drawn of.
struct Place {
    PathItem item;
    Size title;
    double icon = 16.0;
    bool last = false, highlighted = false, targeted = false;
    double cap = 3.0;   // how far the capsule of a place a drag is over goes past its title
    Appearance appearance = Appearance::Light;
    std::shared_ptr<const ControlArt> art;

    //@re D AppKit sub_18AE25AEC
    double Whole() const { return IconStart + icon + IconGap + title.width + (last ? LastRoom : ChevronRoom); }
    //@re D AppKit sub_18AE25D74
    double Least() const { return std::min(icon + LeastRoom, Whole()); }

    // A title that is wider than its room is not shortened: it fades out over the last ten points.
    //@re D AppKit sub_18AE27460
    void Title(const Rect& frame, const Color& color, std::vector<ControlOverlay>& parts) const {
        const double from = frame.x + IconStart + icon + IconGap, room = frame.x + frame.width - (last ? LastRoom : ChevronRoom) - from;
        if (room <= 0.0) return;
        if (targeted) {
            const double high = title.height - 1.0;
            parts.push_back({{from - cap, frame.y + std::round((frame.height - title.height) * 0.5) + 1.0, std::min(title.width, room) + 2.0 * cap, high}, std::floor(title.height * 0.5), AlternateSelectedControlColor(AccentColor(appearance), appearance), 1.0, {}});
        }
        ControlOverlay look;
        look.frame = {from, frame.y + std::round((frame.height - title.height) * 0.5), title.width, title.height};
        look.text = item.title, look.pointSize = FontSize, look.color = targeted ? Color{1.0f, 1.0f, 1.0f, 1.0f} : color;
        if (title.width <= room + 0.01) return parts.push_back(std::move(look));
        const double fades = std::min(FadeWidth, room), solid = room - fades;
        if (solid > 0.0) look.clip = Rect{from, frame.y, solid, frame.height}, parts.push_back(look);
        const int steps = static_cast<int>(std::ceil(fades));
        for (int i = 0; i < steps; ++i) {
            look.clip = Rect{from + solid + i * fades / steps, frame.y, fades / steps, frame.height};
            look.opacity = 1.0 - (i + 0.5) / steps;
            parts.push_back(look);
        }
    }
    //@re D AppKit sub_18AE26AF8
    void Draw(const Rect& frame, double scale, bool mirrored, std::vector<ControlOverlay>& parts) const {
        Color color = BorderlessContentColor(appearance, highlighted);
        if (!item.enabled) color.a *= 0.5f;
        const Rect box{frame.x + IconStart, frame.y + std::round((frame.height - icon) * 0.5), icon, icon};
        ControlOverlay mark;
        mark.frame = box;
        if (item.image) mark.picture = item.image, mark.pictureKey = KeyOf(item.image), mark.opacity = item.enabled ? 1.0 : 0.5, parts.push_back(std::move(mark));
        else if (!item.symbol.empty()) mark.symbol = item.symbol, mark.pointSize = FontSize * icon / IconOf(ControlSize::Regular), mark.color = color, parts.push_back(std::move(mark));
        Title(frame, color, parts);
        if (last || frame.width < icon + ChevronHides || !art) return;
        const int pixels = scale > 1.0 ? 2 : 1;
        ControlOverlay arrow;
        arrow.picture = art->Template("PathLocationArrow", pixels);
        if (!arrow.picture) return;
        if (mirrored) arrow.picture = Flipped(arrow.picture);
        arrow.pictureKey = KeyOf(arrow.picture);
        arrow.frame = {frame.x + frame.width - ChevronWidth, frame.y + (frame.height - ChevronHeight) * 0.5 + 0.5, ChevronWidth, ChevronHeight};
        arrow.multiply = {color.r, color.g, color.b, 1.0f}, arrow.opacity = color.a;
        parts.push_back(std::move(arrow));
    }
};

// Where the places are: the start of each, along the way they go, and whether it can be chosen.
struct PlaceRow {
    std::vector<double> widths;
    std::vector<bool> enabled;
    double height = 0.0;
    //@own: the place at a point counted from the start of one of them
    std::optional<std::size_t> At(std::size_t from, Point point) const {
        double x = point.x;
        for (std::size_t i = 0; i < from; ++i) x += widths[i];
        if (point.y < 0.0 || point.y >= height || x < 0.0) return std::nullopt;
        for (std::size_t i = 0; i < widths.size(); x -= widths[i++])
            if (x < widths[i]) return enabled[i] ? std::optional(i) : std::nullopt;
        return std::nullopt;
    }
};

// A place's press, which goes on over the others, and the pointer over it.
class PlaceInput final : public PressInput {
public:
    using Pressed = Runtime::Binding<std::optional<std::size_t>>;
    //@own: a button that tells of the pointer too
    PlaceInput(Runtime::State<bool> highlighted, std::function<void(std::size_t)> choose, std::size_t place, std::shared_ptr<const PlaceRow> row, Pressed pressed, std::function<void(bool)> over)
        : PressInput(std::move(highlighted), [choose, place] { choose(place); }, row->enabled[place], FocusShape{{}, 4.0}), over_(std::move(over)), choose_(std::move(choose)), place_(place), row_(std::move(row)), pressed_(std::move(pressed)) {}
    //@re D AppKit sub_18AE1DBC8
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        if (phase == Runtime::PointerPhase::Move) over_(true);
        if (phase == Runtime::PointerPhase::Leave) over_(false);
        const bool down = phase == Runtime::PointerPhase::Down, up = phase == Runtime::PointerPhase::Up;
        if (down || phase == Runtime::PointerPhase::Drag) return Press(row_->At(place_, point));
        if (up || phase == Runtime::PointerPhase::Cancel) {
            const std::optional<std::size_t> at = up ? row_->At(place_, point) : std::nullopt;
            Press(std::nullopt);
            if (at) choose_(*at);
            return;
        }
        PressInput::OnPointer(phase, point, size, clicks, modifiers);
    }

private:
    //@own: another place is the one pressed
    void Press(std::optional<std::size_t> at) {
        if (pressed_.Get() != at) pressed_.Set(at);
    }
    std::function<void(bool)> over_;
    std::function<void(std::size_t)> choose_;
    std::size_t place_;
    std::shared_ptr<const PlaceRow> row_;
    Pressed pressed_;
};

//@own: a place is told as a button by its title
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    node.role = Runtime::AccessibilityRole::Button;
    node.press = Runtime::AccessibilityPress(item);
}

struct PlaceView {
    Place place;
    std::size_t number = 0;
    std::shared_ptr<const PlaceRow> row;
    PlaceInput::Pressed pressed;
    std::function<void(std::size_t)> choose;
    std::function<void(bool)> over;
    Runtime::State<bool> highlighted = false;
    //@own: a leaf that fills the width it is given
    Runtime::Element body() const {
        auto drawn = std::make_shared<Place>(place);
        drawn->highlighted = (*highlighted || pressed.Get() == number) && place.item.enabled;
        Runtime::LeafOptions leaf;
        leaf.kind = DrawnKind;
        leaf.sizing = [](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(0.0), proposal.height.value_or(0.0)}; };
        leaf.payload = std::make_shared<const DrawnLeaf>(DrawnLeaf{[drawn](const Runtime::DrawItem& item, Point origin, std::optional<double>, double scale, std::vector<ControlOverlay>& parts) {
            drawn->Draw({origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height}, scale, item.mirrored, parts);
            return false;
        }});
        leaf.input = std::make_shared<PlaceInput>(highlighted, choose, number, row, pressed, over);
        leaf.describe = Describe;
        return Runtime::Leaf(std::move(leaf)).AccessibilityLabel(place.item.title);
    }
};

struct PathControlView {
    std::vector<PathItem> items;
    PathControlOptions options;
    Runtime::State<std::optional<std::size_t>> open = std::optional<std::size_t>();
    Runtime::State<std::optional<std::size_t>> pressed = std::optional<std::size_t>(), targeted = std::optional<std::size_t>();

    //@re D AppKit sub_18AE1D92C
    void Open(std::optional<std::size_t> next) const {
        if (*open != next) Runtime::WithAnimation(Runtime::Animation::EaseInOut(OpenTime), [&] { open.Set(next); });
    }
    // From the last place, which is the one shown, to the first.
    //@re D AppKit sub_18AE1F034
    Runtime::Element PopUp() const {
        PopUpButtonView button;
        for (auto item = items.rbegin(); item != items.rend(); ++item) {
            button.titles.push_back(item->title);
            MenuItem icon;
            icon.symbol = item->symbol;
            if (item->image) icon.picture = [image = item->image] { return image; }, icon.pictureKey = KeyOf(item->image);
            button.icons.push_back(std::move(icon));
        }
        button.action = [chosen = options.chosen, count = items.size()](int which) {
            if (chosen) chosen(count - 1 - static_cast<std::size_t>(which));
        };
        return button;
    }
    //@own: a place that takes what is dropped on it
    Runtime::Element Dropping(Runtime::Element view, std::size_t i) const {
        if (!options.accepts || !options.dropped) return view;
        return std::move(view).OnDrop({
            .accepts = [accepts = options.accepts, i](const Runtime::Transfer& transfer) { return accepts(i, transfer); },
            .dropped = [dropped = options.dropped, i](const Runtime::Transfer& transfer, Point) { return dropped(i, transfer); },
            .targeted = [targeted = targeted, i](bool over) {
                if (over) targeted.Set(i);
                else if (*targeted == i) targeted.Set(std::nullopt);
            },
        });
    }
    //@own: the places in the widths the control's own gives them, cut at its edges
    Runtime::Element body() const {
        if (options.style == PathStyle::PopUp) return PopUp();
        const ControlSize size = Runtime::Env<ControlSizeKey>();
        const auto measure = Runtime::Env<LabelMeasureKey>();
        const double scale = Runtime::Env<DisplayScaleKey>(), height = HeightOf(size);
        auto places = std::make_shared<std::vector<Place>>();
        std::vector<double> whole, least;
        std::vector<std::string> seams;
        for (std::size_t i = 0; i < items.size(); ++i) {
            Place place;
            place.item = items[i], place.icon = IconOf(size), place.last = i + 1 == items.size();
            if (measure) place.title = measure->Measure(items[i].title, FontSize, scale, seams);
            place.targeted = *targeted == i, place.cap = size == ControlSize::Mini || size == ControlSize::Small ? 2.0 : 3.0;
            place.appearance = Runtime::Env<AppearanceKey>(), place.art = Runtime::Env<ControlArtKey>();
            whole.push_back(place.Whole()), least.push_back(place.Least());
            places->push_back(std::move(place));
        }
        const double all = std::accumulate(whole.begin(), whole.end(), 0.0);
        return Runtime::GeometryReader([view = *this, places, whole, least, height](const Runtime::GeometryProxy& proxy) -> Runtime::Element {
                   const std::vector<double> widths = PathWidths(whole, least, proxy.GetSize().width, *view.open);
                   auto along = std::make_shared<PlaceRow>(PlaceRow{widths, {}, height});
                   for (const Place& place : *places) along->enabled.push_back(place.item.enabled);
                   const auto choose = [chosen = view.options.chosen](std::size_t i) {
                       if (chosen) chosen(i);
                   };
                   std::vector<Runtime::Element> row;
                   for (std::size_t i = 0; i < places->size(); ++i)
                       row.push_back(view.Dropping(Runtime::Element(PlaceView{(*places)[i], i, along, view.pressed, choose, [view, i](bool over) {
                                                                                  if (over) view.Open(i);
                                                                                  else if (*view.open == i) view.Open(std::nullopt);
                                                                              }}).Frame(widths[i], height), i)
                                         .Id(std::to_string(i)));
                   return Runtime::HStack({.spacing = 0.0}, std::move(row));
               })
            .Frame(Runtime::FlexFrameOptions{.minWidth = 0.0, .idealWidth = all, .maxWidth = all, .minHeight = height, .maxHeight = height})
            .Clipped();
    }
};

} // namespace

// The middle ones, all but the first and the last two, are cut to the same width from the widest down; then the first, then the last but one.
//@re D AppKit sub_18AE1ABFC
std::vector<double> PathWidths(std::vector<double> whole, const std::vector<double>& least, double available, std::optional<std::size_t> open) {
    std::vector<double> widths = whole;
    const std::size_t count = widths.size();
    double over = std::accumulate(widths.begin(), widths.end(), 0.0) - available;
    while (over > 1e-6 && count >= 4) {
        double widest = 0.0, next = 0.0;
        for (std::size_t i = 1; i + 2 < count; ++i)
            if (widths[i] > least[i]) widest = std::max(widest, widths[i]);
        if (widest <= 0.0) break;
        std::vector<std::size_t> cut;
        for (std::size_t i = 1; i + 2 < count; ++i) {
            if (widths[i] <= least[i]) continue;
            if (widths[i] == widest) cut.push_back(i), next = std::max(next, least[i]);
            else next = std::max(next, widths[i]);
        }
        const double to = std::max(next, widest - over / static_cast<double>(cut.size()));
        for (const std::size_t i : cut) widths[i] = to;
        over -= (widest - to) * static_cast<double>(cut.size());
    }
    const auto give = [&](std::size_t i) {
        const double part = std::clamp(over, 0.0, std::max(widths[i] - least[i], 0.0));
        widths[i] -= part, over -= part;
    };
    if (count >= 2) give(0);
    if (count >= 3) give(count - 2);
    if (open && *open < count) widths[*open] = whole[*open];
    return widths;
}

//@own: see the header
Runtime::Element PathControl(std::vector<PathItem> items, std::function<void(std::size_t)> chosen) { return PathControl(std::move(items), PathControlOptions{.chosen = std::move(chosen)}); }
//@own: see the header
Runtime::Element PathControl(std::vector<PathItem> items, PathControlOptions options) { return PathControlView{std::move(items), std::move(options)}; }

} // namespace Glassier::Components
