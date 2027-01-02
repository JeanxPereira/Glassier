#include <Glassier/Components/Switch.h>

#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/Idiom.h>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <utility>

namespace Glassier::Components {

namespace {

// MacSwitchEngineering.body's two animations (0x195e34e54, 0x195e34e68: 0.47 and 0.7; 0.2).
//@re D DesignLibrary DesignLibrary.MacSwitchEngineering.body_getter
const Runtime::ValueAnimation kValueAnimation = Runtime::ValueAnimation::Spring(0.47, 0.7);
//@re D DesignLibrary DesignLibrary.MacSwitchEngineering.body_getter
const Runtime::ValueAnimation kInteractionAnimation = Runtime::ValueAnimation::EaseInOut(0.2);

//@own: whether the interaction is one the knob grows in
bool IsPressed(InteractionState state) {
    return state == InteractionState::Pressed || state == InteractionState::DeeplyPressed;
}

//@own: a rectangle scaled about its centre, then moved
Rect Scaled(const Rect& r, double sx, double sy, double dx, double dy) {
    const double w = r.width * sx, h = r.height * sy;
    return {r.x + (r.width - w) * 0.5 + dx, r.y + (r.height - h) * 0.5 + dy, w, h};
}

// The switch's input on the Runtime: NSSwitch's tracking and key actions.
class SwitchInput final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input of one description of a switch, sharing its node's tracker and states
    SwitchInput(const SwitchView& view, std::shared_ptr<SwitchTracker> tracker, bool enabled)
        : view_(view), tracker_(std::move(tracker)), enabled_(enabled) {}

    //@own: a pointer event in the switch's coordinates to its tracker
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        if (!enabled_) return;
        using Event = SwitchTracker::Event;
        const Event event = phase == Runtime::PointerPhase::Down ? Event::Down : phase == Runtime::PointerPhase::Up ? Event::Up
                            : phase == Runtime::PointerPhase::Cancel ? Event::Cancel : Event::Move;
        const std::optional<bool> asked = tracker_->Handle(event, point, size, view_.on);
        if (*view_.highlighted != tracker_->Highlighted()) view_.highlighted = tracker_->Highlighted();
        const int presented = tracker_->Presented() ? static_cast<int>(*tracker_->Presented()) : -1;
        if (*view_.presented != presented) view_.presented = presented;
        if (asked) Ask(*asked);
    }

    // performClick: on space; moveRight: and moveLeft: on the arrows.
    //@re D AppKit -[NSSwitch moveRight:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
        switch (key) {
        case Runtime::Key::Space: Ask(!view_.on); return true;
        case Runtime::Key::Right: Ask(true); return true;
        case Runtime::Key::Left: Ask(false); return true;
        default: return false;
        }
    }
    bool Focusable() const override { return enabled_; }
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, size.height * 0.5}; }

private:
    //@own: the caller told when the state asked for is another one
    void Ask(bool on) {
        if (on != view_.on && view_.action) view_.action(on);
    }
    SwitchView view_;
    std::shared_ptr<SwitchTracker> tracker_;
    bool enabled_;
};

} // namespace

//@re D DesignLibrary sub_195E353A0
Size SwitchTrackSize(MacSizeClass sizeClass) {
    return SwitchTrackSizes[static_cast<std::size_t>(sizeClass)];
}

//@re D DesignLibrary sub_195E353A0
Size SwitchKnobSize(MacSizeClass sizeClass, double displayScale) {
    const double fine = displayScale < 2.0 ? 14.0 : 13.0;
    switch (sizeClass) {
    case MacSizeClass::Mini: return {21.0, fine};
    case MacSizeClass::Small: return {26.0, 16.0};
    case MacSizeClass::Medium: return {32.0, 20.0};
    case MacSizeClass::Large: return {38.0, 24.0};
    case MacSizeClass::XLarge: return {47.0, 30.0};
    case MacSizeClass::MiniCompatibility: return {14.0, 11.0};
    case MacSizeClass::SmallCompatibility: return {17.0, fine};
    case MacSizeClass::MediumCompatibility: return {21.0, 16.0};
    }
    return {21.0, 16.0};
}

//@re D DesignLibrary sub_195E353A0
double SwitchKnobPadding(MacSizeClass sizeClass, double displayScale) {
    switch (sizeClass) {
    case MacSizeClass::Mini: return displayScale < 2.0 ? 1.0 : 1.5;
    case MacSizeClass::XLarge: return 3.0;
    case MacSizeClass::MiniCompatibility: return 1.0;
    case MacSizeClass::SmallCompatibility: return displayScale < 2.0 ? 2.0 : 1.5;
    default: return 2.0;
    }
}

//@re D AppKit -[NSSwitch _stateForDragAtPoint:]
bool SwitchTracker::StateForDrag(double x, double width) const {
    if (!mustToggleByDistance_) return x >= width * 0.5;
    const double moved = x - startX_, distance = width * 0.4;
    if (!startState_) return moved > distance;
    return !(-moved > distance);
}

//@re D AppKit -[NSSwitch _updateStateForDragAtPoint:isFinished:isDirectTouch:]
std::optional<bool> SwitchTracker::Handle(Event event, Point point, Size track, bool on) {
    const bool inside = point.x >= 0.0 && point.y >= 0.0 && point.x < track.width && point.y < track.height;
    if (event == Event::Down) {
        if (!inside) return std::nullopt;
        // _initializeTrackingStateForInitialPoint: asks for the state with the last press's mustToggleByDistance.
        tracking_ = highlighted_ = true;
        startState_ = on, startX_ = point.x, everDragged_ = false;
        presented_.reset();
        mustToggleByDistance_ = StateForDrag(point.x, track.width) != on;
        return std::nullopt;
    }
    if (!tracking_) return std::nullopt;
    if (event == Event::Cancel) {
        tracking_ = highlighted_ = false;
        presented_.reset();
        return std::nullopt;
    }
    const bool finished = event == Event::Up;
    const bool shown = presented_.value_or(on);
    const bool wanted = finished && !everDragged_ && inside ? !startState_ : StateForDrag(point.x, track.width);
    if (finished) {
        tracking_ = highlighted_ = false;
        presented_.reset();
        if (wanted != on) everDragged_ = true, mustToggleByDistance_ = false;
        return wanted != on ? std::optional<bool>(wanted) : std::nullopt;
    }
    if (wanted != shown) {
        everDragged_ = true, mustToggleByDistance_ = false;
        presented_ = wanted;
    }
    return std::nullopt;
}

//@own: the pose every animation ends in
SwitchPose SwitchRestPose(const SwitchDrawing& drawing) {
    return {drawing.on ? 1.0 : 0.0, IsPressed(drawing.interaction) ? 1.0 : 0.0, {}};
}

//@re D DesignLibrary sub_195E350E8
Rect SwitchKnobFrame(const SwitchDrawing& drawing, double on) {
    const Size track = SwitchTrackSize(drawing.sizeClass), knob = SwitchKnobSize(drawing.sizeClass, drawing.displayScale);
    const double padding = SwitchKnobPadding(drawing.sizeClass, drawing.displayScale);
    const double travel = track.width - knob.width - padding - padding;
    return {padding + travel * on, (track.height - knob.height) * 0.5, knob.width, knob.height};
}

//@re D DesignLibrary sub_195E353A0
SwitchLook SwitchLookOf(const SwitchDrawing& drawing, const SwitchPose& pose, Point origin, double scale) {
    SwitchLook look;
    const Size track = SwitchTrackSize(drawing.sizeClass);
    const Rect frame{origin.x, origin.y, track.width, track.height};
    // The fills between the off track's and the on track's, the pressed layer between its two states.
    const InteractionState rest = drawing.interaction == InteractionState::Disabled ? InteractionState::Disabled : InteractionState::Idle;
    const ControlFillKind onKind = drawing.appearsActive ? ControlFillKind::Tint : ControlFillKind::Hierarchical;
    const double press = std::clamp(pose.pressed, 0.0, 1.0);
    const auto fills = [&](InteractionState state) {
        const auto off = ControlFillLayers(ControlFillKind::Hierarchical, state, false, drawing.appearance);
        const auto on = ControlFillLayers(onKind, state, true, drawing.appearance);
        std::array<ControlFillLayer, 4> mixed;
        for (std::size_t i = 0; i < mixed.size(); ++i)
            mixed[i] = {AnimatedColor(off[i].color, on[i].color, pose.on), off[i].opacity + (on[i].opacity - off[i].opacity) * pose.on};
        return mixed;
    };
    const auto idle = fills(rest), pressed = fills(InteractionState::Pressed);
    for (std::size_t i = 0; i < idle.size(); ++i) {
        const ControlFillLayer fill{AnimatedColor(idle[i].color, pressed[i].color, rest == InteractionState::Disabled ? 0.0 : press),
                                    rest == InteractionState::Disabled ? idle[i].opacity : idle[i].opacity + (pressed[i].opacity - idle[i].opacity) * press};
        const double opacity = std::clamp(fill.opacity, 0.0, 1.0);
        if (opacity > 0.0 && fill.color.a > 0.0f) look.parts.push_back({frame, track.height * 0.5, fill.color, opacity, {}});
    }
    const double grown = 1.0 + (SwitchKnobPressedScale - 1.0) * pose.pressed;
    const Rect unscaled = SwitchKnobFrame(drawing, pose.on);
    const Rect knob = Scaled({origin.x + unscaled.x, origin.y + unscaled.y, unscaled.width, unscaled.height}, grown * pose.flex.scaleX,
                             grown * pose.flex.scaleY, pose.flex.translateX, pose.flex.translateY);
    const ControlOverlay opaque{knob, std::min(knob.width, knob.height) * 0.5, {1.0f, 1.0f, 1.0f, 1.0f}, 1.0 - press, KnobShadows()};
    if (press > 0.0) look.glass = ControlGlass{CapsuleGlass(knob, drawing.controlSize, drawing.appearance, scale, Material::Recipe::GlassVariant::Control), std::nullopt, {}};
    if (press > 0.0 && press < 1.0) look.glass->over = opaque;
    if (press <= 0.0) look.parts.push_back(opaque);
    return look;
}

// The value's .animation is inside the interaction's, so a change of both moves everything on the spring.
//@re D DesignLibrary DesignLibrary.MacSwitchEngineering.body_getter
SwitchPose SwitchMotion::Step(const SwitchDrawing& drawing, double time) {
    const double step = time_ ? std::max(0.0, time - *time_) : 0.0;
    time_ = time;
    const SwitchPose rest = SwitchRestPose(drawing);
    const bool pressed = rest.pressed > 0.0;
    const Size knob = SwitchKnobSize(drawing.sizeClass, drawing.displayScale);
    GlassFlexConfiguration configuration;
    configuration.activation = drawing.interaction == InteractionState::Pressed ? FlexActivation::AlwaysActive : FlexActivation::Inactive;
    configuration.interactionSource = false;
    configuration.movementSource = true;
    const GlassFlexSettings settings = GlassFlexSettingsOf(GlassFlexVariant::LiquidLens, knob);
    if (!on_) {
        on_.emplace(rest.on), pressed_.emplace(rest.pressed);
        wasOn_ = drawing.on, wasPressed_ = pressed;
        flex_.emplace(settings, knob, configuration, FlexPointer::Mouse);
    }
    on_->Advance(step), pressed_->Advance(step);
    flex_->SetSettings(settings, knob);
    flex_->SetConfiguration(configuration);
    flex_->SetEnabled(true);
    flex_->Advance(step);
    const bool valueChanged = wasOn_ != drawing.on;
    on_->SetTarget(rest.on, kValueAnimation);
    if (wasPressed_ != pressed) pressed_->SetTarget(rest.pressed, valueChanged ? kValueAnimation : kInteractionAnimation);
    wasOn_ = drawing.on, wasPressed_ = pressed;
    const Rect view = SwitchKnobFrame(drawing, on_->Value());
    flex_->Update({view.x, view.y});
    return {on_->Value(), pressed_->Value(), flex_->Transform()};
}

//@own: whether a value or the flex still moves
bool SwitchMotion::NeedsFrame() const {
    return (on_ && (!on_->Settled() || !pressed_->Settled())) || (flex_ && flex_->NeedsFrame());
}

namespace {

//@re D AppKit -[NSSwitch accessibilitySubrole]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const SwitchDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Switch, node.enabled = d.interaction != InteractionState::Disabled, node.checked = d.on ? 1 : 0;
    node.press = Runtime::AccessibilityPress(item);
}

} // namespace

// In a grouped Form it is mini unless the program gave a size, and a large one stands at the top of its row (SwitchToggleStyle.makeBody,
// 0x19b9b0798 and 0x19b9b1018 in SwiftUI).
//@re D DesignLibrary DesignLibrary.MacSolariumSwitch.body_getter
Runtime::Element SwitchView::body() {
    if (Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone) return PhoneSwitch(on, action);
    auto drawing = std::make_shared<SwitchDrawing>();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    drawing->on = *presented < 0 ? on : *presented == 1;
    drawing->interaction = !enabled ? InteractionState::Disabled : *highlighted ? InteractionState::Pressed : InteractionState::Idle;
    drawing->controlSize = Runtime::Env<InGroupedFormKey>() && !Runtime::Env<ControlSizeStatedKey>() ? ControlSize::Mini : Runtime::Env<ControlSizeKey>();
    const bool large = drawing->controlSize == ControlSize::Large;
    drawing->sizeClass = MacSizeClassOf(drawing->controlSize);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    drawing->displayScale = Runtime::Env<DisplayScaleKey>();
    drawing->diffusion = Runtime::Env<GlassDiffusionKey>();
    drawing->seams = {"SwitchUpdateMerge", "KnobGlassOpacity"};
    Runtime::LeafOptions leaf;
    leaf.kind = SwitchKind;
    leaf.sizing = [size = SwitchTrackSize(drawing->sizeClass)](const Runtime::ProposedSize&) { return size; };
    leaf.input = std::make_shared<SwitchInput>(*this, *tracker, enabled);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf)).Trait<Runtime::TopAlignedFormValueKey>(large);
}

//@own: a switch as a Runtime element
Runtime::Element Switch(bool on, std::function<void(bool)> action) {
    return SwitchView{on, std::move(action)};
}

//@own: each switch's motion toward what the list has it draw
void SwitchScene::Step(const Runtime::DrawList& list, double time) {
    std::map<std::uint64_t, Moving> kept;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != SwitchKind || item.payload == nullptr) continue;
        Moving& moving = kept[item.node] = std::move(motions_[item.node]);
        moving.pose = moving.motion.Step(*static_cast<const SwitchDrawing*>(item.payload.get()), time);
    }
    motions_ = std::move(kept);
}

//@own: every switch of the list in its pose, at rest before its first Step
void SwitchScene::Append(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlOverlay>& parts, std::vector<ControlGlass>& glasses) const {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != SwitchKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts, &glasses);
        const auto& drawing = *static_cast<const SwitchDrawing*>(item.payload.get());
        const auto moving = motions_.find(item.node);
        SwitchLook look = SwitchLookOf(drawing, moving == motions_.end() ? SwitchRestPose(drawing) : moving->second.pose, {origin.x + item.frame.x, origin.y + item.frame.y}, scale);
        std::move(look.parts.begin(), look.parts.end(), std::back_inserter(parts));
        if (look.glass) glasses.push_back(*look.glass);
    }
}

//@own: whether a switch still moves
bool SwitchScene::NeedsFrame() const {
    return std::any_of(motions_.begin(), motions_.end(), [](const auto& m) { return m.second.motion.NeedsFrame(); });
}

} // namespace Glassier::Components
