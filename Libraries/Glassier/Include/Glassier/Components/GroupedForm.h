#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <optional>
#include <string>
#include <vector>

// SwiftUI's grouped Form on macOS 27.2.1 (26B131): GroupedFormRoot's stack of top-level sections, each a RootSection: its header above,
// then a GroupedSection in DesignLibrary's Solarium MacGroupBox (radius 12, continuous, no content insets) holding a VStack(.leading,
// spacing 0) of the rows (FormCell). A GroupedSection draws a header and divider of its own only for a nested section, which this port
// does not have; a RootSection's footer is not read. Notes: Settings\SettingsWindow26B131.md, sections 4, 9.1, 11.1, 12.7, 13.4 and 34.
namespace Glassier::Components {

// The section's box: a rounded rectangle of 12, continuous, filled with the primary colour at 0.03 (SeximalShapeStyle).
inline constexpr double GroupedFormBoxCorner = 12.0;
inline constexpr double GroupedFormBoxFillOpacity = 0.03;

struct FormRowInput {
    double contentHeight = 0.0;   // the row's HStack: the label and its value, as tall as the taller
    int indent = 0;               // FormRowIndentationKey
};

struct FormSectionInput {
    std::optional<double> headerHeight;   // the header's text, measured; none without a header
    std::vector<FormRowInput> rows;
};

struct FormRowLayout {
    Rect cell;                    // the cell in the box, as wide as it
    Rect content;                 // the row's HStack inside the cell's insets
    std::optional<Rect> divider;  // under the cell, between it and the next
};

struct FormSectionLayout {
    std::optional<Rect> header;   // the header above the box, as wide as it, as tall as its text
    Rect headerText;              // 10 in from the header's leading edge
    Rect box;
    std::vector<FormRowLayout> rows;
};

struct GroupedFormLayout {
    std::vector<FormSectionLayout> sections;
    double height = 0.0;
};

// The form laid out in a column `width` points wide from its top; `dividerThickness` is the Divider's height.
GroupedFormLayout LayOutGroupedForm(const std::vector<FormSectionInput>& sections, double width, double dividerThickness);

// The same Form as Runtime views, for a host to lay out and draw. The Divider is a leaf as tall as EnvironmentValues.dividerThickness, 1.0
// when no one sets it (SwiftUICore 0x1911e2ee0), in the separator style, whose default is the quaternary level (0x190b9d08c).
inline constexpr const char* FormBoxKind = "FormBox";
inline constexpr const char* FormDividerKind = "FormDivider";
inline constexpr double FormDividerThickness = 1.0;

// GroupedFormStyleContext: whether a view is in a grouped Form, for the controls that have a style of their own there.
struct InGroupedFormKey {
    using Value = bool;
    static bool DefaultValue() { return false; }
};

// groupedFormSizeVariant: a compact Form has a small grey header above each box and less room around it. An inspector's is compact.
struct CompactFormKey {
    using Value = bool;
    static bool DefaultValue() { return false; }
};

// What a box or a divider is filled with, resolved in the view's appearance.
struct FormFill {
    Color color;
    double opacity = 1.0;
};

// A row: the label at the cell's top-leading corner, then the value, at a level of indentation.
struct FormRowSpec {
    std::string label;
    Runtime::Element value;
    int indent = 0;
    bool plain = false;   // the cell holds the value itself, no label beside it (a row that is a view of its own, not a LabeledContent)
};
FormRowSpec FormRow(std::string label, Runtime::Element value, int indent = 0);
// A row whose cell holds a view of its own (Appearance's GlassStyleRow: the picker alone, no LabeledContent).
FormRowSpec FormCellRow(Runtime::Element content, int indent = 0);
// A top-level section: an optional header above the box of its rows and their dividers.
struct FormSectionSpec {
    std::optional<std::string> header;
    std::vector<FormRowSpec> rows;
    std::optional<Runtime::Element> trailing = {};   // at the end of the header's line, past its Spacer (a header that is a view of its own)
};
FormSectionSpec FormSection(std::optional<std::string> header, std::vector<FormRowSpec> rows);
// The root: the sections 10 apart, 20 in (`insets`: .formInsets(.all, n)) or 10 in a compact form; a header after the first section's lower.
Runtime::Element GroupedFormView(std::vector<FormSectionSpec> sections, std::optional<double> insets = std::nullopt);
// SwiftUI's Divider: a line as wide as it is offered, FormDividerThickness tall, in the separator style.
Runtime::Element FormDivider();
// The boxes and the dividers of a draw list as parts (the texts and controls are the other appenders').
void AppendGroupedFormParts(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
