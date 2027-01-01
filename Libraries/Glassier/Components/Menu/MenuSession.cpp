#include <Glassier/Components/MenuSession.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace Glassier::Components {

namespace {

//@re D AppKit -[NSPopupMenuWindow presentAsSubmenuRelativeToView:animated:fromParentBoundsInWindow:withDelay:]
constexpr double kSubmenuDelay = 0.2;
//@re D AppKit -[NSMenuTrackingSession _resetClassicTrackingTimer]
constexpr double kClassicSeconds = 0.5;
//@re D AppKit -[NSMenuTrackingSession _trackMovedDraggedEventHandler:]
constexpr double kClassicDistance = 10.0;
//@re D AppKit -[NSCocoaMenuImpl performDefaultAction:completion:]
constexpr double kFlashOut = 0.034, kFlashIn = 0.067;
//@re D AppKit -[NSMenuScrollView _autoScrollWithDirection:forEvent:]
constexpr double kScrollInterval = 0.06, kScrollFaster = 0.75, kScrollFastest = 8.0;
//@re D AppKit -[NSMenuScrollView wantsMouseMovedEvent:]
constexpr double kScrollEdge = 20.0;

//@own: the distance along the axes, as the tracking adds it
double Along(Point a, Point b) { return std::fabs(a.x - b.x) + std::fabs(a.y - b.y); }

} // namespace

//@own: the first menu open
MenuSession::MenuSession(MenuRequest request, const LabelMeasure& measure, double scale, const Rect& available, double now)
    : measure_(measure), scale_(scale), available_(available), closed_(request.closed), opening_(request.pressed), hovered_(request.hovered) {
    if (opening_) classicAt_ = now + kClassicSeconds;
    Add(std::move(request));
}

//@own: the item that has the highlight told that it goes
MenuSession::~MenuSession() {
    ended_ = true;
    TellHighlight();
}

// A choice that flashes keeps the highlight it was made with.
//@own: the last highlighted item told, and the one before it
void MenuSession::TellHighlight() {
    if (flash_ && !ended_) return;
    std::pair<std::uint64_t, std::size_t> now{};
    std::function<void(bool)> light;
    for (std::size_t i = ended_ ? 0 : levels_.size(); i-- > 0;) {
        const std::optional<std::size_t> item = levels_[i]->menu.Highlighted();
        if (!item) continue;
        now = {levels_[i]->id, *item}, light = levels_[i]->menu.Request().items[*item].highlight;
        break;
    }
    if (now == lit_) return;
    lit_ = now;
    if (const std::function<void(bool)> before = std::exchange(unlight_, light)) before(false);
    if (light) light(true);
}

//@own: a menu over the last one
void MenuSession::Add(MenuRequest request) {
    levels_.push_back(std::make_unique<Level>(Level{++ids_, 0, Menu(std::move(request), measure_, scale_)}));
    levels_.back()->menu.Open(available_);
    levels_.back()->menu.Hold(held_);
}

// Not while a choice flashes: what was chosen is what is done.
//@own: the modifiers told to every menu open
void MenuSession::Hold(Runtime::KeyModifiers held) {
    if (ended_ || flash_) return;
    held_ = held;
    for (std::size_t i = 0; i < levels_.size(); ++i) {
        if (!levels_[i]->menu.Hold(held)) continue;
        ++levels_[i]->version;
        // An open submenu goes with the item it was of.
        const std::optional<std::size_t> lit = levels_[i]->menu.Highlighted();
        if (i + 1 < levels_.size() && (!lit || !levels_[i]->menu.Request().items[*lit].HasSubmenu())) CloseFrom(i + 1);
    }
}

//@own: the front menu under a point
std::optional<std::size_t> MenuSession::LevelAt(Point p) const {
    for (std::size_t i = levels_.size(); i-- > 0;) {
        const Rect& f = levels_[i]->menu.Frame();
        if (p.x >= f.x && p.y >= f.y && p.x < f.x + f.width && p.y < f.y + f.height) return i;
    }
    return std::nullopt;
}

//@own: a level's item under a point
std::optional<std::size_t> MenuSession::ItemAt(std::size_t level, Point p) const {
    const Rect& f = levels_[level]->menu.Frame();
    return levels_[level]->menu.ItemAt({p.x - f.x, p.y - f.y});
}

//@own: a level and those over it gone
void MenuSession::CloseFrom(std::size_t level) {
    if (level < levels_.size()) levels_.resize(level);
    if (submenu_ && submenu_->level + 1 > level) submenu_.reset();
    if (aim_ && aim_->level + 1 >= level) aim_.reset();
    if (scroll_ && scroll_->level >= level) scroll_.reset();
}

//@own: a level's highlight changed: the submenu of the item it left goes, the new item's is asked for
void MenuSession::HighlightAt(std::size_t level, std::optional<std::size_t> item, double now, bool delayed) {
    Level& at = *levels_[level];
    if (!at.menu.Highlight(item)) return;
    ++at.version;
    CloseFrom(level + 1);
    submenu_.reset();
    const std::optional<std::size_t> now_ = at.menu.Highlighted();
    if (delayed && now_ && at.menu.Request().items[*now_].HasSubmenu()) submenu_ = Pending{level, now + kSubmenuDelay};
}

//@re D AppKit -[NSCocoaMenuImpl _openSubmenuFromView:highlightingFirstItem:withDelay:]
void MenuSession::OpenSubmenu(std::size_t level, bool first) {
    submenu_.reset();
    const Menu& parent = levels_[level]->menu;
    const std::optional<std::size_t> item = parent.Highlighted();
    if (!item || !parent.Request().items[*item].HasSubmenu()) return;
    if (level + 1 == levels_.size()) {
        MenuRequest request;
        request.items = parent.Request().items[*item].opens ? parent.Request().items[*item].opens() : parent.Request().items[*item].submenu;
        request.controlSize = parent.Request().controlSize, request.selection = parent.Request().selection, request.tint = parent.Request().tint, request.rightToLeft = parent.Request().rightToLeft;
        request.beside = parent.RowFrame(*item);
        request.pressed = false;
        Add(std::move(request));
    }
    Level& child = *levels_[level + 1];
    if (first && !child.menu.Highlighted()) child.menu.Step(true), ++child.version;
}

// The pointer may cross other items on its way to the submenu: while it goes toward the submenu's near edge, within 15 degrees of its
// two ends seen from where it set out, and does not rest (0.4 s within 3 points) or take too long (0.5 s in all, 1 s on an item).
//@re D AppKit -[NSMenuTrackingSession _trackMovedDraggedEventHandler:]
bool MenuSession::Aiming(std::size_t level, Point p, double now) {
    const std::optional<std::size_t> highlighted = levels_[level]->menu.Highlighted();
    if (level + 1 >= levels_.size() || !highlighted) {
        aim_.reset();
        return false;
    }
    const std::optional<std::size_t> item = ItemAt(level, p);
    if (!aim_ || aim_->level != level) {
        aim_ = Aim{level, p, p, *highlighted, highlighted, now, std::nullopt};
        return item == highlighted;
    }
    Aim& aim = *aim_;
    const auto give = [&] {
        aim_.reset();
        return false;
    };
    const Rect row = levels_[level]->menu.RowFrame(aim.entryItem);
    const bool inside = p.x >= row.x && p.y >= row.y && p.x < row.x + row.width && p.y < row.y + row.height;
    if (inside && aim.left) return give();
    if (!inside) aim.left = true;
    const Rect& to = levels_[level + 1]->menu.Frame();
    const bool rightward = to.x >= p.x;
    const double edge = rightward ? to.x : to.x + to.width;
    const double run = rightward ? p.x - aim.entry.x : aim.entry.x - p.x, whole = rightward ? edge - aim.entry.x : aim.entry.x - edge;
    if (run <= 0.0) return give();
    constexpr double degrees = 180.0 / std::numbers::pi;
    const double angle = std::atan2(p.y - aim.entry.y, run) * degrees;
    if (angle < std::atan2(to.y - aim.entry.y, whole) * degrees - 15.0 || angle > std::atan2(to.y + to.height - aim.entry.y, whole) * degrees + 15.0) return give();
    if (!aim.timeout) aim.timeout = now + 0.5;
    if (now >= aim.since + 1.0) return give();
    if (item == aim.lastItem) {
        if (Along(aim.last, p) > 3.0) aim.last = p;
        else if (now >= aim.since + 0.4) return give();
    } else {
        aim.last = p, aim.lastItem = item, aim.since = now;
    }
    return true;
}

//@own: the pointer's place taken: the item under it, unless it is on its way to a submenu
void MenuSession::Track(Point p, double now) {
    const std::optional<std::size_t> level = LevelAt(p);
    if (!level) {
        // Off every menu the last one has no highlight; the items whose submenus are open keep theirs.
        aim_.reset();
        HighlightAt(levels_.size() - 1, std::nullopt, now, false);
        return;
    }
    if (Aiming(*level, p, now)) return;
    HighlightAt(*level, ItemAt(*level, p), now, true);
}

//@own: the scrolling an edge asks for
void MenuSession::AutoScroll(Point p, double now) {
    const std::size_t level = LevelAt(p).value_or(levels_.size() - 1);
    const Menu& menu = levels_[level]->menu;
    const Rect& f = menu.Frame();
    const bool across = p.x >= f.x && p.x <= f.x + f.width;
    const bool down = across && menu.HiddenBelow() && p.y >= f.y + f.height - kScrollEdge, up = across && menu.HiddenAbove() && p.y <= f.y + kScrollEdge;
    if (!down && !up) {
        scroll_.reset();
        return;
    }
    const bool beyond = down ? p.y >= f.y + f.height : p.y <= f.y;
    if (scroll_ && scroll_->level == level && scroll_->down == down) scroll_->beyond = beyond;
    else scroll_ = Scroll{level, down, beyond, now, now + kScrollFaster};
}

// An item with a submenu opens it; any other goes out, comes back, and the menu ends with its action.
//@re D AppKit -[NSCocoaMenuImpl performDefaultAction:completion:]
void MenuSession::Choose(std::size_t level, std::size_t item, double now) {
    Level& at = *levels_[level];
    if (!at.menu.Selectable(item)) return;
    at.menu.Highlight(item);
    ++at.version;
    if (at.menu.Request().items[item].HasSubmenu()) {
        OpenSubmenu(level, false);
        return;
    }
    CloseFrom(level + 1);
    at.menu.Highlight(std::nullopt);
    scroll_.reset(), aim_.reset(), submenu_.reset();
    flash_ = Flash{level, item, now + kFlashOut, now + kFlashOut + kFlashIn};
}

//@own: a pointer event
void MenuSession::OnPointer(Runtime::PointerPhase phase, Point p, double now) {
    using Phase = Runtime::PointerPhase;
    const Telling telling{*this};
    if (ended_ || flash_) return;
    Tick(now);
    if (ended_ || flash_) return;
    if (!pressedAt_) pressedAt_ = p;
    pointer_ = p;
    if (opening_ && Along(p, *pressedAt_) > kClassicDistance) classic_ = true, classicAt_.reset();
    const std::optional<std::size_t> level = LevelAt(p);
    if (hovered_) {
        const Rect& r = *hovered_;
        if (level || (p.x >= r.x && p.y >= r.y && p.x < r.x + r.width && p.y < r.y + r.height)) leavesAt_.reset();
        else if (!leavesAt_) leavesAt_ = now + MenuLeaveSeconds;
    }
    switch (phase) {
    case Phase::Move:
    case Phase::Drag:
        Track(p, now);
        AutoScroll(p, now);
        return;
    case Phase::Down:
        if (!level) {
            ended_ = true;
            return;
        }
        opening_ = false;
        aim_.reset();
        HighlightAt(*level, ItemAt(*level, p), now, true);
        return;
    case Phase::Up: {
        const bool opening = std::exchange(opening_, false), held = std::exchange(classic_, false);
        classicAt_.reset();
        if (opening && !held) return;
        if (!level) {
            ended_ = held;
            return;
        }
        if (const std::optional<std::size_t> item = ItemAt(*level, p)) Choose(*level, *item, now);
        return;
    }
    case Phase::Cancel: ended_ = true; return;
    default: return;
    }
}

//@re D AppKit -[NSMenuScrollView _handleScrollEvent:]
void MenuSession::OnWheel(Point p, double lines, double now) {
    const Telling telling{*this};
    if (ended_ || flash_ || lines == 0.0) return;
    const std::optional<std::size_t> level = LevelAt(p);
    if (!level) return;
    Menu& menu = levels_[*level]->menu;
    if (!menu.Scroll(-std::copysign(std::ceil(std::fabs(lines)), lines) * menu.LineHeight())) return;
    ++levels_[*level]->version;
    CloseFrom(*level + 1);
    menu.Highlight(ItemAt(*level, p));
    (void)now;
}

// The keys go to the last menu that has a highlight: right opens its submenu with the first item taken, left closes the menu, Return and
// Space choose, Escape and Tab end.
//@re D AppKit -[NSMenuTrackingSession _arrowRightKeyEventHandler]
void MenuSession::OnKey(Runtime::Key key, Runtime::KeyPhase phase, double now) {
    using Runtime::Key;
    const Telling telling{*this};
    if (ended_ || flash_ || phase == Runtime::KeyPhase::Up) return;
    std::size_t level = levels_.size() - 1;
    while (level > 0 && !levels_[level]->menu.Highlighted()) --level;
    Level& at = *levels_[level];
    aim_.reset();
    if (at.menu.Request().rightToLeft && (key == Key::Left || key == Key::Right)) key = key == Key::Left ? Key::Right : Key::Left;
    switch (key) {
    case Key::Down:
    case Key::Up:
    case Key::Home:
    case Key::End:
        if (key == Key::Home || key == Key::End) at.menu.Highlight(std::nullopt);
        at.menu.Step(key == Key::Down || key == Key::Home);
        ++at.version;
        CloseFrom(level + 1);
        return;
    case Key::Right:
    case Key::Left:
        if (at.menu.StepAcross(key == Key::Right)) {
            ++at.version;
            return;
        }
        if (key == Key::Right) {
            OpenSubmenu(level, true);
            return;
        }
        if (level > 0) CloseFrom(level);
        return;
    case Key::Return:
    case Key::Space:
        if (const std::optional<std::size_t> item = at.menu.Highlighted()) {
            if (at.menu.Request().items[*item].HasSubmenu()) OpenSubmenu(level, true);
            else Choose(level, *item, now);
        } else {
            ended_ = true;
        }
        return;
    case Key::Escape:
    case Key::Tab: ended_ = true; return;
    default: return;
    }
}

//@own: the times that have come
void MenuSession::Tick(double now) {
    if (ended_) return;
    const Telling telling{*this};
    if (flash_) {
        Level& at = *levels_[flash_->level];
        if (flash_->out && now >= flash_->back) {
            flash_->out = false;
            at.menu.Highlight(flash_->item);
            ++at.version;
        }
        if (now >= flash_->end) {
            action_ = at.menu.Request().items[flash_->item].action;
            ended_ = true;
        }
        return;
    }
    if (leavesAt_ && now >= *leavesAt_) {
        ended_ = true;
        return;
    }
    if (classicAt_ && now >= *classicAt_) classic_ = true, classicAt_.reset();
    if (aim_ && aim_->timeout && now >= *aim_->timeout) {
        aim_.reset();
        if (const std::optional<std::size_t> level = LevelAt(pointer_)) HighlightAt(*level, ItemAt(*level, pointer_), now, true);
    }
    if (submenu_ && now >= submenu_->at) OpenSubmenu(submenu_->level, false);
    while (scroll_ && now >= scroll_->at) {
        Scroll& scroll = *scroll_;
        Level& at = *levels_[scroll.level];
        if (!scroll.beyond) scroll.multiplier = 1.0, scroll.faster = scroll.at + kScrollFaster;
        else if (scroll.at >= scroll.faster && scroll.multiplier <= kScrollFastest) scroll.multiplier *= 2.0, scroll.faster = scroll.at + kScrollFaster;
        if (!at.menu.Scroll((scroll.down ? 1.0 : -1.0) * at.menu.LineHeight() * scroll.multiplier)) {
            scroll_.reset();
            break;
        }
        ++at.version;
        at.menu.Highlight(ItemAt(scroll.level, pointer_));
        scroll.at += kScrollInterval;
    }
}

//@own: the first of the times to come
std::optional<double> MenuSession::Next() const {
    std::optional<double> next;
    const auto take = [&](double at) { next = next ? std::min(*next, at) : at; };
    if (ended_) return next;
    if (flash_) return flash_->out ? flash_->back : flash_->end;
    if (classicAt_) take(*classicAt_);
    if (leavesAt_) take(*leavesAt_);
    if (aim_ && aim_->timeout) take(*aim_->timeout);
    if (submenu_) take(submenu_->at);
    if (scroll_) take(scroll_->at);
    return next;
}

// The deepest menu with a highlight has the keys, its item with it.
//@own: see the comment
std::vector<Runtime::AccessibilityNode> MenuSession::Accessibility(std::uint64_t space, double now, const std::function<void(const std::function<void(MenuSession&)>&)>& with) const {
    using Runtime::AccessibilityRole;
    std::vector<Runtime::AccessibilityNode> out;
    std::size_t deepest = levels_.size() - 1;
    while (deepest > 0 && !levels_[deepest]->menu.Highlighted()) --deepest;
    if (flash_) deepest = flash_->level;
    for (std::size_t i = 0; i < levels_.size(); ++i) {
        const Menu& menu = levels_[i]->menu;
        const std::uint64_t id = levels_[i]->id;
        // A chosen item keeps the keys while it goes out and comes back.
        const std::optional<std::size_t> highlighted = flash_ && flash_->level == i ? std::optional(flash_->item) : menu.Highlighted();
        // The level as it is when the action runs: another may have closed it.
        const auto act = [with, id](std::function<void(MenuSession&, std::size_t level)> run) {
            return [with, id, run = std::move(run)] {
                with([&](MenuSession& session) {
                    const auto at = std::ranges::find(session.levels_, id, [](const std::unique_ptr<Level>& level) { return level->id; });
                    if (at != session.levels_.end() && !session.ended_ && !session.flash_) run(session, static_cast<std::size_t>(at - session.levels_.begin()));
                });
            };
        };
        Runtime::AccessibilityNode& node = out.emplace_back();
        node.id = {space, id, 0}, node.role = AccessibilityRole::Menu, node.frame = menu.Frame();
        node.focusable = true, node.focused = i == deepest && !highlighted;
        if (i > 0)
            if (const std::optional<std::size_t> from = levels_[i - 1]->menu.Highlighted()) node.label = levels_[i - 1]->menu.Request().items[*from].title;
        node.cancel = act([](MenuSession& session, std::size_t level) {
            if (level > 0) session.CloseFrom(level);
            else session.ended_ = true;
        });
        for (std::size_t k = 0; k < menu.Request().items.size(); ++k) {
            const MenuItem& item = menu.Request().items[k];
            if (!menu.Shows(k)) continue;
            Runtime::AccessibilityNode& row = node.children.emplace_back();
            row.id = {space, id, static_cast<std::uint32_t>(k + 1)}, row.frame = menu.RowFrame(k), row.label = item.title;
            row.offscreen = row.frame.y + row.frame.height <= node.frame.y || row.frame.y >= node.frame.y + node.frame.height;
            row.role = item.separator ? AccessibilityRole::Separator : item.header ? AccessibilityRole::StaticText : AccessibilityRole::MenuItem;
            if (item.separator || item.header) continue;
            row.enabled = menu.Selectable(k), row.focusable = row.enabled, row.focused = i == deepest && highlighted == k;
            if (item.Marked()) row.checked = item.checked ? 1 : 2;
            if (item.HasSubmenu()) row.expanded = i + 1 < levels_.size() && highlighted == k;
            row.press = act([k, now](MenuSession& session, std::size_t level) { session.Choose(level, k, now); });
            row.focus = act([k, now](MenuSession& session, std::size_t level) { session.HighlightAt(level, k, now, false); });
            if (item.HasSubmenu())
                row.expand = [open = row.press, close = act([](MenuSession& session, std::size_t level) { session.CloseFrom(level + 1); })](bool expanded) { expanded ? open() : close(); };
        }
    }
    return out;
}

} // namespace Glassier::Components
