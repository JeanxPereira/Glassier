#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Symbol/Name.h>
#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// The macOS search field under Solarium (26B131), on the Runtime (M3 Stage 8). SwiftUI's `.searchable` in a toolbar is an
// AppKit NSSearchField (SwiftUI.AppKitSearchToolbarItem, 0x19aa37c30, an NSSearchToolbarItem holding SwiftUI.AppKitSearchField);
// under Solarium its cell's visual provider is NSSearchFieldAquaduckVisualProvider (+[NSSearchFieldCell
// _visualProviderClassForStyle:appearance:], AppKit 0x18b182c2c), which hosts DesignLibrary.SearchField -> MacEngineeringSearchField
// (body 0x195e48bc0) for the bezel and lays AppKit's search button, text and cancel button into it:
//
//   HStack(alignment: .firstTextLineCenter, spacing: 0) {
//       search button (13 x 16 .. 29 x 36 by control size, .padding(.leading, 3))
//       content.font(.system(size: FontSize)) in FlexiblePaddingLayout(.vertical, min, ideal)
//       Spacer()
//       cancel button (square 16 .. 36, 0 x 0 when hidden)
//   }
//   .<BaselineLayout(height, baseline)>          capsule and circle only
//   .background { none in a bar; else the shape filled .quinary at an opacity, with _glassEffect(.regular, in: shape) }
//   .contentShape(capsule)
//
// AppKit writes searchFieldAccessoryViewsNeedPadding false, so DesignLibrary's own paddings around the accessories are off.
// Notes: DesignLibrary\GlassSearchField.md.
namespace Glassier::Components {

// BaselineLayout's height for the capsule and the circle (qword_195F9EA10, sub_195E4896C); nil for the rounded rectangle.
//@re D DesignLibrary sub_195E4896C
inline constexpr std::array<double, 8> SearchFieldHeights{16.0, 20.0, 24.0, 28.0, 36.0, 13.0, 16.0, 20.0};

// The baseline's distance from the bottom: (mini ? 1 : 0) + dbl_195F9EA50 (sub_195E48A7C).
//@re D DesignLibrary sub_195E48A7C
inline constexpr std::array<double, 8> SearchFieldBaselineTable{4.0, 6.0, 7.0, 9.0, 13.0, 4.0, 4.0, 6.0};

// The content's font size, .system(size:) (dbl_195F9EA90 in sub_195E49874).
//@re D DesignLibrary sub_195E49874
inline constexpr std::array<double, 8> SearchFieldFontSizes{11.0, 11.0, 13.0, 13.0, 13.0, 10.0, 11.0, 13.0};

// The content's vertical FlexiblePaddingLayout lengths (dbl_195F9E9B8, dbl_195F9E9D0).
//@re D DesignLibrary sub_195E488D8
inline constexpr std::array<double, 8> SearchFieldVerticalMinLengths{2.0, 2.0, 2.0, 2.0, 2.0, 0.5, 1.0, 1.0};
//@re D DesignLibrary sub_195E48924
inline constexpr std::array<double, 8> SearchFieldVerticalIdealLengths{2.0, 4.0, 4.0, 4.0, 4.0, 0.5, 1.0, 2.0};

// AppKit's search button frame without a menu, by ControlSize (sub_18B649FEC): 13 x 16, 15 x 20, 21 x 24, 25 x 28, 29 x 36.
//@re D AppKit sub_18B649FEC
inline constexpr std::array<Size, 5> SearchFieldSearchButtonSizes{Size{13.0, 16.0}, Size{15.0, 20.0}, Size{21.0, 24.0},
                                                                  Size{25.0, 28.0}, Size{29.0, 36.0}};

// AppKit's cancel button, a square of 16, 20, 24, 28, 36 by ControlSize (sub_18B64AF90).
//@re D AppKit sub_18B64AF90
inline constexpr std::array<double, 5> SearchFieldCancelButtonSides{16.0, 20.0, 24.0, 28.0, 36.0};

// The search button's leading padding when the cell overrides no rect method (SwiftUI's AppKitSearchFieldCell), every size
// (sub_18B64A268); the gap after it and the padding after the cancel button are 0 then.
//@re D AppKit sub_18B64A268
inline constexpr double SearchFieldLeadingPadding = 3.0;

// NSSearchToolbarItem's widths: minimum 160 and preferred 240 set when it is made (0x18ab3cbbc); its view's expanded maximum
// 325 (0x18ab3bb28), the same as NSToolbar's search item maximum (0x18a4c3898).
//@re D AppKit -[NSSearchToolbarItem _initWithItemIdentifier:searchField:]
inline constexpr double SearchToolbarItemMinWidth = 160.0;
//@re D AppKit -[NSSearchToolbarItem _initWithItemIdentifier:searchField:]
inline constexpr double SearchToolbarItemPreferredWidth = 240.0;
//@re D AppKit -[NSSearchToolbarItemView _maximumExpandedSize]
inline constexpr double SearchToolbarItemMaxWidth = 325.0;

// The search field of a toolbar group (ToolbarControlGroupSearchFieldStyle.Implementation.body, SwiftUI 0x19a69ff74): the field in
// `_FlexFrameLayout(minWidth: 127, maxWidth: 320)` (`MOV X0, #0x405FC00000000000` and `MOV X4, #0x4074000000000000` at
// 0x19a6a0240, 0x19a6a0254; the other dimensions nil).
inline constexpr double ToolbarGroupSearchFieldMinWidth = 127.0;
inline constexpr double ToolbarGroupSearchFieldMaxWidth = 320.0;

// The symbols: "magnifyingglass" (_NSSearchFieldCellGetSearchImage, 0x18b184a98; "magnifyingglass.and.chevron.down" with a menu)
// and "xmark.circle.fill" (-[NSSearchFieldCell _adjustCancelButtonCellImages::], 0x18a4c1e08).
extern const char* const SearchFieldSearchSymbol;
extern const char* const SearchFieldCancelSymbol;

// NSFontWeight of the symbols: medium (0.23) in a Solarium toolbar, regular (0) elsewhere (0x18b182ef4, 0x18b182f90).
enum class SymbolWeight : std::uint8_t { Regular, Medium };

// BaselineLayout's height and baseline for a size class (the field's shape is the capsule).
double SearchFieldHeight(MacSizeClass sizeClass);
double SearchFieldBaseline(MacSizeClass sizeClass);
double SearchFieldFontSize(MacSizeClass sizeClass);
double SearchFieldVerticalMinLength(MacSizeClass sizeClass);
double SearchFieldVerticalIdealLength(MacSizeClass sizeClass);
Size SearchFieldSearchButtonSize(ControlSize controlSize);
double SearchFieldCancelButtonSide(ControlSize controlSize);

// The symbols' point size: +[NSFont systemFontSizeForControlSize:] of the control size, extraLarge taken as large.
double SearchFieldSymbolPointSize(ControlSize controlSize);

// The control size AppKit gives a search field in a unified Solarium toolbar (NSControlSizeForToolbarControl, 0x18acece30):
// extraLarge. How the hosting view carries it into the DesignLibrary environment is not read (seam SearchFieldControlSize).
ControlSize SearchFieldToolbarControlSize();

// The background's fill opacity outside a bar (sub_195E4A258): light 0.75 (0 disabled), dark 1 (0.5 disabled).
double SearchFieldFillOpacity(Appearance appearance, bool disabled);

// The search and cancel buttons' symbol colour in a toolbar of a key window, at rest. The buttons are borderless NSButtons whose
// cell is the field's own (resetSearchButtonCell 0x18a4c1388, resetCancelButtonCell 0x18a4c1a50); a borderless cell draws its
// image through NSButtonAppearanceBasedVisualProvider (0x18b0bbcb8) with effectiveButtonContentStyleForImage (0x18b0bcc3c):
// contentBacking 1 (0x18b0bc714, no bezel, not a checkbox) asks the button's -[NSView effectiveContentStyle] (0x18a49053c), the
// first contentStyle up the superview chain; no view between the button and the window sets one (AppKit's -[NSView
// setContentStyle:] callers set it on a control's own label, image or segment views, an alert image view and the search field's
// label; SwiftUI's only on SwiftUIAppKitButton.ContentViewHost; no class overrides contentStyle or effectiveContentStyle), so it is
// nil and configuredButtonContentStyle (0x18b0bca3c) answers: NSCellBorderlessContentStyle (0x18b0d526c) for semantic context 4
// (NSToolbarView and NSToolbarItemViewer set 4), state 0 (_interiorContentStateInView:, 0x18a44b2c8), presentation state from
// -[NSButtonCell _interiorContentPresentationStateInView:] (0x18a423ab0) -> -[NSCell _bezelPresentationStateInView:]
// (0x18a423f74): semantic context 3 or 4, not a HUD window (styleMask bit 0x2000), the root's _hasActiveAppearanceIgnoringKeyFocus
// -> 0. The style resolves to CoreUI's Borderless effect (element 113, part 178): a colour fill, blend 0, composition opacity 1;
// Aqua.car #6076 black at 0.5, DarkAqua.car #6048 white at 0.55 (the float 0x3f0ccccd).
// An inactive window gives presentation state 2, which neither catalog holds for this part (CoreUI's fallback is not read:
// seam SearchFieldAccessoryInactive); outside a toolbar the semantic context and the presentation state follow other branches.
Color SearchFieldAccessoryColor(Appearance appearance);

// The placeholder's colour in a Solarium toolbar, enabled and empty. __NSGetStringAndAttributesFromTextCell (0x18a432640) gives
// it placeholderTextColor; the Solarium provider (sub_18B64CDD4) draws it in an NSSimpleLabel whose content style is
// -[NSCell _effectiveContentStyleForTextInView:] (0x18a44ac38). _shouldUseStyledTextInView:withBackgroundStyle: holds: the
// NSTextFieldCell override (0x18b193b24) for an editable cell calls NSCell's (0x18b0cfa6c): no string, a plain placeholder
// (_placeholderAttributedString 0x18a4332a0 is nil for a string), semantic context 4 in the mask 0x1BB, the Photoshop workaround
// off (0x18a427470), background style at most 3; then the cell's textColor, controlTextColor (initTextCell: 0x18a42dba0,
// _getTextColor: 0x18a4c3450), is in NSCell's _allowsStyledTextForColor: list (0x18a50a4e4), so the label takes
// _controlContentStyleInView: (0x18b0cfcb8) at the cell's content state, 4 for an empty enabled field in a toolbar
// (0x18a50a6a0). The label draws (sub_18B651F54) through stylizedStringAttributesForAttributes: (0x18a50a950):
// _equivalentForegroundColorForColor:textStyleName:contentType: (0x18aa326dc) answers secondaryLabelColor at state 4 under
// Solarium: Aqua.car 00 00 00 7f, DarkAqua.car ff ff ff 8c.
Color SearchFieldPlaceholderColor(Appearance appearance, bool inToolbar = true);

// What a search field draws, resolved when its body runs.
struct SearchFieldDrawing {
    std::string placeholder;
    std::string text;
    bool cancelVisible = false;
    bool inToolbar = true;
    bool inBar = false; // ControlContext.bar: no background in a bar
    bool inToolbarGroup = false; // an item of a toolbar group (ToolbarGroupKey): its width is ToolbarControlGroupSearchFieldStyle's
    bool disabled = false;
    bool edited = false; // the text is its editor's to draw
    ControlSize controlSize = ControlSize::ExtraLarge;
    MacSizeClass sizeClass = MacSizeClass::XLarge;
    Appearance appearance = Appearance::Light;
    Size label; // the text's (or the placeholder's) measured size at the content's font
    GlassDiffusion diffusion = GlassDiffusionKey::DefaultValue(); // the environment's glassDiffusion, an input of the glass's recipe
    std::vector<std::string> seams;
};

// One piece of a drawn search field, in the field's coordinates.
struct SearchFieldPart {
    enum class Kind { Glass, Fill, SearchSymbol, Text, Placeholder, CancelSymbol };
    Kind kind;
    Rect frame;
    double cornerRadius = 0.0;
    std::optional<Color> color; // nullopt is a seam
    double opacity = 1.0;
    std::optional<Components::Glass> glass;
    std::string symbol;                              // the symbols' names; the text or the placeholder
    double pointSize = 0.0;                          // the symbols' point size, the text's font size
    SymbolWeight weight = SymbolWeight::Regular;     // the symbols' weight; the placeholder's font weight (medium is 0.23)
};

// A search field: `.searchable(text:prompt:)` in a toolbar when inToolbar.
struct SearchFieldView {
    std::string placeholder;
    std::string text;
    bool cancelVisible = false;
    bool inToolbar = true;
    bool inBar = false;
    bool disabled = false;
    bool edited = false;   // the line is drawn by its editor (TextField.h)
    Runtime::Element body() const;
    // The leaf the body is, for a view that gives it its input (TextField.h).
    Runtime::LeafOptions Leaf() const;
    bool operator==(const SearchFieldView&) const = default;
};

Runtime::Element SearchField(std::string placeholder, std::string text = {});

inline constexpr const char* SearchFieldKind = "SearchField";

Size SearchFieldSize(const SearchFieldDrawing& drawing, const Runtime::ProposedSize& proposal);
std::vector<SearchFieldPart> SearchFieldParts(const SearchFieldDrawing& drawing, Size size, std::vector<std::string>* seams = nullptr);

} // namespace Glassier::Components
