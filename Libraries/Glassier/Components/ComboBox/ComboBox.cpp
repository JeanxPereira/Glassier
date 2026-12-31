#include <Glassier/Components/ComboBox.h>

#include "Components/Control/Baseline.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Symbol/Name.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <utility>

namespace Glassier::Components {

namespace {

//@re D DesignLibrary DesignLibrary.MacCombobox.body_getter
constexpr double kFontSize[8] = {11.0, 11.0, 13.0, 13.0, 13.0, 10.0, 11.0, 13.0};
//@re D DesignLibrary DesignLibrary.MacCombobox.body_getter
constexpr double kHeight[8] = {16.0, 20.0, 24.0, 28.0, 36.0, 13.0, 16.0, 20.0};
//@re D DesignLibrary sub_195DE2F98
constexpr double kButtonTrailing[8] = {3.0, 3.0, 4.0, 4.0, 5.0, 2.0, 3.0, 3.0};
//@re D DesignLibrary sub_195DE2FFC
constexpr double kButtonBottom[8] = {0.0, 1.0, 1.0, 1.0, 0.0, 1.0, 0.0, 1.0};
// The Spacer's minLength, nil for medium, large, extra large and the third compatibility class (flag word 0x101010000).
//@re D DesignLibrary sub_195DE2E5C
constexpr double kSpacerMinimum[8] = {3.0, 3.0, -1.0, -1.0, -1.0, 3.0, 3.0, -1.0};
//@re D DesignLibrary sub_195DE8F84
constexpr double kChevronSize[8] = {7.0, 8.0, 8.0, 10.0, 10.0, 6.0, 7.0, 8.0};
//@re D DesignLibrary sub_195DE8F84
constexpr double kButtonVertical[8] = {2.0, 4.0, 6.0, 6.0, 9.0, 2.0, 3.0, 4.0};
//@re D DesignLibrary sub_195DE8F84
constexpr double kButtonHorizontal[8] = {3.5, 5.0, 7.0, 6.0, 9.0, 2.5, 3.5, 5.0};
//@re D DesignLibrary sub_195DE8F84
constexpr double kButtonRadius[8] = {2.5, 3.5, 4.5, 5.5, 6.5, 2.0, 2.5, 3.5};

} // namespace

//@re D DesignLibrary DesignLibrary.MacCombobox.body_getter
ComboBoxMetrics ComboBoxMetricsFor(MacSizeClass sizeClass) {
    const auto i = static_cast<std::size_t>(sizeClass);
    ComboBoxMetrics m;
    m.fontSize = kFontSize[i];
    m.height = kHeight[i];
    m.labelLeadingMinimum = 3.0;
    m.labelLeadingIdeal = 6.0;
    if (kSpacerMinimum[i] >= 0.0) m.spacerMinimum = kSpacerMinimum[i];
    else m.spacerMinimum.reset();
    m.buttonTrailing = kButtonTrailing[i];
    m.buttonBottom = kButtonBottom[i];
    m.chevronSize = kChevronSize[i];
    m.chevronWeight = (sizeClass == MacSizeClass::Large || sizeClass == MacSizeClass::XLarge) ? ComboChevronWeight::Bold
                                                                                               : ComboChevronWeight::Heavy;
    m.buttonVerticalInset = kButtonVertical[i];
    m.buttonHorizontalInset = kButtonHorizontal[i];
    m.buttonRadius = kButtonRadius[i];
    return m;
}

//@re D AppKit _defaultItemHeightForFont
double ComboItemHeight(double emptyStringHeight) { return emptyStringHeight + 2.0; }

//@re D AppKit -[NSComboBoxCell frameForPopUpWithOldFrame:cellFrame:controlView:]
int ComboListRows(int numberOfVisibleItems, int numberOfRows) {
    return std::max(1, std::min(numberOfVisibleItems, numberOfRows));
}

//@re D AppKit -[NSComboBoxCell frameForPopUpWithOldFrame:cellFrame:controlView:]
double ComboListHeight(int rows, double itemHeight, double intercellHeight, double insetTop, double insetBottom, double scrollExtra) {
    return insetTop + scrollExtra + insetBottom + (intercellHeight + itemHeight) * static_cast<double>(rows);
}

//@re D AppKit -[NSComboBoxCell frameForPopUpWithOldFrame:cellFrame:controlView:]
ComboListSpan ComboListWidth(double textX, double maximumTextX, double maximumTextWidth, double scrollerWidth, bool rightToLeft,
                             double buttonX) {
    const double offset = maximumTextX - textX;
    ComboListSpan span{textX, maximumTextWidth + scrollerWidth + offset};
    if (rightToLeft) {
        span.x = buttonX;
        span.width -= offset;
    }
    span.width = std::max(span.width, scrollerWidth + 20.0);
    return span;
}

//@re D AppKit -[NSComboBoxCell frameForPopUpWithOldFrame:cellFrame:controlView:]
ComboListSpan ComboListSnap(ComboListSpan span, double insetLeft, double insetRight) {
    const double x = span.x - insetLeft;
    const double width = insetLeft + insetRight + span.width;
    ComboListSpan out;
    out.x = std::abs(x - std::round(x)) < 0.125 ? std::round(x) : std::floor(x);
    out.width = std::abs(width - std::round(width)) < 0.125 ? std::round(width) : std::ceil(width);
    return out;
}

//@re D AppKit -[NSComboBoxCell frameForPopUpWithOldFrame:cellFrame:controlView:]
ComboListPlace ComboListPlacement(Rect cell, double listHeight, double quarterItem, std::optional<Rect> oldFrame, Rect visible) {
    const double cellBottom = cell.y, cellTop = cell.y + cell.height;
    const double visibleTop = visible.y + visible.height;
    bool below;
    if (!oldFrame) {
        const double hungBottom = cellBottom + 2.0 - listHeight;
        below = hungBottom + quarterItem >= visible.y || (cellBottom - visible.y) >= (visibleTop - cellTop);
    } else {
        below = oldFrame->y + 0.5 * oldFrame->height < cellBottom + 0.5 * cell.height;
    }
    ComboListPlace place{below, 0.0, listHeight};
    if (below) {
        place.y = cellBottom + 1.0 - listHeight;
        const double under = visible.y - place.y;
        if (under > 0.0) {
            place.height = listHeight - under;
            place.y = visible.y;
        }
    } else {
        place.y = cellTop - 1.0;
        const double over = place.y + listHeight - visibleTop;
        if (over > 0.0) place.height = listHeight - (over + 1.0);
    }
    return place;
}

// Three run-loop timers from the choice: InDelay, InDelay + OutDelay, 2 InDelay + OutDelay.
//@re D AppKit -[NSComboBoxCell _flashSelectedRowAndDismiss]
void ComboListFlash::Start(double now, bool hasRow) { started_ = true, row_ = hasRow, start_ = now; }

//@re D AppKit -[NSComboBoxCell _flashSelectedRowAndDismiss]
bool ComboListFlash::RowSelected(double now) const {
    if (!started_ || !row_) return row_;
    const double t = now - start_;
    return t < ComboFlashInDelay || t >= ComboFlashInDelay + ComboFlashOutDelay;
}

//@re D AppKit -[NSComboBoxCell _flashSelectedRowAndDismiss]
bool ComboListFlash::Dismissed(double now) const {
    return started_ && (!row_ || now - start_ >= 2.0 * ComboFlashInDelay + ComboFlashOutDelay);
}

//@own: the time left to the next of the three steps
std::optional<double> ComboListFlash::NextStep(double now) const {
    if (!started_ || !row_) return std::nullopt;
    const double t = now - start_;
    for (const double step : {ComboFlashInDelay, ComboFlashInDelay + ComboFlashOutDelay, 2.0 * ComboFlashInDelay + ComboFlashOutDelay})
        if (t < step) return step - t;
    return std::nullopt;
}

//@re D AppKit -[NSComboBoxCell _controlView:textView:doCommandBySelector:]
ComboCommandOutcome ComboHandleCommand(ComboCommand command, bool popUpIsUp) {
    using C = ComboCommand;
    using R = ComboCommandResult;
    if (!popUpIsUp) return {command == C::MoveDown ? R::Open : R::NotTaken};
    switch (command) {
    case C::MoveUp: return {R::SelectRow, true, false};
    case C::MoveDown: return {R::SelectRow, false, false};
    case C::MoveToBeginningOfParagraph: return {R::SelectRow, true, true};
    case C::MoveToEndOfParagraph: return {R::SelectRow, false, true};
    case C::MoveForward:
    case C::MoveBackward: return {R::Consumed};
    case C::InsertNewline:
    case C::InsertLineBreak: return {R::Accept};
    case C::CancelOperation: return {R::Dismiss};
    // AppKit compares against the selector named without its colon, which the field editor never sends: the command is not taken.
    case C::InsertNewlineIgnoringFieldEditor:
    case C::Other: break;
    }
    return {R::NotTaken};
}

//@re D AppKit -[NSComboBoxCell _controlView:textView:doCommandBySelector:]
TableSelection ComboSelectRow(const TableSelection& current, const ComboCommandOutcome& outcome, const TableSelectionRules& rules) {
    return TableArrow(current, outcome.up, false, outcome.jump, rules);
}

//@re D AppKit -[NSComboBoxCell completedString:]
std::optional<std::string> ComboCompletion(const std::vector<std::string>& items, const std::string& typed) {
    for (const std::string& item : items)
        if (item.size() > typed.size() && item.starts_with(typed)) return item;
    return std::nullopt;
}

//@re D AppKit -[NSComboBoxCell _completeNoRecursion:]
bool ComboShouldComplete(std::size_t previousLocation, std::size_t previousSelectionLength, std::size_t previousLength, std::size_t newLength) {
    return previousLocation + previousSelectionLength >= previousLength && newLength > previousLength - previousSelectionLength;
}

//@re D AppKit +[NSScroller scrollerWidthForControlSize:scrollerStyle:]
double ComboScrollerWidth(ControlSize size) {
    return size == ControlSize::Small || size == ControlSize::Mini ? 15.0 : 17.0;
}

// The row's rectangle in the table against the visible part: up to its top when it is above, down to its bottom when it is below.
//@re D AppKit -[NSTableView scrollRowToVisible:]
double ComboScrollToVisible(double scroll, int row, double pitch, double itemHeight, double visible) {
    const double top = pitch * row, bottom = top + itemHeight;
    if (top < scroll) return top;
    if (bottom > scroll + visible) return bottom - visible;
    return scroll;
}

//@re D DesignLibrary DesignLibrary.MacCombobox.body_getter
ComboFieldLayout ComboFieldLayoutFor(const ComboBoxMetrics& metrics, Size field, Size chevron) {
    const double width = chevron.width + 2.0 * metrics.buttonHorizontalInset, height = chevron.height + 2.0 * metrics.buttonVerticalInset;
    ComboFieldLayout layout;
    layout.button = {field.width - metrics.buttonTrailing - width, (field.height - height - metrics.buttonBottom) * 0.5, width, height};
    layout.labelLeading = metrics.labelLeadingIdeal;
    layout.labelEnd = std::max(layout.labelLeading, layout.button.x - metrics.spacerMinimum.value_or(0.0));
    return layout;
}

namespace {

struct ComboDrawing {
    ComboBoxMetrics metrics;
    ComboFieldLayout layout;
    ControlSize controlSize = ControlSize::Regular;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    bool enabled = true;
    bool buttonPressed = false;
    bool rightToLeft = false;
    std::string placeholder;   // drawn when the field is empty and not edited
    double lineHeight = 0.0;   // the line's, where the placeholder sits as the text would
    // The list: its items and model, whether the field edits (the list's selection follows the text only then), and how a change of the
    // model or a choice reaches the field.
    std::vector<std::string> items;
    std::shared_ptr<ComboListModel> list;
    bool editing = false;
    std::function<void()> changed;
    std::function<void(const std::string&)> choose;
};

// The list's frame and rows for a field at `field` in a body of `body` points.
struct ListGeometry {
    Rect frame;
    double itemHeight = 0.0, pitch = 0.0, content = 0.0, maxScroll = 0.0;
    int count = 0;
};

// frameForPopUpWithOldFrame:cellFrame:controlView: with the window as the screen (y turned up for the rule and back): T = the label's
// content bounds (its leading padding less the line fragment padding), maximumBoundsForTextCellFrame: the same bounds at the label's whole
// width, the width max(sw + 20, mw + sw), the height the insets and a pitch per row shown; below or above, the style's side insets put
// back and snapped.
//@re D AppKit -[NSComboBoxCell frameForPopUpWithOldFrame:cellFrame:controlView:]
ListGeometry GeometryOf(const ComboDrawing& d, Rect field, Size body) {
    ListGeometry g;
    g.count = static_cast<int>(d.items.size());
    g.itemHeight = ComboItemHeight(d.lineHeight);
    g.pitch = g.itemHeight + ComboIntercellHeight;
    const int rows = ComboListRows(ComboVisibleItems, g.count);
    const double height = ComboListHeight(rows, g.itemHeight, ComboIntercellHeight, ComboInsetTop, ComboInsetBottom, 0.0);
    const double sw = ComboScrollerWidth(d.controlSize);
    const double textX = field.x + (d.rightToLeft ? field.width - d.layout.labelEnd : d.layout.labelLeading) - ComboLineFragmentPadding;
    const double buttonX = field.x + (d.rightToLeft ? field.width - d.layout.button.x - d.layout.button.width : d.layout.button.x);
    const double textWidth = d.layout.labelEnd - d.layout.labelLeading + 2.0 * ComboLineFragmentPadding;
    const ComboListSpan span = ComboListSnap(ComboListWidth(textX, textX, textWidth, sw, d.rightToLeft, buttonX), ComboInsetSide, ComboInsetSide);
    const Rect cellUp{field.x, body.height - field.y - field.height, field.width, field.height};
    const ComboListPlace place = ComboListPlacement(cellUp, height, 0.25 * g.itemHeight, d.list->frame, {0.0, 0.0, body.width, body.height});
    g.frame = {span.x, body.height - place.y - place.height, span.width, place.height};
    g.content = ComboInsetTop + ComboInsetBottom + g.pitch * g.count;
    g.maxScroll = std::max(0.0, g.content - g.frame.height);
    return g;
}

// The open list's field: its drawing and its frame in the body.
struct OpenList {
    ComboDrawing* drawing = nullptr;
    Rect field;
    std::optional<Color> tint;
};

//@own: the combo box whose list is open
std::optional<OpenList> FindOpen(const Runtime::DrawList& list, Point origin) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ComboBoxKind || item.payload == nullptr) continue;
        auto* d = static_cast<ComboDrawing*>(const_cast<void*>(item.payload.get()));
        if (d->list && d->list->open) return OpenList{d, {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height}, item.tint};
    }
    return std::nullopt;
}

// popUp: makes the table first responder and, while the field edits, selects the first item equal to its text and scrolls it to the
// top (scrollItemAtIndexToTop:); with no match, or no editor, no row is selected.
//@re D AppKit -[NSComboBoxCell popUp:]
void PopUp(ComboDrawing& d, const std::string& text) {
    ComboListModel& m = *d.list;
    if (m.open) return;
    m.open = true, m.flash = {}, m.tracking = false, m.selected = -1, m.scroll = 0.0;
    if (d.editing && !text.empty())
        for (std::size_t i = 0; i < d.items.size(); ++i)
            if (d.items[i] == text) {
                m.selected = static_cast<int>(i), m.scroll = (ComboItemHeight(d.lineHeight) + ComboIntercellHeight) * static_cast<double>(i);
                break;
            }
    if (d.changed) d.changed();
}

// dismissPopUp: and orderOutPopUpWindow: : the window ordered out at once.
//@re D AppKit -[NSComboBoxCell dismissPopUp:]
void Dismiss(ComboDrawing& d) {
    d.list->open = false, d.list->tracking = false, d.list->flash = {};
    if (d.changed) d.changed();
}

// tableViewAction: selectItemAtIndex: (the field's text the item's), the action, then the flash and the dismissal.
//@re D AppKit -[NSComboBoxCell tableViewAction:]
void Accept(ComboDrawing& d, double now) {
    ComboListModel& m = *d.list;
    if (m.flash.Running()) return;
    const bool row = m.selected >= 0 && m.selected < static_cast<int>(d.items.size());
    if (row && d.choose) d.choose(d.items[static_cast<std::size_t>(m.selected)]);
    m.flash.Start(now, row);
    if (m.flash.Dismissed(now)) Dismiss(d);
    else if (d.changed) d.changed();
}

//@own: the row under a body point, -1 off the rows
int RowAt(const ListGeometry& g, const ComboListModel& m, Point p) {
    if (p.x < g.frame.x || p.x >= g.frame.x + g.frame.width || p.y < g.frame.y || p.y >= g.frame.y + g.frame.height) return -1;
    const double y = p.y - g.frame.y - ComboInsetTop + m.scroll;
    if (y < 0.0) return -1;
    const int row = static_cast<int>(y / g.pitch);
    if (row >= g.count || y - row * g.pitch >= g.itemHeight) return -1;
    return row;
}

//@own: the chevron's weight row
Symbol::GlyphScalars ChevronScalars(ComboChevronWeight weight) {
    return weight == ComboChevronWeight::Bold ? Symbol::MediumBoldScalars : Symbol::MediumHeavyScalars;
}

// The input of one description of a field, over its node's model.
class Input final : public LineInput {
public:
    //@own: a field's input
    Input(const ComboBoxView& view, TextFieldLook look, std::shared_ptr<const Clipboard> clipboard, std::shared_ptr<ComboDrawing> drawing)
        : LineInput(std::move(look), std::move(clipboard), drawing->enabled, view.revision, view.focused), view_(view), drawing_(std::move(drawing)) {}

    // The ring is the system's around ResolvedControlBorderShape (contentShape(.focusEffect)).
    //@re D DesignLibrary DesignLibrary.MacCombobox.body_getter
    FocusShape Focus(Size size) const override {
        const Rect frame{0.0, 0.0, size.width, size.height};
        return {frame, BorderShapeCornerRadius(GlassButtonBorderShape(drawing_->controlSize), drawing_->controlSize, frame)};
    }

    // shouldEdit: is false over the button: a press there tracks the button cell and leaves the field as it was.
    //@re D AppKit -[NSComboBoxCell trackMouse:inRect:ofView:untilMouseUp:]
    bool PressEdits(Point point, Size) const override { return point.x < drawing_->layout.labelEnd; }

    // trackMouse: a press in the text rect goes to the field; elsewhere the button cell is highlighted while it is held, and its action
    // (sendActionOn: the press) pops the list up.
    //@re D AppKit -[NSComboBoxCell trackMouse:inRect:ofView:untilMouseUp:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        using Phase = Runtime::PointerPhase;
        if (!enabled_) return;
        if ((phase == Phase::Up || phase == Phase::Cancel) && *view_.buttonPressed) view_.buttonPressed = false;
        if (phase == Phase::Down && point.x >= drawing_->layout.labelEnd) {
            view_.buttonPressed = true;
            PopUp(*drawing_, look_.model->editor.Text());
            return;
        }
        LineInput::OnPointer(phase, point, size, clicks, modifiers);
    }

    //@own: Return commits; the rest edits the line
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        if (phase == Runtime::KeyPhase::Up || !enabled_) return false;
        // With the list down, moveDown: pops it up (the list's own keys reach it before the field while it is up).
        if (key == Runtime::Key::Down && !drawing_->list->open && !modifiers.shift &&
            ComboHandleCommand(ComboCommand::MoveDown, false).result == ComboCommandResult::Open) {
            PopUp(*drawing_, look_.model->editor.Text());
            return true;
        }
        return key == Runtime::Key::Return ? Commit() : LineInput::OnKey(key, phase, modifiers);
    }

    // The field editor takes the text when the field becomes first responder; the focus leaving ends the editing and sends the action.
    //@own: the focus entering selects the text as NSTextField's selectText:, its leaving commits
    void OnFocus(bool focused) override {
        if (focused) Editor().SelectAll();
        else Editor().Compose({}, 0), Commit();
        LineInput::OnFocus(focused);
    }

private:
    // A change of the text completes it when `completes` is set and the change typed at the end: the item's rest added and selected.
    //@re D AppKit -[NSComboBoxCell _completeNoRecursion:]
    bool Changed() override {
        Runtime::TextEditor& editor = look_.model->editor;
        const std::string now = editor.Text();
        if (view_.completes &&
            ComboShouldComplete(before_.location, before_.length, before_.text, now.size()))
            if (const std::optional<std::string> item = ComboCompletion(view_.items, now)) {
                editor.Insert(item->substr(now.size()));
                editor.PlaceCaret(now.size(), false);
                editor.PlaceCaret(item->size(), true);
                // _complete: syncs the table's row with the completed item while the list is up.
                ComboListModel& m = *drawing_->list;
                if (m.open)
                    for (std::size_t i = 0; i < view_.items.size(); ++i)
                        if (view_.items[i] == *item) m.selected = static_cast<int>(i);
            }
        return Moved();
    }
    // _updateLengthAndSelectedRange: keeps the selection and the length before each change.
    //@re D AppKit -[NSComboBoxCell _updateLengthAndSelectedRange:]
    void Changing() override {
        const Runtime::TextEditor& editor = look_.model->editor;
        before_ = {editor.SelectionStart(), editor.SelectionEnd() - editor.SelectionStart(), editor.Text().size()};
    }
    // The flash's next step and the knob's fade while the list is up.
    //@re D AppKit -[NSComboBoxCell _flashSelectedRowAndDismiss]
    std::optional<double> Wake(double now) override {
        const ComboListModel& m = *drawing_->list;
        if (!m.open) return std::nullopt;
        if (const std::optional<double> step = m.flash.NextStep(now)) return now + *step;
        if (m.flash.Running()) return now;
        if (m.fade.Animating(now)) return now + 1.0 / 60.0;
        return std::nullopt;
    }

    //@own: the field's action with its text
    bool Commit() {
        look_.model->given = look_.model->editor.Text();
        if (view_.action) view_.action(look_.model->given);
        return Moved();
    }

    struct Before {
        std::size_t location = 0, length = 0, text = 0;
    };
    ComboBoxView view_;
    std::shared_ptr<ComboDrawing> drawing_;
    Before before_;
};

//@re D AppKit -[NSComboBoxCell accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    DescribeTextInput(item, node);
    const auto& d = *static_cast<const ComboDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::ComboBox, node.placeholder = d.placeholder, node.expanded = d.list->open;
    node.expand = [input = item.input, open = d.list->open](bool opens) {
        if (opens && !open) input->OnKey(Runtime::Key::Down, Runtime::KeyPhase::Down, {});
    };
}

} // namespace

// MacCombobox at the environment's size class: the field's height, the label at its font in controlTextColor, the field button.
//@re D DesignLibrary DesignLibrary.MacCombobox.body_getter
Runtime::Element ComboBoxView::body() {
    TextFieldModel& kept = **model;
    if (!*focused && kept.given != text) kept.given = text, kept.editor.SetText(text);
    const std::string& line = kept.editor.Text();
    auto drawing = std::make_shared<ComboDrawing>();
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->metrics = ComboBoxMetricsFor(MacSizeClassOf(drawing->controlSize));
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    drawing->enabled = Runtime::Env<IsEnabledKey>();
    drawing->buttonPressed = *buttonPressed;
    drawing->rightToLeft = Runtime::Env<Runtime::LayoutDirectionKey>() == Runtime::LayoutDirection::RightToLeft;
    if (line.empty() && !*focused) drawing->placeholder = placeholder;
    drawing->items = items;
    drawing->list = *list;
    drawing->editing = *focused;
    drawing->changed = [revision = revision, kept = *model]() mutable { revision = ++kept->moves; };
    drawing->choose = [kept = *model, action = action, revision = revision](const std::string& item) mutable {
        kept->editor.SetText(item);
        kept->editor.PlaceCaret(item.size(), false);
        kept->given = item;
        if (action) action(item);
        revision = ++kept->moves;
    };
    TextFieldLook look;
    look.model = *model, look.rightToLeft = drawing->rightToLeft;
    look.pointSize = drawing->metrics.fontSize;
    look.focused = *focused;
    look.appearance = drawing->appearance;
    look.color = TextFieldTextColor(drawing->appearance, drawing->enabled);
    look.appearsActive = drawing->appearsActive;
    Size chevron;
    const double scale = Runtime::Env<DisplayScaleKey>();
    if (const auto measure = Runtime::Env<LabelMeasureKey>()) {
        std::vector<std::string> seams;
        look.lineHeight = measure->Measure("x", look.pointSize, scale, seams).height;
        drawing->lineHeight = look.lineHeight;
        MeasureLine(look, *measure, line, scale);
        chevron = measure->MeasureSymbolAt("chevron.down"_symbol, drawing->metrics.chevronSize, scale, ChevronScalars(drawing->metrics.chevronWeight))
                      .value_or(Size{});
    } else {
        look.offsets.assign(line.size() + 1, 0.0);
    }
    auto input = std::make_shared<Input>(*this, look, Runtime::Env<ClipboardKey>(), drawing);
    auto placed = input;
    Runtime::LeafOptions leaf;
    leaf.kind = ComboBoxKind;
    leaf.explicitAlignment = MiddleLine(Runtime::Env<LabelMeasureKey>().get(), look.pointSize, look.lineHeight);
    leaf.describe = Describe;
    const double height = drawing->metrics.height;
    leaf.sizing = [placed, drawing, chevron, height](const Runtime::ProposedSize& proposed) {
        const ComboFieldLayout probe = ComboFieldLayoutFor(drawing->metrics, {0.0, height}, chevron);
        const Size size{proposed.width.value_or(drawing->metrics.labelLeadingIdeal - probe.button.x), height};
        drawing->layout = ComboFieldLayoutFor(drawing->metrics, size, chevron);
        TextFieldLook& l = const_cast<TextFieldLook&>(placed->Look());
        l.leading = drawing->layout.labelLeading, l.trailing = size.width - drawing->layout.labelEnd;
        return size;
    };
    leaf.input = std::move(input);
    leaf.payload = std::move(drawing);
    return Runtime::Leaf(std::move(leaf));
}

//@own: ComboBoxView as a Runtime element
Runtime::Element ComboBox(std::vector<std::string> items, std::string text, std::function<void(std::string)> action, std::string placeholder) {
    ComboBoxView view;
    view.items = std::move(items), view.text = std::move(text), view.action = std::move(action), view.placeholder = std::move(placeholder);
    return view;
}

// The field's fill and stroke in its border shape, the button's PushButtonFill (prominence 0, not on) in its continuous rounded rectangle
// with chevron.down over it (.primary, .tertiary when disabled), the placeholder at the label's place.
//@re D DesignLibrary sub_195DE3060
void AppendComboBoxes(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ComboBoxKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const ComboDrawing*>(item.payload.get());
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        AppendTextFieldBezel(frame, BorderShapeCornerRadius(GlassButtonBorderShape(d.controlSize), d.controlSize, frame), d.appearance, d.enabled, parts);
        const Rect button{frame.x + d.layout.button.x, frame.y + d.layout.button.y, d.layout.button.width, d.layout.button.height};
        const InteractionState state = !d.enabled ? InteractionState::Disabled : d.buttonPressed ? InteractionState::Pressed : InteractionState::Idle;
        const std::size_t first = parts.size();
        AppendControlFill(parts, button, d.metrics.buttonRadius, PushButtonFillKind(TintProminence::None, d.appearsActive), state, false, d.appearance);
        for (std::size_t i = first; i < parts.size(); ++i) parts[i].continuous = true;
        ControlOverlay chevron;
        chevron.frame = button, chevron.symbol = "chevron.down"_symbol, chevron.pointSize = d.metrics.chevronSize;
        chevron.weight = ChevronScalars(d.metrics.chevronWeight);
        chevron.color = HierarchicalColor(d.enabled ? HierarchicalLevel::Primary : HierarchicalLevel::Tertiary, d.appearance);
        parts.push_back(std::move(chevron));
        if (!d.placeholder.empty()) {
            ControlOverlay text;
            text.frame = {frame.x + d.layout.labelLeading, frame.y + (frame.height - d.lineHeight) * 0.5, d.layout.labelEnd - d.layout.labelLeading,
                          d.lineHeight};
            text.text = d.placeholder, text.pointSize = d.metrics.fontSize, text.color = TextFieldPlaceholderColor(d.appearance);
            parts.push_back(std::move(text));
        }
    }
}

// The list as drawn: the window's frame, its rows from the top inset at the pitch less the offset, each text in its cell view (14 in, 1 down,
// 2 shorter) and text field (4 in), at the line fragment padding; the selected row's blur view the row less 5 at each side; the knob.
//@re D AppKit -[NSComboBoxCell frameForPopUpWithOldFrame:cellFrame:controlView:]
std::optional<ComboListPicture> ComboListPictureOf(const Runtime::DrawList& list, Point origin, Size body, double now) {
    const std::optional<OpenList> open = FindOpen(list, origin);
    if (!open) return std::nullopt;
    const ComboDrawing& d = *open->drawing;
    ComboListModel& m = *d.list;
    const ListGeometry g = GeometryOf(d, open->field, body);
    m.scroll = std::clamp(m.scroll, 0.0, g.maxScroll);
    ComboListPicture p;
    p.tint = open->tint;
    p.frame = g.frame, p.content = g.frame, p.rightToLeft = d.rightToLeft, p.pointSize = d.metrics.fontSize, p.appearance = d.appearance;
    const bool selectedShown = m.flash.Running() ? m.flash.RowSelected(now) : true;
    const double column = g.frame.width - 2.0 * ComboInsetSide;
    for (int r = 0; r < g.count; ++r) {
        const double y = g.frame.y + ComboInsetTop + g.pitch * r - m.scroll;
        if (y + g.itemHeight < g.frame.y || y > g.frame.y + g.frame.height) continue;
        const bool selected = r == m.selected && selectedShown;
        const double cellY = y + ComboCellViewInset, cellH = g.itemHeight - 2.0 * ComboCellViewInset;
        ComboListRow row;
        row.text = {g.frame.x + ComboInsetSide + ComboTextFieldInset + ComboLineFragmentPadding, cellY + (cellH - d.lineHeight) * 0.5,
                    column - 2.0 * ComboTextFieldInset - 2.0 * ComboLineFragmentPadding, d.lineHeight};
        row.title = d.items[static_cast<std::size_t>(r)], row.selected = selected;
        p.rows.push_back(std::move(row));
        if (selected) p.selection = Rect{g.frame.x + ComboSelectionInset, y, g.frame.width - 2.0 * ComboSelectionInset, g.itemHeight};
    }
    ScrollIndicatorInput scroller;
    scroller.viewport = g.frame.height, scroller.content = g.content, scroller.offset = m.scroll;
    const ScrollIndicatorKnob knob = ScrollIndicatorOf(scroller);
    if (knob.visible && g.count > ComboVisibleItems) {
        p.knob = Rect{g.frame.x + g.frame.width - knob.rightInset - knob.width, g.frame.y + knob.y, knob.width, knob.length};
        p.knobAlpha = m.fade.Alpha(now);
    }
    m.frame = Rect{g.frame.x, body.height - g.frame.y - g.frame.height, g.frame.width, g.frame.height};
    return p;
}

// NSComboTableView's hover (_setHoveredRow: selects the row under the pointer, -1 off the rows), its press gesture (the row tracked while held,
// committed through tableViewAction: when it ends on one) and the dismissal interaction (a press outside the list ends it and is taken).
//@re D AppKit -[NSComboTableView _setHoveredRow:]
bool ComboListPointer(const Runtime::DrawList& list, Point origin, Size body, Runtime::PointerPhase phase, Point point, double now) {
    using Phase = Runtime::PointerPhase;
    const std::optional<OpenList> open = FindOpen(list, origin);
    if (!open) return false;
    ComboDrawing& d = *open->drawing;
    ComboListModel& m = *d.list;
    if (m.flash.Running()) return true;
    const ListGeometry g = GeometryOf(d, open->field, body);
    const bool inside = point.x >= g.frame.x && point.x < g.frame.x + g.frame.width && point.y >= g.frame.y && point.y < g.frame.y + g.frame.height;
    const int row = RowAt(g, m, point);
    switch (phase) {
    case Phase::Down:
        if (!inside) {
            Dismiss(d);
            return true;
        }
        m.tracking = true;
        if (row >= 0) m.selected = row;
        break;
    case Phase::Move:
    case Phase::Drag:
        if (m.tracking || inside) m.selected = row;
        else if (m.selected >= 0 && !m.tracking) m.selected = -1;
        break;
    case Phase::Up:
        if (!m.tracking) return inside;
        m.tracking = false;
        if (row >= 0) {
            m.selected = row;
            Accept(d, now);
            return true;
        }
        break;
    case Phase::Leave:
    case Phase::Cancel:
        m.tracking = false;
        m.selected = -1;
        break;
    }
    if (d.changed) d.changed();
    return inside || m.tracking;
}

// _controlView:textView:doCommandBySelector: with the list up: up and down move the selection (and scroll it to visible), Return accepts,
// Escape dismisses; the forward and backward moves are taken.
//@re D AppKit -[NSComboBoxCell _controlView:textView:doCommandBySelector:]
bool ComboListKey(const Runtime::DrawList& list, Runtime::Key key, Runtime::KeyPhase phase, double now) {
    const std::optional<OpenList> open = FindOpen(list, {});
    if (!open) return false;
    if (phase == Runtime::KeyPhase::Up) return key == Runtime::Key::Up || key == Runtime::Key::Down || key == Runtime::Key::Return || key == Runtime::Key::Escape;
    ComboDrawing& d = *open->drawing;
    ComboListModel& m = *d.list;
    ComboCommand command = ComboCommand::Other;
    if (key == Runtime::Key::Up) command = ComboCommand::MoveUp;
    else if (key == Runtime::Key::Down) command = ComboCommand::MoveDown;
    else if (key == Runtime::Key::Return) command = ComboCommand::InsertNewline;
    else if (key == Runtime::Key::Escape) command = ComboCommand::CancelOperation;
    const ComboCommandOutcome outcome = ComboHandleCommand(command, true);
    switch (outcome.result) {
    case ComboCommandResult::SelectRow: {
        if (m.flash.Running() || d.items.empty()) return true;
        TableSelection current;
        if (m.selected >= 0) current.rows = {m.selected}, current.anchor = m.selected;
        TableSelectionRules rules;
        rules.rowCount = static_cast<int>(d.items.size()), rules.allowsMultipleSelection = false, rules.allowsEmptySelection = true;
        const TableSelection next = ComboSelectRow(current, outcome, rules);
        if (!next.rows.empty()) {
            m.selected = *next.rows.begin();
            const double itemHeight = ComboItemHeight(d.lineHeight), pitch = itemHeight + ComboIntercellHeight;
            const int rows = ComboListRows(ComboVisibleItems, static_cast<int>(d.items.size()));
            const double visible = ComboListHeight(rows, itemHeight, ComboIntercellHeight, 0.0, 0.0, 0.0);
            m.scroll = ComboScrollToVisible(m.scroll, m.selected, pitch, itemHeight, visible);
        }
        if (d.changed) d.changed();
        return true;
    }
    case ComboCommandResult::Accept: Accept(d, now); return true;
    case ComboCommandResult::Dismiss: Dismiss(d); return true;
    case ComboCommandResult::Consumed: return true;
    default: return false;
    }
}

// NSScrollView's default wheel over the list (NSComboTableView defines no scrollWheel:), the overlay knob shown while it scrolls.
//@re D AppKit -[NSScrollView scrollWheel:]
bool ComboListScroll(const Runtime::DrawList& list, Point origin, Size body, Point point, double lines, double now) {
    const std::optional<OpenList> open = FindOpen(list, origin);
    if (!open) return false;
    ComboDrawing& d = *open->drawing;
    ComboListModel& m = *d.list;
    const ListGeometry g = GeometryOf(d, open->field, body);
    const bool inside = point.x >= g.frame.x && point.x < g.frame.x + g.frame.width && point.y >= g.frame.y && point.y < g.frame.y + g.frame.height;
    if (!inside) return true;
    m.scroll = std::clamp(m.scroll - lines * g.pitch, 0.0, g.maxScroll);
    m.fade.Scrolled(now);
    if (d.changed) d.changed();
    return true;
}

// The flash's last timer: dismissPopUp:.
//@re D AppKit -[NSComboBoxCell _flashSelectedRowAndDismiss]
void ComboListStep(const Runtime::DrawList& list, double now) {
    const std::optional<OpenList> open = FindOpen(list, {});
    if (open && open->drawing->list->flash.Running() && open->drawing->list->flash.Dismissed(now)) Dismiss(*open->drawing);
}

} // namespace Glassier::Components
