#pragma once

// The desktop's settings and dialogs on Linux, asked from xdg-desktop-portal over the session bus. Every desktop answers the same calls.
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace Glassier::Platform {

// org.freedesktop.appearance color-scheme: true for dark, false for light; none when the desktop has no preference or no portal.
std::optional<bool> PortalPrefersDark();
// org.gnome.desktop.interface enable-animations; none when nothing answers.
std::optional<bool> PortalAnimations();

// Hears the settings change, on the thread that calls Dispatch when Descriptor is readable.
class PortalSettingsWatch {
public:
    // Nothing when there is no session bus.
    static std::unique_ptr<PortalSettingsWatch> Create(std::function<void()> changed);
    ~PortalSettingsWatch();
    PortalSettingsWatch(const PortalSettingsWatch&) = delete;
    PortalSettingsWatch& operator=(const PortalSettingsWatch&) = delete;
    int Descriptor() const;
    void Dispatch();

private:
    PortalSettingsWatch();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
