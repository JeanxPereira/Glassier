#pragma once

#include <GlassierApp/Window.h>

#include <Glassier/Components/Alert.h>
#include <Glassier/Types.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

// The system's alert (NSAlert run as an application's modal window) over the desktop: Components/Alert.h on a window's glass, popped in, moved by
// its background; on Linux a window the compositor places and animates. It needs no window of the program's, and of Apple's files only what its content is drawn with.
namespace Glassier::App {

class AlertWindow {
public:
    struct Options {
        std::string program;                 // the window's name for the system
        std::filesystem::path font, assets;  // the font of its texts, and the assets root (it may have nothing yet)
        Appearance appearance = Appearance::Light;
        bool reduceMotion = false;
        std::function<void()> step;          // before each frame and ten times a second, on the thread of Run: where another page is shown
    };
    static std::unique_ptr<AlertWindow> Create(Options options, Components::AlertContent content, std::string* error);
    ~AlertWindow();
    AlertWindow(const AlertWindow&) = delete;
    AlertWindow& operator=(const AlertWindow&) = delete;

    // Another content from the next frame on, the window's top edge where it is. From the thread of Run, as Close.
    void Show(Components::AlertContent content);
    // Ends Run: at once, as a button that does something closes an alert, or fading, as Cancel does.
    void Close(bool cancelled);
    // 0, or 1 with *error when it could not be shown.
    int Run(std::string* error);
    // The panel in a body with no window, for a check (GlassierApp/Dump.h).
    static WindowContent WithoutWindow(Options options, Components::AlertContent content);

private:
    AlertWindow();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::App
