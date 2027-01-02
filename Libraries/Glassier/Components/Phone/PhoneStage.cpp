// Addresses are UIKitCore's.
#include "PhoneStage.h"

#include "PhoneControl.h"
#include "PhoneSheet.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include <Glassier/Components/GlassEffect.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Components/Path.h>
#include <Glassier/Components/PhoneScreen.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/WindowActions.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace Glassier::Components {

using namespace Glassier::Runtime;

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();

// The scroll view in a sheet: whether it is at its top.
struct SheetScroll final : ScrollObserver {
    double top = 0.0;   // how far from it
    //@own: one that goes up and down is the sheet's
    void Tell(const ScrollGeometry& geometry, ScrollMotion) override {
        if (geometry.content.width <= geometry.container.width + 0.5) top = geometry.offset.y;
    }
};

// A sheet that is up: what its content asks, and the finger on it.
struct SheetState {
    SheetOptions options;
    SheetScreen screen;
    std::shared_ptr<SheetScroll> scroll = std::make_shared<SheetScroll>();
    SheetDrag drag;
    std::size_t stop = 0;      // the one it rests at
    double height = 0.0;       // how high its top is now
    double pointer = 0.0;      // how far down the mouse that drags it has gone
    bool known = false;        // its content has said what it asks
    bool chosen = false;       // a finger or a binding has put it at its stop
    std::function<void()> dismiss;
    std::function<void()> moved;   // `height` is another

    //@own: the large one unless the content says others
    std::vector<SheetStop> Stops() const { return SheetStops(options.detents.value_or(std::vector{PresentationDetent::Large()}), screen); }
    bool Dismisses() const { return !options.dismissDisabled.value_or(false); }

    // The tallest stop that leaves what is behind as it is; their count without one.
    //@own: of the heights the content names
    std::size_t Undimmed() const {
        const std::vector<SheetStop> stops = Stops();
        if (!options.interactiveThrough) return stops.size();
        const double through = SheetStops({*options.interactiveThrough}, screen).front().height;
        return static_cast<std::size_t>(std::ranges::find_if(stops, [&](const SheetStop& stop) { return stop.height <= through; }) - stops.begin());
    }
    SheetPlace Place(double depth) const { return PlaceSheetAt(height, Stops(), Undimmed(), options.cornerRadius, depth, screen); }

    //@re D UIKitCore -[_UISheetPresentationControllerConfiguration _setSelectedDetentIdentifier:]
    void Select(std::size_t to, const Animation& animation) {
        const std::vector<SheetStop> stops = Stops();
        stop = std::min(to, stops.size() - 1), height = stops[stop].height;
        WithAnimation(animation, [&] {
            if (moved) moved();
        });
        if (options.selection && options.selected != stops[stop].detent) options.selected = stops[stop].detent, options.selection->Set(stops[stop].detent);
    }
    // The content says other heights, or the screen is another: it is at the one its binding has, else where it was, else at the lowest.
    //@re D UIKitCore -[_UISheetPresentationControllerConfiguration _setSelectedDetentIdentifier:]
    void Settle() {
        const std::vector<SheetStop> stops = Stops();
        std::size_t to = chosen ? std::min(stop, stops.size() - 1) : stops.size() - 1;
        if (options.selected)
            for (std::size_t i = 0; i < stops.size(); ++i)
                if (stops[i].detent == *options.selected) to = i;
        stop = to;
        if (!drag.Held()) height = stops[stop].height;
    }
    //@own: the finger has it from where it is
    void Begin(double now) { drag.Begin(height, now), chosen = true; }
    //@own: see SheetPulled
    void Move(double down, double now) {
        height = SheetPulled(drag.Move(down, now), Stops(), Dismisses(), screen);
        if (moved) moved();
    }
    //@re D UIKitCore sub_18503C37C
    void End(double speed) {
        drag.End();
        const std::vector<SheetStop> stops = Stops();
        const SheetRelease goes = ReleaseSheet(height, speed, stops, Dismisses());
        if (goes.stop < stops.size()) Select(goes.stop, SheetSpring(goes.fast));
        else if (dismiss) dismiss();
    }
};

// What is over a screen: each thing presented over the one before, from whose views it comes.
struct Stage {
    struct Level {
        PhonePresented shown;
        std::shared_ptr<SheetState> sheet;   // a sheet's
        std::shared_ptr<const std::function<void()>> dismiss;
        double depth = 0.0;                  // how many tall sheets are over it
    };
    std::vector<Level> levels;
    std::function<void()> changed;
    SheetScreen screen;

    //@own: the layers are described again
    void Tell() const {
        if (changed) changed();
    }

    // What the views of the screen (0), or of a level, present now. One at a time: what shows until its view asks no more, and the next one then; what
    // was over it goes with it.
    //@own: see above
    void Follow(std::size_t over, const std::vector<PhonePresented>& wanted) {
        if (over > levels.size()) return;
        const PhonePresented* before = over < levels.size() ? &levels[over].shown : nullptr;
        const auto asks = [](const PhonePresented& p) { return p.what->asked; };
        const auto same = before ? std::ranges::find_if(wanted, [&](const PhonePresented& p) { return p.source == before->source && asks(p); }) : wanted.end();
        const auto next = same != wanted.end() ? same : std::ranges::find_if(wanted, asks);
        const bool is = next != wanted.end();
        if ((!before && !is) || (before && is && *before == *next)) return;
        if (before && is && before->source == next->source) {
            levels[over].shown = *next;
            return Tell();
        }
        const std::vector<Level> gone(levels.begin() + static_cast<std::ptrdiff_t>(over), levels.end());
        levels.resize(over);
        const bool thrown = !is && gone.front().sheet && gone.front().sheet->drag.Speed() >= 1000.0;
        if (is) {
            Level level{*next, nullptr, std::make_shared<const std::function<void()>>([shown = next->what->shown] {
                            if (shown.Get()) shown.Set(false);
                        })};
            if (next->what->kind == PresentationKind::Sheet || next->what->kind == PresentationKind::Popover) {
                level.sheet = std::make_shared<SheetState>();
                level.sheet->dismiss = *level.dismiss, level.sheet->moved = [this] { Tell(); }, level.sheet->screen = screen;
                level.sheet->Settle();
            }
            levels.push_back(std::move(level));
        }
        WithAnimation(thrown ? SheetSpring(true) : ComingAnimation(*(is ? *next : gone.front().shown).what, is), [&] { Tell(); });
        for (const Level& level : gone)
            if (level.shown.what->dismissed) level.shown.what->dismissed();
    }

    // How a presentation comes and goes.
    //@re D UIKitCore -[UITransitionView _startTransition:withDuration:]
    static Animation ComingAnimation(const Presentation& what, bool comes) {
        switch (what.kind) {
        case PresentationKind::Alert: return what.dialog ? SpringOver(comes ? 0.4937 : 0.51566, comes ? 0.8 : 0.85) : SpringOver(0.404, 1.0);
        case PresentationKind::Cover: return Animation::Spring(0.4, 1.0);
        default: return SheetSpring(false);
        }
    }
};

// What a sheet or a cover shows, in its presenting view's environment. The same as long as its view says the same.
struct Presented {
    std::shared_ptr<const Presentation> what;
    std::shared_ptr<const std::function<void()>> dismiss;
    std::shared_ptr<SheetState> sheet;
    Stage* stage;
    std::size_t level;   // what its views present is over it
    bool operator==(const Presented&) const = default;

    //@own: see above
    Element body() const {
        NearestScroll nearest;
        if (sheet) nearest.observers.push_back(sheet->scroll);
        const auto given = [values = what->environment, action = DismissAction{dismiss}, nearest, elevated = sheet != nullptr](EnvironmentValues& to) {
            const Appearance appearance = to.Get<AppearanceKey>();
            const double scale = to.Get<DisplayScaleKey>();
            to = values;
            to.Set<AppearanceKey>(appearance), to.Set<DisplayScaleKey>(scale), to.Set<DismissKey>(action), to.Set<InSheetKey>(true), to.Set<PhoneElevatedKey>(elevated);
            to.Set<NearestScrollKey>(nearest), to.Set<GlassContainerKey>(GlassContainerKey::DefaultValue()), to.Set<IsEnabledKey>(true);
        };
        return Element(std::make_shared<Detail::EnvironmentModel>(Element(*what->content), given))
            .OnPreferenceChange<PhonePresentedKey>([stage = stage, level = level](const std::vector<PhonePresented>& wanted) { stage->Follow(level + 1, wanted); })
            .TransformPreference<PhonePresentedKey>([](std::vector<PhonePresented>& wanted) { wanted.clear(); });
    }
};

// A finger, or the mouse, on a sheet. What scrolls in it has what goes up and down once the sheet is at its tallest, and until it is at its own top.
class SheetInput final : public InputHandler {
public:
    //@own: over one sheet
    explicit SheetInput(std::shared_ptr<SheetState> sheet) : sheet_(std::move(sheet)) {}
    bool Contains(Point, Size) const override { return false; }   // a press is the content's
    bool PansDown() const override { return true; }
    bool TakesPan() const override { return false; }
    //@re D UIKitCore sub_18503B988
    bool OnPan(const ScrollEvent& event, double now) override {
        using Phase = ScrollPhase;
        SheetState& sheet = *sheet_;
        if (!sheet.drag.Held()) {
            if (event.phase != Phase::Began || (event.scrolls && sheet.scroll->top > 0.5) || (event.scrolls && event.points < 0.0 && sheet.stop == 0)) return false;
            sheet.Begin(now), sheet.Move(event.points, now);
            return true;
        }
        if (event.points != 0.0) {
            // At its tallest it stays, and the content goes on.
            if (event.scrolls && event.points < 0.0 && sheet.height - event.points > sheet.Stops().front().height) {
                sheet.Move(sheet.height - sheet.Stops().front().height, now), sheet.drag.End(), sheet.Select(0, Animation::None());
                return false;
            }
            sheet.Move(event.points, now);
        }
        if (event.phase == Phase::Ended || event.phase == Phase::Cancelled) sheet.End(event.phase == Phase::Ended ? sheet.drag.Speed() : 0.0);
        return true;
    }

private:
    std::shared_ptr<SheetState> sheet_;
};

// The layers over a screen, each where it goes.
class LayersPlace final : public LayoutSpec {
public:
    struct Layer {
        enum class Kind : std::uint8_t { Whole, Middle, Menu, Sheet } kind = Kind::Whole;
        Rect frame = {};   // a sheet's, or what a menu is over
        EdgeInsets margins = {};
    };
    explicit LayersPlace(std::vector<Layer> layers) : layers_(std::move(layers)) {}
    //@own: the whole screen
    Size SizeThatFits(const ProposedSize& proposal, std::span<LayoutChild* const>, const LayoutContext&) const override { return {proposal.width.value_or(0.0), proposal.height.value_or(0.0)}; }
    //@own: each layer by its kind
    std::vector<Placement> Place(const Rect& bounds, const ProposedSize&, std::span<LayoutChild* const> children, const LayoutContext&) const override {
        std::vector<Placement> placed;
        const Size screen{bounds.width, bounds.height};
        for (std::size_t i = 0; i < children.size(); ++i) {
            const Layer& layer = layers_[i];
            Rect at{0.0, 0.0, screen.width, screen.height};
            if (layer.kind == Layer::Kind::Sheet) at = layer.frame;
            else if (layer.kind == Layer::Kind::Menu) at = PlaceActionMenu(children[i]->SizeThatFits({}), layer.frame, screen, layer.margins);
            else if (layer.kind == Layer::Kind::Middle) {
                const Size size = children[i]->SizeThatFits({});
                at = {(screen.width - size.width) * 0.5, layer.margins.top + (screen.height - layer.margins.top - layer.margins.bottom - size.height) * 0.5, size.width, size.height};
            }
            at.x += bounds.x, at.y += bounds.y;
            placed.push_back({at, {at.width, at.height}, true});
        }
        return placed;
    }

private:
    std::vector<Layer> layers_;
};

// What is over a screen.
struct StageLayers {
    std::shared_ptr<Stage> stage;
    EdgeInsets safeArea;
    double cornerRadius = 0.0;
    State<int> tick = 0;
    State<Size> size = Size{};
    State<Point> origin = Point{};
    using Layer = LayersPlace::Layer;
    struct Layers {
        std::vector<Element> views;
        std::vector<Layer> places;
    };

    //@own: each level over its dimming
    Element body() const {
        (void)*tick;
        stage->screen = {*size, safeArea, cornerRadius};
        stage->changed = [tick = tick] { tick = *tick + 1; };
        // A tall sheet sends back the sheets right under it.
        double depth = 0.0;
        for (std::size_t i = stage->levels.size(); i-- > 0;) {
            Stage::Level& level = stage->levels[i];
            level.depth = depth;
            if (!level.sheet) {
                depth = 0.0;
                continue;
            }
            SheetState& sheet = *level.sheet;
            if (sheet.screen.size.width != size->width || sheet.screen.size.height != size->height || sheet.screen.safeArea != safeArea) sheet.screen = stage->screen, sheet.Settle();
            depth += sheet.Place(0.0).tallness;
        }
        Layers layers;
        for (std::size_t i = 0; i < stage->levels.size(); ++i) Over(layers, i);
        struct Place {
            Point origin;
            Size size;
            bool operator==(const Place& other) const { return origin.x == other.origin.x && origin.y == other.origin.y && size.width == other.size.width && size.height == other.size.height; }
        };
        return CustomLayout(std::make_shared<LayersPlace>(std::move(layers.places)), std::move(layers.views))
            .OnGeometryChange([](const GeometryProxy& proxy) { return Place{{proxy.GlobalFrame().x, proxy.GlobalFrame().y}, proxy.GetSize()}; },
                              [origin = origin, size = size](const Place& now) { origin = now.origin, size = now.size; });
    }

    //@own: the dimming and what is presented
    void Over(Layers& layers, std::size_t index) const {
        const Stage::Level& level = stage->levels[index];
        const std::shared_ptr<const Presentation> what = level.shown.what;
        const auto dismiss = level.dismiss;
        const std::string id = std::to_string(reinterpret_cast<std::uintptr_t>(level.shown.source.get()));
        // _alertControllerDimmingViewColor.
        const Color dim{0.0f, 0.0f, 0.0f, Env<AppearanceKey>() == Appearance::Dark ? 0.48f : 0.2f};
        const auto behind = [&](const Color& color, double opacity, bool takes, std::function<void()> pressed) {
            layers.views.push_back(Shape(ShapeKind::Rectangle, color).Opacity(opacity).Overlay(TapArea(std::move(pressed))).AllowsHitTesting(takes).Transition(Transition::Opacity()).Id(id + "behind"));
            layers.places.push_back({});
        };
        const auto add = [&](Element view, Layer place) { layers.views.push_back(std::move(view).Id(id)), layers.places.push_back(place); };
        if (what->kind == PresentationKind::Alert) {
            const bool menu = what->dialog;
            // A menu is ended by a press outside it, an alert is not.
            behind(menu ? Color{} : dim, 1.0, true, menu ? *dismiss : [] {});
            Element panel = PhoneDialog(what->alert, menu, *dismiss);
            constexpr double kSide = 24.0, kEdge = 8.0, kMenuMargin = 16.0;
            const auto least = [&](double edge, double side) { return EdgeInsets{std::max(safeArea.top, edge), std::max(safeArea.leading, side), std::max(safeArea.bottom, edge), std::max(safeArea.trailing, side)}; };
            if (menu) {
                const Rect& from = level.shown.frame;
                add(std::move(panel).Transition(Transition::Scale(0.01).Combined(Transition::Opacity())), {Layer::Kind::Menu, {from.x - (*origin).x, from.y - (*origin).y, from.width, from.height}, least(kMenuMargin, kMenuMargin)});
            } else add(std::move(panel).Transition(Transition::Asymmetric(Transition::Scale(1.2), Transition::Scale(1.0)).Combined(Transition::Opacity())), {Layer::Kind::Middle, {}, least(kEdge, kSide)});
            return;
        }
        Presented content{what, dismiss, level.sheet, stage.get(), index};
        if (what->kind == PresentationKind::Cover)
            return add(Element(std::move(content)).Frame(FlexFrameOptions{.maxWidth = kInfinity, .maxHeight = kInfinity})
                           .Background(Shape(ShapeKind::Rectangle, PhoneSystemColor(PhoneColor::SystemBackground, Env<AppearanceKey>())).Overlay(TapArea([] {}))).Transition(Transition::Move(Edge::Bottom)), {});
        const std::shared_ptr<SheetState> sheet = level.sheet;
        const SheetPlace place = sheet->Place(level.depth);
        behind(dim, place.dimming, sheet->stop < sheet->Undimmed(), [sheet] {
            if (sheet->Dismisses()) sheet->dismiss();
        });
        add(Sheet(sheet, std::move(content), place).Transition(Transition::Move(Edge::Bottom)), {Layer::Kind::Sheet, place.frame});
    }

    // Its content under the grabber, on its ground and cut to its corners.
    //@re D UIKitCore sub_18629D1EC
    Element Sheet(const std::shared_ptr<SheetState>& sheet, Presented content, const SheetPlace& place) const {
        const auto outline = [corners = place.corners](Size size) { return Path::RoundedRectangle({0.0, 0.0, size.width, size.height}, corners); };
        const double foot = sheet->height > 100.0 ? safeArea.bottom : 0.0;
        Runtime::Gesture mouse = DragGesture(10.0).OnChanged([sheet](const DragValue& value) {
            if (!sheet->drag.Held()) sheet->Begin(value.time), sheet->pointer = 0.0;
            sheet->Move(value.Translation().y - std::exchange(sheet->pointer, value.Translation().y), value.time);
        }).OnEnded([sheet](const DragValue& value) { sheet->End(value.velocity.y); });
        mouse.pointerOnly = true;
        std::vector<Element> parts;
        parts.push_back(Element(std::move(content)).Frame(FlexFrameOptions{.maxWidth = kInfinity, .maxHeight = kInfinity}).SafeAreaInset(Edge::Bottom, Spacer(0.0).Frame(std::nullopt, foot), 0.0)
                            .OnPreferenceChange<SheetOptionsKey>([sheet](const SheetOptions& options) {
                                // The first time it is as it comes, and it goes from there to what the program says next.
                                const bool known = std::exchange(sheet->known, true);
                                sheet->options = options, sheet->Settle();
                                WithAnimation(known ? SheetSpring(false) : Animation::None(), sheet->moved);
                            }).Id("content"));
        if (sheet->options.grabber.value_or(sheet->Stops().size() > 1)) parts.push_back(Grabber(sheet).Id("grabber"));
        Element ground = place.solid ? Shape(ShapeKind::Rectangle, PhoneSystemColor(PhoneColor::ElevatedBackground, Env<AppearanceKey>())).Id("solid")
                                     : Shape(ShapeKind::Rectangle, Color{}).GlassEffect(Glass::Regular(), ButtonBorderShape::RoundedRectangle(std::min(place.corners.topLeft, place.corners.bottomLeft))).Id("glass");
        return ZStack(Alignment::Top(), std::move(parts)).Background(ZStack(Alignment::Center(), std::vector<Element>{std::move(ground), Area(std::make_shared<SheetInput>(sheet)).Gesture(std::move(mouse)).Id("finger")})).ClipShape(outline)
            .ScaleEffect(place.scale).Offset(0.0, place.down);
    }

    //@re D UIKitCore -[_UIGrabber sizeThatFits:]
    Element Grabber(const std::shared_ptr<SheetState>& sheet) const {
        constexpr Size kGrabber{60.0, 4.0};
        constexpr double kTouch = 44.0, kSpacing = 6.0;
        return Shape(ShapeKind::Capsule, HierarchicalColor(HierarchicalLevel::Tertiary, Env<AppearanceKey>())).Frame(kGrabber.width, kGrabber.height).Padding(EdgeInsets{kSpacing, 0.0, 0.0, 0.0})
            .Frame(kGrabber.width, kTouch, Alignment::Top()).Overlay(TapArea([sheet] {
                const std::size_t count = sheet->Stops().size();
                if (count > 1) sheet->chosen = true, sheet->Select(sheet->stop == 0 ? count - 1 : sheet->stop - 1, SheetSpring(false));
            }))
            .Accessibility({.label = "Sheet Grabber", .role = AccessibilityRole::Button, .children = AccessibilityChildren::Ignore});
    }
};

// A view under what it presents.
struct StageView {
    Element content;
    EdgeInsets safeArea;
    double cornerRadius = 0.0;
    State<std::shared_ptr<Stage>> stage = std::make_shared<Stage>();
    //@own: see the header
    Element body() const {
        const std::shared_ptr<Stage> mine = *stage;
        Element under = Element(content).Environment<PhoneStageKey>(true).OnPreferenceChange<PhonePresentedKey>([mine](const std::vector<PhonePresented>& wanted) { mine->Follow(0, wanted); })
                            .TransformPreference<PhonePresentedKey>([](std::vector<PhonePresented>& wanted) { wanted.clear(); });
        return ZStack(Alignment::Center(), std::move(under), StageLayers{mine, safeArea, cornerRadius});
    }
};

struct Presenter {
    Presentation presentation;
    State<std::shared_ptr<PhoneSource>> source = std::make_shared<PhoneSource>();
    //@own: what is presented, and from where
    Element body() const {
        Presentation mine = presentation;
        mine.environment = Detail::CurrentEnvironment();
        // As many buttons as the program gave: a menu and a column of them have no number.
        if (mine.kind == PresentationKind::Alert) {
            std::vector<AlertButton> buttons = mine.actions;
            if (std::ranges::none_of(buttons, [](const AlertButton& button) { return !button.disabled; })) buttons.push_back({"OK", {}});
            mine.alert.buttons = std::move(buttons);
        }
        const auto what = std::make_shared<const Presentation>(std::move(mine));
        (*source)->what = what;
        return GeometryReader([source = *source, what](const GeometryProxy& proxy) {
            return Spacer().Preference<PhonePresentedKey>({PhonePresented{source, what, what->dialog ? proxy.GlobalFrame() : Rect{}}});
        });
    }
};

} // namespace

//@own: one view's, said the same way
bool PhonePresented::operator==(const PhonePresented& other) const {
    return source == other.source && what == other.what && frame.x == other.frame.x && frame.y == other.frame.y && frame.width == other.frame.width && frame.height == other.frame.height;
}

//@own: see the header
Element PhoneStage(Element content, EdgeInsets safeArea, double cornerRadius) { return StageView{std::move(content), safeArea, cornerRadius}; }

//@own: see the header
Element PhoneScreen::body() const { return PhoneStage(content, safeArea, cornerRadius).Environment<InterfaceIdiomKey>(InterfaceIdiom::Phone); }

//@own: see the header
Element PhonePresents(Presentation presentation) { return Presenter{std::move(presentation)}; }

} // namespace Glassier::Components
