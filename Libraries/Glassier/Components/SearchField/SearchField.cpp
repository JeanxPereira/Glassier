#include <Glassier/Components/SearchField.h>

#include <Glassier/Components/HierarchicalColors.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <utility>

namespace Glassier::Components {

const char* const SearchFieldSearchSymbol = "magnifyingglass"_symbol;
const char* const SearchFieldCancelSymbol = "xmark.circle.fill"_symbol;

namespace {

//@own: the index of a size class in DesignLibrary's per-size-class tables
std::size_t IndexOf(MacSizeClass sizeClass) {
    return static_cast<std::size_t>(sizeClass);
}

//@own: the index of a control size in AppKit's per-size tables (mini .. extraLarge)
std::size_t IndexOf(ControlSize controlSize) {
    return static_cast<std::size_t>(controlSize);
}

//@own: a capsule's corner radius, half its shorter side
double CapsuleRadius(Size size) {
    return std::min(size.width, size.height) * 0.5;
}

} // namespace

//@re D DesignLibrary sub_195E4896C
double SearchFieldHeight(MacSizeClass sizeClass) {
    return SearchFieldHeights[IndexOf(sizeClass)];
}

//@re D DesignLibrary sub_195E48A7C
double SearchFieldBaseline(MacSizeClass sizeClass) {
    return (sizeClass == MacSizeClass::Mini ? 1.0 : 0.0) + SearchFieldBaselineTable[IndexOf(sizeClass)];
}

//@re D DesignLibrary sub_195E49874
double SearchFieldFontSize(MacSizeClass sizeClass) {
    return SearchFieldFontSizes[IndexOf(sizeClass)];
}

//@re D DesignLibrary sub_195E488D8
double SearchFieldVerticalMinLength(MacSizeClass sizeClass) {
    return SearchFieldVerticalMinLengths[IndexOf(sizeClass)];
}

//@re D DesignLibrary sub_195E48924
double SearchFieldVerticalIdealLength(MacSizeClass sizeClass) {
    return SearchFieldVerticalIdealLengths[IndexOf(sizeClass)];
}

//@re D AppKit sub_18B649FEC
Size SearchFieldSearchButtonSize(ControlSize controlSize) {
    return SearchFieldSearchButtonSizes[IndexOf(controlSize)];
}

//@re D AppKit sub_18B64AF90
double SearchFieldCancelButtonSide(ControlSize controlSize) {
    return SearchFieldCancelButtonSides[IndexOf(controlSize)];
}

//@re D AppKit -[NSSearchFieldCell _symbolImageHintsForSearchImage]
double SearchFieldSymbolPointSize(ControlSize controlSize) {
    // systemFontSizeForControlSize(cs == 4 ? 3 : cs), judged in the button note (SystemFontSize.txt): 13, 11, 9, 13, 13.
    int size = NSControlSizeOf(controlSize);
    if (size == 4) size = 3;
    switch (size) {
    case 1: return 11.0;
    case 2: return 9.0;
    default: return 13.0;
    }
}

//@re D AppKit _NSControlSizeForToolbarControl
ControlSize SearchFieldToolbarControlSize() {
    // A unified toolbar (style 3) with the metrics appearance (Aqua and DarkAqua answer yes) under Solarium: extraLarge.
    return ControlSize::ExtraLarge;
}

//@re D DesignLibrary sub_195E4A258
double SearchFieldFillOpacity(Appearance appearance, bool disabled) {
    if (appearance == Appearance::Dark) return disabled ? 0.5 : 1.0;
    return disabled ? 0.0 : 0.75;
}

//@re D AppKit -[NSButtonAppearanceBasedVisualProvider effectiveButtonContentStyleForImage]
Color SearchFieldAccessoryColor(Appearance appearance) {
    return BorderlessContentColor(appearance);
}

//@re D AppKit -[NSAppearanceContentStyle _equivalentForegroundColorForColor:textStyleName:contentType:]
Color SearchFieldPlaceholderColor(Appearance appearance, bool inToolbar) {
    // secondaryLabelColor in SystemAppearance's Aqua.car and DarkAqua.car (re car ... colors), B G R A. It stands for placeholderTextColor at
    // the content state 4 alone, which an empty field has in a toolbar only (-[NSSearchFieldCell _interiorContentStateInView:] 0x18a50a6a0).
    if (!inToolbar) return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, static_cast<float>(0x3f / 255.0)} : Color{0.0f, 0.0f, 0.0f, static_cast<float>(0x3f / 255.0)};
    if (appearance == Appearance::Dark) return Color{1.0f, 1.0f, 1.0f, static_cast<float>(0x8c / 255.0)};
    return Color{0.0f, 0.0f, 0.0f, static_cast<float>(0x7f / 255.0)};
}

//@own: NSSearchToolbarItem's read widths bound the proposal; its view's constraint logic is not read (seam SearchToolbarItemWidth)
Size SearchFieldSize(const SearchFieldDrawing& drawing, const Runtime::ProposedSize& proposal) {
    // BaselineLayout answers its child's fitted width and the height of its size class.
    const double height = SearchFieldHeight(drawing.sizeClass);
    if (drawing.inToolbarGroup && drawing.inToolbar) {
        // The flex frame takes the proposal clamped to its minimum and maximum; with no width the ideal width, which the field's
        // own is not read (seam SearchFieldIdealWidth): NSSearchToolbarItem's preferred.
        if (!proposal.width) return {SearchToolbarItemPreferredWidth, height};
        return {std::clamp(*proposal.width, ToolbarGroupSearchFieldMinWidth, ToolbarGroupSearchFieldMaxWidth), height};
    }
    if (drawing.inToolbar) {
        if (!proposal.width) return {SearchToolbarItemPreferredWidth, height};
        return {std::clamp(*proposal.width, SearchToolbarItemMinWidth, SearchToolbarItemMaxWidth), height};
    }
    if (proposal.width) return {*proposal.width, height};
    // A nil width: the HStack's children side by side; the Spacer's own minimum length is not read (seam SearchFieldSpacer).
    const double cancel = drawing.cancelVisible ? SearchFieldCancelButtonSide(drawing.controlSize) : 0.0;
    return {SearchFieldLeadingPadding + SearchFieldSearchButtonSize(drawing.controlSize).width + drawing.label.width + cancel, height};
}

//@re D DesignLibrary sub_195E49874
std::vector<SearchFieldPart> SearchFieldParts(const SearchFieldDrawing& drawing, Size size, std::vector<std::string>* seamsOut) {
    std::vector<std::string> seams;
    std::vector<SearchFieldPart> parts;
    const Rect bounds{0.0, 0.0, size.width, size.height};
    const double radius = CapsuleRadius(size);

    // The background (sub_195E4A258): none in a bar; else the capsule filled .quinary at the read opacity, with
    // _glassEffect(_Glass.regular, in: capsule) behind it, not interactive.
    if (!drawing.inBar) {
        SearchFieldPart glass{SearchFieldPart::Kind::Glass, bounds, radius, std::nullopt, 1.0, Glass::Regular(), {}, 0.0, {}};
        parts.push_back(glass);
        parts.push_back({SearchFieldPart::Kind::Fill, bounds, radius, HierarchicalColor(HierarchicalLevel::Quinary, drawing.appearance),
                         SearchFieldFillOpacity(drawing.appearance, drawing.disabled), std::nullopt, {}, 0.0, {}});
        seams.emplace_back("SearchFieldGlassCheck: the glass check (sub_195E48648) reads two unnamed keys and sub_195DF0FF8(2, 2); "
                           "it is taken as passing");
    }
    seams.emplace_back("SearchFieldBarContext: whether ControlContext.bar is set for a field hosted in an NSToolbar is not read; "
                       "the drawing's inBar decides");

    // The leading accessory, AppKit's search button: its frame by control size after a 3 pt leading padding, no gap after it.
    const Size search = SearchFieldSearchButtonSize(drawing.controlSize);
    const double symbolSize = SearchFieldSymbolPointSize(drawing.controlSize);
    const SymbolWeight weight = drawing.inToolbar ? SymbolWeight::Medium : SymbolWeight::Regular;
    // The symbols' colour: CoreUI's Borderless effect at rest in a key window (SearchFieldAccessoryColor), in a toolbar the presentation state
    // 0, outside one 0 or 1, the same rendition; disabled, pressed and an inactive window take branches not read.
    // A toolbar group's field that is not AppKit's stands for a label of the group's own (seam ToolbarSearchLabel): it draws neither.
    const bool draws = !drawing.disabled && (drawing.inToolbar || !drawing.inToolbarGroup);
    std::optional<Color> accessoryColor;
    if (draws) accessoryColor = SearchFieldAccessoryColor(drawing.appearance);
    SearchFieldPart searchPart{SearchFieldPart::Kind::SearchSymbol,
                               {SearchFieldLeadingPadding, (size.height - search.height) * 0.5, search.width, search.height},
                               0.0, accessoryColor, 1.0, std::nullopt, SearchFieldSearchSymbol, symbolSize, weight};
    if (drawing.disabled) seams.emplace_back("SearchFieldAccessoryDisabled: the accessories' disabled look is not read");
    parts.push_back(searchPart);
    if (accessoryColor) {
        seams.emplace_back("SearchFieldAccessoryInactive: the window is taken as key; an inactive window's presentation state 2 has no "
                           "rendition of the Borderless effect and CoreUI's fallback is not read; the pressed states are not drawn");
    } else {
        seams.emplace_back("SearchFieldAccessoryTint: the symbols' colour disabled is not read");
    }
    seams.emplace_back("SearchFieldContentBaseline: BaselineLayout places the content by its first text baseline, which AppKit's view "
                       "(sub_18B64888C) answers; the accessories and the text are centred instead");

    // The trailing accessory, the cancel button: a square by control size at the trailing edge, only when visible.
    const double cancelSide = drawing.cancelVisible ? SearchFieldCancelButtonSide(drawing.controlSize) : 0.0;
    seams.emplace_back("SearchFieldCancelVisibility: when AppKit shows the cancel button (_sfFlags.cancelVisible) is not read; the "
                       "drawing's cancelVisible decides");

    // The content, the text or the placeholder at the size class's font, after the search button; the Spacer takes the rest.
    // The placeholder, in a Solarium toolbar enabled: secondaryLabelColor, its font re-weighted to medium (0.23) by
    // __NSGetStringAndAttributesFromTextCell (0x18a432640, semantic context 4).
    const bool placeholder = drawing.text.empty();
    const double x = SearchFieldLeadingPadding + search.width;
    const double width = std::max(0.0, std::min(drawing.label.width, size.width - cancelSide - x));
    std::optional<Color> labelColor;
    SymbolWeight labelWeight = SymbolWeight::Regular;
    if (placeholder && draws) {
        labelColor = SearchFieldPlaceholderColor(drawing.appearance, drawing.inToolbar);
        if (drawing.inToolbar) labelWeight = SymbolWeight::Medium;
    }
    if (placeholder || !drawing.edited)
        parts.push_back({placeholder ? SearchFieldPart::Kind::Placeholder : SearchFieldPart::Kind::Text,
                     {x, (size.height - drawing.label.height) * 0.5, width, drawing.label.height}, 0.0, labelColor, 1.0,
                     std::nullopt, placeholder ? drawing.placeholder : drawing.text, SearchFieldFontSize(drawing.sizeClass), labelWeight});
    if (!placeholder) {
        seams.emplace_back("SearchFieldTextColor: the text's colour is not read");
    } else if (!labelColor) {
        seams.emplace_back("SearchFieldPlaceholder: the placeholder's colour outside a toolbar or disabled is not read");
    }
    seams.emplace_back("SearchFieldTextFont: the cell's font is SwiftUI's environment font (FallbackAlignmentProvider.update, "
                       "0x19aac2124, setFont: of the platform font), whose value in a toolbar is not read; the content's "
                       ".system(size:) is used");

    if (drawing.cancelVisible) {
        parts.push_back({SearchFieldPart::Kind::CancelSymbol, {size.width - cancelSide, (size.height - cancelSide) * 0.5, cancelSide, cancelSide},
                         0.0, accessoryColor, 1.0, std::nullopt, SearchFieldCancelSymbol, symbolSize, weight});
    }

    if (seamsOut) seamsOut->insert(seamsOut->end(), seams.begin(), seams.end());
    return parts;
}

//@re D AppKit sub_18B64B89C
Runtime::LeafOptions SearchFieldView::Leaf() const {
    auto drawing = std::make_shared<SearchFieldDrawing>();
    drawing->placeholder = placeholder;
    drawing->text = text;
    drawing->cancelVisible = cancelVisible;
    drawing->edited = edited;
    drawing->inToolbar = inToolbar;
    // ToolbarView.body writes ControlContext [.bar, .glass]: no background of its own in a bar.
    drawing->inBar = inBar || (Runtime::Env<ControlContextKey>() & ControlContextBar) != 0;
    drawing->inToolbarGroup = Runtime::Env<ToolbarGroupKey>() != nullptr;
    drawing->disabled = disabled;
    // In a toolbar AppKit sizes the field itself (NSControlSizeForToolbarControl); elsewhere the environment's control size.
    drawing->controlSize = inToolbar ? SearchFieldToolbarControlSize() : Runtime::Env<ControlSizeKey>();
    drawing->sizeClass = MacSizeClassOf(drawing->controlSize);
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->diffusion = Runtime::Env<GlassDiffusionKey>();
    drawing->seams.emplace_back("SearchFieldControlSize: how NSCoreHostingViewBase carries the cell's control size into DesignLibrary's "
                                "environment is not read; the button's ControlSize to MacSizeClass mapping is taken");
    const std::shared_ptr<const LabelMeasure> measure = Runtime::Env<LabelMeasureKey>();
    const std::string& label = text.empty() ? placeholder : text;
    if (measure && !label.empty()) {
        drawing->label = measure->Measure(label, SearchFieldFontSize(drawing->sizeClass), Runtime::Env<DisplayScaleKey>(), drawing->seams);
    } else if (!measure) {
        drawing->seams.emplace_back("LabelMeasure: no measure in the environment; the label measures zero");
    }
    std::shared_ptr<const SearchFieldDrawing> shared = drawing;
    return {SearchFieldKind, [shared](const Runtime::ProposedSize& proposal) { return SearchFieldSize(*shared, proposal); }, {}, shared, {}};
}

//@own: the field's leaf alone
Runtime::Element SearchFieldView::body() const {
    return Runtime::Leaf(Leaf());
}

//@own: `.searchable(text:prompt:)` in a toolbar as a Runtime view
Runtime::Element SearchField(std::string placeholder, std::string text) {
    return SearchFieldView{std::move(placeholder), std::move(text), false, true, false, false};
}

} // namespace Glassier::Components
