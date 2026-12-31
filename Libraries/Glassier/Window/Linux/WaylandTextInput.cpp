#include "WaylandTextInput.h"

#include "WaylandHandle.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <utility>

#include <text-input-unstable-v3-client-protocol.h>
#include <wayland-client.h>

// The text around the caret is not told (seam WaylandSurroundingText): an input method that rewrites what is already typed composes instead.
namespace Glassier::Platform {

struct WaylandTextInput::Impl {
    Owned<zwp_text_input_v3, zwp_text_input_v3_destroy> input;
    TextInputEvents events;
    const wl_surface* surface = nullptr;
    using Place = std::array<std::int32_t, 4>;
    std::optional<Place> told;   // the caret told, while the input method is on
    std::string composed;        // what the text shows of it now
    // What the next `done` brings.
    struct Coming {
        std::string composed, committed;
        std::int32_t caret = 0;
    } coming;

    void Turn(const std::optional<Place>& to);
    void Compose(std::string text, std::size_t caret);
    void Done();
};

//@own: the input method on at a caret, moved to it, or off
void WaylandTextInput::Impl::Turn(const std::optional<Place>& to) {
    if (to == told) return;
    if (!to) {
        zwp_text_input_v3_disable(input.get());
    } else {
        if (!told) {
            zwp_text_input_v3_enable(input.get());
            zwp_text_input_v3_set_content_type(input.get(), ZWP_TEXT_INPUT_V3_CONTENT_HINT_NONE, ZWP_TEXT_INPUT_V3_CONTENT_PURPOSE_NORMAL);
        }
        zwp_text_input_v3_set_cursor_rectangle(input.get(), (*to)[0], (*to)[1], (*to)[2], (*to)[3]);
    }
    told = to;
    zwp_text_input_v3_commit(input.get());
}

//@own: the composition told when there is one, or was
void WaylandTextInput::Impl::Compose(std::string text, std::size_t caret) {
    if (text.empty() && composed.empty()) return;
    composed = std::move(text);
    events.composition(composed, caret);
}

//@own: what came since the last one, in the protocol's order: the old composition replaced by the text, then the new composition
void WaylandTextInput::Impl::Done() {
    Coming now = std::exchange(coming, {});
    // What was on its way when the input method was turned off.
    if (!told) return;
    if (!now.committed.empty()) {
        Compose({}, 0);
        events.text(now.committed);
    }
    // A caret below nought is a hidden one.
    const std::size_t caret = now.caret < 0 ? now.composed.size() : std::min(static_cast<std::size_t>(now.caret), now.composed.size());
    Compose(std::move(now.composed), caret);
}

//@own: the seat's text input listened to
WaylandTextInput::WaylandTextInput(zwp_text_input_manager_v3* manager, wl_seat* seat, TextInputEvents events) : impl_(std::make_unique<Impl>()) {
    impl_->events = std::move(events);
    impl_->input.reset(zwp_text_input_manager_v3_get_text_input(manager, seat));
    // By name: newer protocols' listeners have more events, which version 1 does not send.
    static const zwp_text_input_v3_listener listener = [] {
        zwp_text_input_v3_listener made{};
        made.enter = [](void* data, zwp_text_input_v3*, wl_surface* surface) {
            auto& impl = *static_cast<Impl*>(data);
            impl.surface = surface;
            impl.events.entered();
        };
        made.leave = [](void* data, zwp_text_input_v3*, wl_surface*) {
            auto& impl = *static_cast<Impl*>(data);
            impl.surface = nullptr, impl.coming = {};
            impl.Turn(std::nullopt);
            impl.Compose({}, 0);
        };
        made.preedit_string = [](void* data, zwp_text_input_v3*, const char* text, std::int32_t, std::int32_t end) {
            auto& coming = static_cast<Impl*>(data)->coming;
            coming.composed = text != nullptr ? text : "", coming.caret = end;   // of a stretch it marks, the end
        };
        made.commit_string = [](void* data, zwp_text_input_v3*, const char* text) { static_cast<Impl*>(data)->coming.committed = text != nullptr ? text : ""; };
        made.delete_surrounding_text = [](void*, zwp_text_input_v3*, std::uint32_t, std::uint32_t) {};
        made.done = [](void* data, zwp_text_input_v3*, std::uint32_t) { static_cast<Impl*>(data)->Done(); };
        return made;
    }();
    zwp_text_input_v3_add_listener(impl_->input.get(), &listener, impl_.get());
}

//@own: the text input destroyed
WaylandTextInput::~WaylandTextInput() = default;

//@own: accessor
const wl_surface* WaylandTextInput::Surface() const { return impl_->surface; }

//@own: see the header
void WaylandTextInput::Edit(const std::optional<Rect>& caret) {
    if (impl_->surface == nullptr) return;
    if (!caret) {
        impl_->Turn(std::nullopt);
        impl_->Compose({}, 0);
        return;
    }
    const auto whole = [](double value) { return static_cast<std::int32_t>(std::lround(value)); };
    impl_->Turn(Impl::Place{whole(caret->x), whole(caret->y), std::max(whole(caret->width), 1), std::max(whole(caret->height), 1)});
}

//@own: see the header
void WaylandTextInput::Finish() {
    if (impl_->composed.empty()) return;
    const std::string text = impl_->composed;
    impl_->Turn(std::nullopt);   // which has it forget; the next Edit turns it on again
    impl_->Compose({}, 0);
    impl_->events.text(text);
}

} // namespace Glassier::Platform
