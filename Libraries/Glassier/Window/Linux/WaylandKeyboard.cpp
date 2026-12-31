#include "WaylandKeyboard.h"

#include <Glassier/Platform/InputStatus.h>
#include <Glassier/Runtime/KeyBindings.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <mutex>
#include <utility>

#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>
#include <xkbcommon/xkbcommon-compose.h>
#include <xkbcommon/xkbcommon.h>

namespace Glassier::Platform {

namespace {

//@own: the steady clock in seconds
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: the Runtime's name of a key symbol
std::optional<Runtime::Key> KeyOf(xkb_keysym_t symbol) {
    using Runtime::Key;
    if (symbol >= XKB_KEY_F1 && symbol <= XKB_KEY_F20) return static_cast<Key>(static_cast<int>(Key::F1) + static_cast<int>(symbol - XKB_KEY_F1));
    if (symbol >= XKB_KEY_1 && symbol <= XKB_KEY_9) return static_cast<Key>(static_cast<int>(Key::Digit1) + static_cast<int>(symbol - XKB_KEY_1));
    switch (xkb_keysym_to_lower(symbol)) {
    case XKB_KEY_space: return Key::Space;
    case XKB_KEY_Return: case XKB_KEY_KP_Enter: return Key::Return;
    case XKB_KEY_Escape: return Key::Escape;
    case XKB_KEY_Tab: case XKB_KEY_ISO_Left_Tab: return Key::Tab;
    case XKB_KEY_Left: case XKB_KEY_KP_Left: return Key::Left;
    case XKB_KEY_Right: case XKB_KEY_KP_Right: return Key::Right;
    case XKB_KEY_Up: case XKB_KEY_KP_Up: return Key::Up;
    case XKB_KEY_Down: case XKB_KEY_KP_Down: return Key::Down;
    case XKB_KEY_Home: case XKB_KEY_KP_Home: return Key::Home;
    case XKB_KEY_End: case XKB_KEY_KP_End: return Key::End;
    case XKB_KEY_Page_Up: case XKB_KEY_KP_Page_Up: return Key::PageUp;
    case XKB_KEY_Page_Down: case XKB_KEY_KP_Page_Down: return Key::PageDown;
    case XKB_KEY_BackSpace: return Key::Backspace;
    case XKB_KEY_Delete: case XKB_KEY_KP_Delete: return Key::Delete;
    case XKB_KEY_a: return Key::A;
    case XKB_KEY_c: return Key::C;
    case XKB_KEY_f: return Key::F;
    case XKB_KEY_s: return Key::S;
    case XKB_KEY_o: return Key::O;
    case XKB_KEY_b: return Key::B;
    case XKB_KEY_d: return Key::D;
    case XKB_KEY_e: return Key::E;
    case XKB_KEY_g: return Key::G;
    case XKB_KEY_h: return Key::H;
    case XKB_KEY_i: return Key::I;
    case XKB_KEY_j: return Key::J;
    case XKB_KEY_k: return Key::K;
    case XKB_KEY_l: return Key::L;
    case XKB_KEY_m: return Key::M;
    case XKB_KEY_n: return Key::N;
    case XKB_KEY_p: return Key::P;
    case XKB_KEY_q: return Key::Q;
    case XKB_KEY_r: return Key::R;
    case XKB_KEY_t: return Key::T;
    case XKB_KEY_u: return Key::U;
    case XKB_KEY_w: return Key::W;
    case XKB_KEY_y: return Key::Y;
    case XKB_KEY_v: return Key::V;
    case XKB_KEY_x: return Key::X;
    case XKB_KEY_z: return Key::Z;
    case XKB_KEY_0: case XKB_KEY_KP_0: return Key::Digit0;
    case XKB_KEY_plus: case XKB_KEY_equal: case XKB_KEY_KP_Add: return Key::Plus;
    case XKB_KEY_minus: case XKB_KEY_KP_Subtract: return Key::Minus;
    case XKB_KEY_comma: return Key::Comma;
    case XKB_KEY_bracketleft: return Key::LeftBracket;
    case XKB_KEY_bracketright: return Key::RightBracket;
    case XKB_KEY_period: return Key::Period;
    case XKB_KEY_slash: return Key::Slash;
    case XKB_KEY_semicolon: return Key::Semicolon;
    case XKB_KEY_apostrophe: return Key::Quote;
    case XKB_KEY_backslash: return Key::Backslash;
    case XKB_KEY_grave: return Key::Grave;
    default: return std::nullopt;
    }
}

// The layout in use, as the program's keyboards were last told of it: a program that never had the keyboard knows none.
struct LayoutName {
    std::mutex mutex;
    std::string name;
};

//@own: the program's one
LayoutName& Layout() {
    static LayoutName layout;
    return layout;
}

} // namespace

struct WaylandKeyboard::Impl {
    wl_keyboard* keyboard = nullptr;
    KeyboardEvents events;
    xkb_context* context = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
    xkb_keymap* keymap = nullptr;
    xkb_state* state = nullptr;
    xkb_compose_table* table = nullptr;
    xkb_compose_state* compose = nullptr;
    Runtime::KeyModifiers held;
    std::int32_t rate = 25, delay = 600;   // repeats a second and milliseconds, until the compositor says
    struct Held {
        xkb_keycode_t code = 0;
        std::optional<Runtime::Key> key;
        std::string text;
        double next = 0.0;
    };
    std::optional<Held> repeating;

    void Keymap(int file, std::uint32_t size);
    void Pressed(xkb_keycode_t code);
    std::string TextOf(xkb_keycode_t code, xkb_keysym_t symbol);
    void Changed();
    void NameLayout(xkb_layout_index_t group) const;
};

//@own: the name of the keymap's layout of a group, and only of more than one, as on Windows
void WaylandKeyboard::Impl::NameLayout(xkb_layout_index_t group) const {
    const char* const name = xkb_keymap_num_layouts(keymap) > 1 ? xkb_keymap_layout_get_name(keymap, group) : nullptr;
    LayoutName& layout = Layout();
    const std::lock_guard<std::mutex> lock(layout.mutex);
    layout.name = name != nullptr ? name : "";
}

//@own: the compositor's keymap compiled, with a state of its own
void WaylandKeyboard::Impl::Keymap(int file, std::uint32_t size) {
    void* const text = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, file, 0);
    close(file);
    if (text == MAP_FAILED) return;
    xkb_keymap* const made = xkb_keymap_new_from_buffer(context, static_cast<const char*>(text), size - 1, XKB_KEYMAP_FORMAT_TEXT_V1, XKB_KEYMAP_COMPILE_NO_FLAGS);
    munmap(text, size);
    if (made == nullptr) return;
    xkb_state_unref(state);
    xkb_keymap_unref(keymap);
    keymap = made, state = xkb_state_new(made);
    NameLayout(0);
}

//@own: what a key types: a dead key waits for the next, control characters are the keys' business, and Control or Alt make a command
std::string WaylandKeyboard::Impl::TextOf(xkb_keycode_t code, xkb_keysym_t symbol) {
    if (held.control || held.option || held.system) return {};
    char text[64] = {};
    if (compose != nullptr && xkb_compose_state_feed(compose, symbol) == XKB_COMPOSE_FEED_ACCEPTED) {
        switch (xkb_compose_state_get_status(compose)) {
        case XKB_COMPOSE_COMPOSING: return {};
        case XKB_COMPOSE_CANCELLED: xkb_compose_state_reset(compose); return {};
        case XKB_COMPOSE_COMPOSED:
            xkb_compose_state_get_utf8(compose, text, sizeof text);
            xkb_compose_state_reset(compose);
            return text;
        case XKB_COMPOSE_NOTHING: break;
        }
    }
    xkb_state_key_get_utf8(state, code, text, sizeof text);
    return static_cast<unsigned char>(text[0]) < 0x20 || text[0] == 0x7F ? std::string() : std::string(text);
}

//@own: a press told, and the key held for its repeats when the layout says that it repeats
void WaylandKeyboard::Impl::Pressed(xkb_keycode_t code) {
    const xkb_keysym_t symbol = xkb_state_key_get_one_sym(state, code);
    repeating.reset();
    if (symbol == XKB_KEY_F11) {
        if (events.fullScreen) events.fullScreen();
        return;
    }
    // The symbol of the key alone when the held modifiers make it one the Runtime does not name (Shift with a digit).
    std::optional<Runtime::Key> key = KeyOf(symbol);
    const xkb_keysym_t* plain = nullptr;
    if (!key && xkb_keymap_key_get_syms_by_level(keymap, code, xkb_state_key_get_layout(state, code), 0, &plain) == 1) key = KeyOf(plain[0]);
    const std::string text = TextOf(code, symbol);
    if (rate > 0 && xkb_keymap_key_repeats(keymap, code) != 0) repeating = Held{code, key, text, Now() + delay / 1000.0};
    events.key(key, Runtime::KeyPhase::Down, text);
}

//@own: the modifiers read again, told when they differ
void WaylandKeyboard::Impl::Changed() {
    const auto active = [&](const char* name) { return state != nullptr && xkb_state_mod_name_is_active(state, name, XKB_STATE_MODS_EFFECTIVE) > 0; };
    const Runtime::KeyModifiers now = Runtime::ModifiersFor({active(XKB_MOD_NAME_SHIFT), active(XKB_MOD_NAME_CTRL), active(XKB_MOD_NAME_ALT), active(XKB_MOD_NAME_LOGO)},
                                                            Runtime::CurrentKeyboardSettings().command);
    if (now == held) return;
    held = now;
    if (events.modifiers) events.modifiers(held);
}

//@own: the keyboard listened to, with the locale's compose sequences
WaylandKeyboard::WaylandKeyboard(wl_keyboard* keyboard, KeyboardEvents events) : impl_(std::make_unique<Impl>()) {
    impl_->keyboard = keyboard, impl_->events = std::move(events);
    const char* locale = nullptr;
    for (const char* variable : {"LC_ALL", "LC_CTYPE", "LANG"})
        if (locale == nullptr || locale[0] == '\0') locale = std::getenv(variable);
    impl_->table = xkb_compose_table_new_from_locale(impl_->context, locale == nullptr || locale[0] == '\0' ? "C" : locale, XKB_COMPOSE_COMPILE_NO_FLAGS);
    if (impl_->table != nullptr) impl_->compose = xkb_compose_state_new(impl_->table, XKB_COMPOSE_STATE_NO_FLAGS);
    static constexpr wl_keyboard_listener listener = {
        [](void* data, wl_keyboard*, std::uint32_t format, int file, std::uint32_t size) {
            if (format == WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1) static_cast<Impl*>(data)->Keymap(file, size);
            else close(file);
        },
        [](void* data, wl_keyboard*, std::uint32_t, wl_surface*, wl_array*) {
            if (const auto& focus = static_cast<Impl*>(data)->events.focus) focus(true);
        },
        [](void* data, wl_keyboard*, std::uint32_t, wl_surface*) {
            auto& impl = *static_cast<Impl*>(data);
            impl.repeating.reset();
            if (impl.state != nullptr) xkb_state_update_mask(impl.state, 0, 0, 0, 0, 0, 0);
            if (impl.compose != nullptr) xkb_compose_state_reset(impl.compose);
            impl.Changed();
            if (impl.events.focus) impl.events.focus(false);
        },
        [](void* data, wl_keyboard*, std::uint32_t serial, std::uint32_t, std::uint32_t key, std::uint32_t phase) {
            auto& impl = *static_cast<Impl*>(data);
            const xkb_keycode_t code = key + 8;   // evdev's codes begin at 8 in xkb's
            if (impl.state == nullptr) return;
            if (impl.events.serial) impl.events.serial(serial);
            if (phase == WL_KEYBOARD_KEY_STATE_PRESSED) {
                impl.Pressed(code);
                return;
            }
            if (impl.repeating && impl.repeating->code == code) impl.repeating.reset();
            impl.events.key(KeyOf(xkb_state_key_get_one_sym(impl.state, code)), Runtime::KeyPhase::Up, {});
        },
        [](void* data, wl_keyboard*, std::uint32_t, std::uint32_t depressed, std::uint32_t latched, std::uint32_t locked, std::uint32_t group) {
            auto& impl = *static_cast<Impl*>(data);
            if (impl.state != nullptr) xkb_state_update_mask(impl.state, depressed, latched, locked, 0, 0, group), impl.NameLayout(group);
            impl.Changed();
        },
        [](void* data, wl_keyboard*, std::int32_t rate, std::int32_t delay) {
            auto& impl = *static_cast<Impl*>(data);
            impl.rate = rate, impl.delay = delay;
        },
    };
    wl_keyboard_add_listener(keyboard, &listener, impl_.get());
}

//@own: the keyboard released, xkb's objects with it
WaylandKeyboard::~WaylandKeyboard() {
    wl_keyboard_release(impl_->keyboard);
    xkb_compose_state_unref(impl_->compose);
    xkb_compose_table_unref(impl_->table);
    xkb_state_unref(impl_->state);
    xkb_keymap_unref(impl_->keymap);
    xkb_context_unref(impl_->context);
}

//@own: see LayoutName
std::string InputSourceName() {
    LayoutName& layout = Layout();
    const std::lock_guard<std::mutex> lock(layout.mutex);
    return layout.name;
}

//@own: accessor
Runtime::KeyModifiers WaylandKeyboard::Modifiers() const { return impl_->held; }

//@own: accessor
std::optional<double> WaylandKeyboard::NextRepeat() const { return impl_->repeating ? std::optional(impl_->repeating->next) : std::nullopt; }

//@own: the repeats that are due
void WaylandKeyboard::Repeat(double now) {
    while (impl_->repeating && impl_->repeating->next <= now) {
        const Impl::Held held = *impl_->repeating;
        // After a stall one repeat stands for all that were missed.
        impl_->repeating->next = std::max(held.next + 1.0 / impl_->rate, now);
        impl_->events.key(held.key, Runtime::KeyPhase::Repeat, held.text);
        if (impl_->repeating && impl_->repeating->next <= now) break;
    }
}

} // namespace Glassier::Platform
