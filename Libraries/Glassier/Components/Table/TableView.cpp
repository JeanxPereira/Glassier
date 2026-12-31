#include <Glassier/Components/TableView.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Components {

namespace {

// defaultMetrics' four rows: rowHeight, groupRowHeight, intergroupSpacing, headerHeight, intercell width and height,
// rowContentPadding, topPadding, bottomPadding, rowContentInset, cornerRadius, indentationPerLevel, the disclosure's leading
// spacing, width and trailing spacing.
//@re D AppKit -[NSTableView _updateProperties]
constexpr std::array<std::array<double, 15>, 4> DefaultMetrics{{
    {17.0, 25.0, 0.0, 25.0, 3.0, 2.0, 0.0, 0.0, 0.0, 0.0, 0.0, 16.0, 2.0, 12.0, 4.0},
    {24.0, 28.0, 0.0, 28.0, 17.0, 0.0, 6.0, 5.0, 10.0, 10.0, 5.0, 13.0, 2.0, 13.0, 0.0},
    {22.0, 22.0, 0.0, 22.0, 6.0, 0.0, 9.0, 5.0, 5.0, 5.0, 4.0, 13.0, 2.0, 13.0, 0.0},
    {24.0, 28.0, 20.0, 28.0, 17.0, 0.0, 6.0, 5.0, 10.0, 10.0, 5.0, 13.0, 2.0, 13.0, 0.0},
}};

//@own: a row the rules allow
bool Selectable(const TableSelectionRules& rules, int row) {
    return row >= 0 && row < rules.rowCount && (!rules.selectable || rules.selectable(row));
}

//@own: the next selectable row from `row` going up or down, none past an end
std::optional<int> NextSelectable(const TableSelectionRules& rules, int row, bool up) {
    for (int r = up ? row - 1 : row + 1; r >= 0 && r < rules.rowCount; r += up ? -1 : 1)
        if (Selectable(rules, r)) return r;
    return std::nullopt;
}

//@own: the first selectable row from an end
std::optional<int> EndSelectable(const TableSelectionRules& rules, bool first) {
    return NextSelectable(rules, first ? -1 : rules.rowCount, !first);
}

// _removeSelectedIndexesFromIndexSet:goingDown:fromRow:: past `from` (never itself), the rows already selected or not selectable up to the
// first one that is neither (or the table's end) leave `rows`.
//@re D AppKit -[NSTableView _removeSelectedIndexesFromIndexSet:goingDown:fromRow:]
void RemoveSelectedRun(std::set<int>& rows, const std::set<int>& selected, bool down, int from, const TableSelectionRules& rules) {
    for (int i = down ? from + 1 : from - 1; i >= 0 && i < rules.rowCount; i += down ? 1 : -1) {
        if (!selected.contains(i) && Selectable(rules, i)) break;
        rows.erase(i);
    }
}

//@own: the selectable rows between two rows, both included
void AddRange(std::set<int>& rows, int a, int b, const TableSelectionRules& rules) {
    for (int r = std::min(a, b); r <= std::max(a, b); ++r)
        if (Selectable(rules, r)) rows.insert(r);
}

} // namespace

//@re D AppKit NSTableViewBaseEffectiveStyleForStyle
int TableEffectiveStyle(TableStyle style, TableStyleContext context, bool narrow) {
    if (style == TableStyle::Automatic)
        style = context.inSidebar ? TableStyle::SourceList : context.borderedScrollView ? TableStyle::FullWidth : TableStyle::Inset;
    switch (style) {
    case TableStyle::Plain: return 1;
    case TableStyle::FullWidth: return 2;
    case TableStyle::SourceList: return 5;
    default: return narrow ? 4 : 3;
    }
}

// Style 1 takes row 0, 6 row 2, the others row 3 with star metrics else row 1. Only 3, 4 and 6 take the paddings and the content inset;
// 3 and 6 the background inset and the radius, which Solarium makes 8. Full width (2) keeps no inset and no radius.
//@re D AppKit -[NSTableView _updateProperties]
TableMetrics TableMetricsFor(int effectiveStyle, bool starMetrics, bool solarium) {
    const std::size_t index = effectiveStyle == 1 ? 0 : effectiveStyle == 6 ? 2 : starMetrics ? 3 : 1;
    const std::array<double, 15>& m = DefaultMetrics[index];
    TableMetrics t;
    t.rowHeight = m[0], t.groupRowHeight = m[1], t.intergroupSpacing = m[2], t.headerHeight = m[3];
    t.intercellSpacing = {m[4], m[5]};
    t.rowContentPadding = m[6];
    t.indentationPerLevel = m[11];
    t.disclosureLeadingSpacing = m[12], t.disclosureWidth = m[13], t.disclosureTrailingSpacing = m[14];
    if (effectiveStyle == 3 || effectiveStyle == 4 || effectiveStyle == 6) {
        t.topPadding = m[7], t.bottomPadding = m[8];
        t.rowContentInset = m[9];
    }
    if (effectiveStyle == 3 || effectiveStyle == 6) {
        t.rowBackgroundInset = m[9];
        t.cornerRadius = solarium ? 8.0 : m[10];
    }
    return t;
}

//@re D AppKit -[NSOutlineView _outlineCellIndentation]
double OutlineCellIndentation(const TableMetrics& metrics) {
    if (metrics.indentationPerLevel == 0.0) return 0.0;
    return metrics.disclosureLeadingSpacing + metrics.disclosureWidth + metrics.disclosureTrailingSpacing;
}

//@re D AppKit -[NSOutlineView _indentationForRow:withLevel:isSourceListGroupRow:]
double OutlineContentIndentation(const TableMetrics& metrics, int level) {
    if (metrics.indentationPerLevel == 0.0) return 0.0;
    return OutlineCellIndentation(metrics) + std::max(level, 0) * metrics.indentationPerLevel;
}

// The level's shift applies only while its whole indentation fits the outline column (indent <= width, FCMP then B.HI).
//@re D AppKit -[NSOutlineView _frameOfOutlineCellAtRow:]
Rect OutlineDisclosureFrame(const TableMetrics& metrics, double columnX, double columnWidth, Rect row, int level) {
    const double indent = OutlineContentIndentation(metrics, level);
    const double indentation = indent <= columnWidth ? indent - OutlineContentIndentation(metrics, 0) : 0.0;
    const double h = metrics.intercellSpacing.height;
    return {columnX + metrics.disclosureLeadingSpacing + indentation, row.y + std::floor(h / 2.0), std::min(metrics.disclosureWidth, columnWidth),
            row.height - h};
}

//@re D AppKit -[NSTableView mouseDown:]
TableSelection TableClick(const TableSelection& current, std::optional<int> row, bool command, bool shift, const TableSelectionRules& rules,
                          bool* deferred) {
    if (deferred != nullptr) *deferred = false;
    if (!row || *row >= rules.rowCount) {
        if (!rules.allowsEmptySelection) return current;
        return {{}, current.anchor};
    }
    if (!Selectable(rules, *row)) return current;
    const int r = *row;
    if (rules.allowsMultipleSelection && command) {
        TableSelection next = current;
        if (next.rows.contains(r)) next.rows.erase(r);
        else next.rows.insert(r);
        next.anchor = r;
        return next;
    }
    if (rules.allowsMultipleSelection && shift) {
        const int a = current.anchor && current.rows.contains(*current.anchor) ? *current.anchor
                      : current.rows.empty()                                  ? 0
                                                                              : *current.rows.rbegin();
        TableSelection next{current.rows, a};
        AddRange(next.rows, a, r, rules);
        if (current.rows.contains(r)) RemoveSelectedRun(next.rows, current.rows, r >= a, r, rules);
        RemoveSelectedRun(next.rows, current.rows, r < a, a, rules);
        return next;
    }
    if (rules.allowsMultipleSelection && current.rows.size() > 1 && current.rows.contains(r)) {
        if (deferred != nullptr) *deferred = true;
        return current;
    }
    return {{r}, r};
}

//@re D AppKit -[NSTableView _selectRowsGoingUp:extendSelection:jumpToFirstOrLast:]
TableSelection TableArrow(const TableSelection& current, bool up, bool shift, bool command, const TableSelectionRules& rules) {
    const bool extend = shift && rules.allowsMultipleSelection;
    int at = current.rows.size() == 1 ? *current.rows.begin()
             : current.rows.empty()  ? (up ? rules.rowCount : -1)
             : up                    ? *current.rows.rbegin()
                                     : *current.rows.begin();
    if (!extend) {
        const std::optional<int> next = command ? EndSelectable(rules, up) : NextSelectable(rules, at, up);
        if (next) return {{*next}, *next};
        if (current.rows.size() > 1) return {{at}, at};
        return current;
    }
    const int anchor = current.anchor.value_or(at);
    TableSelection next = current;
    if (command) {
        if (const std::optional<int> end = EndSelectable(rules, up)) AddRange(next.rows, anchor, *end, rules);
        next.anchor = anchor;
        return next;
    }
    if (current.rows.empty()) {
        const std::optional<int> first = NextSelectable(rules, at, up);
        if (first) next.rows.insert(*first), next.anchor = *first;
        return next;
    }
    const int low = *current.rows.begin(), high = *current.rows.rbegin();
    if (up && high > anchor) next.rows.erase(high);
    else if (!up && low < anchor) next.rows.erase(low);
    else if (const std::optional<int> grow = NextSelectable(rules, up ? low : high, up)) next.rows.insert(*grow);
    next.anchor = anchor;
    return next;
}

// While the pointer is dragged the selection is made again from what it was at the press.
//@re D AppKit -[NSTableView mouseDown:]
TableSelection TableDrag(const TableSelection& before, int pressed, int row, bool command, bool shift, const TableSelectionRules& rules) {
    if (!rules.allowsMultipleSelection) return TableClick(before, pressed, command, shift, rules);
    if (shift && !command) return TableClick(before, row, false, true, rules);
    TableSelection next;
    AddRange(next.rows, pressed, row, rules);
    next.anchor = pressed;
    if (!command) return next;
    TableSelection changed{before.rows, pressed};
    for (const int r : next.rows)
        if (!changed.rows.erase(r)) changed.rows.insert(r);
    return changed;
}

//@re D AppKit -[NSTableView mouseDown:]
TableSelection TableAnchored(TableSelection selection) {
    if (!selection.anchor || selection.rows.empty() || selection.rows.contains(*selection.anchor)) return selection;
    const auto below = selection.rows.upper_bound(*selection.anchor);
    selection.anchor = below != selection.rows.end() ? *below : *selection.rows.rbegin();
    return selection;
}

} // namespace Glassier::Components
