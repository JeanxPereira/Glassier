#include "WaylandHandle.h"

#include <Glassier/Platform/InputStatus.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#include <ext-idle-notify-v1-client-protocol.h>
#include <poll.h>
#include <wayland-client.h>

// Wayland tells no program of input that is not its own, only that there was none for a time that it asks for.
namespace Glassier::Platform {

namespace {

constexpr double kQuiet = 1.0;   // seconds without input that are told; below them there was some just now

//@own: the steady clock in seconds
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

struct Watch {
    Owned<wl_display, wl_display_disconnect> display{wl_display_connect(nullptr)};
    Owned<wl_registry, wl_registry_destroy> registry;
    Owned<wl_seat, wl_seat_destroy> seat;
    Owned<ext_idle_notifier_v1, ext_idle_notifier_v1_destroy> notifier;
    Owned<ext_idle_notification_v1, ext_idle_notification_v1_destroy> notification;
    std::optional<double> since;   // the last input, while there is none

    //@own: a connection of its own, asked for the quiet
    Watch() {
        if (!display) return;
        registry.reset(wl_display_get_registry(display.get()));
        static constexpr wl_registry_listener globals = {
            [](void* data, wl_registry* from, std::uint32_t name, const char* interface, std::uint32_t version) {
                auto& self = *static_cast<Watch*>(data);
                if (std::strcmp(interface, wl_seat_interface.name) == 0 && !self.seat) self.seat.reset(static_cast<wl_seat*>(wl_registry_bind(from, name, &wl_seat_interface, 1)));
                if (std::strcmp(interface, ext_idle_notifier_v1_interface.name) == 0)
                    self.notifier.reset(static_cast<ext_idle_notifier_v1*>(wl_registry_bind(from, name, &ext_idle_notifier_v1_interface, std::min(version, 2u))));
            },
            [](void*, wl_registry*, std::uint32_t) {},
        };
        wl_registry_add_listener(registry.get(), &globals, this);
        wl_display_roundtrip(display.get());
        if (!seat || !notifier) return;
        // A film that keeps the screen on is no input, where the compositor can tell the two apart.
        constexpr auto quiet = static_cast<std::uint32_t>(kQuiet * 1000.0);
        notification.reset(ext_idle_notifier_v1_get_version(notifier.get()) >= EXT_IDLE_NOTIFIER_V1_GET_INPUT_IDLE_NOTIFICATION_SINCE_VERSION
                               ? ext_idle_notifier_v1_get_input_idle_notification(notifier.get(), quiet, seat.get())
                               : ext_idle_notifier_v1_get_idle_notification(notifier.get(), quiet, seat.get()));
        static constexpr ext_idle_notification_v1_listener told = {
            [](void* data, ext_idle_notification_v1*) { static_cast<Watch*>(data)->since = Now() - kQuiet; },
            [](void* data, ext_idle_notification_v1*) { static_cast<Watch*>(data)->since.reset(); },
        };
        ext_idle_notification_v1_add_listener(notification.get(), &told, this);
        wl_display_flush(display.get());
    }

    //@own: what has come, without waiting for more
    std::optional<double> Read() {
        if (!notification) return std::nullopt;
        while (wl_display_prepare_read(display.get()) != 0) wl_display_dispatch_pending(display.get());
        pollfd file{wl_display_get_fd(display.get()), POLLIN, 0};
        if (poll(&file, 1, 0) > 0) wl_display_read_events(display.get());
        else wl_display_cancel_read(display.get());
        if (wl_display_dispatch_pending(display.get()) < 0) return notification.reset(), std::nullopt;
        return since ? Now() - *since : 0.0;
    }
};

} // namespace

//@own: followed from the first question on, by the thread that asks
std::optional<double> SecondsSinceInput() {
    static thread_local Watch watch;
    return watch.Read();
}

} // namespace Glassier::Platform
