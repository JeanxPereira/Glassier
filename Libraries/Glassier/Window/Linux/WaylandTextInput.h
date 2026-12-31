#pragma once

// The desktop's input method over a window's text (zwp_text_input_v3): what it composes and what it commits, and the caret it puts its own
// windows by. While it is on, the compositor sends the keys to it first. All calls from the host's thread.
#include <Glassier/Runtime/Input.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>

struct wl_seat;
struct wl_surface;
struct zwp_text_input_manager_v3;

namespace Glassier::Platform {

struct TextInputEvents {
    // As HostCallbacks' of the same names.
    std::function<void(const std::string& utf8)> text;
    std::function<void(const std::string& utf8, std::size_t caret)> composition;
    std::function<void()> entered;   // a surface of the program has the keyboard: Edit is asked for
};

class WaylandTextInput {
public:
    WaylandTextInput(zwp_text_input_manager_v3* manager, wl_seat* seat, TextInputEvents events);
    ~WaylandTextInput();
    WaylandTextInput(const WaylandTextInput&) = delete;
    WaylandTextInput& operator=(const WaylandTextInput&) = delete;
    // The surface with the keyboard; null without one.
    const wl_surface* Surface() const;
    // The caret of the text being edited, in that surface's points; none turns the input method off.
    void Edit(const std::optional<Rect>& caret);
    // What is being composed goes into the text as it is, as a press elsewhere asks.
    void Finish();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
