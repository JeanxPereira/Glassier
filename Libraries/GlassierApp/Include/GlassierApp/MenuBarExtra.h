#pragma once

#include <GlassierApp/ViewWindow.h>
#include <GlassierApp/Window.h>

#include <Glassier/Components/Menu.h>
#include <Glassier/Components/WindowActions.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's MenuBarExtra: a picture of the program's that stays in the bar while it runs, and opens a menu or a small window of glass. The bar
// is the taskbar's notification area on Windows and the desktop's own on Linux (Glassier/Window/TrayIcon.h). A program gives its extras to
// ProgramOptions (Application.h), and with one it goes on without a window until Terminate.
//
//     App::MenuBarExtra timer;
//     timer.title = "Timer", timer.symbol = "timer"_symbol;
//     timer.content = [] { return TimerPanel{}; };
//
// The panel is 298 wide without a size of its own, as tall as its views up to a third of the screen, 2 points from the picture, its glass and
// corner the ones read (Notes: AppKit\StatusItem26B131.md); over a bar at the bottom of the screen that rule is mirrored.
//
// Seams: ExtraMenuGap (how far under the bar AppKit has the menu is not read: it touches the picture), ExtraClose (the motion of the panel's
// going is not read: it goes at once), ExtraPresents (what the panel's views present, popovers and sheets, is not shown over the desktop),
// ExtraAccessibility (a screen reader is not told of the open panel).
namespace Glassier::App {

struct MenuBarExtra {
    std::string title;         // what the bar says of it when the pointer rests there
    std::string symbol = {};   // its picture, a symbol's name, in the colour the bar asks for
    std::function<Image(int pixels, bool dark)> picture = {};   // or one of the program's, so many pixels square, for a dark bar or a light one
    // The menu style: the items, made each time it opens. `open` opens a scene of the program.
    std::function<std::vector<Components::MenuItem>(Components::OpenWindowAction open)> menu = {};
    // The window style, in place of a menu: the view, made once. Its Env<DismissKey> closes the panel.
    std::function<Runtime::Element()> content = {};
    std::optional<Size> size = {};   // the panel's own, else 298 by what the view asks for
};

inline constexpr double ExtraPanelWidth = 298.0, ExtraPanelGap = 2.0, ExtraPanelRadius = 16.0;

// Where what an extra opens goes, all in the same points: from the item's leading edge, or back from its trailing one when it does not fit, `gap` under it;
// over it when the bar is in the lower half. `work` is the screen without its bars.
Rect PlaceExtra(const Rect& item, Size panel, const Rect& work, double gap);

// The picture of an extra for a bar: the symbol as large as fits, white on a dark bar and black on a light one; empty without either.
Image ExtraPicture(const std::filesystem::path& resources, const MenuBarExtra& extra, int pixels, bool dark);

// The extra opened at `item` over a window's content, for a check's picture (DumpContent).
WindowContent ExtraContent(std::filesystem::path resources, MenuBarExtra extra, Rect item);

// An extra in the bar, on the thread that makes it, whose loop calls `post`'s work between two events.
class MenuBarExtraHost {
public:
    struct Program {
        std::string name;
        std::optional<Color> accent = {};
        Components::OpenWindowAction openWindow = {};
        std::function<void(std::function<void()> work)> post;
    };
    static std::unique_ptr<MenuBarExtraHost> Create(std::filesystem::path resources, MenuBarExtra extra, Program program, std::string* error);
    ~MenuBarExtraHost();
    MenuBarExtraHost(const MenuBarExtraHost&) = delete;
    MenuBarExtraHost& operator=(const MenuBarExtraHost&) = delete;

private:
    MenuBarExtraHost();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::App
