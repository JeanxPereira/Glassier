#pragma once

// The settings window of a program's window: System Settings' window over the program's stage, on a thread of its own.
#include <GlassierApp/SettingsSurface.h>
#include <GlassierApp/Stage.h>

#include <Glassier/Window/WindowHost.h>

#include <atomic>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

namespace Glassier::App {

class SettingsWindow {
public:
    // `panes` are the sidebar's: the settings window's own two, or a program's (which may hold those by their `builtIn`).
    // `button` is the program's own under the Wallpaper pane.
    SettingsWindow(std::filesystem::path resources, std::shared_ptr<Stage> stage, std::vector<SidebarPane> panes = SettingsPanes(),
                   WallpaperButton button = {})
        : resources_(std::move(resources)), stage_(std::move(stage)), panes_(std::move(panes)), button_(std::move(button)) {}
    ~SettingsWindow() { Close(); }
    SettingsWindow(const SettingsWindow&) = delete;
    SettingsWindow& operator=(const SettingsWindow&) = delete;

    // Shows it, or does nothing while it is open; `pane` names the pane it shows first (its title, case ignored), the first when empty.
    void Open(bool activates = true, std::string pane = {});
    // Closes it and waits for its thread.
    void Close();
    // The pane shown is made again: what it shows changed elsewhere. Any thread, the window's own from a pane's action too.
    void Refresh();
    bool IsOpen() const { return open_.load(); }
    // The window's picture written to `png` after a hundred frames of the next Open (a check that needs no screenshot).
    void Capture(std::filesystem::path png) { capture_ = std::move(png); }

private:
    std::filesystem::path resources_;
    std::shared_ptr<Stage> stage_;
    std::vector<SidebarPane> panes_;
    WallpaperButton button_;
    std::filesystem::path capture_;
    std::thread thread_;
    std::atomic<bool> open_{false};
    std::mutex mutex_;
    Platform::WindowHost* host_ = nullptr;
    SettingsSurface* surface_ = nullptr;   // the open window's
};

} // namespace Glassier::App
