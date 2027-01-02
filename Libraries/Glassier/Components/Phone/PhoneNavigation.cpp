// Addresses are UIKitCore's.
#include "PhoneNavigation.h"

#include "PhoneControl.h"
#include "PhoneList.h"
#include "PhoneRefresh.h"
#include "PhoneStage.h"

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/Canvas.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/GlassEffect.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();
// _horizontalContentMarginForViewWidth:safeAreaInsets:traitCollection: (1847eb2e4) of an iPhone that is not wide.
constexpr double kMargin = 16.0;
constexpr double kBaseline = 16.0;
constexpr double kButtonLeast = 36.0, kButtonPadding = 4.0, kGap = 8.0;
// _UIParallaxDimmingView's black, and the part of the width the page below travels (184f1f5e0).
constexpr double kDimmed = 0.1, kParallax = 0.3;
constexpr double kHiddenDown = 15.0, kHiddenBlur = 4.0;
// Past the height of any screen.
constexpr double kBeyond = 4096.0;

// The buttons at the two ends and the title in the middle of the bar, or of what they leave where it would meet them.
class BarRow final : public Runtime::LayoutSpec {
public:
    //@own: as wide as there is, a button high
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override {
        return {proposal.width.value_or(320.0), PhoneBarRow};
    }
    //@re D UIKitCore sub_184A28D94
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const Runtime::ProposedSize asked{std::nullopt, PhoneBarRow};
        const Size before = children[0]->SizeThatFits(asked), after = children[2]->SizeThatFits(asked);
        const double left = before.width > 0.0 ? before.width + kGap : 0.0, right = after.width > 0.0 ? after.width + kGap : 0.0, room = std::max(bounds.width - left - right, 0.0);
        const Runtime::ProposedSize middle{room, PhoneBarRow};
        const Size title = children[1]->SizeThatFits(middle);
        const double x = std::clamp((bounds.width - title.width) * 0.5, left, std::max(left, bounds.width - right - title.width));
        const auto at = [&](double from, Size size) { return Rect{bounds.x + from, bounds.y + (bounds.height - size.height) * 0.5, size.width, size.height}; };
        return {{at(0.0, before), asked, true}, {at(x, title), middle, true}, {at(bounds.width - after.width, after), asked, true}};
    }
};

// One item of the bar: a symbol or a word, or what the program gave as it is.
struct BarButton {
    WindowToolbarItem item;
    Runtime::State<bool> pressed = false;

    //@re D UIKitCore -[_UIBarButtonItemDataBaseFallback fontForState:style:]
    Runtime::Element body() const {
        using namespace Runtime;
        if (!item.menu || (item.menu->symbol.empty() && item.menu->title.empty())) return Element(item.content).Frame(FlexFrameOptions{.minWidth = kButtonLeast, .minHeight = kButtonLeast});
        const MenuItem& face = *item.menu;
        const bool menu = !face.submenu.empty(), live = menu || face.action;
        const Color color = HierarchicalColor(live ? HierarchicalLevel::Primary : HierarchicalLevel::Tertiary, Env<AppearanceKey>());
        const bool back = face.symbol == "chevron.backward";
        Element shown = face.symbol.empty() ? Text(face.title).FontWeight(FontWeight::Medium).LineLimit(1).ForegroundStyle(color).Padding(EdgeInsets{0.0, 8.0, 0.0, 8.0})
                                            : SymbolImage(face.symbol, TextStyleSize(TextStyle::Body, InterfaceIdiom::Phone), SymbolScalars(back ? FontWeight::Semibold : FontWeight::Medium, ImageScale::Large), color);
        const auto told = [state = std::make_shared<State<bool>>(pressed)](bool now) {
            if (**state != now) *state = now;
        };
        Element over = menu ? MenuArea([items = face.submenu] { return items; }, pressed) : TapArea([act = face.action] { if (act) act(); }, told, {});
        return std::move(shown).Opacity(*pressed ? 0.5 : 1.0).Frame(FlexFrameOptions{.minWidth = kButtonLeast}).Frame(std::nullopt, kButtonLeast).Overlay(std::move(over))
            .Accessibility({.label = face.title.empty() ? SymbolWords(face.symbol) : face.title, .role = menu ? AccessibilityRole::MenuButton : AccessibilityRole::Button, .children = AccessibilityChildren::Ignore, .enabled = live});
    }
};

// Items side by side share a platter, but for one that asks for its own.
//@re D UIKitCore sub_184A28D94
Runtime::Element Platters(std::vector<WindowToolbarItem> items) {
    using namespace Runtime;
    std::vector<Element> platters;
    std::vector<Element> on;
    const auto close = [&] {
        if (on.empty()) return;
        platters.push_back(HStack({.spacing = 0.0}, std::exchange(on, {})).Padding(kButtonPadding).GlassEffect(Glass::Regular().Interactive(), ButtonBorderShape::Capsule()).Id(std::to_string(platters.size())));
    };
    for (WindowToolbarItem& item : items) {
        const int glass = item.spec.glassBehavior;
        if (glass != 2) close();
        on.push_back(Element(BarButton{std::move(item)}).Id(std::to_string(on.size())));
        if (glass != 2) close();
    }
    close();
    return HStack({.spacing = kGap}, std::move(platters));
}

// What a page's scroll view says: where its top is, and how high it is.
struct TitleWatch final : ScrollObserver {
    std::function<void(double, double)> told;
    //@own: of one that scrolls across nothing
    void Tell(const Runtime::ScrollGeometry& geometry, Runtime::ScrollMotion) override {
        if (told && geometry.content.width <= geometry.container.width + 0.5) told(geometry.offset.y, geometry.container.height);
    }
};

// A page under its bar.
struct PhonePage {
    Runtime::Element page;
    std::string name;
    bool large = true;   // what an automatic title is
    bool pushed = false;
    std::shared_ptr<PhoneStackState> stack;
    Runtime::State<int> tick;
    Runtime::State<std::string> title = std::string();
    Runtime::State<std::shared_ptr<const std::vector<WindowToolbarItem>>> items = std::shared_ptr<const std::vector<WindowToolbarItem>>();
    Runtime::State<TitleDisplayMode> mode = TitleDisplayMode::Automatic;
    Runtime::State<std::shared_ptr<TitleWatch>> watch = std::make_shared<TitleWatch>();
    Runtime::State<double> offset = 0.0, height = 0.0;
    Runtime::State<std::optional<Color>> under = std::optional<Color>();   // the page's own ground
    Runtime::State<bool> away = false, edge = false;   // the large title is, and the page is from its top
    Runtime::State<bool> refreshes = false;

    //@re D UIKitCore sub_1848B30D0
    Runtime::Element body() const {
        using namespace Runtime;
        const bool big = !(*title).empty() && (*mode == TitleDisplayMode::Large || (*mode == TitleDisplayMode::Automatic && large));
        const double high = PhoneBarHeight + (big ? PhoneLargeTitle : 0.0);
        (*watch)->told = [offset = offset, height = height, away = away, edge = edge](double at, double tall) {
            const double shown = std::min(at, PhoneLargeTitle);
            if (*offset != shown) offset = shown;
            if (*height != tall) height = tall;
            if (const bool now = at >= PhoneLargeTitle; *away != now) WithAnimation(Animation::Spring(0.45, 1.0), [&] { away = now; });
            if (const bool now = at > 0.5; *edge != now) WithAnimation(Animation::EaseInOut(0.25), [&] { edge = now; });
        };
        NearestScroll nearest = Env<NearestScrollKey>();
        nearest.observers.push_back(*watch);
        ScrollSettings settings = Env<ScrollSettingsKey>();
        if (big && settings.behavior.GetKind() == ScrollTargetBehavior::Kind::Automatic)
            settings.behavior = ScrollTargetBehavior::Custom([](Point proposed, const ScrollTargetContext& context) { return context.vertical ? Point{proposed.x, LargeTitleRest(proposed.y)} : proposed; });
        const auto chose = [mode = mode, stack = stack, name = name, tick = tick](TitleDisplayMode now) {
            mode = now;
            if (stack->modes[name] != now) stack->modes[name] = now, tick = *tick + 1;
        };
        const Color ground = under->has_value() ? **under : PhoneSystemColor(Env<PhoneElevatedKey>() ? PhoneColor::ElevatedBackground : PhoneColor::SystemBackground, Env<AppearanceKey>());
        return Element(page).Environment<NearestScrollKey>(std::move(nearest)).Environment<ScrollSettingsKey>(std::move(settings))
            .OnPreferenceChange<TitleKey>([title = title](const std::string& now) { title = now; })
            .Environment<PhoneTitleRoomKey>(big ? PhoneLargeTitle : 0.0)
            .OnPreferenceChange<PhoneRefreshesKey>([refreshes = refreshes](const bool& now) { refreshes = now; })
            .OnPreferenceChange<PhoneGroundKey>([under = under](const std::optional<Color>& now) { under = now; })
            .OnPreferenceChange<BarItemsKey>([items = items](const BarItemsKey::Value& now) { items = now; })
            .OnPreferenceChange<TitleModeKey>(chose)
            .Frame(FlexFrameOptions{.maxWidth = kInfinity, .maxHeight = kInfinity})
            .SafeAreaInset(Edge::Top, HorizontalAlignment::Center, Bar(big, ground).Frame(std::nullopt, high, Alignment::Top()), 0.0)
            .Background(Shape(ShapeKind::Rectangle, ground));
    }

    // The large title is over the page and goes up with it, under what fades the page into the bar.
    //@re D UIKitCore -[_UINavigationBarLargeTitleViewLayout layoutViewsWithOffset:useRestingTitleHeight:]
    Runtime::Element Bar(bool big, const Color& ground) const {
        using namespace Runtime;
        const bool small = !big || *away;
        std::vector<Element> parts;
        if (big) {
            const auto measure = Env<LabelMeasureKey>();
            const double points = TextStyleSize(TextStyle::LargeTitle, InterfaceIdiom::Phone, Env<DynamicTypeSizeKey>()), scale = Env<DisplayScaleKey>();
            const double width = measure ? measure->MeasureIn(*title, points, {.weight = FontWeight::Bold}, scale).width : 0.0, at = *offset;
            const double room = stack->width > 0.0 ? stack->width - 2.0 * kMargin : kInfinity;
            const double grown = LargeTitleScale(*refreshes ? 0.0 : -at, scale, *height, width, room);
            FlexFrameOptions wide{.maxWidth = kInfinity, .alignment = Alignment::BottomLeading()};
            wide.minHeight = wide.maxHeight = PhoneLargeTitle;
            parts.push_back(Text(*title).Font(Font::LargeTitle()).FontWeight(FontWeight::Bold).LineLimit(1)
                                .AlignmentGuide(VerticalAlignment::Bottom, [](const ViewDimensions& d) { return d[VerticalAlignment::LastTextBaseline] + kBaseline; })
                                .Frame(wide).ScaleEffect(grown, UnitPoint{0.0, (PhoneLargeTitle - kBaseline) / PhoneLargeTitle})
                                .Padding(EdgeInsets{0.0, kMargin, 0.0, kMargin}).AccessibilityAddTraits(AccessibilityTraits::IsHeader)
                                .Offset(0.0, PhoneBarHeight - at).Opacity(at < PhoneLargeTitle ? 1.0 : 0.0).AccessibilityHidden(at >= PhoneLargeTitle).Id("large"));
        }
        const auto fades = [ground](GraphicsContext& context, Size size) {
            Color clear = ground;
            clear.a = 0.0f;
            context.Fill(Path::Rectangle({0.0, 0.0, size.width, size.height}), Gradient::Linear({ground, clear}, {0.0, size.height * 0.35}, {0.0, size.height}));
        };
        parts.push_back(Canvas(fades).Frame(FlexFrameOptions{.maxWidth = kInfinity}).Frame(std::nullopt, PhoneBarHeight + 10.0).Opacity(*edge ? 0.9 : 0.0).AllowsHitTesting(false).Id("edge"));
        std::vector<WindowToolbarItem> before, after;
        if (pushed) {
            before.push_back(ToolbarSymbolItem("chevron.backward"_symbol, [stack = stack] { if (stack->back) stack->back(); }, true, "Back"_localized));
            before.back().spec.glassBehavior = 1;
        }
        if (*items)
            for (const WindowToolbarItem& item : **items)
                if (item.spec.kind == Window::ToolbarItemSpec::Kind::Icon) (item.spec.navigational ? before : after).push_back(item);
        Element named = Text(*title).Font(Font::Headline()).LineLimit(1).Opacity(small ? 1.0 : 0.0).Blur(small ? 0.0 : kHiddenBlur).Offset(0.0, small ? 0.0 : kHiddenDown)
                            .AccessibilityHidden(!small).AllowsHitTesting(false);
        parts.push_back(CustomLayout(std::make_shared<BarRow>(), std::vector<Element>{Platters(std::move(before)), std::move(named), Platters(std::move(after))})
                            .Padding(EdgeInsets{0.0, kMargin, 0.0, kMargin}).Id("row"));
        return ZStack(Alignment::Top(), std::move(parts));
    }
};

// The top page over the one it came from, which is a part of the width to the left while either moves and is not drawn else.
//@re D UIKitCore -[_UINavigationParallaxTransition parallaxOffset]
class SlidingPages final : public Runtime::LayoutSpec {
public:
    SlidingPages(std::shared_ptr<PhoneStackState> state, double progress) : state_(std::move(state)), progress_(progress), moving_(state_->moving || progress > 0.0) {}
    //@own: all the room
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const Size root = !children.empty() && (!proposal.width || !proposal.height) ? children.front()->SizeThatFits(proposal) : Size{};
        return {proposal.width.value_or(root.width), proposal.height.value_or(root.height)};
    }
    //@re D UIKitCore -[_UINavigationParallaxTransition parallaxOffset]
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        state_->width = bounds.width;
        std::vector<Runtime::Placement> placed;
        for (std::size_t i = 0; i < children.size(); ++i) {
            const std::size_t over = children.size() - 1 - i;
            const double x = over == 0 ? progress_ * bounds.width : -kParallax * bounds.width * (over == 1 ? 1.0 - progress_ : 1.0);
            placed.push_back({{bounds.x + x, bounds.y, bounds.width, bounds.height}, {bounds.width, bounds.height}, over == 0 || (over == 1 && moving_)});
        }
        return placed;
    }

private:
    std::shared_ptr<PhoneStackState> state_;
    double progress_;
    bool moving_;
};

// A finger across a page, and the end of a motion.
class PagesInput final : public Runtime::InputHandler {
public:
    //@own: over one description of the stack
    PagesInput(std::shared_ptr<PhoneStackState> state, bool pushed, Runtime::State<double> progress, Runtime::State<int> tick) : state_(std::move(state)), pushed_(pushed), progress_(std::move(progress)), tick_(std::move(tick)) {}
    //@own: a press is the page's
    bool Contains(Point, Size) const override { return false; }
    bool TakesPan() const override { return pushed_; }
    //@re D UIKitCore -[_UINavigationInteractiveTransitionBase handleNavigationTransition:]
    bool OnPan(const Runtime::ScrollEvent& event, double now) override {
        using Phase = Runtime::ScrollPhase;
        BackSwipe& swipe = state_->swipe;
        if (event.phase == Phase::Began) {
            if (!pushed_ || event.pointsX <= 0.0 || state_->width <= 0.0) return false;
            swipe.Begin(now), swipe.Move(event.pointsX, state_->width, now);
            state_->moving = true, state_->until.reset();
            progress_ = swipe.Progress();
            return true;
        }
        if (event.pointsX != 0.0) swipe.Move(event.pointsX, state_->width, now);
        if (event.phase == Phase::Changed) {
            progress_ = swipe.Progress();
            return true;
        }
        state_->until.reset();
        const bool goes = event.phase == Phase::Ended && swipe.Completes(state_->width);
        Runtime::WithAnimation(Runtime::Animation::Spring(0.3, 0.85), [&] {
            progress_ = 0.0;
            tick_ = *tick_ + 1;
            if (goes) state_->back();
        });
        return true;
    }
    //@own: the page below is put away once the springs are at rest
    std::optional<double> Wake(double now) override {
        if (!state_->moving || *progress_ > 0.0) return std::nullopt;
        if (!state_->until) state_->until = now + 0.8;
        if (now < *state_->until) return state_->until;
        state_->moving = false, state_->until.reset();
        tick_ = *tick_ + 1;
        return std::nullopt;
    }

private:
    std::shared_ptr<PhoneStackState> state_;
    bool pushed_;
    Runtime::State<double> progress_;
    Runtime::State<int> tick_;
};

} // namespace

//@re D UIKitCore -[_UINavigationBarLargeTitleViewLayout layoutViewsWithOffset:useRestingTitleHeight:]
double LargeTitleScale(double past, double scale, double height, double width, double room) {
    double grown = height > 0.0 && scale > 0.0 ? std::clamp(past / (scale * height * 0.66) + 1.0, 1.0, 1.1) : 1.0;
    if (width > 0.0 && width * grown > room) grown = room / width;
    return grown;
}

//@re D UIKitCore -[UINavigationController _scrollOffsetRetargettedToDetentOffsetIfNecessary:unclampedOriginalTargetOffset:scrollView:]
double LargeTitleRest(double offset) {
    if (offset <= 0.0 || offset >= PhoneLargeTitle) return offset;
    return offset < PhoneLargeTitle * 0.5 ? 0.0 : PhoneLargeTitle;
}

//@re D UIKitCore -[_UINavigationInteractiveTransitionBase _updateStatistics:firstSample:finalSample:]
void BackSwipe::Begin(double now) { *this = {}, time_ = asked_ = now, count_ = 1; }

// A sample counts a hundredth of a second after the one before, or sooner where the finger moved; how fast the speed grows changes by 5 at each at most.
//@re D UIKitCore -[_UINavigationInteractiveTransitionBase _updateStatistics:firstSample:finalSample:]
void BackSwipe::Move(double points, double width, double now) {
    points_ += points;
    at_ = width > 0.0 ? std::max(points_, 0.0) / width : 0.0;
    if (count_ == 1 && now <= time_) return void(place_ = at_);   // what the finger had gone when it was taken
    const double since = now - std::exchange(asked_, now);
    if (!(since >= 0.01 || (since > 0.001 && at_ != place_)) || now <= time_) return;
    const double lasted = now - time_, speed = (at_ - place_) / lasted;
    // The finger's speed where it began is not known before it has gone somewhere.
    if (count_ == 1) speed_ = meanSpeed_ = speeds_[0] = speed;
    const double gain = std::clamp((speed - speed_) / lasted, gain_ - 5.0, gain_ + 5.0);
    const std::size_t slot = count_ % 3;
    const auto mean = [&](double& of, double old, double value) { of = count_ > 2 ? of + (value - old) / 3.0 : (value + of * static_cast<double>(count_)) / static_cast<double>(count_ + 1); };
    mean(meanSpeed_, std::exchange(speeds_[slot], speed), speed);
    mean(meanGain_, std::exchange(gains_[slot], gain), gain);
    speed_ = speed, gain_ = gain, place_ = at_, time_ = now, ++count_;
}

//@re D UIKitCore -[_UINavigationInteractiveTransitionBase handleNavigationTransition:]
double BackSwipe::Progress() const { return std::clamp(at_, 0.0, 0.999); }

// Where the page would be a transition's time later; with less than three samples, by its speed alone.
//@re D UIKitCore -[_UINavigationInteractiveTransitionBase popGesture:withRemainingDuration:shouldPopWithVelocity:]
bool BackSwipe::Completes(double width) const {
    constexpr double kSeconds = 0.35;
    if (count_ < 3) return meanSpeed_ > 0.0;
    return at_ + meanSpeed_ * kSeconds + meanGain_ * kSeconds * kSeconds * 0.5 > std::min(187.5 / width, 0.5);
}

//@re D UIKitCore -[UINavigationController loadView]
Runtime::Element PhonePages(std::shared_ptr<PhoneStackState> state, std::vector<Runtime::Element> pages, std::vector<std::string> names, Runtime::State<double> progress, Runtime::State<int> tick) {
    using namespace Runtime;
    (void)*tick;
    std::vector<Element> shown;
    bool large = true;
    for (std::size_t i = 0; i < pages.size(); ++i) {
        const bool top = i + 1 == pages.size();
        Element made = PhonePage{.page = std::move(pages[i]), .name = names[i], .large = large, .pushed = i > 0, .stack = state, .tick = tick};
        if (const auto chosen = state->modes.find(names[i]); chosen != state->modes.end() && chosen->second != TitleDisplayMode::Automatic) large = chosen->second == TitleDisplayMode::Large;
        made = std::move(made).AllowsHitTesting(top).AccessibilityHidden(!top)
                   .Overlay(Shape(ShapeKind::Rectangle, Color{0.0f, 0.0f, 0.0f, 1.0f}).Opacity(top ? 0.0 : kDimmed * (1.0 - *progress)).AllowsHitTesting(false))
                   .Frame(FlexFrameOptions{.maxWidth = kInfinity, .maxHeight = kInfinity});
        if (i > 0) made = std::move(made).Transition(Transition::Move(Edge::Trailing));
        shown.push_back(std::move(made).ZIndex(static_cast<double>(i)).Id(names[i]));
    }
    const bool pushed = shown.size() > 1;
    // UIKit cuts the pages at the whole screen, the status bar's part with them, and not where the bar begins: a button grows over it as it is pressed.
    const EdgeInsets beyond{kBeyond, 0.0, kBeyond, 0.0}, back{-kBeyond, 0.0, -kBeyond, 0.0};
    return CustomLayout(std::make_shared<SlidingPages>(state, *progress), std::move(shown)).Background(Area(std::make_shared<PagesInput>(state, pushed, progress, tick))).Padding(beyond).Clipped().Padding(back);
}

} // namespace Glassier::Components
