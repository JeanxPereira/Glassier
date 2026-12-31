#pragma once

#include <Glassier/Components/ComboList.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/ScrollIndicator.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Components/TableView.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// NSComboBox of macOS 27.2.1 (26B131): under Solarium NSComboBoxAquaduckVisualProvider hosts AppKit.AppKitComboBox, which is
// DesignLibrary's MacCombobox (the label, a Spacer, the field button over TextField's fill and stroke); the list is NSComboBoxWindow with
// an NSComboTableView of style 6. Notes: AppKit\ComboDate26B131.md.
namespace Glassier::Components {

enum class ComboChevronWeight : std::uint8_t { Bold, Heavy };

// MacCombobox's and MacFieldButton's measures for a size class.
struct ComboBoxMetrics {
    double fontSize = 13.0;
    double height = 24.0;                    // the field's frame, and the label's minimum height
    double labelLeadingMinimum = 3.0;        // the label's flexible leading padding
    double labelLeadingIdeal = 6.0;
    std::optional<double> spacerMinimum;     // Spacer(minLength:), the default where it is nil
    double buttonTrailing = 4.0;             // the field button's trailing padding, then its bottom padding
    double buttonBottom = 1.0;
    double chevronSize = 8.0;                // chevron.down, grade 1
    ComboChevronWeight chevronWeight = ComboChevronWeight::Heavy;
    double buttonVerticalInset = 6.0;
    double buttonHorizontalInset = 7.0;
    double buttonRadius = 4.5;               // the button's continuous rounded rectangle
};
ComboBoxMetrics ComboBoxMetricsFor(MacSizeClass sizeClass);

// A list row's height: an empty string's height in the font, plus 2.
double ComboItemHeight(double emptyStringHeight);

// The rows the list shows: the visible items or the rows there are, the fewer, and at least one.
int ComboListRows(int numberOfVisibleItems, int numberOfRows);
// The list's height: the style's top and bottom insets, the scroll view's own extra height, and a row and its spacing for each row shown.
double ComboListHeight(int rows, double itemHeight, double intercellHeight, double insetTop, double insetBottom, double scrollExtra);
// The list's width before the style's insets: the text's widest bounds and the scroller, at least the scroller and 20. In right-to-left the
// list starts at the button and loses the offset of the widest bounds from the text.
struct ComboListSpan {
    double x = 0.0, width = 0.0;
};
ComboListSpan ComboListWidth(double textX, double maximumTextX, double maximumTextWidth, double scrollerWidth, bool rightToLeft,
                             double buttonX);
// The style's insets put back and the span snapped: x rounded when within 0.125 of a whole number, else floored; the width rounded when
// within 0.125, else ceiled.
ComboListSpan ComboListSnap(ComboListSpan span, double insetLeft, double insetRight);

// The list window's place in screen coordinates (y up). `cell` is the field on screen; `list` the list's span before the snap and its
// height. On the first opening (no `oldFrame`) the list goes below when its bottom, hung 2 under the cell, plus `quarterItem` (a quarter
// of a row converted out of the flipped field; its sign is the conversion's) reaches the visible frame, else on the side with more room;
// on a reopening, below when the old list's centre is under the cell's. Below, its top is 1 over the cell's bottom; above, its bottom 1
// under the cell's top. The visible frame clamps the height only: below at its bottom, above at its top with 1 to spare.
struct ComboListPlace {
    bool below = true;
    double y = 0.0, height = 0.0;
};
ComboListPlace ComboListPlacement(Rect cell, double listHeight, double quarterItem, std::optional<Rect> oldFrame, Rect visible);

// The chosen row's flash before the list goes (_flashSelectedRowAndDismiss): with no selected row the list goes at once; else the row is
// unselected at InDelay (0.067 s), selected again OutDelay (0.034 s) later, and the list goes InDelay after that.
inline constexpr double ComboFlashInDelay = 0.067, ComboFlashOutDelay = 0.034;
class ComboListFlash {
public:
    // A choice at `now`; `hasRow` whether a row is selected.
    void Start(double now, bool hasRow);
    bool Running() const { return started_; }
    // Whether the chosen row draws selected at `now`.
    bool RowSelected(double now) const;
    // Whether the list is gone by `now` (dismissPopUp:).
    bool Dismissed(double now) const;
    // Seconds from `now` to the next step, none when no step is left.
    std::optional<double> NextStep(double now) const;

private:
    bool started_ = false, row_ = false;
    double start_ = 0.0;
};

// What the field editor's command does while the field edits (_controlView:textView:doCommandBySelector:).
enum class ComboCommand : std::uint8_t {
    MoveUp, MoveDown, MoveToBeginningOfParagraph, MoveToEndOfParagraph, MoveForward, MoveBackward, InsertNewline,
    InsertNewlineIgnoringFieldEditor, InsertLineBreak, CancelOperation, Other
};
enum class ComboCommandResult : std::uint8_t { NotTaken, Consumed, SelectRow, Accept, Dismiss, Open };
struct ComboCommandOutcome {
    ComboCommandResult result = ComboCommandResult::NotTaken;
    bool up = false;     // for SelectRow: the direction
    bool jump = false;   // for SelectRow: to the first or last row
};
ComboCommandOutcome ComboHandleCommand(ComboCommand command, bool popUpIsUp);
// A SelectRow outcome on the list's table: one selectable row, no wrap, a jump to the first or last.
TableSelection ComboSelectRow(const TableSelection& current, const ComboCommandOutcome& outcome, const TableSelectionRules& rules);

// completedString: the first item that starts with the typed text and is longer than it, else none.
std::optional<std::string> ComboCompletion(const std::vector<std::string>& items, const std::string& typed);
// Whether a change of the edited text completes (with `completes` set): the previous caret or selection reached the end of the text, and
// the new text is longer than what the previous selection left (a typed character, not a deletion). Lengths are the text's units.
bool ComboShouldComplete(std::size_t previousLocation, std::size_t previousSelectionLength, std::size_t previousLength, std::size_t newLength);

// The field's pieces at a size: the label's leading padding (FlexiblePaddingLayout gives the ideal 6 whenever its content plus 6 fits, and
// the label's frame, maxWidth infinity, takes any room), where the label's room ends (at the Spacer's minimum before the button; the default
// minimum of a nil one, medium to extra large, is not read: seam ComboSpacerDefault, none taken), and the field button's rounded rectangle:
// the chevron's box in its insets, trailing and bottom paddings after it, centred in the field's height (HStack spacing 0).
struct ComboFieldLayout {
    double labelLeading = 0.0;
    double labelEnd = 0.0;   // where the label's room ends, from the field's left
    Rect button;             // in the field
};
ComboFieldLayout ComboFieldLayoutFor(const ComboBoxMetrics& metrics, Size field, Size chevron);

// The open list's state, kept with the field across its bodies.
struct ComboListModel {
    bool open = false;
    int selected = -1;                 // the table's selected row, -1 none
    double scroll = 0.0;               // the clip's offset in points
    bool tracking = false;             // a press began on the list
    ComboListFlash flash;
    ScrollIndicatorFade fade;
    std::optional<Rect> frame;         // the list's last frame, screen y up: the old frame of a reopening
    std::uint64_t moves = 0;
};

// The list's metrics as read (sections 10.10 and 12): numberOfVisibleItems 5, the table's intercell height 2, its style content insets
// (top 5, left 14, bottom 5, right 14: rowContentInset 5 + rowContentPadding 9 at the sides), the selection's inset 5 from the row's sides, the
// row's cell view 1 under the row's top and 2 shorter, the text field 4 in from the cell view, the line fragment padding 2 (4 only for
// alignment 1, the field's is natural).
inline constexpr int ComboVisibleItems = 5;
inline constexpr double ComboIntercellHeight = 2.0, ComboInsetTop = 5.0, ComboInsetSide = 14.0, ComboInsetBottom = 5.0;
inline constexpr double ComboSelectionInset = 5.0, ComboCellViewInset = 1.0, ComboTextFieldInset = 4.0, ComboLineFragmentPadding = 2.0;
// scrollerWidthForControlSize:scrollerStyle: with the overlay style under Solarium: 17 regular, large and extra large, 15 small and mini.
double ComboScrollerWidth(ControlSize size);
// The row of the list scrolled so that `row` shows (scrollRowToVisible:), from the offset `scroll`; `visible` the clip's height less the insets.
double ComboScrollToVisible(double scroll, int row, double pitch, double itemHeight, double visible);

// An editable NSComboBox: the text typed or chosen, the items its list offers; `action` is told the text when it is committed (Return,
// the focus leaving, an item chosen).
struct ComboBoxView {
    std::vector<std::string> items;
    std::string text;
    std::string placeholder;
    std::function<void(std::string)> action;
    bool completes = false;
    Runtime::State<std::uint64_t> revision = std::uint64_t{0};
    Runtime::State<bool> focused = false;
    Runtime::State<bool> buttonPressed = false;
    Runtime::State<std::shared_ptr<TextFieldModel>> model = std::make_shared<TextFieldModel>();
    Runtime::State<std::shared_ptr<ComboListModel>> list = std::make_shared<ComboListModel>();
    Runtime::Element body();
};

Runtime::Element ComboBox(std::vector<std::string> items, std::string text, std::function<void(std::string)> action = {}, std::string placeholder = {});
//@own: the binding's value and its write
inline Runtime::Element ComboBox(std::vector<std::string> items, Runtime::Binding<std::string> text, std::string placeholder = {}) {
    return ComboBox(std::move(items), *text, text.Setter(), std::move(placeholder));
}

inline constexpr const char* ComboBoxKind = "ComboBox";
// The fields' bezels, buttons and placeholders in a list (their text is the hosted fields' line).
void AppendComboBoxes(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

// The open list of a combo box in `list`, in a body of `body` points (the window is its screen: the list is placed and clamped in it), at
// `now` on the host's clock; none when no list is open.
std::optional<ComboListPicture> ComboListPictureOf(const Runtime::DrawList& list, Point origin, Size body, double now);
// While a list is open: the pointer (true: the list took it, a press outside dismisses it and is taken), the keys (up and down select, Return
// accepts, Escape dismisses), the wheel over it, and the flash's end at `now`.
bool ComboListPointer(const Runtime::DrawList& list, Point origin, Size body, Runtime::PointerPhase phase, Point point, double now);
bool ComboListKey(const Runtime::DrawList& list, Runtime::Key key, Runtime::KeyPhase phase, double now);
bool ComboListScroll(const Runtime::DrawList& list, Point origin, Size body, Point point, double lines, double now);
void ComboListStep(const Runtime::DrawList& list, double now);

} // namespace Glassier::Components
