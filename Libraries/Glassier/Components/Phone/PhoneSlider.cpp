#include "PhoneControl.h"

#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/Accessibility.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kThickness = 6.0;
constexpr double kStretch = 12.0;      // how far past an end it is pulled at the most
constexpr double kDrift = 0.27;        // how much of the pull moves the track and does not lengthen it
constexpr double kHit = 48.0;          // the least side of the thumb's hit area
constexpr double kPressed = 1.55;
constexpr double kProjection = 0.099;  // the seconds its speed carries it on: 0.99 / ((1 - 0.99) * 1000)
constexpr double kLeast = 10.0;        // the points it has to go on for that

//@own: the seconds of a steady clock, for the finger's speed
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct PhoneSliderView {
    double value = 0.0;
    std::function<void(double)> action;
    Runtime::State<std::shared_ptr<PhoneSliderModel>> model = std::make_shared<PhoneSliderModel>();
    Runtime::State<int> tick = 0;
    Runtime::Element body();
};

class Input final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input of one description of a slider
    Input(const PhoneSliderView& view, bool enabled) : view_(view), enabled_(enabled) {}

    // The track takes no touch (UISliderDataModel's isTrackEnabled is NO), so a finger beside the thumb scrolls what the slider is in.
    //@re D UIKitCore sub_185F662F4
    bool Contains(Point point, Size size) const override { return PhoneSliderModel::Hits(point, size, view_.value); }

    //@own: the finger to the model, its value to the caller
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        PhoneSliderModel& model = **view_.model;
        if (!enabled_ || (phase != Phase::Down && !model.Held())) return;
        std::optional<double> value;
        if (phase == Phase::Down) model.Down(point.x, view_.value, Now());
        else if (phase == Phase::Up || phase == Phase::Cancel) value = model.Up(size.width);
        else value = model.Move(point.x, size.width, Now());
        view_.tick = *view_.tick + 1;
        if (value) Take(*value);
    }

    //@own: the Mac's keys, for a keyboard: a twentieth of the whole each
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
        const bool up = key == Runtime::Key::Right || key == Runtime::Key::Up;
        if (!up && key != Runtime::Key::Left && key != Runtime::Key::Down) return false;
        Take(std::clamp(view_.value + (up ? 0.05 : -0.05), 0.0, 1.0));
        return true;
    }
    bool Focusable() const override { return enabled_; }
    //@own: around the thumb
    FocusShape Focus(Size size) const override {
        return {{(size.width - PhoneKnobSize.width) * view_.value, (size.height - PhoneKnobSize.height) * 0.5, PhoneKnobSize.width, PhoneKnobSize.height}, PhoneKnobSize.height * 0.5};
    }
    //@own: the caller told of another value
    void Take(double value) {
        if (value != view_.value && view_.action) view_.action(value);
    }

private:
    PhoneSliderView view_;
    bool enabled_;
};

//@own: a slider to a screen reader
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PhoneDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Slider, node.enabled = d.enabled;
    node.range = {d.range.at(0), d.range.at(1), d.range.at(2), d.range.at(3)};
    node.adjust = Runtime::AccessibilityArrows(item);
    node.setValue = [input = std::static_pointer_cast<Input>(item.input)](double value) { input->Take(std::clamp(value, 0.0, 1.0)); };
}

// Half its opacity when it is disabled (disabledAlpha).
//@re D UIKitCore sub_185F61468
Runtime::Element PhoneSliderView::body() {
    const bool enabled = Runtime::Env<IsEnabledKey>(), still = Runtime::Env<ReduceMotionKey>();
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    value = std::clamp(value, 0.0, 1.0);
    auto drawing = std::make_shared<PhoneDrawing>();
    drawing->enabled = enabled, drawing->opacity = enabled ? 1.0 : 0.5, drawing->range = {value, 0.0, 1.0, 0.05};
    drawing->append = [model = *model, value = value, still, appearance](const PhoneCanvas& canvas) { return model->Append(canvas, value, still, appearance); };
    Runtime::LeafOptions leaf;
    leaf.kind = PhoneControlKind;
    leaf.sizing = [](const Runtime::ProposedSize& proposal) { return Size{std::max(proposal.width.value_or(0.0), kHit), PhoneSliderHeight}; };
    leaf.input = std::make_shared<Input>(*this, enabled);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

} // namespace

//@re D UIKitCore sub_185F662F4
bool PhoneSliderModel::Hits(Point at, Size size, double value) {
    const double center = PhoneKnobSize.width * 0.5 + (size.width - PhoneKnobSize.width) * value;
    return std::abs(at.x - center) <= kHit * 0.5 && std::abs(at.y - size.height * 0.5) <= kHit * 0.5;
}

//@re D UIKitCore sub_185F9AEE4
void PhoneSliderModel::Down(double x, double value, double time) {
    held_ = true, x_ = x, target_ = shown_.Settled() ? value : shown_.Value();
    velocity_ = {}, velocity_.Add({x, 0.0}, time);
}

//@re D UIKitCore sub_185F9AEE4
double PhoneSliderModel::Move(double x, double width, double time) {
    target_ += (x - x_) / std::max(width, 1.0), x_ = x;
    velocity_.Add({x, 0.0}, time);
    return std::clamp(target_, 0.0, 1.0);
}

// The value goes on by its speed, if that is ten points at the least, and comes to rest on a spring.
//@re D UIKitCore sub_185F9AEE4
double PhoneSliderModel::Up(double width) {
    const double length = std::max(width, 1.0), from = RubberBand(target_, 0.0, 1.0, kStretch / length);
    const double on = velocity_.Velocity().x / length * kProjection, end = std::clamp(std::abs(on) < kLeast / length ? target_ : from + on, 0.0, 1.0);
    held_ = false;
    shown_.Jump(from), shown_.SetTarget(end, Runtime::ValueAnimation::Spring(0.4, 1.0));
    return end;
}

// Pulled past an end the track is longer by most of the pull, thinner down to two points, and drawn after the finger.
//@re D UIKitCore -[_UIFluidSliderInteraction _issueUpdate]
Rect PhoneSliderTrack(Size size, double value) {
    const double over = size.width * (value < 0.0 ? value : std::max(value - 1.0, 0.0)), part = std::abs(over) / kStretch;
    const double least = std::min(kThickness * 0.92, kThickness - 4.0);
    const double width = size.width + (1.0 - kDrift) * std::abs(over), height = kThickness * (1.0 - part) + least * part;
    return {(size.width - width) * 0.5 + (kDrift + 0.5) * over, (size.height - height) * 0.5, width, height};
}

// It ends under the thumb's middle, but for the last fiftieth at each end, where it goes on to the end of the track.
//@re D UIKitCore sub_185F62468
double PhoneSliderFill(double width, double value) {
    const double end = std::min(value, 1.0 - value) / 0.02, thumb = PhoneKnobSize.width * std::clamp(end, 0.0, 1.0);
    return thumb * 0.5 + value * (width - thumb);
}

//@re D UIKitCore sub_185F674C8
bool PhoneSliderModel::Append(const PhoneCanvas& canvas, double value, bool still, Appearance appearance) {
    const double step = clock_.Step(canvas.time);
    shown_.Advance(step);
    if (!started_ || !canvas.time || (!held_ && shown_.Target() != value)) shown_.Jump(value), started_ = true;
    if (held_) shown_.Jump(RubberBand(target_, 0.0, 1.0, kStretch / std::max(canvas.frame.width, 1.0)));
    const double at = shown_.Value(), inside = std::clamp(at, 0.0, 1.0);
    Rect track = PhoneSliderTrack({canvas.frame.width, canvas.frame.height}, at);
    track.x += canvas.frame.x, track.y += canvas.frame.y;
    const double radius = track.height * 0.5;
    const float white = appearance == Appearance::Dark ? 1.0f : 0.0f;
    canvas.parts.push_back({track, radius, {white, white, white, 0.1f}, 1.0, {}});
    const double end = std::floor(PhoneSliderFill(track.width, inside) * canvas.scale) / canvas.scale;
    if (end > 0.0) {
        ControlOverlay fill{{track.x, track.y, end, track.height}, std::min(radius, end * 0.5), AccentColor(appearance), 1.0, {}};
        canvas.parts.push_back(std::move(fill));
    }
    const double center = track.x + PhoneKnobSize.width * 0.5 + inside * (track.width - PhoneKnobSize.width);
    const Rect thumb{center - PhoneKnobSize.width * 0.5, canvas.frame.y + (canvas.frame.height - PhoneKnobSize.height) * 0.5, PhoneKnobSize.width, PhoneKnobSize.height};
    lens_.Append(canvas, thumb,
                 {.fill = {1.0f, 1.0f, 1.0f, 1.0f},
                  .shadows = {{{0.0f, 0.0f, 0.0f, 0.14f}, 5.0, 0.0, 1.0}},
                  .lifted = {PhoneKnobSize.width * kPressed, PhoneKnobSize.height * kPressed},
                  .appearance = appearance},
                 held_ && !still, step);
    return !shown_.Settled() || lens_.Moving();
}

//@own: a slider in an iPhone's form
Runtime::Element PhoneSlider(double value, std::function<void(double)> action) { return PhoneSliderView{value, std::move(action)}; }

} // namespace Glassier::Components
