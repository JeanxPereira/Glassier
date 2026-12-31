#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

// NSStepper of macOS 27.2.1 (26B131): the value model AppKit keeps (_NSStepperControlModel) and steps, the SwiftUI view
// (DesignLibrary's MacStepper) only drawing it and reporting its two halves. Notes: AppKit\StepperProgress26B131.md.
namespace Glassier::Components {

// The defaults -[NSStepper initWithFrame:] sets: autorepeat YES, increment 1, wraps YES, min 0, max 59 (the value starts at 0).
struct StepperModel {
    double value = 0.0;
    double minValue = 0.0;
    double maxValue = 59.0;
    double increment = 1.0;
    bool valueWraps = true;
    bool autorepeat = true;
};

// The value one step up or down gives: past an end it wraps to the other when the model wraps, then it is held in [min, max].
double StepperStepValue(bool up, const StepperModel& model);
// Whether a half can step: always when the value wraps, else while the value is short of that end.
bool StepperCanIncrement(const StepperModel& model);
bool StepperCanDecrement(const StepperModel& model);

// The periodic action's delay before the first repeat and the interval after it, in seconds.
//@re D AppKit -[NSStepper getPeriodicDelay:interval:]
inline constexpr double StepperPeriodicDelay = 0.5;
//@re D AppKit -[NSStepper getPeriodicDelay:interval:]
inline constexpr double StepperPeriodicInterval = 0.1;

// How long a key's arrow is highlighted at least, in seconds.
//@re D AppKit -[NSStepper _doSingleStep:]
inline constexpr double StepperKeyHighlight = 0.1;

// A step that leaves the value as it is sends no new value (the action still runs).
bool StepperStepChangesValue(bool up, const StepperModel& model);

// MacStepper as a plain NSStepper draws it (Stepper.bordered = 1, not in a grouped form): a VStack (spacing 4) of the up button, the
// divider and the down button, each button its half's width x height with the chevron centred.
struct StepperMetrics {
    double width = 0.0, buttonHeight = 0.0, radius = 0.0, chevronPointSize = 0.0, dividerInset = 0.0;
    bool semibold = false;   // the chevron's weight: semibold, else bold
};
StepperMetrics StepperMetricsOf(ControlSize size);
inline constexpr double StepperSpacing = 4.0;
inline constexpr double StepperDividerHeight = 1.0;
// The two buttons' frames in a stepper of `width`: the up half on top.
Rect StepperHalfFrame(bool up, const StepperMetrics& metrics);
double StepperHeight(const StepperMetrics& metrics);
// The half at a point of the stepper (1 increment, 2 decrement, 0 neither), as sub_18B63E4CC tests the two anchors.
int StepperHitHalf(Point point, const StepperMetrics& metrics);

// The press as AppKit tracks it: the half the pointer was last over, highlighted while over a half; with autorepeat a step at the
// press, then after StepperPeriodicDelay and every StepperPeriodicInterval while the press holds; without it one step at a release
// inside the stepper.
class StepperTracker {
public:
    // Returns the steps to send (true up), in order, for this event at `now`.
    std::vector<bool> Down(int half, bool autorepeat);
    std::vector<bool> Drag(int half);
    std::vector<bool> Up(bool inside, bool autorepeat);
    // A key's step: its half highlighted for StepperKeyHighlight from the next Due on.
    void Key(bool up);
    // The periodic steps due by `now`, and when the next falls due (none while not held). The first call after a press starts the
    // timer at `now` (the host's clock reaches the input only at a frame).
    std::vector<bool> Due(double now);
    std::optional<double> Next() const;
    bool Highlighted() const { return highlighted_; }
    bool TrackingUp() const { return up_; }
    bool Held() const { return held_; }

private:
    bool held_ = false, highlighted_ = false, up_ = false, repeating_ = false, starting_ = false;
    bool key_ = false;   // the highlight is a key's, until `keyEnds_`
    std::optional<double> keyEnds_;
    double next_ = 0.0;
};

struct StepperDrawing {
    StepperMetrics metrics;
    InteractionState up = InteractionState::Idle, down = InteractionState::Idle;
    Appearance appearance = Appearance::Light;
    bool enabled = true;
    StepperModel model = {};
};

struct StepperView {
    StepperModel model;
    std::function<void(double)> action;
    Runtime::State<std::shared_ptr<StepperTracker>> tracker = std::make_shared<StepperTracker>();
    Runtime::State<int> hovered = 0;
    Runtime::State<int> pressedTick = 0;
    Runtime::Element body();
};

// Stepper(value:in:step:) over NSStepper's model: `action` gets each new value.
Runtime::Element Stepper(StepperModel model, std::function<void(double)> action = {});
// Stepper(value: $value, in: min...max, step:).
inline Runtime::Element Stepper(Runtime::Binding<double> value, double minValue, double maxValue, double step = 1.0, bool wraps = false) {
    StepperModel model;
    model.value = *value, model.minValue = minValue, model.maxValue = maxValue, model.increment = step, model.valueWraps = wraps;
    return Stepper(model, value.Setter());
}

inline constexpr const char* StepperKind = "Stepper";

void AppendSteppers(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
