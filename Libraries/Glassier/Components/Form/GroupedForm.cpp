// SwiftUI's grouped Form on macOS (GroupedForm.h; Notes\Settings\SettingsWindow26B131.md). Addresses are SwiftUI's.
#include <Glassier/Components/GroupedForm.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/NavigationStack.h>
#include <Glassier/Components/Text.h>

#include <algorithm>
#include <limits>
#include <memory>

namespace Glassier::Components {

namespace {

// FormCell's insets without a FormRowInsetsTraitKey (FMOV #10.0), and the leading edge's 31 a level of indentation.
constexpr double kCellInset = 10.0, kIndent = 31.0;
// GroupedFormMetrics' regular insets around the sections (+0x00).
constexpr double kFormInset = 20.0;
// The VStack of RootSections in GroupedFormRoot.body's closure (0x19adc33b8, MOV #10.0).
constexpr double kSectionSpacing = 10.0;
// GroupedFormRoot.body's outer VStack between the sections and the form's footer (0x19adc2c8c, MOV #20.0).
constexpr double kFooterSpacing = 20.0;
// RootSection.body's VStack spacing between its header and its boxes: GroupedFormMetrics +0x68, 10 regular.
constexpr double kHeaderSpacing = 10.0;
// RootSection.Header: padding(.horizontal, 10), then padding(.top) of GroupedFormMetrics +0x60 (20 regular) after the form's first section.
constexpr double kHeaderInset = 10.0, kHeaderTop = 20.0;

// What of GroupedFormMetrics its variants differ in: +0x00, +0x60 and +0x68.
struct FormMetrics {
    double inset = kFormInset, headerTop = kHeaderTop, headerSpacing = kHeaderSpacing;
    bool compact = false;
};
//@re D SwiftUI GroupedFormMetrics.init(sizeVariant:)
FormMetrics MetricsOf(bool compact) { return compact ? FormMetrics{10.0, 0.0, 6.0, true} : FormMetrics{}; }

//@re D SwiftUI FormCell.body
double LeadingInset(int indent) { return kCellInset + indent * kIndent; }

} // namespace

// GroupedFormRoot's VStack of RootSections (spacing 10) under padding of the form's insets; each RootSection a VStack(spacing 10) of its
// header (as wide as the column: HeaderStack's HStack ends with a Spacer) and the box; the box a VStack(.leading, spacing 0) of each row's
// cell (its insets, then its divider when a next cell follows, the leading inset the smaller of the two cells').
//@re D SwiftUI RootSection.body
GroupedFormLayout LayOutGroupedForm(const std::vector<FormSectionInput>& sections, double width, double dividerThickness) {
    GroupedFormLayout layout;
    const double boxX = kFormInset, boxWidth = std::max(0.0, width - 2.0 * kFormInset);
    double y = kFormInset;
    for (std::size_t s = 0; s < sections.size(); ++s) {
        const FormSectionInput& input = sections[s];
        FormSectionLayout section;
        if (input.headerHeight) {
            if (s > 0) y += kHeaderTop;
            section.header = Rect{boxX, y, boxWidth, *input.headerHeight};
            section.headerText = {boxX + kHeaderInset, y, boxWidth - 2.0 * kHeaderInset, *input.headerHeight};
            y += *input.headerHeight + kHeaderSpacing;
        }
        const double top = y;
        for (std::size_t r = 0; r < input.rows.size(); ++r) {
            const FormRowInput& row = input.rows[r];
            FormRowLayout cell;
            const double leading = LeadingInset(row.indent);
            const double height = kCellInset + row.contentHeight + kCellInset;
            cell.cell = {boxX, y, boxWidth, height};
            cell.content = {boxX + leading, y + kCellInset, boxWidth - leading - kCellInset, row.contentHeight};
            y += height;
            if (r + 1 < input.rows.size()) {
                const double dividerLeading = std::min(leading, LeadingInset(input.rows[r + 1].indent));
                cell.divider = Rect{boxX + dividerLeading, y, boxWidth - dividerLeading - kCellInset, dividerThickness};
                y += dividerThickness;
            }
            section.rows.push_back(cell);
        }
        section.box = {boxX, top, boxWidth, y - top};
        layout.sections.push_back(std::move(section));
        if (s + 1 < sections.size()) y += kSectionSpacing;
    }
    layout.height = y + kFormInset;
    return layout;
}

} // namespace Glassier::Components

namespace Glassier::Components {

namespace {

// The box: MacGroupBox's RoundedRectangle(12, .continuous) filled with SeximalShapeStyle, as large as what it is the background of.
struct FormBoxView {
    //@re D DesignLibrary sub_195DE9BF8
    Runtime::Element body() const {
        auto fill = std::make_shared<FormFill>(FormFill{HierarchicalColor(HierarchicalLevel::Primary, Runtime::Env<AppearanceKey>()), GroupedFormBoxFillOpacity});
        Runtime::LeafOptions leaf;
        leaf.kind = FormBoxKind;
        leaf.sizing = [](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(0.0), proposal.height.value_or(0.0)}; };
        leaf.payload = std::move(fill);
        return Runtime::Leaf(std::move(leaf));
    }
    bool operator==(const FormBoxView&) const = default;
};

// Divider: the proposal's width, dividerThickness high, in the separator style.
struct FormDividerView {
    //@re D SwiftUICore EnvironmentValues.dividerThickness.getter
    Runtime::Element body() const {
        auto fill = std::make_shared<FormFill>(FormFill{HierarchicalColor(HierarchicalLevel::Quaternary, Runtime::Env<AppearanceKey>()), 1.0});
        Runtime::LeafOptions leaf;
        leaf.kind = FormDividerKind;
        leaf.sizing = [](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(0.0), FormDividerThickness}; };
        leaf.payload = std::move(fill);
        return Runtime::Leaf(std::move(leaf));
    }
    bool operator==(const FormDividerView&) const = default;
};

//@re D SwiftUI GroupedSection.body
Runtime::Element PaddedDivider(double leading) {
    return Runtime::Element(FormDividerView{}).Padding(Runtime::EdgeInsets{0.0, leading, 0.0, kCellInset});
}

} // namespace

//@own: the Divider view as an element, for a host outside a Form
Runtime::Element FormDivider() { return Runtime::Element(FormDividerView{}); }

//@own: a row's parts, for its section
FormRowSpec FormRow(std::string label, Runtime::Element value, int indent) { return {std::move(label), std::move(value), indent}; }

//@own: a row spec whose cell holds its content alone
FormRowSpec FormCellRow(Runtime::Element content, int indent) { return {std::string(), std::move(content), indent, true}; }

//@own: a section's parts, for the root
FormSectionSpec FormSection(std::optional<std::string> header, std::vector<FormRowSpec> rows) { return {std::move(header), std::move(rows), std::nullopt}; }

namespace {

// GroupedSection without a header of its own (a top-level section's): each FormCell (the row's GroupedFormRowLayout in the cell's insets),
// a divider after it when another follows at the smaller leading inset of the two, in the box.
//@re D SwiftUI GroupedSection.body
Runtime::Element SectionBox(std::vector<FormRowSpec> rows) {
    std::vector<Runtime::Element> children;
    for (std::size_t r = 0; r < rows.size(); ++r) {
        const double leading = LeadingInset(rows[r].indent);
        if (rows[r].plain) {
            const Runtime::EdgeInsets insets{kCellInset, leading, kCellInset, kCellInset};
            children.push_back(std::move(rows[r].value).Environment<LinkRowKey>({LinkPlace::Form, insets, r == 0, r + 1 == rows.size()}).Padding(insets));
            if (r + 1 < rows.size()) children.push_back(PaddedDivider(std::min(leading, LeadingInset(rows[r + 1].indent))));
            continue;
        }
        std::vector<Runtime::Element> items;
        const std::string name = rows[r].label;
        items.push_back(Text(name));
        items.push_back(std::move(rows[r].value));
        children.push_back(Runtime::CustomLayout(std::make_shared<Runtime::GroupedFormRowLayout>(), std::move(items))
                               .Padding(Runtime::EdgeInsets{kCellInset, leading, kCellInset, kCellInset})
                               .Accessibility({.name = name}));
        if (r + 1 < rows.size()) children.push_back(PaddedDivider(std::min(leading, LeadingInset(rows[r + 1].indent))));
    }
    Runtime::FlexFrameOptions wide;
    wide.maxWidth = std::numeric_limits<double>::infinity();
    wide.alignment = Runtime::Alignment::Leading();
    return Runtime::VStack({Runtime::HorizontalAlignment::Leading, 0.0}, std::move(children)).Frame(wide).Background(FormBoxView{});
}

// RootSection.Header: HeaderStack, an HStack(spacing 0) of the label in SectionHeaderLabelGroupStyle's level 0 (the semibold body,
// primary) and a Spacer; padding(.horizontal, 10); padding(.top, 20) when the section is not the form's first.
//@re D SwiftUI RootSection.Header.body
Runtime::Element SectionHeader(std::string text, std::optional<Runtime::Element> trailing, bool first, const FormMetrics& metrics) {
    std::vector<Runtime::Element> parts;
    parts.push_back((metrics.compact ? SemiboldText(std::move(text), 11.0, HierarchicalLevel::Secondary) : SemiboldText(std::move(text))).AccessibilityAddTraits(Runtime::AccessibilityTraits::IsHeader));
    parts.push_back(Runtime::Spacer());
    if (trailing) parts.push_back(std::move(*trailing));
    return Runtime::HStack({trailing ? Runtime::VerticalAlignment::FirstTextBaseline : Runtime::VerticalAlignment::Center, 0.0}, std::move(parts))
        .Padding(Runtime::EdgeInsets{first ? 0.0 : metrics.headerTop, kHeaderInset, 0.0, kHeaderInset});
}

} // namespace

// GroupedFormRoot's VStack(.center, spacing 10) of RootSections, in the outer VStack(.trailing, spacing 20) with the form's footer (none
// here) under padding of the form's insets (formInsets(.all, n) in place of the metrics' 20); each RootSection a VStack(.center, spacing 10) of its header and its box.
//@re D SwiftUI GroupedFormRoot.body
Runtime::Element GroupedFormView(std::vector<FormSectionSpec> sections, std::optional<double> insets) {
    const FormMetrics metrics = MetricsOf(Runtime::Env<CompactFormKey>());
    std::vector<Runtime::Element> roots;
    for (std::size_t s = 0; s < sections.size(); ++s) {
        std::vector<Runtime::Element> parts;
        if (sections[s].header) parts.push_back(SectionHeader(*sections[s].header, std::move(sections[s].trailing), s == 0, metrics));
        parts.push_back(SectionBox(std::move(sections[s].rows)));
        roots.push_back(Runtime::VStack({Runtime::HorizontalAlignment::Center, metrics.headerSpacing}, std::move(parts)));
    }
    Runtime::Element stack = Runtime::VStack({Runtime::HorizontalAlignment::Center, kSectionSpacing}, std::move(roots));
    return Runtime::VStack({Runtime::HorizontalAlignment::Trailing, kFooterSpacing}, std::move(stack)).Padding(insets.value_or(metrics.inset)).Environment<InGroupedFormKey>(true);
}

//@own: the boxes and dividers at their places
void AppendGroupedFormParts(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        const bool box = item.kind == FormBoxKind;
        if ((!box && item.kind != FormDividerKind) || item.payload == nullptr) continue;
        const auto& fill = *static_cast<const FormFill*>(item.payload.get());
        ControlOverlay part;
        part.frame = {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        part.color = fill.color, part.opacity = fill.opacity * Runtime::ShownOpacity(item);
        if (item.clip) part.clip = Rect{origin.x + item.clip->frame.x, origin.y + item.clip->frame.y, item.clip->frame.width, item.clip->frame.height}, part.clipRadius = item.clip->cornerRadius;
        if (box) part.cornerRadius = GroupedFormBoxCorner, part.continuous = true;
        parts.push_back(std::move(part));
    }
}

} // namespace Glassier::Components
