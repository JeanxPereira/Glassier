#include <Glassier/Components/ColorPencils.h>

#include <Glassier/Components/Text.h>
#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Runtime/StackLayout.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <vector>

namespace Glassier::Components {

// What the grid's leaf carries: each pencil's rise as it moves, and the clock of the last drawing.
struct ColorPencilsMotion {
    std::vector<Runtime::AnimatedValue> rises;
    std::optional<double> last;
};

namespace {

// _calculateFrameForPencil:atRow:column: (0x18b7edd70 12 and 0.7, 0x18b7ee1b8 15/19, 0x18b7ee1c0 the rows' divisor, an FMOV 16).
//@re D AppKit -[NSColorPickerPencilView _calculateFrameForPencil:atRow:column:]
constexpr double Columns = 12.0, Overlap = 0.7, UnitOfWidth = 0.7894736842105263, RowDivisor = 4.553191489361702, UnitFloor = 16.0;
constexpr int ColumnCount = 12, RowCount = 4;
// NSColorPanelPencilSnow, the template picture (___NSColorPickerPencilTemplateImage_block_invoke): 80 x 576.
//@re D AppKit ___NSColorPickerPencilTemplateImage_block_invoke
constexpr double TemplateWidth = 80.0, TemplateHeight = 576.0;
// _hoverPencil: 0.12 s, _selectPencil:updateSelection:animate: 0.18 s, both EaseInEaseOut (_updateFramesForPencils:duration:); the
// hovered pencil's 0.4 (0x18b7ed840).
//@re D AppKit -[NSColorPickerPencilView _hoverPencil:]
constexpr double HoverSeconds = 0.12, SelectSeconds = 0.18, HoverRise = 0.4;
// NSColorPickerPencils.nib: the header 44 high, the name's first baseline 25 below the container's top, bold 11; the container's mask
// rounds its bottom corners 6 (-[NSPencilContainerView ...] 0x18a914200).
//@own: NSColorPickerPencils.nib's constraints, a resource with no function behind it
constexpr double HeaderHeight = 44.0, NameBaseline = 25.0, NamePointSize = 11.0, ContainerRadius = 6.0;

using Motion = ColorPencilsMotion;

struct Drawing {
    std::shared_ptr<const std::vector<ColorPencil>> pencils;
    std::shared_ptr<Motion> motion;
};

// The press runs from the mouse down (an NSPressGestureRecognizer of minimumPressDuration 0): each step chooses the pencil under it, with
// tracking until it ends; a move without a press hovers (the tracking area's mouseMoved:). mouseExited: does nothing, so the hovered pencil
// stays when the pointer leaves.
class Input final : public Runtime::InputHandler {
public:
    Input(std::shared_ptr<const std::vector<ColorPencil>> pencils, std::shared_ptr<Motion> motion, std::shared_ptr<Runtime::State<int>> hovered,
          std::shared_ptr<Runtime::State<int>> selected, std::function<void(int, bool)> changed)
        : pencils_(std::move(pencils)), motion_(std::move(motion)), hovered_(std::move(hovered)), selected_(std::move(selected)),
          changed_(std::move(changed)) {}

    //@re D AppKit -[NSColorPickerPencilView _handlePress:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (phase == Phase::Leave) return;
        const std::optional<int> at = PencilAt(point, size);
        if (phase == Phase::Move) {
            Hover(at);
            return;
        }
        // updateColorWithGesture:: hover the pencil there and choose it; a press on none chooses nothing.
        Hover(at);
        if (!at) {
            if (phase == Phase::Up || phase == Phase::Cancel) Tell(selected_->Get(), false);
            return;
        }
        const bool tracking = phase == Phase::Down || phase == Phase::Drag;
        if (*at != selected_->Get()) {
            selected_->Set(*at);
            Animate(SelectSeconds);
        }
        Tell(*at, tracking);
    }

private:
    //@own: the pencil under a point of the grid, the frames as they show now
    std::optional<int> PencilAt(Point point, Size size) const {
        std::vector<double> rises;
        for (const Runtime::AnimatedValue& v : motion_->rises) rises.push_back(v.Value());
        return ColorPencilAt(point, size, {0.0, -HeaderHeight, size.width, size.height + HeaderHeight}, *pencils_, rises);
    }

    //@re D AppKit -[NSColorPickerPencilView _hoverPencil:]
    void Hover(std::optional<int> at) {
        const int next = at.value_or(-1);
        if (next == hovered_->Get()) return;
        hovered_->Set(next);
        Animate(HoverSeconds);
    }

    // _updateFramesForPencils:duration:: each pencil moves to the frame its state gives, over the duration.
    //@re D AppKit -[NSColorPickerPencilView _updateFramesForPencils:duration:]
    void Animate(double seconds) {
        const int hovered = hovered_->Get(), selected = selected_->Get();
        for (std::size_t i = 0; i < motion_->rises.size(); ++i) {
            const double target = ColorPencilRise(static_cast<int>(i) == hovered, static_cast<int>(i) == selected);
            if (motion_->rises[i].Target() != target) motion_->rises[i].SetTarget(target, Runtime::ValueAnimation::EaseInOut(seconds));
        }
    }

    //@own: the pencil's colour to the panel
    void Tell(int index, bool tracking) {
        if (index >= 0 && changed_) changed_(index, tracking);
    }

    std::shared_ptr<const std::vector<ColorPencil>> pencils_;
    std::shared_ptr<Motion> motion_;
    std::shared_ptr<Runtime::State<int>> hovered_, selected_;
    std::function<void(int, bool)> changed_;
};

// The header and the grid: the header's label centred at its baseline, the grid below it.
class PencilsLayout final : public Runtime::LayoutSpec {
public:
    //@own: the whole proposal
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override {
        return {proposal.width.value_or(0.0), proposal.height.value_or(0.0)};
    }
    //@own: the label centred on the container, its first baseline 25 below the top; the grid under the 44 point header
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children,
                                          const Runtime::LayoutContext&) const override {
        std::vector<Runtime::Placement> placed;
        const Size label = children[0]->SizeThatFits({std::nullopt, std::nullopt});
        const double ascent = children[0]->AlignmentValue(Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::FirstTextBaseline), label);
        placed.push_back({{bounds.x + (bounds.width - label.width) * 0.5, bounds.y + NameBaseline - ascent, label.width, label.height}, {label.width, label.height}});
        const Size grid{bounds.width, std::max(0.0, bounds.height - HeaderHeight)};
        children[1]->SizeThatFits({grid.width, grid.height});
        placed.push_back({{bounds.x, bounds.y + HeaderHeight, grid.width, grid.height}, {grid.width, grid.height}});
        return placed;
    }
};

} // namespace

//@own: the motion a grid keeps while its node lives
std::shared_ptr<ColorPencilsMotion> MakeColorPencilsMotion() {
    return std::make_shared<ColorPencilsMotion>();
}

//@re D AppKit -[NSColorPickerPencilView _calculateFrameForPencil:atRow:column:]
Rect ColorPencilFrame(Size bounds, int row, int column, double rise) {
    const double width = bounds.width / Columns + Overlap;
    const double height = width / (TemplateWidth / TemplateHeight);
    const double unit = width * UnitOfWidth;
    const double base = std::max(unit - UnitFloor, 0.0) + row * (bounds.height / RowDivisor);
    return {(width - Overlap) * column, base - unit * rise, width, height};
}

//@re D AppKit -[NSColorPickerPencilView _calculateFrameForPencil:atRow:column:]
double ColorPencilRise(bool hovered, bool selected) {
    if (selected) return 1.0;
    return hovered ? HoverRise : 0.0;
}

// Last to first (the topmost first): a point in the pencil's frame cut to what shows (_frameOfPencil:) and on an opaque pixel of its picture
// at that frame (-[NSImage hitTestRect:withImageDestinationRect:...]).
//@re D AppKit -[NSColorPickerPencilView _pencilAtViewPoint:]
std::optional<int> ColorPencilAt(Point point, Size bounds, const Rect& visible, const std::vector<ColorPencil>& pencils, std::span<const double> rises) {
    if (point.x < 0.0 || point.y < 0.0 || point.x >= bounds.width || point.y >= bounds.height) return std::nullopt;
    const int count = std::min(static_cast<int>(pencils.size()), ColumnCount * RowCount);
    for (int i = count - 1; i >= 0; --i) {
        const Rect f = ColorPencilFrame(bounds, i / ColumnCount, i % ColumnCount, i < static_cast<int>(rises.size()) ? rises[i] : 0.0);
        const double x0 = std::max(f.x, visible.x), y0 = std::max(f.y, visible.y);
        const double x1 = std::min(f.x + f.width, visible.x + visible.width), y1 = std::min(f.y + f.height, visible.y + visible.height);
        if (point.x < x0 || point.x >= x1 || point.y < y0 || point.y >= y1) continue;
        const Image* art = pencils[i].art.get();
        if (art == nullptr || art->width <= 0 || art->height <= 0) continue;
        const int px = std::clamp(static_cast<int>((point.x - f.x) / f.width * art->width), 0, art->width - 1);
        const int py = std::clamp(static_cast<int>((point.y - f.y) / f.height * art->height), 0, art->height - 1);
        if (art->rgba[(static_cast<std::size_t>(py) * art->width + px) * 4 + 3] > 0.0f) return i;
    }
    return std::nullopt;
}

// The name shown is the hovered pencil's, else the chosen one's, else none (localizedColorNameComponent); the label is a disabled
// NSTextField whose disabled look is not read (seam PencilsNameDisabled): drawn in the label colour.
//@re D AppKit -[NSColorPickerPencilView localizedColorNameComponent]
Runtime::Element ColorPencilsView::body() {
    const auto hovered = std::make_shared<Runtime::State<int>>(hoveredState);
    const auto chosen = std::make_shared<Runtime::State<int>>(selectedState);
    if (selected.value_or(-1) != lastGiven.Get()) {
        lastGiven.Set(selected.value_or(-1));
        chosen->Set(selected.value_or(-1));
    }
    const std::vector<ColorPencil>& list = pencils ? *pencils : std::vector<ColorPencil>{};
    Motion& kept = **motion;
    if (kept.rises.size() != list.size()) {
        kept.rises.clear();
        for (std::size_t i = 0; i < list.size(); ++i)
            kept.rises.emplace_back(ColorPencilRise(static_cast<int>(i) == hovered->Get(), static_cast<int>(i) == chosen->Get()));
    }
    const int named = hovered->Get() >= 0 ? hovered->Get() : chosen->Get();
    const std::string name = named >= 0 && named < static_cast<int>(list.size()) ? list[named].name : std::string{};
    auto drawing = std::make_shared<Drawing>(Drawing{pencils, *motion});
    Runtime::LeafOptions leaf;
    leaf.kind = ColorPencilsKind, leaf.mirrors = false;
    leaf.sizing = [](const Runtime::ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; };
    leaf.payload = std::move(drawing);
    leaf.input = std::make_shared<Input>(pencils ? pencils : std::make_shared<const std::vector<ColorPencil>>(), *motion, hovered, chosen, changed);
    return Runtime::CustomLayout(std::make_shared<PencilsLayout>(), {BoldText(name, NamePointSize), Runtime::Leaf(std::move(leaf))});
}

// One layer per pencil in list order (later pencils over earlier ones), its picture stretched to its frame, under the container's mask.
// Their shadows (black, radius 3, offset (-3, 1) in the flipped view, 0.17 on the first row and 0.34 below) follow the pictures' alpha
// (_removeFocusFromLayer:, a ShadowNode).
//@re D AppKit __33-[NSColorPickerPencilView layout]_block_invoke
bool AppendColorPencils(Runtime::DrawSpan list, Point origin, std::optional<double> time, std::vector<ControlOverlay>& parts) {
    bool moving = false;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ColorPencilsKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const Drawing*>(item.payload.get());
        if (!d.pencils) continue;
        Motion& m = *d.motion;
        if (time) {
            if (m.last) for (Runtime::AnimatedValue& v : m.rises) v.Advance(std::max(0.0, *time - *m.last));
            m.last = time;
        }
        const Size bounds{item.frame.width, item.frame.height};
        const Rect container{origin.x + item.frame.x, origin.y + item.frame.y - HeaderHeight, item.frame.width, item.frame.height + HeaderHeight};
        const int count = std::min(static_cast<int>(d.pencils->size()), ColumnCount * RowCount);
        for (int i = 0; i < count; ++i) {
            const ColorPencil& pencil = (*d.pencils)[i];
            const double rise = i < static_cast<int>(m.rises.size()) ? m.rises[i].Value() : 0.0;
            moving = moving || (i < static_cast<int>(m.rises.size()) && !m.rises[i].Settled());
            if (!pencil.art) continue;
            const Rect f = ColorPencilFrame(bounds, i / ColumnCount, i % ColumnCount, rise);
            ControlOverlay part;
            part.frame = {origin.x + item.frame.x + f.x, origin.y + item.frame.y + f.y, f.width, f.height};
            part.picture = pencil.art, part.pictureKey = "pencil" + std::to_string(i);
            part.clip = container, part.clipRadius = ContainerRadius, part.clipCorners = 12;
            part.silhouette = DropShadow{{0.0f, 0.0f, 0.0f, i / ColumnCount == 0 ? 0.17f : 0.34f}, 3.0, -3.0, 1.0};
            parts.push_back(std::move(part));
        }
    }
    return moving;
}

} // namespace Glassier::Components
