#pragma once

#include <GlassierApp/Window.h>

#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <filesystem>
#include <functional>
#include <optional>

// A view in a window: what a program whose window is one view starts with.
namespace Glassier::App {

struct ViewOptions {
    std::optional<Color> accent = {};   // the window's own, in place of the program's (its view's Tint)
    double top = 0.0;                   // what the title bar takes of the body: the view is in the middle of the rest. PrepareView sets it
    // What the view asks of its program (Glassier/Components/WindowActions.h). An Application sets them.
    Components::OpenWindowAction openWindow = {};
    Components::DismissAction dismiss = {};
    // Tab stops at every control, not at text and lists alone: macOS's Keyboard navigation setting, off there by default.
    bool fullKeyboardAccess = false;
    // The program's own keys, but while a text is typed in: true when it takes one. With Control held it is asked before the controls, as a
    // menu's key equivalent is; else for what they left (a player's Space).
    std::function<bool(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers)> key = {};
    // The view is a picture as far as the title bar goes (a cover, a film): the traffic lights are the light ones in both appearances.
    bool overPicture = false;
    // How much of the traffic lights is there, 0 to 1 (WindowContent::titleBar): asked after each frame, so what changes it has the window drawn.
    std::function<double()> titleBar = {};
    // A split view, or one with a stack, is over the window's own backdrop (WindowOptions::backdrop) and not over a colour. PrepareView sets it.
    bool overBackdrop = false;
};

// `root` as a window's content, for RunWindow and DumpContent: its text measured, its controls told the pointer, the keys, the wheel and the
// clipboard, the menus they ask for over it. A root that is a NavigationSplitView has the window whole, its toolbar with it: RunView gives the
// window the unified toolbar for it, and a caller of RunWindow sets WindowOptions::toolbar to UnifiedToolbar() (SplitWindow.h). A root with a NavigationStack
// or a WindowToolbar in it goes under that toolbar too with RunView and PrepareView. The callbacks keep it alive; the States of `root` are read and written on the window's thread.
WindowContent ViewContent(std::filesystem::path resources, Runtime::Element root, ViewOptions view = {});

// The same for a window of `window`, whose options that are the view's to say are set; none with *error when its text cannot be measured.
std::optional<WindowContent> PrepareView(const std::filesystem::path& resources, Runtime::Element root, ViewOptions view, WindowOptions& window, std::string* error);

// The whole of a program's main: the assets found, `root` in a window of options.body points until it is closed, a failure shown to the
// person. Its command line: --dark and --light, --language pt-BR, --no-activate, --inspect (App.h). The exit code. A program
// of more windows has RunApp (Application.h).
int RunView(int argc, char** argv, WindowOptions options, Runtime::Element root, ViewOptions view = {});

} // namespace Glassier::App
