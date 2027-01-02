#include "PhoneControl.h"

#include <Glassier/Components/ControlArt.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/Accessibility.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kOff = 20.5, kOn = 42.5;   // the knob's middle
constexpr double kTurn = 25.0;              // how far a drag goes to turn it over
constexpr double kBand = 12.0;
// The track's picture: ten tracks wide, its colour full for the first and gone in the last.
constexpr double kSweep = 630.0;

// White from the left, gone from 567 on; the track's colour multiplies it.
//@re D UIKitCore UISwitchModernVisualElement
std::shared_ptr<const Image> Sweep() {
    static const std::shared_ptr<const Image> picture = [] {
        auto image = std::make_shared<Image>(Image::Make(static_cast<int>(kSweep), 1));
        for (int x = 0; x < image->width; ++x) {
            const float alpha = static_cast<float>(1.0 - std::clamp((x + 0.5 - PhoneSwitchSize.width) / (kSweep - 2.0 * PhoneSwitchSize.width), 0.0, 1.0));
            for (std::size_t c = 0; c < 4; ++c) image->rgba[static_cast<std::size_t>(x) * 4 + c] = alpha;
        }
        return image;
    }();
    return picture;
}

struct PhoneSwitchView {
    bool on = false;
    std::function<void(bool)> action;
    Runtime::State<std::shared_ptr<PhoneSwitchModel>> model = std::make_shared<PhoneSwitchModel>();
    Runtime::State<int> tick = 0;
    Runtime::Element body();
};

class Input final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input of one description of a switch
    Input(const PhoneSwitchView& view, bool enabled) : view_(view), enabled_(enabled) {}

    //@own: the finger to the model, what it asks for to the caller
    void OnPointer(Runtime::PointerPhase phase, Point point, Size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        PhoneSwitchModel& model = **view_.model;
        if (!enabled_ || (phase != Phase::Down && !model.Held())) return;
        std::optional<bool> asked;
        if (phase == Phase::Down) model.Down(point.x, view_.on);
        else if (phase == Phase::Up) asked = model.Up();
        else if (phase == Phase::Cancel) model.Cancel();
        else model.Move(point.x);
        view_.tick = *view_.tick + 1;
        if (asked) Ask(*asked);
    }

    //@own: the Mac's keys, for a keyboard
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
        if (key == Runtime::Key::Space) return Ask(!view_.on), true;
        if (key == Runtime::Key::Right || key == Runtime::Key::Left) return Ask(key == Runtime::Key::Right), true;
        return false;
    }
    bool Focusable() const override { return enabled_; }
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, size.height * 0.5}; }

private:
    //@own: the caller told of another state
    void Ask(bool on) {
        if (on != view_.on && view_.action) view_.action(on);
    }
    PhoneSwitchView view_;
    bool enabled_;
};

//@own: a switch to a screen reader
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PhoneDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Switch, node.enabled = d.enabled, node.checked = d.checked;
    node.press = Runtime::AccessibilityPress(item);
}

// Half its opacity when it is disabled (-[UISwitchVisualElement setEnabled:]).
//@re D UIKitCore -[UISwitchVisualElement setEnabled:]
Runtime::Element PhoneSwitchView::body() {
    const bool enabled = Runtime::Env<IsEnabledKey>(), still = Runtime::Env<ReduceMotionKey>();
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    const auto art = Runtime::Env<ControlArtKey>();
    const Color green = (art ? art->SystemColor("systemGreenColor", appearance) : std::nullopt).value_or(AccentColor(appearance));
    auto drawing = std::make_shared<PhoneDrawing>();
    drawing->enabled = enabled, drawing->opacity = enabled ? 1.0 : 0.5, drawing->checked = on ? 1 : 0;
    drawing->append = [model = *model, on = on, still, appearance, green](const PhoneCanvas& canvas) { return model->Append(canvas, on, still, appearance, green); };
    Runtime::LeafOptions leaf;
    leaf.kind = PhoneControlKind;
    leaf.sizing = [](const Runtime::ProposedSize&) { return PhoneSwitchSize; };
    leaf.input = std::make_shared<Input>(*this, enabled);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

} // namespace

//@re D UIKitCore UISwitchModernVisualElement
void PhoneSwitchModel::Down(double x, bool on) {
    held_ = true, shown_ = on, dragged_ = false;
    startX_ = zero_ = x_ = x, startCenter_ = on ? kOn : kOff;
}

//@re D UIKitCore UISwitchModernVisualElement
void PhoneSwitchModel::Move(double x) {
    if (!held_) return;
    x_ = x;
    const double moved = x - zero_;
    if (shown_ ? moved < -kTurn : moved > kTurn) shown_ = !shown_, dragged_ = true, zero_ = x;
}

//@re D UIKitCore UISwitchModernVisualElement
bool PhoneSwitchModel::Up() {
    held_ = false;
    return dragged_ ? shown_ : !shown_;
}

//@re D UIKitCore UISwitchModernVisualElement
double PhoneSwitchModel::KnobCenter(bool still) const { return RubberBand(startCenter_ + x_ - startX_, kOff, kOn, still ? 0.0 : kBand); }

// The knob goes on a spring of 0.3 with no bounce; the track's colour sweeps across it, in on a spring of 0.68 seconds and out on one of 0.4
// (stiffness 85.377 and 246.74 at a mass of 1).
//@re D UIKitCore UISwitchModernVisualElement
bool PhoneSwitchModel::Append(const PhoneCanvas& canvas, bool on, bool still, Appearance appearance, const Color& green) {
    const double step = clock_.Step(canvas.time);
    const bool shown = Shown(on);
    const double center = held_ ? KnobCenter(still) : shown ? kOn : kOff;
    center_.Advance(step), track_.Advance(step);
    if (!was_ || !canvas.time) center_.Jump(center), track_.Jump(shown ? 1.0 : 0.0);
    if (center_.Target() != center) center_.SetTarget(center, Runtime::ValueAnimation::Spring(0.3, 1.0));
    if (track_.Target() != (shown ? 1.0 : 0.0)) track_.SetTarget(shown ? 1.0 : 0.0, Runtime::ValueAnimation::Spring(shown ? 0.68 : 0.4, 1.0));
    was_ = shown;

    const Rect track{canvas.frame.x, canvas.frame.y, PhoneSwitchSize.width, PhoneSwitchSize.height};
    const double in = track_.Value(), radius = track.height * 0.5;
    ControlOverlay plain{track, radius, track_.Settled() && shown ? green : HierarchicalColor(HierarchicalLevel::Tertiary, appearance), 1.0, {}};
    plain.continuous = true;
    canvas.parts.push_back(plain);
    if (!track_.Settled()) {
        ControlOverlay sweep;
        sweep.frame = {track.x - (kSweep - track.width) * (1.0 - in), track.y, kSweep, track.height};
        sweep.picture = Sweep(), sweep.pictureKey = "phoneSwitchSweep", sweep.multiply = green;
        sweep.clip = track, sweep.clipRadius = radius;
        canvas.parts.push_back(std::move(sweep));
    }
    const Rect knob{track.x + center_.Value() - PhoneKnobSize.width * 0.5, track.y + (track.height - PhoneKnobSize.height) * 0.5, PhoneKnobSize.width, PhoneKnobSize.height};
    lens_.Append(canvas, knob, {.fill = {1.0f, 1.0f, 1.0f, 1.0f}, .lifted = {58.0, 38.0 + 1.0 / 3.0}, .appearance = appearance}, held_, step);
    return !center_.Settled() || !track_.Settled() || lens_.Moving();
}

//@own: a switch in an iPhone's form
Runtime::Element PhoneSwitch(bool on, std::function<void(bool)> action) { return PhoneSwitchView{on, std::move(action)}; }

} // namespace Glassier::Components
