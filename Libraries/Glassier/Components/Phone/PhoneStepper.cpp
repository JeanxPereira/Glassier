#include "PhoneControl.h"

#include <Glassier/Components/Font.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Runtime/Accessibility.h>
#include <Glassier/Symbol/Name.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kHalf = 46.5;

struct PhoneStepperView {
    StepperModel model;
    std::function<void(double)> action;
    Runtime::State<std::shared_ptr<PhoneStepperModel>> held = std::make_shared<PhoneStepperModel>();
    Runtime::State<int> tick = 0;
    Runtime::Element body();
};

class Input final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input of one description of a stepper
    Input(const PhoneStepperView& view, bool enabled) : view_(view), enabled_(enabled) {}

    //@own: the finger to the model, the steps to the caller
    void OnPointer(Runtime::PointerPhase phase, Point point, Size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        PhoneStepperModel& held = **view_.held;
        if (!enabled_ || phase == Phase::Move || phase == Phase::Leave) return;
        int step = 0;
        if (phase == Phase::Down) held.Down(PhoneStepperModel::HalfAt(point));
        else if (phase == Phase::Drag) held.Move(PhoneStepperModel::HalfAt(point));
        else if (phase == Phase::Up) step = held.Up();
        else held.Cancel();
        view_.tick = *view_.tick + 1;
        Send(step);
    }

    //@own: the Mac's keys, for a keyboard
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up || (key != Runtime::Key::Up && key != Runtime::Key::Down)) return false;
        Send(key == Runtime::Key::Up ? 1 : -1);
        return true;
    }
    bool Focusable() const override { return enabled_; }
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, size.height * 0.5}; }

    //@own: the steps that fell due while it is held
    std::optional<double> Wake(double now) override {
        if (view_.model.autorepeat) Send((*view_.held)->Due(now));
        return view_.model.autorepeat ? (*view_.held)->Next() : std::nullopt;
    }

private:
    //@re D UIKitCore -[UIStepperHorizontalVisualElement _updateCount:]
    void Send(int step) {
        if (step == 0 || !StepperStepChangesValue(step > 0, view_.model)) return;
        view_.model.value = StepperStepValue(step > 0, view_.model);
        if (view_.action) view_.action(view_.model.value);
    }
    PhoneStepperView view_;
    bool enabled_;
};

//@own: a stepper to a screen reader
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PhoneDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Stepper, node.enabled = d.enabled;
    node.range = {d.range.at(0), d.range.at(1), d.range.at(2), d.range.at(3)};
    node.adjust = Runtime::AccessibilityArrows(item);
}

// Two halves in one capsule, each a fill of .quinary that darkens under the finger, and a line between them.
//@re D DesignLibrary DesignLibrary.iOSStepper
bool Append(const PhoneCanvas& canvas, int half, bool canLess, bool canMore, Appearance appearance) {
    const Rect& f = canvas.frame;
    const double radius = f.height * 0.5;
    ControlOverlay back{f, radius, HierarchicalColor(HierarchicalLevel::Quinary, appearance), 1.0, {}};
    back.continuous = true;
    canvas.parts.push_back(back);
    for (const bool more : {false, true}) {
        const Rect side{more ? f.x + f.width - kHalf : f.x, f.y, kHalf, f.height};
        const bool can = more ? canMore : canLess;
        if (can && half == (more ? 2 : 1)) {
            ControlOverlay press;
            press.frame = side, press.color = {0.0f, 0.0f, 0.0f, 1.0f}, press.opacity = 0.08, press.plusDarker = true;
            press.clip = f, press.clipRadius = radius;
            canvas.parts.push_back(std::move(press));
        }
        ControlOverlay symbol;
        symbol.frame = side, symbol.symbol = more ? "plus"_symbol : "minus"_symbol, symbol.pointSize = 17.0;
        symbol.weight = SymbolScalars(FontWeight::Medium, ImageScale::Medium);
        symbol.color = HierarchicalColor(can ? HierarchicalLevel::Primary : HierarchicalLevel::Tertiary, appearance);
        canvas.parts.push_back(std::move(symbol));
    }
    canvas.parts.push_back({{f.x + kHalf, f.y + (f.height - 24.0) * 0.5, 1.0, 24.0}, 0.5, HierarchicalColor(canLess && canMore ? HierarchicalLevel::Tertiary : HierarchicalLevel::Quaternary, appearance), 1.0, {}});
    return false;
}

//@re D DesignLibrary DesignLibrary.iOSStepper
Runtime::Element PhoneStepperView::body() {
    const bool enabled = Runtime::Env<IsEnabledKey>();
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    auto drawing = std::make_shared<PhoneDrawing>();
    drawing->enabled = enabled, drawing->range = {model.value, model.minValue, model.maxValue, model.increment};
    drawing->append = [half = (*held)->Half(), less = enabled && StepperCanDecrement(model), more = enabled && StepperCanIncrement(model), appearance](const PhoneCanvas& canvas) {
        return Append(canvas, half, less, more, appearance);
    };
    Runtime::LeafOptions leaf;
    leaf.kind = PhoneControlKind;
    leaf.sizing = [](const Runtime::ProposedSize&) { return PhoneStepperSize; };
    leaf.input = std::make_shared<Input>(*this, enabled);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

} // namespace

//@re D DesignLibrary DesignLibrary.iOSStepper
int PhoneStepperModel::HalfAt(Point at) {
    if (at.x < 0.0 || at.y < 0.0 || at.x >= PhoneStepperSize.width || at.y >= PhoneStepperSize.height) return 0;
    return at.x < PhoneStepperSize.width * 0.5 ? 1 : 2;
}

//@re D UIKitCore -[UIStepperHorizontalVisualElement _startTimer]
void PhoneStepperModel::Down(int half) { held_ = true, half_ = half, count_ = 0, next_.reset(); }

//@re D UIKitCore -[UIStepperHorizontalVisualElement _updateCount:]
int PhoneStepperModel::Up() {
    const int step = held_ && count_ == 0 ? (half_ == 2 ? 1 : half_ == 1 ? -1 : 0) : 0;
    Cancel();
    return step;
}

// Half a second between the first ones, a tenth from the fifth on, a twentieth past the nineteenth.
//@re D UIKitCore -[UIStepperHorizontalVisualElement _updateCount:]
int PhoneStepperModel::Due(double now) {
    if (!held_) return 0;
    if (!next_) next_ = now + 0.5;
    if (now < *next_) return 0;
    if (half_ == 0) {
        count_ = std::min(count_, 1), next_ = now + 0.5;
        return 0;
    }
    next_ = now + (count_ <= 3 ? 0.5 : count_ <= 18 ? 0.1 : 0.05);
    ++count_;
    return half_ == 2 ? 1 : -1;
}

//@own: when the timer next fires
std::optional<double> PhoneStepperModel::Next() const { return held_ ? next_ : std::nullopt; }

//@own: a stepper in an iPhone's form
Runtime::Element PhoneStepper(StepperModel model, std::function<void(double)> action) { return PhoneStepperView{model, std::move(action)}; }

} // namespace Glassier::Components
