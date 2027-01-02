#include "Components/Phone/PhoneTabBar.h"

#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Runtime/Accessibility.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <memory>
#include <numeric>
#include <set>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kInset = 4.0;            // between the bar's edge and a tab
constexpr double kLeast = 54.0;           // a tab's width and its square of symbol and title
constexpr double kSymbolMiddle = 20.0, kTitleBottom = 7.0;
constexpr double kSymbolPoints = 18.0, kTitlePoints = 10.0, kBadgePoints = 12.0;
constexpr double kLensGrowth = 8.0, kLensContent = 1.16;
constexpr double kAccessoryGap = 8.0, kInlineGap = 14.0, kAccessoryLeast = 48.0, kAccessoryMost = 64.0;

//@own: a part of the way from one number to another
double Between(double a, double b, double t) { return a + (b - a) * t; }
//@own: a rectangle's right edge
double Right(const Rect& r) { return r.x + r.width; }
//@own: a rectangle's middle across
double Middle(const Rect& r) { return r.x + r.width * 0.5; }

//@re D UIKitCore sub_1860B6558
std::array<float, 20> SelectionMatrix(Appearance appearance) {
    const bool dark = appearance == Appearance::Dark;
    const float values[] = {dark ? -0.07f : -0.2f, dark ? 0.8f : 0.93f, 1.2f};
    std::uint8_t ycc[72] = {};
    std::memcpy(ycc, values, sizeof values);
    ycc[28] = ycc[48] = ycc[68] = 1;
    const Material::Recipe::RecipeColorMatrix matrix = Material::Recipe::YCCColorMatrix(ycc);
    std::array<float, 20> out{};
    std::copy(std::begin(matrix.M), std::end(matrix.M), out.begin());
    return out;
}

// The bar at the foot, the accessory over it, or beside the circle.
//@re D UIKitCore sub_184B13D20
class FootLayout final : public Runtime::LayoutSpec {
public:
    //@own: with the room under the bar
    FootLayout(double bottom, bool small) : bottom_(bottom), small_(small) {}
    //@re D UIKitCore sub_185FD4CA0
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const double width = proposal.width.value_or(320.0);
        return {width, TabBarHeight + bottom_ + (children.size() > 1 && !small_ ? Accessory(children, width) + kAccessoryGap : 0.0)};
    }
    //@re D UIKitCore sub_184B13D20
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const Rect bar{bounds.x, bounds.y + bounds.height - bottom_ - TabBarHeight, bounds.width, TabBarHeight};
        std::vector<Runtime::Placement> placed{{bar, {bar.width, bar.height}}};
        if (children.size() > 1) {
            const double height = Accessory(children, bounds.width), left = small_ ? TabBarMargin + TabBarCircleInset + TabBarCircle + kInlineGap : TabBarMargin;
            const Rect at{bounds.x + left, small_ ? bar.y + (bar.height - height) * 0.5 : bar.y - kAccessoryGap - height, std::max(bounds.width - left - TabBarMargin, 0.0), height};
            placed.push_back({at, {at.width, at.height}});
        }
        return placed;
    }

private:
    //@own: as high as it asks, within its limits
    static double Accessory(std::span<Runtime::LayoutChild* const> children, double width) {
        return std::clamp(children[1]->SizeThatFits({std::max(width - 2.0 * TabBarMargin, 0.0), std::nullopt}).height, kAccessoryLeast, kAccessoryMost);
    }
    double bottom_;
    bool small_;
};

// The pages over the same room, one of them shown.
class TabPages final : public Runtime::LayoutSpec {
public:
    //@own: the pages by their order, one shown
    explicit TabPages(std::size_t shown) : shown_(shown) {}
    //@own: the room it is offered
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const Size fits = shown_ < children.size() ? children[shown_]->SizeThatFits(proposal) : Size{};
        return {proposal.width.value_or(fits.width), proposal.height.value_or(fits.height)};
    }
    //@own: each in the middle
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        std::vector<Runtime::Placement> placed;
        for (std::size_t i = 0; i < children.size(); ++i) {
            const Size size = children[i]->SizeThatFits(proposal);
            placed.push_back({{bounds.x + (bounds.width - size.width) * 0.5, bounds.y + (bounds.height - size.height) * 0.5, size.width, size.height}, proposal, i == shown_});
        }
        return placed;
    }

private:
    std::size_t shown_;
};

// What a tab shows, measured.
struct Face {
    std::string title, symbol, badge;
    Size glyph, plain, chosen, count;   // the symbol, the title and the title of the chosen one, the badge's text
};

struct BarLook {
    std::vector<Face> faces;
    std::vector<double> natural;
    bool accessory = false;
    int selected = -1;
    bool small = false;
    double hint = 0.0;   // the way of a scroll that has not decided
    Appearance appearance = Appearance::Light;
    Color tint, red;
};

// A tab's symbol, title and badge, as the chosen one's or another's, about the square's middle `x` from `y`.
//@re D UIKitCore sub_184995AE0
std::vector<ControlOverlay> FaceParts(const Face& face, const BarLook& look, bool chosen, double x, double y, double words, double grown) {
    std::vector<ControlOverlay> parts;
    const double middle = y + kLeast * 0.5;
    const auto place = [&](double cx, double cy, Size size) { return Rect{x + (cx - x) * grown - size.width * grown * 0.5, middle + (cy - middle) * grown - size.height * grown * 0.5, size.width * grown, size.height * grown}; };
    const Color color = chosen ? look.tint : HierarchicalColor(HierarchicalLevel::Primary, look.appearance);
    const double symbolY = Between(y + kLeast * 0.5, y + kSymbolMiddle, face.title.empty() ? 0.0 : words);
    if (!face.symbol.empty()) {
        ControlOverlay symbol;
        symbol.frame = place(x, symbolY, face.glyph), symbol.symbol = face.symbol, symbol.pointSize = kSymbolPoints * grown;
        symbol.weight = SymbolScalars(FontWeight::Medium, ImageScale::Large), symbol.color = color;
        parts.push_back(std::move(symbol));
    }
    if (!face.title.empty() && words > 0.0) {
        const Size size = chosen ? face.chosen : face.plain;
        ControlOverlay title;
        title.frame = place(x, y + kLeast - kTitleBottom - size.height * 0.5, size), title.text = face.title, title.pointSize = kTitlePoints * grown;
        title.face = Text::TextFace{.weight = chosen ? FontWeight::Semibold : FontWeight::Medium}, title.color = color, title.opacity = words;
        parts.push_back(std::move(title));
    }
    if (!face.badge.empty()) {
        const double height = face.count.height + 4.0, width = std::clamp(face.count.width + 8.0, height, 64.0);
        const double left = x + face.glyph.width * 0.5 - 5.0;
        const Rect at = place(left + width * 0.5, y + height * 0.5, {width, height});
        parts.push_back({at, at.height * 0.5, look.red, words, {}});
        ControlOverlay count;
        count.frame = place(left + width * 0.5, y + height * 0.5, face.count), count.text = face.badge, count.pointSize = kBadgePoints * grown;
        count.face = Text::TextFace{.weight = FontWeight::Medium}, count.color = {1.0f, 1.0f, 1.0f, 1.0f}, count.opacity = words;
        parts.push_back(std::move(count));
    }
    return parts;
}

//@own: a part where it is inside of a room, as it is where it is all inside
void PushInside(std::vector<ControlOverlay>& into, ControlOverlay part, const Rect& room, double radius) {
    const Rect& f = part.frame;
    if (Right(f) <= room.x || f.x >= Right(room) || room.width <= 0.0) return;
    if (f.x < room.x + radius * 0.3 || Right(f) > Right(room) - radius * 0.3) part.clip = room, part.clipRadius = radius;
    into.push_back(std::move(part));
}

// The pill goes to a tab on a spring of 0.4 at 0.85 and takes its size on one of 0.6; under a finger 0.2 and 0.3. The circle is come to on 0.42 at 0.76 and
// left on 0.36 at 0.72.
//@re D UIKitCore sub_18498FEA4
bool AppendBar(const PhoneCanvas& canvas, TabBarModel& model, const BarLook& look) {
    const TabBarPlaces places = TabBarLayout(look.natural, canvas.frame.width, look.accessory);
    TabBarModel::Motion& m = model.motion;
    const double step = m.clock.Step(canvas.time);
    for (Runtime::AnimatedValue* value : {&m.center, &m.width, &m.lift, &m.small}) value->Advance(step);
    const int shown = model.Shown(look.selected);
    const bool any = shown >= 0 && shown < static_cast<int>(places.tabs.size());
    const Rect tab = any ? places.tabs[static_cast<std::size_t>(shown)] : Rect{};
    const double center = model.Held() ? model.Center() : Middle(tab), small = look.small ? 1.0 : 0.0;
    const auto to = [&](Runtime::AnimatedValue& value, double target, double response, double damping) {
        if (!m.started || !canvas.time) value.Jump(target);
        else if (value.Target() != target) value.SetTarget(target, Runtime::ValueAnimation::Spring(response, damping));
    };
    to(m.center, center, model.Held() ? 0.2 : 0.4, 0.85), to(m.width, tab.width, model.Held() ? 0.3 : 0.6, 0.85);
    const bool lifted = model.Held() || (m.lift.Target() > 0.0 && std::abs(m.center.Value() - center) > kLensGrowth);
    to(m.lift, lifted ? 1.0 : 0.0, lifted ? 0.27 : 0.5, lifted ? 0.625 : 0.7);
    to(m.small, small, look.small ? 0.42 : 0.36, look.small ? 0.76 : 0.72);
    m.started = true;

    const double gone = m.small.Value(), words = std::clamp(1.0 - gone * 2.0, 0.0, 1.0);
    const Rect &wide = places.platter, circle{wide.x + TabBarCircleInset, (TabBarHeight - TabBarCircle) * 0.5, TabBarCircle, TabBarCircle};
    const double hint = 1.0 - 0.05 * look.hint;
    const auto placed = [&](Rect r) {   // in the canvas, drawn in by a scroll on its way
        r = {Middle(wide) + (r.x - Middle(wide)) * hint, TabBarHeight * 0.5 + (r.y - TabBarHeight * 0.5) * hint, r.width * hint, r.height * hint};
        return Rect{canvas.frame.x + r.x, canvas.frame.y + r.y, r.width, r.height};
    };
    const Rect platter{Between(wide.x, circle.x, gone), Between(wide.y, circle.y, gone), std::max(Between(wide.width, circle.width, gone), circle.height * 0.5), Between(wide.height, circle.height, gone)};
    ControlGlass bar{CapsuleGlass(placed(platter), ControlSize::Regular, look.appearance, canvas.scale, Material::Recipe::GlassVariant::Regular), std::nullopt, {}};

    const double held = std::clamp(m.lift.Value(), 0.0, 1.0), grow = kLensGrowth * m.lift.Value();
    const Rect pill{m.center.Value() - m.width.Value() * 0.5, kInset, m.width.Value(), TabBarHeight - 2.0 * kInset};
    const Rect lens = any ? Rect{pill.x - grow, pill.y - grow, pill.width + 2.0 * grow, pill.height + 2.0 * grow} : Rect{};
    if (any && held < 1.0 && words > 0.0) {
        ControlOverlay fill{placed(pill), pill.height * 0.5 * hint, {1.0f, 1.0f, 1.0f, 1.0f}, (1.0 - held) * words, {}};
        fill.backdropMatrix = SelectionMatrix(look.appearance);
        bar.above.push_back(std::move(fill));
    }
    const Rect at = placed(lens), around = placed(platter);
    const Rect before{around.x, around.y, std::max(at.x - around.x, 0.0), around.height}, after{Right(at), around.y, std::max(Right(around) - Right(at), 0.0), around.height};
    std::vector<ControlOverlay> chosen;
    for (std::size_t i = 0; i < look.faces.size(); ++i) {
        const bool own = static_cast<int>(i) == look.selected;
        if (!own && words <= 0.0) continue;
        const double x = Between(Middle(places.tabs[i]), own ? Middle(circle) : Middle(places.tabs[i]), gone);
        const auto parts = [&](bool lit, double grown) {
            std::vector<ControlOverlay> made = FaceParts(look.faces[i], look, lit, x, kInset, words, grown);
            for (ControlOverlay& part : made) {
                part.frame = placed(part.frame), part.pointSize *= hint, part.cornerRadius *= hint;
                if (!own) part.opacity *= words;
            }
            return made;
        };
        if (own && words <= 0.0) {
            for (ControlOverlay& part : parts(true, 1.0)) chosen.push_back(std::move(part));
            continue;
        }
        for (const ControlOverlay& part : parts(false, 1.0))
            if (any) PushInside(bar.above, part, before, 0.0), PushInside(bar.above, part, after, 0.0);
            else bar.above.push_back(part);
        if (any)
            for (ControlOverlay& part : parts(true, Between(1.0, kLensContent, m.lift.Value()))) PushInside(chosen, std::move(part), at, at.height * 0.5);
    }
    if (held <= 0.0) std::ranges::move(chosen, std::back_inserter(bar.above));
    canvas.glasses.push_back(std::move(bar));
    if (held > 0.0) {
        ControlGlass glass{CapsuleGlass(at, ControlSize::Regular, look.appearance, canvas.scale, Material::Recipe::GlassVariant::Slider), std::nullopt, std::move(chosen)};
        glass.opacity = held;
        canvas.glasses.push_back(std::move(glass));
    }
    return !m.center.Settled() || !m.width.Settled() || !m.lift.Settled() || !m.small.Settled();
}

//@re D UIKitCore -[UITabBar accessibilityTraits]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PhoneDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::TabList, node.enabled = d.enabled;
    const std::size_t count = d.titles.size();
    const TabBarPlaces places = TabBarLayout(std::span(d.range).first(count), item.frame.width, d.range[count] != 0.0);
    for (std::size_t i = 0; i < count; ++i) {
        Runtime::AccessibilityNode& tab = node.children.emplace_back();
        tab.role = Runtime::AccessibilityRole::Tab, tab.label = d.titles[i];
        tab.selected = static_cast<int>(i) == d.selected, tab.frame = places.tabs[i];
        tab.position = static_cast<int>(i) + 1, tab.count = static_cast<int>(count);
        tab.press = tab.select = Runtime::AccessibilityClick(item, {Middle(tab.frame), item.frame.height * 0.5});
    }
}

class BarInput final : public Runtime::InputHandler {
public:
    //@own: what one description of the bar does with a finger
    BarInput(std::shared_ptr<TabBarModel> model, std::vector<double> natural, bool accessory, Runtime::Binding<int> selection, Runtime::State<int> tick, Runtime::State<bool> small, std::function<void()> open)
        : model_(std::move(model)), natural_(std::move(natural)), accessory_(accessory), selection_(std::move(selection)), tick_(std::move(tick)), small_(std::move(small)), open_(std::move(open)) {}
    bool KeepsTouch() const override { return true; }
    //@own: the capsule, or the circle
    bool Contains(Point point, Size size) const override {
        const Rect wide = TabBarLayout(natural_, size.width, accessory_).platter;
        return point.x >= wide.x && point.x < (*small_ ? wide.x + TabBarHeight : Right(wide)) && point.y >= 0.0 && point.y < size.height;
    }
    //@re D UIKitCore sub_185FD2B08
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (phase == Phase::Move || phase == Phase::Leave) return;
        if (*small_) {
            if (phase == Phase::Up && Contains(point, size)) open_();
            return;
        }
        int picked = -1;
        if (phase == Phase::Down) model_->Down(point, TabBarLayout(natural_, size.width, accessory_), *selection_);
        else if (phase == Phase::Drag) model_->Move(point);
        else if (phase == Phase::Up) picked = model_->Up();
        else model_->Cancel();
        tick_ = *tick_ + 1;
        if (picked >= 0 && picked != *selection_) selection_.Set(picked);
    }
    //@own: the arrows, for a keyboard
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (phase == Runtime::KeyPhase::Up || (key != Runtime::Key::Left && key != Runtime::Key::Right) || natural_.empty()) return false;
        selection_.Set(std::clamp(*selection_ + (key == Runtime::Key::Right ? 1 : -1), 0, static_cast<int>(natural_.size()) - 1));
        return true;
    }
    bool Focusable() const override { return true; }
    //@own: the capsule
    FocusShape Focus(Size size) const override { return {TabBarLayout(natural_, size.width, accessory_).platter, TabBarHeight * 0.5}; }

private:
    std::shared_ptr<TabBarModel> model_;
    std::vector<double> natural_;
    bool accessory_;
    Runtime::Binding<int> selection_;
    Runtime::State<int> tick_;
    Runtime::State<bool> small_;
    std::function<void()> open_;
};

// What the pages' scroll views tell.
struct Away final : ScrollObserver {
    TabBarScrollAway away;
    std::function<void(std::optional<bool>, double)> told;
    //@own: what it decided, and how far it is
    void Tell(const Runtime::ScrollGeometry& geometry, Runtime::ScrollMotion motion) override {
        const double was = away.Progress();
        const std::optional<bool> small = away.Tell(geometry, motion);
        if (small || away.Progress() != was) told(small, away.Progress());
    }
};

struct PhoneTabs {
    std::vector<Tab> tabs;
    Runtime::Binding<int> selection;
    TabViewOptions options;
    Runtime::State<std::shared_ptr<TabBarModel>> model = std::make_shared<TabBarModel>();
    Runtime::State<std::shared_ptr<Away>> away = std::make_shared<Away>();
    Runtime::State<std::shared_ptr<std::set<int>>> seen = std::make_shared<std::set<int>>();
    Runtime::State<bool> small = false;
    Runtime::State<int> tick = 0;
    Runtime::State<double> hint = 0.0;

    //@re D UIKitCore sub_184B13D20
    Runtime::Element body() const {
        using namespace Runtime;
        const int count = static_cast<int>(tabs.size()), at = std::clamp(*selection, 0, std::max(count - 1, 0));
        (*seen)->insert(at);
        std::vector<Element> pages;
        std::size_t shown = 0;
        for (int i = 0; i < count; ++i) {
            if (!(*seen)->contains(i)) continue;
            if (i == at) shown = pages.size();
            pages.push_back(Element(tabs[static_cast<std::size_t>(i)].content).Id(std::to_string(i)));
        }
        Element content = CustomLayout(std::make_shared<TabPages>(shown), std::move(pages));
        const auto turn = [small = small](bool now) { WithAnimation(now ? Animation::Spring(0.42, 0.76) : Animation::Spring(0.36, 0.72), [&] { small = now; }); };
        if (options.minimize == TabBarMinimizeBehavior::OnScrollDown || options.minimize == TabBarMinimizeBehavior::OnScrollUp) {
            (*away)->away.SetUp(options.minimize == TabBarMinimizeBehavior::OnScrollUp);
            (*away)->told = [turn, small = small, hint = hint](std::optional<bool> now, double progress) {
                if (now && *now != *small) turn(*now);
                hint = progress < 1.0 ? progress : 0.0;
            };
            NearestScroll nearest = Env<NearestScrollKey>();
            nearest.observers.push_back(*away);
            content = std::move(content).Environment<NearestScrollKey>(std::move(nearest));
        }
        std::vector<Element> foot{Bar(at, [turn, away = away] { (*away)->away.Open(), turn(false); })};
        if (options.accessory)
            foot.push_back(Element(*options.accessory).Padding(EdgeInsets{8.0, 16.0, 8.0, 16.0}).Frame(FlexFrameOptions{.maxWidth = std::numeric_limits<double>::infinity(), .minHeight = kAccessoryLeast}).GlassEffect().Id("accessory"));
        const double bottom = std::round(std::max(TabBarMargin, Env<SafeAreaInsetsKey>().bottom));
        return std::move(content).SafeAreaInset(Edge::Bottom, HorizontalAlignment::Center, CustomLayout(std::make_shared<FootLayout>(bottom, *small), std::move(foot)), 0.0);
    }

    //@re D UIKitCore sub_184997F84
    Runtime::Element Bar(int at, std::function<void()> open) const {
        using namespace Runtime;
        const auto measure = Env<LabelMeasureKey>();
        const double scale = Env<DisplayScaleKey>();
        const auto text = [&](const std::string& words, double points, FontWeight weight) { return measure && !words.empty() ? measure->MeasureIn(words, points, {.weight = weight}, scale) : Size{}; };
        BarLook look;
        look.accessory = options.accessory.has_value(), look.selected = at, look.small = *small, look.hint = *hint, look.appearance = Env<AppearanceKey>();
        look.tint = AccentColor(look.appearance);
        const auto art = Env<ControlArtKey>();
        look.red = (art ? art->SystemColor("systemRedColor", look.appearance) : std::nullopt).value_or(look.tint);
        auto drawing = std::make_shared<PhoneDrawing>();
        for (const Tab& tab : tabs) {
            Face face{tab.title, tab.symbol, tab.badge, {}, text(tab.title, kTitlePoints, FontWeight::Medium), text(tab.title, kTitlePoints, FontWeight::Semibold), text(tab.badge, kBadgePoints, FontWeight::Medium)};
            if (measure && !tab.symbol.empty()) face.glyph = measure->MeasureSymbolAt(tab.symbol, kSymbolPoints, scale, SymbolScalars(FontWeight::Medium, ImageScale::Large)).value_or(Size{});
            look.natural.push_back(std::max(face.glyph.width, face.chosen.width));
            drawing->titles.push_back(tab.title), look.faces.push_back(std::move(face));
        }
        drawing->selected = at;
        LeafOptions leaf;
        leaf.kind = PhoneControlKind;
        leaf.sizing = [](const ProposedSize& proposal) { return Size{proposal.width.value_or(320.0), TabBarHeight}; };
        leaf.input = std::make_shared<BarInput>(*model, look.natural, look.accessory, selection, tick, small, std::move(open));
        leaf.describe = Describe;
        // What each tab takes, then whether there is an accessory: the frames go by the bar's width.
        drawing->range = look.natural, drawing->range.push_back(look.accessory ? 1.0 : 0.0);
        drawing->append = [model = *model, look = std::move(look)](const PhoneCanvas& canvas) { return AppendBar(canvas, *model, look); };
        leaf.payload = std::move(drawing);
        return Leaf(std::move(leaf)).Id("bar");
    }
};

} // namespace

// Up to three tabs are as wide as they ask, 32 between what they show; more fill the bar. What a tab shows begins 24 from the bar's edge (15 with more than
// four) or nearer where they are many, and the tab itself goes on to 4 from it.
//@re D UIKitCore sub_184996898
TabBarPlaces TabBarLayout(std::span<const double> natural, double width, bool accessory) {
    const double n = static_cast<double>(natural.size()), room = std::max(width - 2.0 * TabBarMargin, 0.0), gaps = std::max(n - 1.0, 0.0);
    TabBarPlaces out;
    out.platter = {TabBarMargin, 0.0, room, TabBarHeight};
    if (natural.empty()) return out;
    const bool fills = natural.size() > 3 || accessory;
    double inset = natural.size() > 4 ? 15.0 : 24.0, spacing = 32.0;
    std::vector<double> widths;
    for (const double w : natural) widths.push_back(std::max(kLeast, w + (fills ? 12.0 : 0.0)));
    const auto sum = [&] { return std::accumulate(widths.begin(), widths.end(), 0.0); };
    double inside = room - 2.0 * inset;
    if (fills) {
        const double widest = *std::ranges::max_element(widths), even = (inside - 2.0 * gaps) / n;
        bool equal = false;
        if (gaps > 0.0 && (inside - sum()) / gaps < 14.0) inset = std::min(inset, 14.0);
        else if (kLeast >= widest) equal = true;
        else inset = std::min(inset, 18.0), equal = widest <= even;
        inside = room - 2.0 * inset;
        if (equal) std::ranges::fill(widths, natural.size() > 1 ? std::max(std::min(widest, even), inside / n - (inset - kInset)) : even);
        else if (const double all = sum(); all < inside)
            for (double& w : widths) w *= inside / all;
        spacing = 0.0;
    } else {
        const double whole = sum() + gaps * spacing + 2.0 * inset;
        if (whole < room) out.platter.x += (room - whole) * 0.5, out.platter.width = whole;
        inside = out.platter.width - 2.0 * inset;
    }
    for (double over = sum() + gaps * spacing - inside; over > 1.0e-9;) {
        double least = std::numeric_limits<double>::infinity(), many = 0.0;
        for (const double w : widths)
            if (w > kLeast) least = std::min(least, w - kLeast), ++many;
        const double by = many > 0.0 ? std::min(least, over / many) : over / n;
        for (double& w : widths)
            if (many == 0.0 || w > kLeast) w -= by;
        over -= by * (many > 0.0 ? many : n);
    }
    if (fills) spacing = gaps > 0.0 ? (inside - sum()) / gaps : 0.0;
    double x = out.platter.x + inset;
    for (const double w : widths) out.tabs.push_back({x - (inset - kInset), kInset, w + 2.0 * (inset - kInset), TabBarHeight - 2.0 * kInset}), x += w + spacing;
    return out;
}

// 64 points of a drag are the whole way. What is not the whole way as the scroll comes to rest is none of it, and either end of the content opens the bar.
//@re D UIKitCore sub_1860476A8
std::optional<bool> TabBarScrollAway::Tell(const Runtime::ScrollGeometry& geometry, Runtime::ScrollMotion motion) {
    constexpr double kWay = 64.0;
    const double range = geometry.content.height + geometry.insets.top + geometry.insets.bottom - geometry.container.height;
    const double offset = std::clamp(geometry.offset.y, 0.0, std::max(range, 0.0)), by = last_ ? offset - *last_ : 0.0;
    last_ = offset;
    if (motion != Runtime::ScrollMotion::Interacting && motion != Runtime::ScrollMotion::Decelerating) {
        if (!std::exchange(active_, false)) return std::nullopt;
        progress_ = std::floor(progress_);
        return progress_ >= 1.0;
    }
    const double v = up_ ? -by : by;
    if (v == 0.0 || range < kWay * 1.5) return std::nullopt;
    if (progress_ > 0.0 && ((v > 0.0 && (up_ ? offset <= 0.0 : offset >= range)) || (v < 0.0 && (up_ ? offset >= range : offset <= 0.0)))) {
        Open();
        return false;
    }
    if (!active_ && (v > 0.0 ? progress_ >= 1.0 : progress_ <= 0.0)) return std::nullopt;
    active_ = true, progress_ = std::clamp(progress_ + v / kWay, 0.01, 1.0);
    if (progress_ < 1.0) return std::nullopt;
    active_ = false;
    return true;
}

//@own: the tab whose middle is nearest
int TabBarModel::TabAt(double x) const {
    int found = -1;
    for (std::size_t i = 0; i < places_.tabs.size(); ++i)
        if (found < 0 || std::abs(Middle(places_.tabs[i]) - x) < std::abs(Middle(places_.tabs[static_cast<std::size_t>(found)]) - x)) found = static_cast<int>(i);
    return found;
}

// A finger on the chosen tab's pill takes it, though a neighbour's place goes under it.
//@re D UIKitCore sub_185FD33F0
void TabBarModel::Down(Point at, const TabBarPlaces& places, int selected) {
    places_ = places, held_ = !places.tabs.empty(), from_ = x_ = at;
    if (!held_) return;
    const bool own = selected >= 0 && selected < static_cast<int>(places.tabs.size()) && at.x >= places.tabs[static_cast<std::size_t>(selected)].x && at.x < Right(places.tabs[static_cast<std::size_t>(selected)]);
    at_ = own ? selected : TabAt(at.x);
    const Rect& tab = places.tabs[static_cast<std::size_t>(at_)];
    grip_ = std::clamp((at.x - tab.x) / tab.width, 0.0, 1.0);
}

//@re D UIKitCore sub_185FD2B08
void TabBarModel::Move(Point at) {
    if (!held_) return;
    x_ = at;
    if (std::abs(at.x - from_.x) >= 4.0) at_ = TabAt(Center());
}

//@re D UIKitCore sub_185FD2B08
int TabBarModel::Up() { return std::exchange(held_, false) ? at_ : -1; }

//@re D UIKitCore sub_185FD2B08
double TabBarModel::Center() const {
    if (at_ < 0) return 0.0;
    const Rect& tab = places_.tabs[static_cast<std::size_t>(at_)];
    if (std::abs(x_.x - from_.x) < 4.0) return Middle(tab);
    const double half = tab.width * 0.5;
    return std::clamp(x_.x + (0.5 - grip_) * tab.width, places_.platter.x + kInset + half, std::max(Right(places_.platter) - kInset - half, places_.platter.x + kInset + half));
}

//@own: a tab view in an iPhone's form
Runtime::Element PhoneTabView(std::vector<Tab> tabs, Runtime::Binding<int> selection, TabViewOptions options) { return PhoneTabs{std::move(tabs), std::move(selection), std::move(options)}; }

namespace {

struct TabsView {
    std::vector<Tab> tabs;
    Runtime::Binding<int> selection;
    TabViewOptions options;
    //@own: by the idiom around it
    Runtime::Element body() const {
        if (Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone) return PhoneTabView(tabs, selection, options);
        std::vector<std::string> titles;
        for (const Tab& tab : tabs) titles.push_back(tab.title);
        const int at = std::clamp(*selection, 0, std::max(static_cast<int>(tabs.size()) - 1, 0));
        return TabView(std::move(titles), selection, tabs.empty() ? Runtime::Element(Runtime::Spacer(0.0)) : Runtime::Element(tabs[static_cast<std::size_t>(at)].content).Id(std::to_string(at)));
    }
};

} // namespace

//@own: the tabs with what they are told
Runtime::Element TabView(std::vector<Tab> tabs, Runtime::Binding<int> selection, TabViewOptions options) { return TabsView{std::move(tabs), std::move(selection), std::move(options)}; }

} // namespace Glassier::Components
