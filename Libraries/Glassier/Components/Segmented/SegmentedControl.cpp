#include <Glassier/Components/SegmentedControl.h>

#include "Components/Control/Baseline.h"
#include "Components/Phone/PhoneControl.h"

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Runtime/AnimatedValue.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <numeric>
#include <utility>

namespace Glassier::Components {

// The selection's x and width in the control, animated on the selection spring; `last` the time they were advanced to.
struct SegmentedMotion {
    Runtime::AnimatedValue x{0.0}, width{0.0};
    Runtime::AnimatedValue lift{0.0};   // LiftedPresentationModifier's value: 1 while tracked, 0 after, on the lift spring
    int shown = -1;
    std::optional<double> last;
};

//@own: a segmented control's motion, made once for its node
std::shared_ptr<SegmentedMotion> MakeSegmentedMotion() { return std::make_shared<SegmentedMotion>(); }

namespace {

// The input of one description: the segment under the press is highlighted, a release on it picks it; the arrows move the key segment, which Space
// picks. How
// NSSegmentedCell tracks from one segment to another under Solarium is not read (seam SegmentTracking).
class Input final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    //@own: a segmented control's input at its drawing
    Input(const SegmentedControlView& view, const SegmentedDrawing& drawing)
        : view_(view), widths_(drawing.widths), enabled_(drawing.enabled), controlSize_(drawing.controlSize), shape_(drawing.shape), sizeClass_(drawing.sizeClass), navigation_(drawing.navigation) {}

    //@own: the press over the segments
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (!enabled_ || phase == Phase::Move) return;
        const int at = point.y >= 0.0 && point.y < size.height ? SegmentAt(widths_, point.x) : -1;
        const int pressed = phase == Phase::Down || phase == Phase::Drag ? at : -1;
        if (*view_.pressed != pressed) view_.pressed = pressed;
        if (phase == Phase::Up && at >= 0) Pick(at);
    }

    // The arrows move the key segment around the ends (makeNextSegmentKey, 0x18a4cbbb8); Space is a click of it (performClick:).
    //@re D AppKit -[NSSegmentedControl moveRight:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        const int count = static_cast<int>(widths_.size());
        if (!enabled_ || !view_.focusable || phase == Runtime::KeyPhase::Up || count == 0) return false;
        const int at = Key();
        switch (key) {
        case Runtime::Key::Right: view_.key = SegmentKey{view_.selected, at + 1 < count ? at + 1 : 0}; return true;
        case Runtime::Key::Left: view_.key = SegmentKey{view_.selected, at > 0 ? at - 1 : count - 1}; return true;
        case Runtime::Key::Space:
            if (at >= 0) Pick(at);
            return true;
        default: return false;
        }
    }
    bool Focusable() const override { return enabled_ && view_.focusable && !widths_.empty(); }
    // The key segment's focusEffect shape alone (sub_195E1F3C0), the composer's own disabled. Its corners are all round: a key segment that
    // is not selected has them so, and the selected one has no selected neighbour.
    //@re D DesignLibrary sub_195E1E7E8
    FocusShape Focus(Size size) const override {
        const int at = Key();
        if (!view_.focusable || at < 0 || at >= static_cast<int>(widths_.size())) return {};
        const Rect segment{std::accumulate(widths_.begin(), widths_.begin() + at, 0.0), 0.0, widths_[static_cast<std::size_t>(at)], size.height};
        return {segment, SegmentFocusRadius(shape_, controlSize_, sizeClass_, navigation_, segment)};
    }

private:
    // A segment that is selected becomes the key one (-[NSSegmentedCell _setSelectedSegment:]).
    //@re D AppKit -[NSSegmentedCell _keySegment]
    int Key() const {
        const SegmentKey key = *view_.key;
        return key.segment >= 0 && key.selected == view_.selected ? key.segment : view_.selected;
    }
    //@own: the caller told of another segment
    void Pick(int segment) {
        if (segment != view_.selected && view_.action) view_.action(segment);
    }
    SegmentedControlView view_;
    std::vector<double> widths_;
    bool enabled_;
    ControlSize controlSize_;
    BorderShape shape_;
    MacSizeClass sizeClass_;
    bool navigation_;
};

// One segment of many is a radio button of its group; a tab view's are its tabs (0x18a4cdfe8).
//@re D AppKit -[NSSegmentedCell accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const SegmentedDrawing*>(item.payload.get());
    node.role = d.navigation ? Runtime::AccessibilityRole::TabList : Runtime::AccessibilityRole::RadioGroup, node.enabled = d.enabled;
    double x = 0.0;
    for (std::size_t i = 0; i < d.titles.size() && i < d.widths.size(); ++i) {
        Runtime::AccessibilityNode& segment = node.children.emplace_back();
        segment.role = d.navigation ? Runtime::AccessibilityRole::Tab : Runtime::AccessibilityRole::RadioButton;
        segment.label = d.titles[i], segment.frame = {x, 0.0, d.widths[i], item.frame.height};
        segment.selected = static_cast<int>(i) == d.selected, segment.checked = *segment.selected ? 1 : 0;
        segment.position = static_cast<int>(i) + 1, segment.count = static_cast<int>(d.titles.size());
        segment.press = segment.select = Runtime::AccessibilityClick(item, {x + d.widths[i] * 0.5, item.frame.height * 0.5});
        x += d.widths[i];
    }
}

} // namespace

// sub_195E1E7E8 with the flag word 257 (key and not selected): the four corners at max(base - inset, 0), the inset sub_195DF0EE8's
// (T340[c - 1] - T378[j]) * 0.5 under navigation (tables 0x195f98340, 0x195f98378); a capsule's +infinity clamped to the shorter side.
//@re D DesignLibrary sub_195E1E7E8
double SegmentFocusRadius(BorderShape shape, ControlSize controlSize, MacSizeClass sizeClass, bool navigation, Rect segment) {
    if (shape == BorderShape::Capsule) return std::min(segment.width, segment.height) * 0.5;
    if (shape == BorderShape::Circle) throw std::logic_error("NOT VERIFIED: a circular segment's ring (kind 2), SegmentedControl.md sixth pass");
    constexpr double kBase[5] = {4.0, 5.0, 6.0, 7.0, 9.0};
    constexpr double kNavigationInset[8] = {0.0, 2.0, 2.0, 2.0, 4.0, 0.0, 1.5, 2.0};
    const double base = kBase[static_cast<std::size_t>(controlSize)];
    const double inset = navigation ? kNavigationInset[static_cast<std::size_t>(sizeClass)] : 0.0;
    return std::max(base - inset, 0.0);
}

//@re D DesignLibrary sub_195E2560C
int SegmentShownIndex(int selected, int pressed) { return pressed >= 0 ? pressed : selected; }

//@own: the segment whose width holds x
int SegmentAt(const std::vector<double>& widths, double x) {
    if (x < 0.0) return -1;
    for (std::size_t i = 0; i < widths.size(); ++i) {
        if (x < widths[i]) return static_cast<int>(i);
        x -= widths[i];
    }
    return -1;
}

// A segment is its label and the paddings, at least as wide as it is tall; the distribution is .fit (seam SegmentDistribution: what a
// Picker asks for is not read).
//@re D DesignLibrary DesignLibrary.MacSegmentedControlItem.body_getter
Runtime::Element SegmentedControlView::body() {
    // A tab view's header stays the Mac's: it is told where each segment is.
    if (!widthsOut && Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone) return PhoneSegmented(titles, selected, action);
    auto drawing = std::make_shared<SegmentedDrawing>();
    drawing->titles = titles, drawing->selected = selected, drawing->pressed = *pressed;
    drawing->enabled = Runtime::Env<IsEnabledKey>();
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->shape = ControlBorderShape(drawing->controlSize);
    drawing->sizeClass = MacSizeClassOf(drawing->controlSize);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    drawing->navigation = morphology == SegmentedControlMorphology::Navigation;
    drawing->motion = *motion;
    const auto measure = Runtime::Env<LabelMeasureKey>();
    const std::size_t c = static_cast<std::size_t>(drawing->sizeClass);
    std::vector<std::string> seams;
    for (const std::string& title : titles) {
        const Size label = measure ? measure->Measure(title, GlassButtonLabelFontSize(drawing->controlSize), Runtime::Env<DisplayScaleKey>(), seams) : Size{};
        drawing->labels.push_back(label);
        drawing->widths.push_back(std::max(label.width + 2.0 * SegmentPaddings[c], SegmentHeights[c]));
    }
    const Size size{std::accumulate(drawing->widths.begin(), drawing->widths.end(), 0.0), SegmentHeights[c]};
    Runtime::LeafOptions leaf;
    leaf.kind = SegmentedControlKind;
    leaf.sizing = [size](const Runtime::ProposedSize&) { return size; };
    if (!drawing->labels.empty()) leaf.explicitAlignment = MiddleLine(measure.get(), GlassButtonLabelFontSize(drawing->controlSize), drawing->labels.front().height);
    if (widthsOut) *widthsOut = drawing->widths;
    leaf.input = std::make_shared<Input>(*this, *drawing);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

//@own: a segmented control as a Runtime element
Runtime::Element SegmentedControl(std::vector<std::string> titles, int selected, std::function<void(int)> action,
                                  SegmentedControlMorphology morphology) {
    return SegmentedControlView{std::move(titles), selected, std::move(action), morphology};
}

namespace {

// The navigation morphology: the background (MacSegmentedControlBackground's navigation branch) a regular glass under a quinary fill at
// 0.75 (1 in dark); the selection (MacSegmentedControlSelectionView) a clear shape in the "tab" glass at the shown segment, moved by the
// selection spring; the labels .primary, .tertiary for a disabled one not selected; the separators as in content. The lift while tracked
// (sub_195E27DBC) is liftedPresentation(isPresented: value > 0, [childWindowDisabled, dismissalGesturesDisabled]): no child window, the
// selection portalled in place above its siblings and hidden at its source, nothing else of its look changed. So while presented the
// selection draws over the labels and separators, until the 0.25 spring is back at 0 after the release.
//@re D DesignLibrary DesignLibrary.MacSegmentedControlBackground.body_getter
bool AppendNavigation(const SegmentedDrawing& d, const Rect& frame, double radius, double scale, std::optional<double> time,
                      std::vector<ControlGlass>& glasses, const ControlLayers* layers) {
    namespace R = Material::Recipe;
    const std::size_t c = static_cast<std::size_t>(d.sizeClass);
    // The track and the tab are regular glasses (role 0, the tab its subvariant 17), which adapt; they are backgrounds of the items, so
    // the labels and the separators keep the environment's scheme. The quinary fill is the track glass's content and takes its adapted
    // scheme; its opacity is read outside the glass, from the environment's (AdaptiveContent26B131.md 3).
    const Appearance inside = layers != nullptr ? layers->Adapted(glasses.size()).value_or(d.appearance) : d.appearance;
    ControlOverlay fill{frame, radius, HierarchicalColor(HierarchicalLevel::Quinary, inside), d.appearance == Appearance::Dark ? 1.0 : 0.75, {}};
    glasses.push_back({CapsuleGlass(frame, d.controlSize, d.appearance, scale, R::GlassVariant::Regular), fill, {}});
    glasses.back().shape.configuration.Options |= R::GlassOptionAdaptive;
    bool moving = false, presented = false;
    const int shown = SegmentShownIndex(d.selected, d.pressed);
    if (shown >= 0 && shown < static_cast<int>(d.widths.size()) && d.motion) {
        SegmentedMotion& m = *d.motion;
        double x = 0.0;
        for (int i = 0; i < shown; ++i) x += d.widths[static_cast<std::size_t>(i)];
        const double width = d.widths[static_cast<std::size_t>(shown)];
        if (time && m.last) {
            const double step = std::max(0.0, *time - *m.last);
            m.x.Advance(step), m.width.Advance(step), m.lift.Advance(step);
        }
        if (time) m.last = time;
        if (m.shown < 0 || !time) {
            m.x.Jump(x), m.width.Jump(width);
        } else if (m.x.Target() != x || m.width.Target() != width) {
            const Runtime::ValueAnimation spring = Runtime::ValueAnimation::Spring(SegmentSelectionResponse, 1.0);
            m.x.SetTarget(x, spring), m.width.SetTarget(width, spring);
        }
        m.shown = shown;
        const double lifted = d.pressed >= 0 ? 1.0 : 0.0;
        if (!time) m.lift.Jump(lifted);
        else if (m.lift.Target() != lifted) m.lift.SetTarget(lifted, Runtime::ValueAnimation::Spring(SegmentLiftResponse, 1.0));
        moving = !m.x.Settled() || !m.width.Settled() || !m.lift.Settled();
        presented = m.lift.Value() > 0.0;
        const Rect at{frame.x + m.x.Value(), frame.y, m.width.Value(), frame.height};
        glasses.push_back({CapsuleGlass(at, d.controlSize, d.appearance, scale, R::GlassVariant::Tab), std::nullopt, {}});
        glasses.back().shape.configuration.Options |= R::GlassOptionAdaptive;
    } else if (d.motion) {
        d.motion->shown = -1;
    }
    std::vector<ControlOverlay>& above = presented ? glasses[glasses.size() - 2].above : glasses.back().above;
    double x = frame.x;
    for (std::size_t i = 0; i < d.widths.size(); ++i) {
        const int n = static_cast<int>(i);
        if (n > 0 && n != d.selected && n - 1 != d.selected)
            above.push_back({{x, frame.y + (frame.height - SegmentSeparatorHeights[c]) * 0.5, 1.0, SegmentSeparatorHeights[c]},
                             0.5,
                             HierarchicalColor(HierarchicalLevel::Quaternary, d.appearance),
                             1.0,
                             {}});
        ControlOverlay label;
        label.frame = {x + (d.widths[i] - d.labels[i].width) * 0.5, frame.y + (frame.height - d.labels[i].height) * 0.5, d.labels[i].width, d.labels[i].height};
        label.color = HierarchicalColor(!d.enabled && n != d.selected ? HierarchicalLevel::Tertiary : HierarchicalLevel::Primary, d.appearance);
        label.text = d.titles[i], label.pointSize = GlassButtonLabelFontSize(d.controlSize);
        above.push_back(std::move(label));
        x += d.widths[i];
    }
    return moving;
}

} // namespace

// The whole control's PushButtonFill (MacSegmentedControlBackground), the pressed segment's, the selected one's at the increased prominence
// and filled (MacSegmentedControlSelectionView), the separators where no neighbour is selected, the labels.
//@re D DesignLibrary DesignLibrary.MacSegmentedControlComposer.body_getter
bool AppendSegmentedControls(Runtime::DrawSpan list, Point origin, double scale, std::optional<double> time,
                             std::vector<ControlOverlay>& parts, std::vector<ControlGlass>& glasses, const ControlLayers* layers) {
    bool moving = false;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != SegmentedControlKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts, &glasses);
        const auto& d = *static_cast<const SegmentedDrawing*>(item.payload.get());
        const std::size_t c = static_cast<std::size_t>(d.sizeClass);
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        const double radius = BorderShapeCornerRadius(d.shape, d.controlSize, frame);
        if (d.navigation) {
            moving = AppendNavigation(d, frame, radius, scale, time, glasses, layers) || moving;
            continue;
        }
        const InteractionState rest = d.enabled ? InteractionState::Idle : InteractionState::Disabled;
        AppendControlFill(parts, frame, radius, ControlFillKind::Plain, rest, false, d.appearance);
        double x = frame.x;
        std::vector<ControlOverlay> labels;
        for (std::size_t i = 0; i < d.widths.size(); ++i) {
            const int n = static_cast<int>(i);
            const Rect segment{x, frame.y, d.widths[i], frame.height};
            const bool selected = n == d.selected;
            const InteractionState state = !d.enabled ? InteractionState::Disabled : n == d.pressed ? InteractionState::Pressed : InteractionState::Idle;
            if (selected)
                AppendControlFill(parts, segment, radius, PushButtonFillKind(TintProminence::Increased, d.appearsActive), state, true, d.appearance);
            else if (state == InteractionState::Pressed)
                AppendControlFill(parts, segment, radius, ControlFillKind::Plain, state, false, d.appearance);
            if (n > 0 && !selected && n - 1 != d.selected)
                parts.push_back({{x, frame.y + (frame.height - SegmentSeparatorHeights[c]) * 0.5, 1.0, SegmentSeparatorHeights[c]},
                                 0.5,
                                 HierarchicalColor(HierarchicalLevel::Quaternary, d.appearance),
                                 1.0,
                                 {}});
            ControlOverlay label;
            label.frame = {x + (segment.width - d.labels[i].width) * 0.5, frame.y + (frame.height - d.labels[i].height) * 0.5, d.labels[i].width, d.labels[i].height};
            label.color = PushButtonLabelColor(selected ? TintProminence::Increased : TintProminence::None, state, d.appearsActive, d.appearance);
            label.text = d.titles[i], label.pointSize = GlassButtonLabelFontSize(d.controlSize);
            labels.push_back(std::move(label));
            x += segment.width;
        }
        parts.insert(parts.end(), labels.begin(), labels.end());
    }
    return moving;
}

} // namespace Glassier::Components
