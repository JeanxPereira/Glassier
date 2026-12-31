#pragma once

// The colour panel (NSColorPanel): a utility window "Colors" of its own, on a thread of its own, shared by the process as
// +[NSColorPanel sharedColorPanel] is. A colour well opens it with its colour and hears every colour it sets (the panel is continuous for
// an active well). Components::ColorPicker is that well; what is here serves a program with a control of its own.
#include <GlassierApp/Window.h>

#include <Glassier/Components/ColorPanelOwners.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Types.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <optional>
#include <memory>
#include <mutex>
#include <thread>

namespace Glassier::App {

class ColorPanelWindow {
public:
    explicit ColorPanelWindow(std::filesystem::path resources);
    ~ColorPanelWindow() { Close(); }
    ColorPanelWindow(const ColorPanelWindow&) = delete;
    ColorPanelWindow& operator=(const ColorPanelWindow&) = delete;

    // Shows it with `color` for an owner, alone or beside those it has (Components::ColorPanelOwners); the owner's functions run on the panel's
    // thread. `appearance` is the asking window's: the panel takes it where it is not the system's.
    std::uint64_t Activate(Color color, Components::ColorPanelOwner owner, bool alone, std::optional<Appearance> appearance = {});
    // The panel shows this colour, when it is still the owner's.
    void Show(std::uint64_t owner, Color color);
    // The panel stays, without the owner.
    void Resign(std::uint64_t owner);
    // One owner alone: `changed` hears each colour the panel sets, `closed` when it goes or another takes it. Both run on the panel's thread.
    void Open(Color color, std::function<void(Color)> changed, std::function<void()> closed = {});
    // Closes it and waits for its thread.
    void Close();
    bool IsOpen() const { return open_.load(); }
    // The appearance the program chose for its windows (NSApp's appearance, which the panel takes); the system's without one. Set before Open.
    void SetTheme(std::optional<Appearance> theme) { theme_ = theme; }

    struct Shared;

private:
    std::filesystem::path resources_;
    std::optional<Appearance> theme_;
    std::shared_ptr<Shared> shared_;
    std::thread thread_;
    std::atomic<bool> open_{false};
    std::mutex mutex_;
    Platform::WindowHost* host_ = nullptr;
};

// The panel's content with no window, on the picker the preferences name, and its body: for a check.
struct ColorPanelPicture {
    WindowContent content;
    Size body;
};
ColorPanelPicture ColorPanelWithoutWindow(const std::filesystem::path& resources, Color color);

// The process's panel, made on first use over the resources it is first asked with.
ColorPanelWindow& SharedColorPanel(const std::filesystem::path& resources);

} // namespace Glassier::App
