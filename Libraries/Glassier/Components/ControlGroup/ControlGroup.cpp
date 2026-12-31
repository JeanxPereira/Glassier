#include <Glassier/Components/ControlGroup.h>

#include "Components/Control/Baseline.h"

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/SegmentedControl.h>

#include <algorithm>
#include <cstddef>
#include <utility>

namespace Glassier::Components {

namespace {

// By ControlSize: a combo button's segment with the menu (dbl_18B7F1358), and the space between a segment's image, label and arrow.
//@re D AppKit -[NSComboButton _configureSegmentedControl]
constexpr double kMenuWidths[5] = {11.0, 15.0, 17.0, 14.0, 14.0};
//@re D AppKit -[NSSegmentItemView contentSpacing]
constexpr double kSpacings[5] = {2.0, 3.0, 4.0, 4.0, 4.0};

//@own: a table's row
std::size_t At(ControlSize size) { return static_cast<std::size_t>(size); }

//@own: whether a click does something other than open the menu
bool Acts(const ControlGroupItem& item) { return item.action || item.on; }
//@own: whether a segment can be pressed: a menu without items opens nothing
bool Live(const ControlGroupItem& item) { return item.enabled && (Acts(item) || !item.menu.empty()); }

class Input final : public Runtime::InputHandler {
public:
    //@own: a group's input at its drawing
    Input(const ControlGroupView& view, const ControlGroupDrawing& drawing, std::shared_ptr<const std::function<void(MenuRequest)>> present, bool enabled)
        : view_(view), controlSize_(drawing.controlSize), shape_(drawing.shape), sizeClass_(drawing.sizeClass), present_(std::move(present)), enabled_(enabled) {
        for (const ControlGroupSegment& segment : drawing.segments) widths_.push_back(segment.width);
    }

    // A segment's menu opens at the press when there is nothing else a click does (_menuDelayTimeForSegment:, noDelaySegments).
    //@re D AppKit -[NSComboButtonSegmentedCell _menuDelayTimeForSegment:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (!enabled_ || phase == Phase::Move) return;
        int at = point.y >= 0.0 && point.y < size.height ? SegmentAt(widths_, point.x) : -1;
        if (at >= 0 && !Live(Item(at))) at = -1;
        ControlGroupHold& hold = **view_.hold;
        const bool down = phase == Phase::Down || phase == Phase::Drag;
        if (phase == Phase::Down && at >= 0 && !Acts(Item(at))) return Open(at, size.height, true);
        if (*view_.open >= 0) return;
        const int before = *view_.pressed, pressed = down ? at : -1;
        hold = phase == Phase::Down && at >= 0 && !Item(at).menu.empty() ? ControlGroupHold{at, std::nullopt} : down && hold.segment == at ? hold : ControlGroupHold{};
        height_ = size.height;
        if (before != pressed) view_.pressed = pressed;
        if (phase == Phase::Up && at >= 0 && before >= 0) Click(at, size.height, true);
    }

    //@re D AppKit -[NSSegmentedCell _segmentedMenuDelayTime]
    std::optional<double> Wake(double now) override {
        ControlGroupHold& hold = **view_.hold;
        if (hold.segment < 0) return std::nullopt;
        if (!hold.since) hold.since = now;
        if (now < *hold.since + SegmentMenuDelay) return *hold.since + SegmentMenuDelay;
        const int at = std::exchange(hold, ControlGroupHold{}).segment;
        if (at < static_cast<int>(view_.items.size())) Open(at, height_, true);
        return std::nullopt;
    }

    //@re D AppKit -[NSSegmentedControl moveRight:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        const int count = static_cast<int>(widths_.size());
        if (!enabled_ || phase == Runtime::KeyPhase::Up || count == 0) return false;
        const int at = std::clamp(*view_.key, 0, count - 1);
        switch (key) {
        case Runtime::Key::Right: view_.key = (at + 1) % count; return true;
        case Runtime::Key::Left: view_.key = (at + count - 1) % count; return true;
        case Runtime::Key::Space:
            if (Live(Item(at))) Click(at, SegmentHeights[static_cast<std::size_t>(sizeClass_)], false);
            return true;
        default: return false;
        }
    }
    bool Focusable() const override { return enabled_ && !widths_.empty(); }
    //@re D DesignLibrary sub_195E1E7E8
    FocusShape Focus(Size size) const override {
        if (widths_.empty()) return {};
        const int at = std::clamp(*view_.key, 0, static_cast<int>(widths_.size()) - 1);
        const Rect segment{Left(at), 0.0, widths_[static_cast<std::size_t>(at)], size.height};
        return {segment, SegmentFocusRadius(shape_, controlSize_, sizeClass_, false, segment)};
    }

private:
    //@own: a segment's item
    const ControlGroupItem& Item(int at) const { return view_.items[static_cast<std::size_t>(at)]; }
    //@own: where a segment begins
    double Left(int at) const {
        double x = 0.0;
        for (int i = 0; i < at; ++i) x += widths_[static_cast<std::size_t>(i)];
        return x;
    }
    //@own: a click of a segment
    void Click(int at, double height, bool pressed) {
        const ControlGroupItem& item = Item(at);
        if (item.on) item.on->Set(!item.on->Get());
        if (item.action) item.action();
        if (!Acts(item)) Open(at, height, pressed);
    }
    //@re D AppKit -[NSSegmentedCell _trackSelectedItemMenu]
    void Open(int at, double height, bool pressed) {
        if (!present_ || *view_.open >= 0 || Item(at).menu.empty()) return;
        MenuRequest request;
        request.items = Item(at).menu;
        request.controlSize = controlSize_;
        request.at = {Left(at) + (at == 0 ? 2.0 : -1.0), height + (controlSize_ == ControlSize::Mini ? 4.0 : 2.0)};
        request.owner = this, request.pressed = pressed;
        request.closed = [open = std::make_shared<Runtime::State<int>>(view_.open)] { *open = -1; };
        view_.pressed = -1, view_.open = at;
        (*present_)(std::move(request));
    }

    ControlGroupView view_;
    std::vector<double> widths_;
    ControlSize controlSize_;
    BorderShape shape_;
    MacSizeClass sizeClass_;
    std::shared_ptr<const std::function<void(MenuRequest)>> present_;
    bool enabled_;
    double height_ = 0.0;
};

//@own: a group of buttons, toggles and menu buttons, each pressed at its middle
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const ControlGroupDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Group;
    double x = 0.0;
    for (const ControlGroupSegment& segment : d.segments) {
        Runtime::AccessibilityNode& child = node.children.emplace_back();
        child.role = segment.toggles ? Runtime::AccessibilityRole::CheckBox : segment.menu ? Runtime::AccessibilityRole::MenuButton : Runtime::AccessibilityRole::Button;
        child.label = segment.title.empty() && !segment.symbol.empty() ? SymbolWords(segment.symbol) : segment.title;
        child.frame = {x, 0.0, segment.width, item.frame.height}, child.enabled = segment.enabled;
        if (segment.toggles) child.checked = segment.on ? 1 : 0;
        child.press = Runtime::AccessibilityClick(item, {x + segment.width * 0.5, item.frame.height * 0.5});
        x += segment.width;
    }
}

} // namespace

//@re D SwiftUI AppKitSegmentedControlAdaptor.updateNSView
Runtime::Element ControlGroupView::body() {
    auto drawing = std::make_shared<ControlGroupDrawing>();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    drawing->pressed = *open >= 0 ? *open : *pressed;
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->shape = ControlBorderShape(drawing->controlSize);
    drawing->sizeClass = MacSizeClassOf(drawing->controlSize);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    const auto measure = Runtime::Env<LabelMeasureKey>();
    const std::size_t c = static_cast<std::size_t>(drawing->sizeClass), s = At(drawing->controlSize);
    const double points = GlassButtonLabelFontSize(drawing->controlSize), scale = Runtime::Env<DisplayScaleKey>();
    std::vector<std::string> seams;
    Size size{0.0, SegmentHeights[c]};
    for (const ControlGroupItem& item : items) {
        ControlGroupSegment& segment = drawing->segments.emplace_back();
        segment.title = item.title, segment.symbol = item.symbol;
        segment.enabled = enabled && Live(item), segment.toggles = item.on.has_value(), segment.on = item.on && item.on->Get(), segment.menu = !item.menu.empty() && !Acts(item);
        if (measure && !item.title.empty()) segment.titleSize = measure->Measure(item.title, points, scale, seams);
        if (measure && !item.symbol.empty()) segment.symbolSize = measure->MeasureSymbol(item.symbol, points, scale, seams).value_or(Size{});
        const bool labelled = !item.title.empty() || !item.symbol.empty();
        if (item.menuIndicator.value_or(combo ? !labelled : !item.menu.empty() && Acts(item))) segment.indicator = kMenuWidths[s];
        if (!labelled) {
            // The width it is given is its content's: the insets are added to it (_preferredSegmentSizeWithOptions: 0x18b1522e8).
            segment.width = segment.indicator + 2.0 * SegmentSymbolPaddings[c];
        } else {
            const double gap = !item.title.empty() && !item.symbol.empty() ? kSpacings[s] : 0.0;
            const double content = segment.symbolSize.width + gap + segment.titleSize.width + (segment.indicator > 0.0 ? kSpacings[s] + segment.indicator : 0.0);
            segment.width = std::max(content + 2.0 * (item.title.empty() ? SegmentSymbolPaddings : SegmentPaddings)[c], SegmentHeights[c]);
        }
        size.width += segment.width;
    }
    Runtime::LeafOptions leaf;
    leaf.kind = ControlGroupKind;
    leaf.sizing = [size](const Runtime::ProposedSize&) { return size; };
    if (const auto titled = std::ranges::find_if(drawing->segments, [](const ControlGroupSegment& segment) { return !segment.title.empty(); }); titled != drawing->segments.end())
        leaf.explicitAlignment = MiddleLine(measure.get(), points, titled->titleSize.height);
    leaf.input = std::make_shared<Input>(*this, *drawing, Runtime::Env<MenuPresenterKey>(), enabled);
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    Runtime::Element group = Runtime::Leaf(std::move(leaf));
    if (!enabled || std::ranges::all_of(items, [](const ControlGroupItem& item) { return item.menu.empty(); })) return group;
    // The keys of the menus' items do what the items do while no menu is open.
    Runtime::Responder keys;
    keys.equivalents = [items = items](const Runtime::KeyboardShortcut& pressed) {
        for (const ControlGroupItem& item : items) {
            const MenuItem* const chosen = item.enabled ? ItemWithKeys(item.menu, pressed) : nullptr;
            if (chosen == nullptr) continue;
            const std::function<void()> act = chosen->action;
            if (act) act();
            return true;
        }
        return false;
    };
    return std::move(group).Responds(std::move(keys));
}

//@own: ControlGroup { items }
Runtime::Element ControlGroup(std::vector<ControlGroupItem> items) { return ControlGroupView{std::move(items)}; }

//@own: a combo button with a title alone
Runtime::Element ComboButton(std::string title, std::function<void()> action, std::vector<MenuItem> menu, ComboButtonStyle style) {
    return ComboButton(std::move(title), std::string(), std::move(action), std::move(menu), style);
}

//@re D AppKit -[NSComboButton _configureSegmentedControl]
Runtime::Element ComboButton(std::string title, std::string systemImage, std::function<void()> action, std::vector<MenuItem> menu, ComboButtonStyle style) {
    ControlGroupItem button{.title = std::move(title), .symbol = std::move(systemImage), .action = std::move(action)};
    std::vector<ControlGroupItem> items;
    if (style == ComboButtonStyle::Unified) {
        button.menu = std::move(menu);
        items.push_back(std::move(button));
    } else {
        items.push_back(std::move(button));
        items.push_back({.menu = std::move(menu)});
    }
    return ControlGroupView{std::move(items), true};
}

// The segmented control's parts (MacSegmentedControlComposer): the fill behind every segment, a pressed one's, a toggle's that is on, the
// separators beside neither, the labels.
//@re D DesignLibrary DesignLibrary.MacSegmentedControlComposer.body_getter
void AppendControlGroups(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ControlGroupKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const ControlGroupDrawing*>(item.payload.get());
        const std::size_t c = static_cast<std::size_t>(d.sizeClass), s = At(d.controlSize);
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        const double radius = BorderShapeCornerRadius(d.shape, d.controlSize, frame), middle = frame.y + frame.height * 0.5, points = GlassButtonLabelFontSize(d.controlSize);
        const bool enabled = std::ranges::any_of(d.segments, &ControlGroupSegment::enabled);
        AppendControlFill(parts, frame, radius, ControlFillKind::Plain, enabled ? InteractionState::Idle : InteractionState::Disabled, false, d.appearance);
        double x = frame.x;
        std::vector<ControlOverlay> labels;
        for (std::size_t i = 0; i < d.segments.size(); ++i) {
            const ControlGroupSegment& segment = d.segments[i];
            const Rect place{x, frame.y, segment.width, frame.height};
            const InteractionState state = !segment.enabled ? InteractionState::Disabled : static_cast<int>(i) == d.pressed ? InteractionState::Pressed : InteractionState::Idle;
            if (segment.on) AppendControlFill(parts, place, radius, PushButtonFillKind(TintProminence::Increased, d.appearsActive), state, true, d.appearance);
            else if (state == InteractionState::Pressed) AppendControlFill(parts, place, radius, ControlFillKind::Plain, state, false, d.appearance);
            if (i > 0 && !segment.on && !d.segments[i - 1].on)
                parts.push_back({{x, middle - SegmentSeparatorHeights[c] * 0.5, 1.0, SegmentSeparatorHeights[c]}, 0.5, HierarchicalColor(HierarchicalLevel::Quaternary, d.appearance), 1.0, {}});
            const Color color = PushButtonLabelColor(segment.on ? TintProminence::Increased : TintProminence::None, state, d.appearsActive, d.appearance);
            const double gap = segment.titleSize.width > 0.0 && segment.symbolSize.width > 0.0 ? kSpacings[s] : 0.0, label = segment.symbolSize.width + gap + segment.titleSize.width;
            double left = x + (segment.width - label - segment.indicator - (segment.indicator > 0.0 && label > 0.0 ? kSpacings[s] : 0.0)) * 0.5;
            if (!segment.symbol.empty()) {
                ControlOverlay symbol;
                symbol.frame = {left, middle - segment.symbolSize.height * 0.5, segment.symbolSize.width, segment.symbolSize.height};
                symbol.color = color, symbol.symbol = segment.symbol, symbol.pointSize = points;
                labels.push_back(std::move(symbol));
                left += segment.symbolSize.width + gap;
            }
            if (!segment.title.empty()) {
                ControlOverlay title;
                title.frame = {left, middle - segment.titleSize.height * 0.5, segment.titleSize.width, segment.titleSize.height};
                title.color = color, title.text = segment.title, title.pointSize = points;
                labels.push_back(std::move(title));
                left += segment.titleSize.width;
            }
            if (segment.indicator > 0.0) {
                ControlOverlay arrow;
                arrow.frame = {left + (label > 0.0 ? kSpacings[s] : 0.0), frame.y, segment.indicator, frame.height};
                arrow.color = color, arrow.symbol = "chevron.pulldown", arrow.bundle = Symbol::SymbolBundle::DesignLibrary, arrow.pointSize = points;
                arrow.weight = c == 3 || c == 4 ? Symbol::MediumSemiboldScalars : Symbol::SmallSemiboldScalars;
                labels.push_back(std::move(arrow));
            }
            x += segment.width;
        }
        parts.insert(parts.end(), labels.begin(), labels.end());
    }
}

} // namespace Glassier::Components
