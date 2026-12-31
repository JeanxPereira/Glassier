#pragma once

// The appearance a person chose, over the system's: what a window draws in, and follows as it changes.
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

namespace Glassier::App {

// The system's appearance, or one of the two.
enum class AppearanceChoice : std::uint8_t { System, Light, Dark };

// The appearance the defaults choose (the global domain, as macOS keeps it: AppleInterfaceStyle "Dark",
// AppleInterfaceStyleSwitchesAutomatically), none for the system's (Automatic, or nothing saved).
std::optional<Appearance> SavedAppearance();

// A choice that a window follows; whoever watches it is called after each change, on the thread that made it.
class Theme {
public:
    Theme() = default;
    virtual ~Theme() = default;
    Theme(const Theme&) = delete;
    Theme& operator=(const Theme&) = delete;

    virtual AppearanceChoice Chosen() const = 0;
    // The appearance to draw in, the system's given.
    Appearance Resolve(Appearance system) const {
        switch (Chosen()) {
        case AppearanceChoice::Light: return Appearance::Light;
        case AppearanceChoice::Dark: return Appearance::Dark;
        case AppearanceChoice::System: break;
        }
        return system;
    }
    // A watcher until Unwatch with what this returns.
    std::size_t Watch(std::function<void()> watcher) {
        std::lock_guard<std::mutex> lock(watching_);
        watchers_.emplace_back(++next_, std::move(watcher));
        return next_;
    }
    void Unwatch(std::size_t id) {
        std::lock_guard<std::mutex> lock(watching_);
        std::erase_if(watchers_, [id](const auto& each) { return each.first == id; });
    }

protected:
    void Tell() {
        std::vector<std::function<void()>> watchers;
        {
            std::lock_guard<std::mutex> lock(watching_);
            for (const auto& [id, watcher] : watchers_) watchers.push_back(watcher);
        }
        for (const auto& watcher : watchers) watcher();
    }

private:
    std::mutex watching_;
    std::vector<std::pair<std::size_t, std::function<void()>>> watchers_;
    std::size_t next_ = 0;
};

} // namespace Glassier::App
