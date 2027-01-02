#include <Glassier/Components/Stepper.h>

#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/Name.h>

#include <array>
#include <cstddef>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

// Indexed by MacSizeClass 0..4 (mini, small, medium, large, xlarge): the button's width (sub_195DF8DFC, the classes 0 and 5..7 give
// 13), its height (sub_195DF8EDC), its radius with the bordered flag (table 0x195F98B50), the chevron's size (dbl_195F98BD0) and the
// divider's horizontal padding (0x195F988C8). StepperProgress26B131.md 10.1, 11.1, 11.4.
constexpr std::array<double, 5> kWidth{13.0, 17.0, 20.0, 23.0, 30.0};
constexpr std::array<double, 5> kHeight{10.0, 10.0, 12.0, 14.0, 18.0};
constexpr std::array<double, 5> kRadius{4.0, 5.0, 6.0, 7.0, 9.0};
constexpr std::array<double, 5> kChevron{8.5, 10.0, 13.0, 13.0, 13.0};
constexpr std::array<double, 5> kDividerInset{2.0, 3.0, 3.0, 4.0, 5.0};

//@own: whether a point lies in a rectangle
bool Inside(Point p, const Rect& r) { return p.x >= r.x && p.x < r.x + r.width && p.y >= r.y && p.y < r.y + r.height; }

} // namespace

//@re D DesignLibrary sub_195DF8DFC
StepperMetrics StepperMetricsOf(ControlSize size) {
    const auto c = static_cast<std::size_t>(MacSizeClassOf(size));
    const std::size_t i = c < kWidth.size() ? c : 2;
    StepperMetrics m;
    m.width = kWidth[i], m.buttonHeight = kHeight[i], m.radius = kRadius[i], m.chevronPointSize = kChevron[i], m.dividerInset = kDividerInset[i];
    m.semibold = c == 4;   // sub_195DF8DA0: semibold for xlarge, bold otherwise
    return m;
}

//@re D DesignLibrary MacStepper.body_getter
Rect StepperHalfFrame(bool up, const StepperMetrics& m) {
    return {0.0, up ? 0.0 : m.buttonHeight + 2.0 * StepperSpacing + StepperDividerHeight, m.width, m.buttonHeight};
}

//@re D DesignLibrary MacStepper.body_getter
double StepperHeight(const StepperMetrics& m) { return 2.0 * m.buttonHeight + 2.0 * StepperSpacing + StepperDividerHeight; }

//@re D AppKit sub_18B63E4CC
int StepperHitHalf(Point point, const StepperMetrics& m) {
    if (Inside(point, StepperHalfFrame(true, m))) return 1;
    if (Inside(point, StepperHalfFrame(false, m))) return 2;
    return 0;
}

//@re D AppKit _NSStepperBeginTrackingMouse
std::vector<bool> StepperTracker::Down(int half, bool autorepeat) {
    held_ = true, repeating_ = false, starting_ = false, key_ = false;
    if (half != 0) up_ = half == 1;
    highlighted_ = half != 0;
    if (!autorepeat || half == 0) return {};
    // _shouldSendActionForEventType:1 with autorepeat: the action at mouse-down, then the periodic timer (getPeriodicDelay:interval:).
    repeating_ = true, starting_ = true;
    return {up_};
}

//@re D AppKit _NSStepperContinueTrackingMouse
std::vector<bool> StepperTracker::Drag(int half) {
    if (!held_) return {};
    if (half != 0) up_ = half == 1;
    highlighted_ = half != 0;
    return {};
}

//@re D AppKit -[NSStepper _stopTrackingFromPoint:endingAtPoint:]
std::vector<bool> StepperTracker::Up(bool inside, bool autorepeat) {
    if (!held_) return {};
    held_ = false, highlighted_ = false, repeating_ = false;
    // Without autorepeat: the action on the ended state iff the release is in the tracking rect, the half last tracked.
    if (!autorepeat && inside) return {up_};
    return {};
}

//@re D AppKit -[NSStepper _doSingleStep:]
void StepperTracker::Key(bool up) {
    if (held_) return;
    up_ = up, highlighted_ = true, key_ = true, keyEnds_.reset();
}

// A periodic action while not highlighted sends no step (_sendActionFrom:updateValue: skips the value when highlighted is NO with
// autorepeat), so the timer runs on but only steps over a half.
//@re D AppKit -[NSStepper _sendActionFrom:updateValue:]
std::vector<bool> StepperTracker::Due(double now) {
    std::vector<bool> steps;
    if (key_ && !keyEnds_) keyEnds_ = now + StepperKeyHighlight;
    if (key_ && now >= *keyEnds_) key_ = false, highlighted_ = false;
    if (starting_) next_ = now + StepperPeriodicDelay, starting_ = false;
    while (held_ && repeating_ && now >= next_) {
        if (highlighted_) steps.push_back(up_);
        next_ += StepperPeriodicInterval;
    }
    return steps;
}

//@own: when the periodic timer next fires
std::optional<double> StepperTracker::Next() const {
    if (key_) return keyEnds_;
    if (held_ && repeating_ && !starting_) return next_;
    return std::nullopt;
}

namespace {

// The stepper's pointer: the halves are the two buttons' frames; hover gives a half rollover, as SwiftUI's own tracking does.
class StepperInput final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input over the view's model and tracker
    StepperInput(StepperModel model, std::function<void(double)> action, std::shared_ptr<StepperTracker> tracker, Runtime::State<int> hovered,
                 Runtime::State<int> tick, StepperMetrics metrics, bool enabled)
        : model_(model), action_(std::move(action)), tracker_(std::move(tracker)), hovered_(std::move(hovered)), tick_(std::move(tick)), metrics_(metrics),
          enabled_(enabled) {}

    //@own: only the two halves take the pointer
    bool Contains(Point point, Size) const override { return StepperHitHalf(point, metrics_) != 0; }

    //@own: the press tracked as AppKit does, each step sent through the model
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        const int half = StepperHitHalf(point, metrics_);
        if (phase == Runtime::PointerPhase::Move) {
            if (*hovered_ != half) hovered_ = half;
            return;
        }
        if (phase == Runtime::PointerPhase::Leave) {
            if (*hovered_ != 0) hovered_ = 0;
            return;
        }
        if (!enabled_) return;
        std::vector<bool> steps;
        if (phase == Runtime::PointerPhase::Down) steps = tracker_->Down(half, model_.autorepeat);
        else if (phase == Runtime::PointerPhase::Drag) steps = tracker_->Drag(half);
        else if (phase == Runtime::PointerPhase::Up || phase == Runtime::PointerPhase::Cancel)
            steps = tracker_->Up(phase == Runtime::PointerPhase::Up && point.x >= 0.0 && point.y >= 0.0 && point.x < size.width && point.y < size.height,
                                 model_.autorepeat);
        Send(steps);
        tick_ = *tick_ + 1;   // the highlighted half is drawn from the tracker
    }

    //@re D AppKit -[NSStepper moveUp:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up || (key != Runtime::Key::Up && key != Runtime::Key::Down)) return false;
        const bool up = key == Runtime::Key::Up;
        tracker_->Key(up);
        Send({up});
        tick_ = *tick_ + 1;
        return true;
    }
    bool Focusable() const override { return enabled_; }
    // MacStepper's content shape: the whole of it with its halves' outer corners.
    //@re D DesignLibrary MacStepper.body_getter
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, metrics_.radius}; }

    //@own: the periodic steps that fell due
    std::optional<double> Wake(double now) override {
        const bool highlighted = tracker_->Highlighted();
        Send(tracker_->Due(now));
        if (tracker_->Highlighted() != highlighted) tick_ = *tick_ + 1;
        return tracker_->Next();
    }

private:
    //@re D AppKit -[NSStepper _sendActionFrom:updateValue:]
    void Send(const std::vector<bool>& steps) {
        for (const bool up : steps) {
            if (!StepperStepChangesValue(up, model_)) continue;
            model_.value = StepperStepValue(up, model_);
            if (action_) action_(model_.value);
        }
    }

    StepperModel model_;
    std::function<void(double)> action_;
    std::shared_ptr<StepperTracker> tracker_;
    Runtime::State<int> hovered_, tick_;
    StepperMetrics metrics_;
    bool enabled_;
};

//@re D AppKit -[NSStepperCell accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const StepperDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Stepper, node.enabled = d.enabled;
    node.range = {d.model.value, d.model.minValue, d.model.maxValue, d.model.increment};
    node.adjust = Runtime::AccessibilityArrows(item);
}

} // namespace

// The half's state (sub_18B63EAF8): disabled when it cannot step or the view is disabled, pressed while highlighted on that half, else
// idle; rollover from the hover.
//@re D AppKit sub_18B63EAF8
Runtime::Element StepperView::body() {
    if (Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone) return PhoneStepper(model, action);
    const bool enabled = Runtime::Env<IsEnabledKey>();
    auto drawing = std::make_shared<StepperDrawing>();
    drawing->metrics = StepperMetricsOf(Runtime::Env<ControlSizeKey>());
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->enabled = enabled, drawing->model = model;
    const StepperTracker& t = **tracker;
    const auto state = [&](bool up, bool can) {
        if (!enabled || !can) return InteractionState::Disabled;
        if (t.Highlighted() && t.TrackingUp() == up) return InteractionState::Pressed;
        if (!t.Held() && *hovered == (up ? 1 : 2)) return InteractionState::Rollover;
        return InteractionState::Idle;
    };
    drawing->up = state(true, StepperCanIncrement(model)), drawing->down = state(false, StepperCanDecrement(model));
    const StepperMetrics m = drawing->metrics;
    Runtime::LeafOptions leaf;
    leaf.kind = StepperKind;
    leaf.sizing = [m](const Runtime::ProposedSize&) { return Size{m.width, StepperHeight(m)}; };
    leaf.input = std::make_shared<StepperInput>(model, action, *tracker, hovered, pressedTick, m, enabled);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

//@own: Stepper over a model
Runtime::Element Stepper(StepperModel model, std::function<void(double)> action) { return StepperView{model, std::move(action)}; }

// Each half: its shape filled by MacButtonGlassInteractionFill (clear at rest and disabled, .quinary hovered, .quaternary pressed; the
// type is inferred from the shape view's layout, seam StepperHalfFill), the up half's top corners and the down half's bottom ones
// rounded; the chevron in .secondary (the Environment<Bool> that would make it ButtonForegroundStyle is not identified, seam
// StepperChevronStyle). The divider is a 1 point capsule of ControlBorderShapeStyle inset by the size's padding: black in light,
// white in dark at 0.125, halved disabled, plusDarker in light and plusLighter in dark (the visibility key taken as visible, seam
// StepperDividerKey). The focus ring goes around the content shape (that the shape is for the focus effect too is not read, seam
// StepperFocusRing).
//@re D DesignLibrary sub_195DF89A4
void AppendSteppers(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != StepperKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const StepperDrawing*>(item.payload.get());
        const StepperMetrics& m = d.metrics;
        const Point at{origin.x + item.frame.x, origin.y + item.frame.y};
        const bool dark = d.appearance == Appearance::Dark;
        for (const bool up : {true, false}) {
            const Rect half = StepperHalfFrame(up, m);
            const Rect frame{at.x + half.x, at.y + half.y, half.width, half.height};
            const InteractionState state = up ? d.up : d.down;
            if (state == InteractionState::Rollover || state == InteractionState::Pressed || state == InteractionState::DeeplyPressed) {
                ControlOverlay fill;
                fill.frame = frame, fill.continuous = true;
                fill.color = HierarchicalColor(state == InteractionState::Rollover ? HierarchicalLevel::Quinary : HierarchicalLevel::Quaternary, d.appearance);
                fill.clip = frame, fill.clipRadius = m.radius, fill.clipCorners = up ? 3 : 12;
                parts.push_back(std::move(fill));
            }
            ControlOverlay chevron;
            chevron.frame = frame;
            chevron.symbol = up ? "chevron.up"_symbol : "chevron.down"_symbol;
            chevron.pointSize = m.chevronPointSize;
            chevron.weight = m.semibold ? Symbol::MediumSemiboldScalars : Symbol::MediumBoldScalars;
            chevron.color = HierarchicalColor(HierarchicalLevel::Secondary, d.appearance);
            parts.push_back(std::move(chevron));
        }
        const bool disabled = !d.enabled;
        ControlOverlay divider;
        divider.frame = {at.x + m.dividerInset, at.y + m.buttonHeight + StepperSpacing, m.width - 2.0 * m.dividerInset, StepperDividerHeight};
        divider.cornerRadius = StepperDividerHeight * 0.5, divider.continuous = true;
        divider.color = dark ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.0f, 0.0f, 0.0f, 1.0f};
        divider.opacity = 0.125 * (disabled ? 0.5 : 1.0);
        divider.plusLighter = dark, divider.plusDarker = !dark;
        parts.push_back(std::move(divider));
    }
}

} // namespace Glassier::Components
