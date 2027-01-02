#include "PhoneControl.h"

#include "Components/Control/Baseline.h"

#include <Glassier/Components/Font.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Runtime/Accessibility.h>

#include <algorithm>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kPadding = 9.0 + 4.0;   // beside a title: the content's and the text's
constexpr double kBand = 12.0;
constexpr double kNear = 70.0;           // how far outside a finger still is on the control

struct PhoneSegmentedView {
    std::vector<std::string> titles;
    int selected = -1;
    std::function<void(int)> action;
    Runtime::State<std::shared_ptr<PhoneSegmentedModel>> model = std::make_shared<PhoneSegmentedModel>();
    Runtime::State<int> tick = 0;
    Runtime::Element body();
};

class Input final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: the input of one description of a segmented control
    Input(const PhoneSegmentedView& view, bool enabled) : view_(view), enabled_(enabled) {}

    //@own: the finger to the model, the segment to the caller
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        PhoneSegmentedModel& model = **view_.model;
        const int count = static_cast<int>(view_.titles.size());
        if (!enabled_ || count == 0 || phase == Phase::Move || phase == Phase::Leave) return;
        int picked = -1;
        if (phase == Phase::Down) model.Down(point.x, count, size.width, view_.selected);
        else if (phase == Phase::Drag) model.Move(point.x, point.x >= -kNear && point.x < size.width + kNear && point.y >= -kNear && point.y < size.height + kNear);
        else if (phase == Phase::Up) picked = model.Up();
        else model.Cancel();
        view_.tick = *view_.tick + 1;
        if (picked >= 0) Pick(picked);
    }

    //@own: the arrows, for a keyboard
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (!enabled_ || phase == Runtime::KeyPhase::Up || (key != Runtime::Key::Left && key != Runtime::Key::Right) || view_.titles.empty()) return false;
        Pick(std::clamp(view_.selected + (key == Runtime::Key::Right ? 1 : -1), 0, static_cast<int>(view_.titles.size()) - 1));
        return true;
    }
    bool Focusable() const override { return enabled_; }
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, size.height * 0.5}; }

private:
    //@own: the caller told of another segment
    void Pick(int segment) {
        if (segment != view_.selected && view_.action) view_.action(segment);
    }
    PhoneSegmentedView view_;
    bool enabled_;
};

//@own: one segment of many is a radio button of its group
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const PhoneDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::RadioGroup, node.enabled = d.enabled;
    const double width = item.frame.width / static_cast<double>(std::max<std::size_t>(d.titles.size(), 1));
    for (std::size_t i = 0; i < d.titles.size(); ++i) {
        Runtime::AccessibilityNode& segment = node.children.emplace_back();
        segment.role = Runtime::AccessibilityRole::RadioButton, segment.label = d.titles[i];
        segment.frame = {width * static_cast<double>(i), 0.0, width, item.frame.height};
        segment.selected = static_cast<int>(i) == d.selected, segment.checked = *segment.selected ? 1 : 0;
        segment.position = static_cast<int>(i) + 1, segment.count = static_cast<int>(d.titles.size());
        segment.press = segment.select = Runtime::AccessibilityClick(item, {segment.frame.x + width * 0.5, item.frame.height * 0.5});
    }
}

// The segments are all as wide as the widest title asks, and wider where there is room. Disabled, the titles are .tertiary (seam PhoneSegmentDisabled: its
// own colours are not read).
//@re D UIKitCore UISegmentedControlGlassStyleProvider
Runtime::Element PhoneSegmentedView::body() {
    const bool enabled = Runtime::Env<IsEnabledKey>(), mini = Runtime::Env<ControlSizeKey>() == ControlSize::Mini;
    const Appearance appearance = Runtime::Env<AppearanceKey>();
    const double height = mini ? 26.0 : 32.0, points = mini ? 12.0 : 13.0;
    const auto measure = Runtime::Env<LabelMeasureKey>();
    const int shown = (*model)->Shown(selected);
    struct Title {
        std::string text;
        Size size;
        FontWeight weight;
    };
    std::vector<Title> labels;
    double widest = 0.0, line = 0.0;
    for (std::size_t i = 0; i < titles.size(); ++i) {
        const auto sized = [&](FontWeight weight) { return measure ? measure->MeasureIn(titles[i], points, {.weight = weight}, Runtime::Env<DisplayScaleKey>()) : Size{}; };
        const FontWeight weight = static_cast<int>(i) == shown ? FontWeight::Semibold : FontWeight::Medium;
        labels.push_back({titles[i], sized(weight), weight});
        widest = std::max(widest, sized(FontWeight::Semibold).width), line = std::max(line, labels.back().size.height);
    }
    const int count = static_cast<int>(titles.size());
    auto drawing = std::make_shared<PhoneDrawing>();
    drawing->enabled = enabled, drawing->titles = titles, drawing->selected = selected;
    drawing->append = [model = *model, labels = std::move(labels), count, selected = selected, enabled, points, appearance](const PhoneCanvas& canvas) {
        const bool moving = model->Append(canvas, count, selected, appearance);
        std::vector<ControlOverlay>& above = canvas.glasses.empty() ? canvas.parts : canvas.glasses.back().above;
        const double width = canvas.frame.width / std::max(count, 1);
        for (int i = 0; i < count; ++i) {
            const Title& title = labels[static_cast<std::size_t>(i)];
            ControlOverlay label;
            label.frame = {canvas.frame.x + width * i + (width - title.size.width) * 0.5, canvas.frame.y + (canvas.frame.height - title.size.height) * 0.5, title.size.width, title.size.height};
            label.text = title.text, label.pointSize = points, label.face = Text::TextFace{.weight = title.weight};
            label.color = HierarchicalColor(enabled ? HierarchicalLevel::Primary : HierarchicalLevel::Tertiary, appearance);
            above.push_back(std::move(label));
        }
        return moving;
    };
    Runtime::LeafOptions leaf;
    leaf.kind = PhoneControlKind;
    leaf.sizing = [least = (widest + 2.0 * kPadding) * count, height](const Runtime::ProposedSize& proposal) { return Size{std::max(proposal.width.value_or(least), least), height}; };
    leaf.explicitAlignment = MiddleLine(measure.get(), points, line);
    leaf.input = std::make_shared<Input>(*this, enabled);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

} // namespace

//@own: the segment whose width holds x, the nearest for one outside
int PhoneSegmentedModel::SegmentAt(double x) const { return std::clamp(static_cast<int>(x / std::max(width_ / count_, 1.0)), 0, count_ - 1); }

//@re D UIKitCore -[UISegmentedControl touchesBegan:withEvent:]
void PhoneSegmentedModel::Down(double x, int count, double width, int selected) {
    held_ = true, count_ = count, width_ = width, startX_ = x_ = x;
    at_ = SegmentAt(x), from_ = selected, dragged_ = at_ == selected;
}

//@re D UIKitCore -[UISegmentedControl touchesMoved:withEvent:]
void PhoneSegmentedModel::Move(double x, bool near) {
    if (!held_) return;
    x_ = x, at_ = dragged_ || near ? SegmentAt(x) : -1;
}

//@re D UIKitCore -[UISegmentedControl touchesEnded:withEvent:]
int PhoneSegmentedModel::Up() {
    const int picked = held_ ? at_ : -1;
    held_ = false;
    return picked;
}

// The selection comes to a segment on a spring of 0.28 with no bounce (stiffness 503.55, damping 44.88), and under the finger goes where it does,
// pulled back past the ends. How much the lens grows here is not read (seam PhoneSegmentLens): it is lifted at its own size.
//@re D UIKitCore -[UISegmentedControl _updateSelectionToSegment:highlight:shouldAnimate:sameSegment:]
bool PhoneSegmentedModel::Append(const PhoneCanvas& canvas, int count, int selected, Appearance appearance) {
    const Rect& f = canvas.frame;
    const double step = clock_.Step(canvas.time), width = f.width / std::max(count, 1);
    ControlOverlay back{f, f.height * 0.5, PhoneSystemColor(PhoneColor::TertiarySystemFill, appearance), 1.0, {}};
    back.continuous = true;
    canvas.parts.push_back(back);
    if (selected < 0 || selected >= count) {
        started_ = false;
        return false;
    }
    const double first = width * 0.5, last = f.width - first;
    const double center = Lifted() ? RubberBand(width * (from_ + 0.5) + x_ - startX_, first, last, kBand) : width * (selected + 0.5);
    center_.Advance(step);
    if (!started_ || !canvas.time) center_.Jump(center), started_ = true;
    else if (center_.Target() != center) center_.SetTarget(center, Runtime::ValueAnimation::Spring(0.28, 1.0));
    const Rect at{f.x + center_.Value() - width * 0.5 + PhoneSegmentInset, f.y + PhoneSegmentInset, width - 2.0 * PhoneSegmentInset, f.height - 2.0 * PhoneSegmentInset};
    lens_.Append(canvas, at, {.fill = PhoneSystemColor(PhoneColor::ControlForeground, appearance), .lifted = {at.width, at.height}, .appearance = appearance}, Lifted(), step);
    return !center_.Settled() || lens_.Moving();
}

//@own: a segmented control in an iPhone's form
Runtime::Element PhoneSegmented(std::vector<std::string> titles, int selected, std::function<void(int)> action) {
    return PhoneSegmentedView{std::move(titles), selected, std::move(action)};
}

} // namespace Glassier::Components
