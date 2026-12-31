#include "RowsInput.h"

#include "Text/Fold.h"

#include <Glassier/Platform/Keyboard.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace Glassier::Components {

//@own: the input over the view's state
RowsInput::RowsInput(RowsRules rules, std::shared_ptr<RowsState> state, std::shared_ptr<ScrollModel> scroll, Runtime::State<bool> focused, bool enabled)
    : rules_(std::move(rules)), state_(std::move(state)), scroll_(std::move(scroll)), focused_(std::move(focused)), enabled_(enabled) {}

//@own: the rules of these rows
TableSelectionRules RowsInput::Rules() const {
    TableSelectionRules rules{Count(), rules_.allowsMultipleSelection, true, {}};
    if (rules_.selectable) rules.selectable = [this](int row) { return rules_.selectable(IdOf(row)); };
    return rules;
}

//@own: see the header
TableSelection RowsInput::Selection() const {
    const std::set<std::string> ids = rules_.selection.Get();
    TableSelection now;
    if (ids.empty() && !state_->anchor) return now;
    for (int r = 0, count = Count(); r < count; ++r) {
        const std::string id = IdOf(r);
        if (ids.contains(id)) now.rows.insert(r);
        if (state_->anchor == id) now.anchor = r;
    }
    return now;
}

//@own: see the header
void RowsInput::Select(const TableSelection& next) const {
    std::set<std::string> ids;
    for (const int row : next.rows) ids.insert(IdOf(row));
    state_->anchor = next.anchor && *next.anchor >= 0 && *next.anchor < Count() ? std::optional(IdOf(*next.anchor)) : std::nullopt;
    if (ids != rules_.selection.Get()) rules_.selection.Set(std::move(ids));
}

//@re D AppKit -[NSTableView mouseDown:]
void RowsInput::OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) {
    using Phase = Runtime::PointerPhase;
    RowsState& state = *state_;
    if (!enabled_ || phase == Phase::Cancel) return state.press.reset();
    if (phase != Phase::Down && !state.press) return;
    const int count = Count();
    const Point on{point.x, point.y + scroll_->Position().y};
    const int at = RowAt(on.y);
    if (phase == Phase::Down) {
        state.press.reset();
        if (at < 0) return;
        if (at < count && Takes(at, on, size.width)) return;
        RowsState::Press press{Selection(), at, modifiers.control, modifiers.shift};
        // With Shift, Option, or Command on a row that is not selected the selection changes first.
        press.waits = at < count && Drags(at) && !modifiers.shift && !modifiers.option && !(modifiers.control && !press.before.rows.contains(at));
        if (press.waits) return void(state.press = std::move(press));
        const TableSelection next = TableClick(press.before, at < count ? std::optional(at) : std::nullopt, press.command, press.shift, Rules(), &press.deferred);
        Select(next);
        if (at < count) state.press = std::move(press);
        return;
    }
    RowsState::Press& press = *state.press;
    if (count == 0 || press.row >= count) return state.press.reset();
    if (phase == Phase::Drag) {
        if (Drags(press.row)) return;
        const int row = std::clamp(at, 0, count - 1);
        if (!press.moved && row == press.row) return;
        press.moved = true;
        Select(TableDrag(press.before, press.row, row, press.command, press.shift, Rules()));
        Reveal(row, false);
    } else if (phase == Phase::Up) {
        RowsState::Press ended = std::move(press);
        state.press.reset();
        if (ended.waits) Select(TableClick(ended.before, ended.row, ended.command, ended.shift, Rules(), &ended.deferred));
        if (ended.deferred && !ended.moved) Select({{ended.row}, ended.row});
        else Select(TableAnchored(Selection()));
        if (!ended.moved) Reveal(ended.row, false);
        if (clicks == 2 && !ended.moved && at == ended.row && rules_.activate) rules_.activate(IdOf(at));
    }
}

// Right expands the selected rows, Left collapses them; where none can and one is selected, Left selects its parent. With Command or Shift
// they are the table's own, which has nothing for them.
//@re D AppKit -[NSOutlineView _handleLeftArrowKeyWithChildren:]
bool RowsInput::Sideways(bool right, Runtime::KeyModifiers modifiers) const {
    if (!Opens() || modifiers.control || modifiers.shift) return false;
    const TableSelection now = Selection();
    std::vector<std::string> ids;
    for (const int r : now.rows)
        if (const Level row = LevelOf(r); row.expandable && row.expanded != right) ids.push_back(IdOf(r));
    if (ids.empty() && !right && now.rows.size() == 1) {
        const int from = *now.rows.begin(), level = LevelOf(from).level;
        const TableSelectionRules rules = Rules();
        for (int r = from - 1; r >= 0; --r) {
            if (LevelOf(r).level >= level) continue;
            if (!rules.selectable || rules.selectable(r)) Select({{r}, r}), Reveal(r, Smooth(modifiers));
            break;
        }
    }
    if (!ids.empty()) Expand(ids, right, modifiers.option);
    return true;
}

//@re D AppKit -[NSTableView _nextTypeSelectMatchFromRow:toRow:forString:]
int TypeSelectRow(int count, int from, const std::string& typed, const std::function<std::vector<std::string>(int row)>& texts, const std::function<bool(int)>& selectable) {
    const std::u32string folded = Text::FoldedForSearch(typed);
    for (int i = 0; i < count; ++i) {
        const int row = (from + i) % count;
        if (selectable && !selectable(row)) continue;
        if (std::ranges::any_of(texts(row), [&](const std::string& text) { return Text::BeginsWithFolded(text, folded); })) return row;
    }
    return -1;
}

// The first key looks from the row after the first one selected, those after it from the row the search is on. A space goes on with a search and
// begins none.
//@re D AppKit -[NSTableView _performTypeSelect:]
bool RowsInput::OnText(const std::string& utf8) {
    if (!enabled_ || !rules_.texts || utf8.empty() || static_cast<unsigned char>(utf8[0]) < 0x20 || utf8[0] == 0x7F) return false;
    RowsState::Search& search = state_->search;
    if (search.typed.empty() && utf8 == " ") return false;
    const int count = Count();
    if (count == 0) return false;
    if (search.typed.empty()) {
        const TableSelection now = Selection();
        search = {}, search.at = now.rows.empty() ? 0 : (*now.rows.begin() + 1) % count;
    }
    search.typed += utf8, search.due.reset();
    if (search.missed) return true;
    const int row = TypeSelectRow(count, std::min(search.at, count - 1), search.typed, rules_.texts, Rules().selectable);
    if (row < 0) return search.missed = true;
    search.at = row;
    Select({{row}, row});
    Reveal(row, false);
    return true;
}

// 2.5 times the delay before a key held repeats.
//@re D AppKit -[_NSTypeSelectData scheduleEndOfSearch]
std::optional<double> RowsInput::Wake(double now) {
    RowsState::Search& search = state_->search;
    if (search.typed.empty()) return std::nullopt;
    if (!search.due) search.due = now + 2.5 * Platform::KeyRepeatDelay();
    if (now < *search.due) return search.due;
    search = {};
    return std::nullopt;
}

// A key that moves about, with no other held, scrolls with a motion (-[NSClipView _scrollTo:animateScroll:flashScrollerKnobs:completionHandler:]).
// Return is a table's to edit its focused cell and no way to open a row: it goes on to the window's default button.
//@re D AppKit -[NSTableView keyDown:]
bool RowsInput::OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    using Key = Runtime::Key;
    if (!enabled_ || phase == Runtime::KeyPhase::Up) return false;
    if (std::string& typed = state_->search.typed; !typed.empty()) {
        if (key == Key::Space) return false;   // it comes as text
        if (key == Key::Escape) return state_->search = {}, true;
        if (key == Key::Backspace || key == Key::Delete) {
            while (typed.size() > 1 && (static_cast<unsigned char>(typed.back()) & 0xC0) == 0x80) typed.pop_back();
            typed.pop_back();
            state_->search.due.reset(), state_->search.missed = false;
            return true;
        }
    }
    switch (key) {
    case Key::Up:
    case Key::Down: {
        const TableSelection next = TableArrow(Selection(), key == Key::Up, modifiers.shift, modifiers.control, Rules());
        Select(next);
        if (next.rows.empty()) return true;
        // The end the arrow moved: the one away from the anchor.
        const int low = *next.rows.begin(), high = *next.rows.rbegin();
        Reveal(next.anchor && low < *next.anchor ? low : high, Smooth(modifiers));
        return true;
    }
    case Key::Left:
    case Key::Right: return Sideways((key == Key::Right) != rules_.rightToLeft, modifiers);
    case Key::Home: return scroll_->GoTo(0.0, Smooth(modifiers)), true;
    case Key::End: return scroll_->GoTo(std::numeric_limits<double>::max(), Smooth(modifiers)), true;
    case Key::PageUp:
    case Key::PageDown: return scroll_->Page(key == Key::PageDown, Axis::Vertical, Smooth(modifiers)), true;
    case Key::A: {
        if (!modifiers.control || !rules_.allowsMultipleSelection) return false;
        const int count = Count();
        const TableSelectionRules rules = Rules();
        TableSelection all{{}, count > 0 ? std::optional(count - 1) : std::nullopt};
        for (int r = 0; r < count; ++r)
            if (!rules.selectable || rules.selectable(r)) all.rows.insert(r);
        Select(all);
        return true;
    }
    case Key::Backspace:
    case Key::Delete:
        if (!rules_.remove || rules_.selection.Get().empty()) return false;
        rules_.remove();
        return true;
    default: return false;
    }
}

//@own: the rows draw their selection emphasized while they have the focus
void RowsInput::OnFocus(bool focused) {
    if (!focused) state_->search = {};
    if (*focused_ != focused) focused_ = focused;
}

} // namespace Glassier::Components
