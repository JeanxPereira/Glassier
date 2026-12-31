#pragma once

// A Wayland keyboard's keys as the Runtime names them and as the text they type, by xkbcommon: the person's layout, its dead keys and its
// repeat. All calls from the host's thread.
#include <Glassier/Runtime/Input.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>

struct wl_keyboard;

namespace Glassier::Platform {

struct KeyboardEvents {
    // F11 is told by `fullScreen`, not here.
    std::function<void(std::optional<Runtime::Key> key, Runtime::KeyPhase phase, const std::string& text)> key;
    std::function<void()> fullScreen;
    std::function<void(Runtime::KeyModifiers)> modifiers;   // when they change, and none as the focus goes
    std::function<void(std::uint32_t serial)> serial;
    std::function<void(bool here)> focus = {};   // the keyboard came to a surface of the connection, or left it
};

class WaylandKeyboard {
public:
    // Takes the keyboard, which it releases.
    WaylandKeyboard(wl_keyboard* keyboard, KeyboardEvents events);
    ~WaylandKeyboard();
    WaylandKeyboard(const WaylandKeyboard&) = delete;
    WaylandKeyboard& operator=(const WaylandKeyboard&) = delete;
    Runtime::KeyModifiers Modifiers() const;
    // When the held key repeats next, in the monotonic clock's seconds, and the repeat itself.
    std::optional<double> NextRepeat() const;
    void Repeat(double now);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
