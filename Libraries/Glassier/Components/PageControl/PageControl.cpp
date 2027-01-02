#include <Glassier/Components/PageControl.h>

#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/Font.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/MaterialFill.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Runtime/Accessibility.h>
#include <Glassier/Runtime/UnitCurve.h>
#include <Glassier/Symbol/Name.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <string>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kSpacing = 8.0, kAcross = 28.0, kDown = 16.0;
constexpr double kScrubDelay = 0.15, kScrubStart = 16.0, kFlick = 800.0, kTapsTogether = 0.75;

//@own: the seconds of a steady clock, for the finger's speed
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: how many dots beside the page stay whole
double Beside(int visible) { return std::clamp((visible - 2) / 2, 0, 2); }

struct PageControlView {
    int pages = 0, current = 0;
    std::function<void(int)> action;
    PageControlBackground background = PageControlBackground::Automatic;
    Runtime::State<std::shared_ptr<PageControlModel>> model = std::make_shared<PageControlModel>();
    Runtime::State<bool> scrubbing = false;
    Runtime::Element body() const;
};

class Input final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input of one description of a page control
    Input(const PageControlView& view, double dot, bool enabled, bool precise) : view_(view), dot_(dot), enabled_(enabled), precise_(precise) {}

    //@own: the finger to the model, the page to the caller
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        PageControlModel& model = **view_.model;
        if (!enabled_ || view_.pages == 0) return;
        std::optional<int> page;
        if (phase == Phase::Down) model.Down(point.x, {view_.pages, dot_, size.width}, view_.current, precise_, Now());
        else if (phase == Phase::Drag) page = model.Move(point.x, Now());
        else if (phase == Phase::Up) page = model.Up();
        else if (phase == Phase::Cancel) model.Cancel();
        Tell(page);
    }
    //@own: a press that lasts becomes a scrub
    std::optional<double> Wake(double now) override {
        const std::optional<double> next = (*view_.model)->Due(now);
        Tell({});
        return next;
    }
    //@own: the arrows, for a keyboard
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up || (key != Runtime::Key::Left && key != Runtime::Key::Right) || view_.pages == 0) return false;
        Tell(std::clamp(view_.current + (key == Runtime::Key::Right ? 1 : -1), 0, view_.pages - 1));
        return true;
    }
    bool Focusable() const override { return enabled_; }
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, size.height * 0.5}; }

private:
    //@own: what changed to the view and the caller
    void Tell(std::optional<int> page) {
        if (const bool now = (*view_.model)->Scrubbing(); now != *view_.scrubbing) view_.scrubbing = now;
        if (page && *page != view_.current && view_.action) view_.action(*page);
    }
    PageControlView view_;
    double dot_;
    bool enabled_, precise_;
};

//@re D UIKitCore -[UIPageControl accessibilityTraits]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PhoneDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Slider, node.enabled = d.enabled;
    node.range = {d.range.at(0), d.range.at(1), d.range.at(2), d.range.at(3)};
    node.adjust = Runtime::AccessibilityArrows(item);
}

// The page goes on a spring of 0.15 with no bounce. Its dot is white at once, and the last one's fades in a quarter of a second.
//@re D UIKitCore -[_UIInteractivePageControlVisualProvider layoutSubviews]
bool Append(const PhoneCanvas& canvas, PageControlModel& model, PhoneClock& clock, std::vector<double>& lit, const PageDots& dots, int current, double points, const Color& other) {
    const double step = clock.Step(canvas.time);
    model.shown.Advance(step);
    if (!model.laid || !canvas.time) model.shown.Jump(current), model.laid = true;
    else if (model.shown.Target() != current) model.shown.SetTarget(current, Runtime::ValueAnimation::Spring(0.15, 1.0));
    model.start = dots.Start(model.start, std::clamp(model.shown.Value(), 0.0, std::max(dots.count - 1.0, 0.0)));
    lit.resize(static_cast<std::size_t>(dots.count), 0.0);
    bool fading = false;
    for (int page = 0; page < dots.count; ++page) {
        double& part = lit[static_cast<std::size_t>(page)];
        part = page == current ? 1.0 : canvas.time ? std::max(0.0, part - step / 0.25) : 0.0;
        fading = fading || (page != current && part > 0.0);
        const double scale = dots.Scale(page, model.start);
        if (scale <= 0.0) continue;
        const double size = dots.dot * scale, eased = part * part;
        ControlOverlay dot;
        dot.frame = {canvas.frame.x + dots.Center(page, model.start) - size * 0.5, canvas.frame.y + (canvas.frame.height - size) * 0.5, size, size};
        dot.symbol = "circlebadge.fill"_symbol, dot.pointSize = points * scale, dot.weight = SymbolScalars(FontWeight::Regular, ImageScale::Small);
        dot.color = {std::lerp(other.r, 1.0f, static_cast<float>(eased)), std::lerp(other.g, 1.0f, static_cast<float>(eased)), std::lerp(other.b, 1.0f, static_cast<float>(eased)),
                     std::lerp(other.a, 1.0f, static_cast<float>(eased))};
        canvas.parts.push_back(std::move(dot));
    }
    return fading || !model.shown.Settled();
}

struct Kept {
    PhoneClock clock;
    std::vector<double> lit;
};

// A dot is circlebadge.fill, small, as large as a footnote. The others are white at 0.45, over the platter black at 0.25, or white in a dark appearance.
//@re D UIKitCore -[_UIInteractivePageControlVisualProvider _indicatorColorForEnabled:]
Runtime::Element PageControlView::body() const {
    const bool enabled = Runtime::Env<IsEnabledKey>(), platter = background == PageControlBackground::Prominent || (background == PageControlBackground::Automatic && *scrubbing);
    const double points = TextStyleSize(TextStyle::Footnote, InterfaceIdiom::Phone, Runtime::Env<DynamicTypeSizeKey>());
    const auto measure = Runtime::Env<LabelMeasureKey>();
    const Size glyph = measure ? measure->MeasureSymbolAt("circlebadge.fill"_symbol, points, Runtime::Env<DisplayScaleKey>(), SymbolScalars(FontWeight::Regular, ImageScale::Small)).value_or(Size{}) : Size{};
    const double dot = glyph.width, grey = platter && Runtime::Env<AppearanceKey>() != Appearance::Dark ? 0.0 : 1.0;
    const Color other{static_cast<float>(grey), static_cast<float>(grey), static_cast<float>(grey), platter ? 0.25f : 0.45f};
    const int at = std::clamp(current, 0, std::max(pages - 1, 0));
    auto drawing = std::make_shared<PhoneDrawing>();
    drawing->enabled = enabled, drawing->range = {at + 1.0, 1.0, static_cast<double>(std::max(pages, 1)), 1.0};
    drawing->append = [model = *model, kept = std::make_shared<Kept>(), count = pages, at, dot, points, other](const PhoneCanvas& canvas) {
        return Append(canvas, *model, kept->clock, kept->lit, {count, dot, canvas.frame.width}, at, points, other);
    };
    Runtime::LeafOptions leaf;
    leaf.kind = PhoneControlKind;
    leaf.sizing = [whole = pages * dot + std::max(pages - 1, 0) * kSpacing + kAcross, least = 5.0 * dot + 4.0 * kSpacing + kAcross, height = glyph.height + kDown](const Runtime::ProposedSize& proposal) {
        return Size{std::min(whole, std::max(proposal.width.value_or(whole), least)), height};
    };
    leaf.input = std::make_shared<Input>(*this, dot, enabled, Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Mac);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf)).Background(Runtime::Element(Runtime::Spacer(0.0)).Background(FillMaterial::Thin, ButtonBorderShape::Capsule()).Opacity(platter ? 1.0 : 0.0));
}

} // namespace

//@re D UIKitCore -[_UIPageIndicatorStore numberOfVisibleIndicatorsForStartIndex:fittingLength:hasExpandedActiveIndicator:]
int PageDots::Visible() const {
    return dot <= 0.0 ? 0 : std::clamp(static_cast<int>(std::floor((width - kAcross + kSpacing + 1e-6) / (dot + kSpacing))), 0, count);
}

// The window stays where it is while the page is inside it with what stays whole beside it.
//@re D UIKitCore -[_UIInteractivePageControlVisualProvider layoutSubviews]
double PageDots::Start(double from, double page) const {
    const int visible = Visible();
    if (visible == 0) return 0.0;
    const double beside = Beside(visible), most = std::max(page - beside, 0.0), least = std::min(static_cast<double>(count), page + beside + 1.0) - visible;
    const double start = from >= most ? most : from > least ? std::round(from) : least;
    return std::clamp(start, 0.0, static_cast<double>(count - visible));
}

//@re D UIKitCore -[_UIInteractivePageControlVisualProvider _indicatorScaleForPage:]
double PageDots::Scale(int page, double start) const {
    const int visible = Visible();
    const double beside = Beside(visible), at = page - start, n = visible;
    const bool first = start < 0.999, last = start > count - n - 1.0;
    const auto toward = [&](double whole) { return (at - n) / (whole - n); };
    const double end = std::max(start, start + n - 1.0);
    double part = 1.0;
    if (page == 0 && first && beside >= 1.0) part = at + 1.0;
    else if (page == 1 && first && beside >= 2.0) part = (at + 0.5) / 1.5;
    else if (page == count - 1 && last && beside >= 1.0) part = toward(n - 1.0);
    else if (page == count - 2 && last && beside >= 2.0) part = toward(n - 1.5);
    else if (start != 0.0 && at < beside) part = (at + 1.0) / (beside + 1.0);
    else if (end + 1.0 != count && end - beside < page) part = toward(n - 1.0 - beside);
    static const Runtime::UnitCurveBezier curve{0.375, -0.125, -0.3125, 0.125};
    return std::abs(curve.ValueAt(std::clamp(part, 0.0, 1.0)));
}

//@re D UIKitCore -[_UIPageIndicatorStore indicatorPositionForContinuousPage:expandedIndicatorPage:]
double PageDots::Center(double page, double start) const {
    const double n = Visible(), shown = n * dot + std::max(n - 1.0, 0.0) * kSpacing;
    return (width - shown) * 0.5 + dot * 0.5 + (page - start) * (dot + kSpacing);
}

//@re D UIKitCore -[_UIInteractivePageControlVisualProvider _preciseIndicatorPageForPoint:]
double PageDots::PageAt(double x, double start) const { return start + (x - Center(start, start)) / (dot + kSpacing) + 0.5; }

//@own: a page of those there are
int PageControlModel::Clamped(double page) const { return static_cast<int>(std::clamp(std::floor(page), 0.0, std::max(dots_.count - 1.0, 0.0))); }

//@re D UIKitCore -[_UIInteractivePageControlVisualProvider didScrubPageControl:]
void PageControlModel::Down(double x, const PageDots& dots, int page, bool precise, double time) {
    held_ = true, scrubbing_ = past_ = false, precise_ = precise;
    dots_ = dots, page_ = page, from_ = x_ = x, since_.reset(), time_ = time;
    velocity_ = {}, velocity_.Add({x, 0.0}, time);
    offset_ = dots.Center(page, start) - dots.Center(Clamped(dots.PageAt(x, start)), start);
}

// The finger goes 16 points before the page does, and keeps to the current dot, wherever it began.
//@re D UIKitCore -[_UIInteractivePageControlVisualProvider displayLinkTicked:]
std::optional<int> PageControlModel::Move(double x, double time) {
    if (!held_) return std::nullopt;
    x_ = x, velocity_.Add({x, 0.0}, time);
    past_ = past_ || std::abs(x - from_) > kScrubStart;
    if (!scrubbing_ || !past_) return std::nullopt;
    return page_ = Clamped(dots_.PageAt(x + offset_, start));
}

// A scrub let go faster than 800 points a second goes to the end. A tap goes to the side of the current dot it is on; another one at the same place soon
// after goes the same way, though the dot has passed it.
//@re D UIKitCore -[_UIInteractivePageControlVisualProvider didTapPageControl:]
std::optional<int> PageControlModel::Up() {
    if (!std::exchange(held_, false)) return std::nullopt;
    if (std::exchange(scrubbing_, false)) {
        const double speed = velocity_.Velocity().x;
        return std::abs(speed) > kFlick ? std::optional(speed > 0.0 ? dots_.count - 1 : 0) : std::nullopt;
    }
    if (past_) return std::nullopt;
    if (precise_) return Clamped(dots_.PageAt(x_, start));
    const bool again = lastWay_ != 0 && time_ - lastTap_ < kTapsTogether && std::abs(x_ - lastTapX_) <= kSpacing;
    const double off = x_ - dots_.Center(page_, start);
    if (dots_.count == 2) return 1 - page_;
    if (!again) lastWay_ = std::abs(off) <= dots_.dot * 0.5 ? 0 : off > 0.0 ? 1 : -1;
    lastTap_ = time_, lastTapX_ = x_;
    return Clamped(page_ + lastWay_);
}

//@re D UIKitCore -[_UIInteractivePageControlVisualProvider prepare]
std::optional<double> PageControlModel::Due(double now) {
    if (!held_ || scrubbing_) return std::nullopt;
    if (!since_) since_ = now;
    if (now - *since_ < kScrubDelay) return *since_ + kScrubDelay;
    scrubbing_ = true;
    return std::nullopt;
}

//@own: a page control as a Runtime element
Runtime::Element PageControl(int pages, int current, std::function<void(int)> action, PageControlBackground background) { return PageControlView{pages, current, std::move(action), background}; }

namespace {

struct PagedView {
    std::vector<Runtime::Element> pages;
    Runtime::Binding<int> selection;
    PageIndexDisplay index;
    PageControlBackground background;

    //@re D SwiftUI PageTabViewStyle
    Runtime::Element body() const {
        using namespace Runtime;
        const int count = static_cast<int>(pages.size());
        const Binding<std::optional<std::string>> shown([selection = selection] { return std::optional(std::to_string(*selection)); },
                                                        [selection = selection, count](const std::optional<std::string>& id) {
                                                            if (!id) return;
                                                            if (const int page = std::stoi(*id); page < count && page != *selection) selection.Set(page);
                                                        });
        Element scroll = GeometryReader([pages = pages](const GeometryProxy& proxy) {
            std::vector<Element> row;
            for (std::size_t i = 0; i < pages.size(); ++i) row.push_back(Element(pages[i]).Frame({.width = proxy.GetSize().width, .height = proxy.GetSize().height}).Id(std::to_string(i)));
            return Element(ScrollContainer{{.horizontal = true, .vertical = false}, HStack({.spacing = 0.0}, std::move(row)).ScrollTargetLayout()});
        });
        scroll = std::move(scroll).ScrollTargetBehavior(Runtime::ScrollTargetBehavior::SinglePage()).ScrollIndicators(ScrollIndicatorVisibility::Hidden).ScrollPosition(shown);
        if (index == PageIndexDisplay::Never || (index == PageIndexDisplay::Automatic && count < 2)) return scroll;
        const auto go = [selection = selection](int page) { WithAnimation(Animation::Default(), [&] { selection.Set(page); }); };
        return std::move(scroll).Overlay(PageControl(count, *selection, go, background), Alignment::Bottom());
    }
};

} // namespace

//@own: the pages with what they are told
Runtime::Element PagedTabView(std::vector<Runtime::Element> pages, Runtime::Binding<int> selection, PageIndexDisplay index, PageControlBackground background) {
    return PagedView{std::move(pages), std::move(selection), index, background};
}

} // namespace Glassier::Components
