#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>

// What a view asks of its program's windows, from the environment: `Env<OpenWindowKey>()("about")` in a body gives an action a button may
// keep. Without a program behind the view (GlassierApp/Application.h) they do nothing.
namespace Glassier::Components {

// openWindow(id:) of SwiftUI's OpenWindowAction: the scene's window opened, or brought to the front when it is one that opens once.
struct OpenWindowAction {
    std::shared_ptr<const std::function<void(const std::string& id)>> run = {};
    //@own: nothing without a program
    void operator()(const std::string& id) const {
        if (run) (*run)(id);
    }
    bool operator==(const OpenWindowAction&) const = default;
};
struct OpenWindowKey {
    using Value = OpenWindowAction;
    static Value DefaultValue() { return {}; }
};

// SwiftUI's OpenURLAction, which Link, HelpLink and the links of a text run: the address given to the program's own handler, and to the system where there
// is none or it answers false. A program sets one with `.Environment<OpenURLKey>(OpenURLAction::Handling(...))`.
struct OpenURLAction {
    std::shared_ptr<const std::function<bool(const std::string& address)>> handler = {};
    void operator()(const std::string& address) const;
    //@own: an action of the program's own
    static OpenURLAction Handling(std::function<bool(const std::string& address)> handler) { return {std::make_shared<const std::function<bool(const std::string&)>>(std::move(handler))}; }
    bool operator==(const OpenURLAction&) const = default;
};
struct OpenURLKey {
    using Value = OpenURLAction;
    static Value DefaultValue() { return {}; }
};

// SwiftUI's DismissAction: the presentation the view is in closed, else its window.
struct DismissAction {
    std::shared_ptr<const std::function<void()>> run = {};
    //@own: nothing without a program
    void operator()() const {
        if (run) (*run)();
    }
    bool operator==(const DismissAction&) const = default;
};
struct DismissKey {
    using Value = DismissAction;
    static Value DefaultValue() { return {}; }
};

// accessibilityReduceMotion: the person asked the system for less movement.
struct ReduceMotionKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
};

} // namespace Glassier::Components
