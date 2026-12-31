#pragma once

#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

// A program's picture among those the system keeps for programs in the background: the notification area of the Windows taskbar, a
// StatusNotifierItem on Linux. The desktop places it, sizes it and may hide it behind an arrow; what a press opens is the program's
// (GlassierApp/MenuBarExtra.h). Made and let go of on a thread with an EventLoop, which is where it calls back.
//
// Seams: TrayPlaceLinux (a StatusNotifierItem is told no rectangle of its own), TrayMenuLinux (a desktop that draws the menus of these pictures
// itself, over com.canonical.dbusmenu alone, is given none: it is told that the item wants the presses).
namespace Glassier::Platform {

class TrayIcon {
public:
    struct Options {
        std::string id;      // the program's name for the desktop
        std::string title;   // what the desktop says of it when the pointer rests there
        // The picture as so many pixels square, for a bar that is dark or light; none where the desktop does not say which its bar is.
        std::function<Image(int pixels, std::optional<bool> dark)> picture;
        // A press of either button, or the keyboard's: where it is on the virtual screen, in pixels, none when the desktop does not tell.
        std::function<void(std::optional<Rect> at)> pressed;
    };
    // A desktop without a place for it, or one that comes later, is no failure: it shows there when there is one.
    static std::unique_ptr<TrayIcon> Create(Options options, std::string* error);
    ~TrayIcon();
    TrayIcon(const TrayIcon&) = delete;
    TrayIcon& operator=(const TrayIcon&) = delete;

    // Its picture asked for again, and another title.
    void Update();
    void SetTitle(std::string title);
    // Where it is now, as `pressed` has it.
    std::optional<Rect> Frame() const;

private:
    TrayIcon();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
