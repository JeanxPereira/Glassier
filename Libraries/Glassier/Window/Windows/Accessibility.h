#pragma once

#include <Glassier/Runtime/Accessibility.h>

#include <windows.h>

#include <functional>
#include <memory>
#include <vector>

// The window's elements for the screen readers of Windows, by UI Automation: a provider for each, over the tree the window's callbacks give. Nothing
// is made and no library is loaded until a reader asks. All calls are on the window's thread; UI Automation comes to it by the thread's apartment.
//
// Open seams: AccessibleText (what is in a field is read and written whole: the caret, the selection and the text by character, word and line are not told),
// AccessibleGrid (a table is a list of rows, each called by all its cells), AccessiblePopups (the element under a point of a popover's or a menu's own
// window is not found by the point; they are in the window's tree).
namespace Glassier::Platform {

class AccessibilityBridge {
public:
    struct Window {
        HWND handle = nullptr;
        std::function<std::vector<Runtime::AccessibilityNode>()> tree;
        std::function<void(const std::function<void()>&)> perform;   // runs an action as the window's own events run
        std::function<void()> acted;                                 // something was done to them: a frame is wanted
        std::function<double()> scale;
        UINT message = 0;                                            // posted to the window for Run, and a timer of the window's for the same
        UINT_PTR timer = 0;
    };
    explicit AccessibilityBridge(Window window);
    ~AccessibilityBridge();
    AccessibilityBridge(const AccessibilityBridge&) = delete;
    AccessibilityBridge& operator=(const AccessibilityBridge&) = delete;

    // Whether WM_GETOBJECT asks for UI Automation's elements, and the answer.
    static bool Asks(LPARAM lp);
    LRESULT Answer(WPARAM wp, LPARAM lp);
    // The views may be others than they were: told after each frame.
    void Changed();
    // The posted message or the timer: the actions that wait, and what changed told to who listens.
    void Run();

    struct Shared;

private:
    std::shared_ptr<Shared> shared_;
};

} // namespace Glassier::Platform
