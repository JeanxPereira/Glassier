#pragma once

#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/TableView.h>

#include <functional>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

// The pointer and the keys of a table's rows, which a Table and a List share: NSTableView's selection by the mouse and by the arrows. Which row
// a point is on, and how a row is brought into view, is the owner's.
namespace Glassier::Components {

// What the rows keep between two events, whichever description of their view they come to.
struct RowsState {
    std::optional<std::string> anchor;
    struct Press {
        TableSelection before;
        int row = 0;
        bool command = false, shift = false, deferred = false, moved = false;
        bool waits = false;   // on a row that may be dragged: it selects when it is let go, if the drag did not take it
    };
    std::optional<Press> press;
    // What is typed over the rows, until some time after the last key.
    struct Search {
        std::string typed;
        std::optional<double> due = {};   // none until a frame's clock is known
        int at = 0;                       // the row it is on
        bool missed = false;              // no row begins with it: the keys that follow do nothing
    } search;
};
// The first selectable row from `from` on, past the last the first ones, with a text that begins with what is typed, whatever the case and the
// accents; -1 for none.
int TypeSelectRow(int count, int from, const std::string& typed, const std::function<std::vector<std::string>(int row)>& texts, const std::function<bool(int)>& selectable);

struct RowsRules {
    Runtime::Binding<std::set<std::string>> selection;
    bool allowsMultipleSelection = true;
    std::function<bool(const std::string& id)> selectable = {};   // none: every row
    std::function<void(const std::string& id)> activate = {};     // a double click on a row
    std::function<void()> remove = {};                            // Delete, for the rows selected
    bool rightToLeft = false;                                     // Right closes and Left opens
    std::function<std::vector<std::string>(int row)> texts = {};  // what a row is found by when its first letters are typed; none: typing is not taken
    bool smooth = true;                                           // the keys scroll with a motion: not with ReduceMotionKey
};

// Over the room the rows show in. Control stands for Command.
class RowsInput : public Runtime::InputHandler {
public:
    RowsInput(RowsRules rules, std::shared_ptr<RowsState> state, std::shared_ptr<ScrollModel> scroll, Runtime::State<bool> focused, bool enabled);

    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override;
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override;
    bool OnText(const std::string& utf8) override;
    std::optional<double> Wake(double now) override;
    bool Focusable() const override { return enabled_; }
    bool FocusOnPress() const override { return enabled_; }
    bool AlwaysKeyView() const override { return enabled_; }
    void OnFocus(bool focused) override;
    FocusShape Focus(Size) const override { return {}; }   // the inset table draws no ring of its own (seam TableFocusRing)

protected:
    virtual int Count() const = 0;
    virtual std::string IdOf(int row) const = 0;
    // The row at a height of what scrolls: before the first or past the last where there is none.
    virtual int RowAt(double y) const = 0;
    // Brought into view, at once or as a key scrolls.
    virtual void Reveal(int row, bool smooth) const = 0;
    // A press on a part of the row that does not select it, at a point of what scrolls, as wide as `width`.
    virtual bool Takes(int, Point, double) const { return false; }
    // Whether a row may be dragged to another place.
    virtual bool Drags(int) const { return false; }
    // Of rows that open in levels: how deep each is, and whether it opens and is open.
    struct Level {
        int level = 0;
        bool expandable = false, expanded = false;
    };
    virtual bool Opens() const { return false; }
    virtual Level LevelOf(int) const { return {}; }
    // Those rows opened or closed, `inside` with every row in them.
    virtual void Expand(const std::vector<std::string>& ids, bool open, bool inside) const { (void)ids, (void)open, (void)inside; }

    TableSelectionRules Rules() const;
    // The rows selected, by where they are now.
    TableSelection Selection() const;
    // The rows' ids to the program, where they are others than it has.
    void Select(const TableSelection& next) const;

private:
    bool Sideways(bool right, Runtime::KeyModifiers modifiers) const;
    // Whether what this key scrolls goes with a motion: no other key is held with it.
    bool Smooth(Runtime::KeyModifiers modifiers) const { return rules_.smooth && modifiers == Runtime::KeyModifiers{}; }

    RowsRules rules_;
    std::shared_ptr<RowsState> state_;
    std::shared_ptr<ScrollModel> scroll_;
    Runtime::State<bool> focused_;
    bool enabled_;
};

} // namespace Glassier::Components
