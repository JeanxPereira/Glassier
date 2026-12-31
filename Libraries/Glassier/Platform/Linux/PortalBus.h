#pragma once

#include <memory>

#include <systemd/sd-bus.h>

// The session bus and the desktop portal's name on it, for what asks the portal.
namespace Glassier::Platform {

inline constexpr const char* kPortal = "org.freedesktop.portal.Desktop";
inline constexpr const char* kPortalPath = "/org/freedesktop/portal/desktop";

struct BusUnref {
    void operator()(sd_bus* bus) const { sd_bus_flush_close_unref(bus); }
    void operator()(sd_bus_message* message) const { sd_bus_message_unref(message); }
};
using Bus = std::unique_ptr<sd_bus, BusUnref>;
using BusMessage = std::unique_ptr<sd_bus_message, BusUnref>;

struct BusErrorScope {
    sd_bus_error error{};
    ~BusErrorScope() { sd_bus_error_free(&error); }
};

//@own: a connection of the caller's own to the session bus
inline Bus OpenBus() {
    sd_bus* bus = nullptr;
    return Bus(sd_bus_open_user(&bus) < 0 ? nullptr : bus);
}

} // namespace Glassier::Platform
