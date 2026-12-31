#pragma once

// The window's elements for the screen readers of the desktop, by AT-SPI: objects on the accessibility bus over the tree the window's callbacks give.
// Nothing is made and that bus is not joined until the desktop says a reader is there. Everything is on the window's thread, and nothing waits for a bus.
//
// Open seams: AtspiApplications (each window is a program of its own to the reader), AtspiExtents (where a character is on the screen, and the lines as
// they are broken there, are not told: a line is a paragraph), AtspiPlace (Wayland tells no window where it is: every place is the window's own),
// AtspiClipboard (copy, cut and paste asked for by a reader), AtspiGrid (a table is a list of rows), AtspiKeys (the keys are not told to the reader).
#include <Glassier/Runtime/Accessibility.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <poll.h>

namespace Glassier::Platform {

class AccessibilityBridge {
public:
    struct Window {
        std::function<std::vector<Runtime::AccessibilityNode>()> tree;
        std::function<void(const std::function<void()>&)> perform;   // runs an action as the window's own events run
        std::function<void()> acted;                                 // something was done to them: a frame is wanted
        std::function<Size()> size;
        std::function<bool()> active;
        std::string program;
    };
    explicit AccessibilityBridge(Window window);
    ~AccessibilityBridge();
    AccessibilityBridge(const AccessibilityBridge&) = delete;
    AccessibilityBridge& operator=(const AccessibilityBridge&) = delete;

    void SetTitle(const std::string& utf8);
    // The views may be others than they were: told after each frame.
    void Changed();
    // The connections to wait for, and the time of what is due next.
    void Prepare(std::vector<pollfd>& files) const;
    std::optional<double> NextTime() const;
    // One of them has something.
    void Come();
    // What came, the actions that wait, and what changed told to the reader.
    void Work(double now);
    // The window is over.
    void Close();

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
