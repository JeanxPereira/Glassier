#include <Glassier/Components/Stepper.h>

#include <cmath>

namespace Glassier::Components {

//@re D AppKit _NSStepperStepValue
double StepperStepValue(bool up, const StepperModel& model) {
    const double step = std::abs(model.increment);
    double r = model.value + (up ? model.increment : -model.increment);
    if (model.valueWraps) {
        if (r < model.minValue) r = step + r - model.minValue + model.maxValue;
        else if (r > model.maxValue) r = r - step - model.maxValue + model.minValue;
    }
    if (r >= model.maxValue) return model.maxValue;
    if (r < model.minValue) return model.minValue;
    return r;
}

//@re D AppKit _NSStepperDrawingStateForStepper
bool StepperCanIncrement(const StepperModel& model) {
    return model.valueWraps || model.value < model.maxValue;
}

//@re D AppKit _NSStepperDrawingStateForStepper
bool StepperCanDecrement(const StepperModel& model) {
    return model.valueWraps || model.value > model.minValue;
}

//@re D AppKit -[NSStepper _sendActionFrom:updateValue:]
bool StepperStepChangesValue(bool up, const StepperModel& model) {
    return StepperStepValue(up, model) != model.value;
}

} // namespace Glassier::Components
