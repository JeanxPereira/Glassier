// Addresses are SwiftUI's.
#include <Glassier/Components/SheetToolbar.h>

#include <Glassier/Components/Primitives.h>
#include <Glassier/Runtime/Shortcut.h>
#include <Glassier/Runtime/Spacing.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double NarrowWidth = 36.0, LeastWidth = 64.0, EvenWidth = 120.0;   // 0x19b6e7514
constexpr double Margin = 20.0;                                               // 0x19aa2f4a4, 0x19aa2f2e4

// The first are at the leading side, and the last `trailing` at the other.
class BottomButtonsLayout final : public Runtime::LayoutSpec {
public:
    //@own: how many are at the trailing side, and whether the last confirms
    BottomButtonsLayout(std::size_t trailing, bool confirms) : trailing_(trailing), confirms_(confirms) {}

    //@re D SwiftUI DialogBottomButtonsHLayout.sizeThatFits(proposal:subviews:cache:)
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const Row row = Measure(children);
        double width = Gaps(children.size()), height = 0.0;
        for (const Button& button : row.buttons) width += button.size.width, height = std::max(height, button.size.height + row.Down(button));
        return {std::max(width, proposal.width.value_or(width)), height};
    }
    //@re D SwiftUI DialogBottomButtonsHLayout.placeSubviews(in:proposal:subviews:cache:)
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        const Row row = Measure(children);
        const double gap = Runtime::DefaultSpacing(Runtime::Axis::Horizontal);
        std::vector<Runtime::Placement> placed(children.size());
        const auto put = [&](std::size_t i, double x) {
            const Size size = row.buttons[i].size;
            const double y = row.based ? bounds.y + row.Down(row.buttons[i]) : bounds.y + (bounds.height - size.height) * 0.5;
            placed[i] = {{x, y, size.width, size.height}, {size.width, size.height}};
        };
        const std::size_t leading = children.size() - trailing_;
        double x = bounds.x;
        for (std::size_t i = 0; i < leading; ++i) put(i, x), x += row.buttons[i].size.width + gap;
        x = bounds.x + bounds.width;
        for (std::size_t i = children.size(); i-- > leading;) x -= row.buttons[i].size.width, put(i, x), x -= gap;
        return placed;
    }

private:
    struct Button {
        Size size;
        double baseline = 0.0;
    };
    struct Row {
        std::vector<Button> buttons;
        bool based = true;      // each has a text, whose baselines are on one line
        double lowest = 0.0;
        //@own: how far under the top it is
        double Down(const Button& button) const { return based ? lowest - button.baseline : 0.0; }
    };
    //@own: between all of them, the two groups too
    double Gaps(std::size_t count) const { return count > 1 ? Runtime::DefaultSpacing(Runtime::Axis::Horizontal) * static_cast<double>(count - 1) : 0.0; }

    // The narrowest are symbols, which stay so; the others are no narrower than the wider at the trailing side, unless that one is very wide.
    //@re D SwiftUI DialogBottomButtonsHLayout.buttonsDimensions(_:)
    Row Measure(std::span<Runtime::LayoutChild* const> children) const {
        std::vector<double> widths;
        std::vector<bool> named;
        double wider = 0.0;
        for (std::size_t i = 0; i < children.size(); ++i) {
            const double width = children[i]->SizeThatFits({}).width;
            if (i >= children.size() - trailing_) wider = std::max(wider, width);
            named.push_back(width >= NarrowWidth || (confirms_ && i + 1 == children.size()));
            widths.push_back(named.back() ? std::max(width, LeastWidth) : NarrowWidth);
        }
        Row row;
        for (std::size_t i = 0; i < children.size(); ++i) {
            const double width = wider <= EvenWidth && named[i] ? std::max(widths[i], wider) : widths[i];
            const Size size = children[i]->SizeThatFits({width, std::nullopt});
            const std::optional<double> baseline = children[i]->ExplicitAlignment(Runtime::AlignmentKey::Vertical(Runtime::VerticalAlignment::LastTextBaseline), size);
            row.based = row.based && baseline.has_value();
            row.buttons.push_back({size, baseline.value_or(0.0)});
            row.lowest = std::max(row.lowest, baseline.value_or(0.0));
        }
        return row;
    }
    std::size_t trailing_;
    bool confirms_;
};

} // namespace

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI SheetToolbarModifier.modalToolbar(_:)
Element Element::SheetToolbar(Components::SheetToolbarItems toolbar) && {
    using namespace Components;
    std::vector<Element> buttons;
    const auto add = [&](Element button, SheetButton kind) { buttons.push_back(std::move(button).Environment<SheetButtonKey>(kind)); };
    for (Element& item : toolbar.items) add(std::move(item), SheetButton::Ordinary);
    if (toolbar.destructive) add(std::move(*toolbar.destructive), SheetButton::Ordinary);
    const std::size_t trailing = (toolbar.cancellation ? 1u : 0u) + (toolbar.confirmation ? 1u : 0u);
    if (toolbar.cancellation) add(std::move(*toolbar.cancellation).KeyboardShortcut(Runtime::KeyboardShortcut::CancelAction()), SheetButton::Ordinary);
    if (toolbar.confirmation) add(std::move(*toolbar.confirmation).KeyboardShortcut(Runtime::KeyboardShortcut::DefaultAction()), SheetButton::Default);
    if (buttons.empty()) return std::move(*this);
    Element row = CustomLayout(std::make_shared<BottomButtonsLayout>(trailing, toolbar.confirmation.has_value()), std::move(buttons)).Padding(EdgeInsets{Margin, Margin, Margin, Margin});
    return VStack({HorizontalAlignment::Center, 0.0}, std::move(*this), VStack({HorizontalAlignment::Trailing, 0.0}, Divider(), std::move(row)));
}

} // namespace Glassier::Runtime
