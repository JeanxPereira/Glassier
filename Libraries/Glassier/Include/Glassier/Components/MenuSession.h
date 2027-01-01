#pragma once

#include <Glassier/Components/Menu.h>
#include <Glassier/Runtime/Accessibility.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

// An open menu and its submenus as AppKit's NSMenuTrackingSession tracks them on 26B131 (Notes: AppKit\MenuTracking.md): the pointer, the
// keys, the wheel and the times, with no window. Points and frames are in one space, the request's.
//
// Seams: MenuScrollWindow (the window grows with the scroll at once), MenuLevelsByPointer (a submenu closes at once when the pointer
// takes another item; how long AppKit keeps it is not read).
namespace Glassier::Components {

class MenuSession {
public:
    MenuSession(MenuRequest request, const LabelMeasure& measure, double scale, const Rect& available, double now);
    ~MenuSession();
    MenuSession(const MenuSession&) = delete;
    MenuSession& operator=(const MenuSession&) = delete;

    struct Level {
        std::uint64_t id = 0;        // another menu has another
        std::uint64_t version = 0;   // what it shows has changed when this has
        Menu menu;
    };
    const std::vector<std::unique_ptr<Level>>& Levels() const { return levels_; }

    void OnPointer(Runtime::PointerPhase phase, Point point, double now);
    void OnWheel(Point point, double lines, double now);
    void OnKey(Runtime::Key key, Runtime::KeyPhase phase, double now);
    // The modifiers held now, which choose among alternates (Menu::Hold).
    void Hold(Runtime::KeyModifiers held);
    // What is due by now; when the next of it is.
    void Tick(double now);
    std::optional<double> Next() const;

    // The session is over, with the chosen item's action or none.
    bool Ended() const { return ended_; }
    const std::function<void()>& Action() const { return action_; }
    const std::function<void()>& Closed() const { return closed_; }

    // The open menus and their items for a screen reader. `with` runs what an element is asked for on the session, and what follows from it.
    std::vector<Runtime::AccessibilityNode> Accessibility(std::uint64_t space, double now, const std::function<void(const std::function<void(MenuSession&)>&)>& with) const;

private:
    std::optional<std::size_t> LevelAt(Point point) const;
    std::optional<std::size_t> ItemAt(std::size_t level, Point point) const;
    void Track(Point point, double now);
    bool Aiming(std::size_t level, Point point, double now);
    void HighlightAt(std::size_t level, std::optional<std::size_t> item, double now, bool delayed);
    void OpenSubmenu(std::size_t level, bool first);
    void CloseFrom(std::size_t level);
    void Choose(std::size_t level, std::size_t item, double now);
    void AutoScroll(Point point, double now);
    void Add(MenuRequest request);
    void TellHighlight();
    // Tells the items of the highlight once the event is over.
    struct Telling {
        MenuSession& session;
        ~Telling() { session.TellHighlight(); }
    };

    const LabelMeasure& measure_;
    double scale_;
    Rect available_;
    std::vector<std::unique_ptr<Level>> levels_;
    std::uint64_t ids_ = 0;
    Runtime::KeyModifiers held_{};
    bool ended_ = false;
    std::function<void()> action_, closed_;

    // The press that opened the menu: held for half a second or moved by more than 10 points, its release chooses.
    bool opening_ = false, classic_ = false;
    std::optional<double> classicAt_;
    std::optional<Point> pressedAt_;
    Point pointer_{};
    // MenuRequest::hovered, and when a pointer that left closes the menu.
    std::optional<Rect> hovered_;
    std::optional<double> leavesAt_;

    struct Pending {
        std::size_t level;
        double at;
    };
    std::optional<Pending> submenu_;

    // The pointer on its way to an open submenu over other items.
    struct Aim {
        std::size_t level;
        Point entry, last;
        std::size_t entryItem;
        std::optional<std::size_t> lastItem;
        double since;
        std::optional<double> timeout;
        bool left = false;
    };
    std::optional<Aim> aim_;

    struct Scroll {
        std::size_t level;
        bool down;
        bool beyond;       // past the window's edge: it speeds up
        double at, faster;
        double multiplier = 1.0;
    };
    std::optional<Scroll> scroll_;

    // A chosen item goes out for 34 ms and comes back for 67 before the menu ends.
    struct Flash {
        std::size_t level, item;
        double back, end;
        bool out = true;
    };
    std::optional<Flash> flash_;

    // The item that was told it has the highlight: its menu's id and its place there.
    std::pair<std::uint64_t, std::size_t> lit_{};
    std::function<void(bool)> unlight_;
};

} // namespace Glassier::Components
