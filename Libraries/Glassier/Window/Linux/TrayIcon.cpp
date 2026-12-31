#include "Window/Linux/EventLoop.h"

#include <Glassier/Window/TrayIcon.h>

#include <systemd/sd-bus.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <ctime>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// org.kde.StatusNotifierItem, as freedesktop.org's StatusNotifierItem says it: an object of the program's own on the session bus, told to the
// watcher, which the desktop's bar reads and calls.
namespace Glassier::Platform {

namespace {

constexpr const char* kPath = "/StatusNotifierItem";
constexpr const char* kInterface = "org.kde.StatusNotifierItem";
constexpr const char* kWatcher = "org.kde.StatusNotifierWatcher";
constexpr int kSides[] = {16, 22, 24, 32, 48};   // the bars' sizes; each takes the nearest and scales it

} // namespace

struct TrayIcon::Impl final : LoopSource {
    Options options;
    sd_bus* bus = nullptr;
    std::string name;
    bool lost = false;

    //@own: the connection, and with it the item
    ~Impl() override {
        if (bus != nullptr) sd_bus_flush_close_unref(bus);
    }

    //@own: the item told to the watcher, when there is one
    void Register() {
        sd_bus_call_method_async(bus, nullptr, kWatcher, "/StatusNotifierWatcher", kWatcher, "RegisterStatusNotifierItem", nullptr, nullptr, "s", name.c_str());
    }

    //@own: a press of any kind; where it was is not told by every bar, and then as the corner
    static int Pressed(sd_bus_message* call, void* data, sd_bus_error*) {
        auto& self = *static_cast<Impl*>(data);
        if (self.options.pressed) self.options.pressed(std::nullopt);
        return sd_bus_reply_method_return(call, "");
    }
    //@own: the wheel over it says nothing
    static int Scrolled(sd_bus_message* call, void*, sd_bus_error*) { return sd_bus_reply_method_return(call, ""); }

    //@own: the texts and the flags
    static int Property(sd_bus*, const char*, const char*, const char* property, sd_bus_message* reply, void* data, sd_bus_error*) {
        const auto& self = *static_cast<const Impl*>(data);
        const std::string_view asked = property;
        if (asked == "ItemIsMenu") return sd_bus_message_append(reply, "b", 0);
        if (asked == "WindowId") return sd_bus_message_append(reply, "i", 0);
        if (asked == "Menu") return sd_bus_message_append(reply, "o", "/NO_DBUSMENU");
        if (asked == "ToolTip") return sd_bus_message_append(reply, "(sa(iiay)ss)", "", 0, self.options.title.c_str(), "");
        const char* const text = asked == "Category" ? "ApplicationStatus" : asked == "Id" ? self.options.id.c_str() : asked == "Title" ? self.options.title.c_str() : asked == "Status" ? "Active" : "";
        return sd_bus_message_append(reply, "s", text);
    }

    // ARGB, straight alpha, in the network's order.
    //@own: the picture at the sizes the bars have
    static int Pixmaps(sd_bus*, const char*, const char*, const char* property, sd_bus_message* reply, void* data, sd_bus_error*) {
        const auto& self = *static_cast<const Impl*>(data);
        int code = sd_bus_message_open_container(reply, 'a', "(iiay)");
        const auto put = [&](int result) {
            if (code >= 0) code = result;
        };
        if (std::strcmp(property, "IconPixmap") == 0 && self.options.picture)
            for (const int side : kSides) {
                const Image picture = self.options.picture(side, std::nullopt);
                std::vector<std::uint8_t> bytes(static_cast<std::size_t>(picture.width) * picture.height * 4);
                const auto byte = [](float value) { return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
                for (std::size_t i = 0; i + 3 < bytes.size(); i += 4) {
                    const float* const from = &picture.rgba[i];
                    const float over = from[3] > 0.0f ? 1.0f / from[3] : 0.0f;
                    bytes[i] = byte(from[3]), bytes[i + 1] = byte(from[0] * over), bytes[i + 2] = byte(from[1] * over), bytes[i + 3] = byte(from[2] * over);
                }
                put(sd_bus_message_open_container(reply, 'r', "iiay"));
                put(sd_bus_message_append(reply, "ii", picture.width, picture.height));
                put(sd_bus_message_append_array(reply, 'y', bytes.data(), bytes.size()));
                put(sd_bus_message_close_container(reply));
            }
        put(sd_bus_message_close_container(reply));
        return code;
    }

    //@own: a watcher came: the bar was started again
    static int Owner(sd_bus_message* message, void* data, sd_bus_error*) {
        const char *of = nullptr, *before = nullptr, *now = nullptr;
        if (sd_bus_message_read(message, "sss", &of, &before, &now) >= 0 && now != nullptr && *now != '\0') static_cast<Impl*>(data)->Register();
        return 0;
    }

    //@own: the object, its name on the bus and the watcher told
    bool Open(std::string* error) {
        static constexpr sd_bus_vtable kItem[] = {
            SD_BUS_VTABLE_START(0),
            SD_BUS_PROPERTY("Category", "s", Property, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("Id", "s", Property, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("Title", "s", Property, 0, 0),
            SD_BUS_PROPERTY("Status", "s", Property, 0, 0),
            SD_BUS_PROPERTY("WindowId", "i", Property, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("IconName", "s", Property, 0, 0),
            SD_BUS_PROPERTY("IconPixmap", "a(iiay)", Pixmaps, 0, 0),
            SD_BUS_PROPERTY("OverlayIconName", "s", Property, 0, 0),
            SD_BUS_PROPERTY("OverlayIconPixmap", "a(iiay)", Pixmaps, 0, 0),
            SD_BUS_PROPERTY("AttentionIconName", "s", Property, 0, 0),
            SD_BUS_PROPERTY("AttentionIconPixmap", "a(iiay)", Pixmaps, 0, 0),
            SD_BUS_PROPERTY("AttentionMovieName", "s", Property, 0, 0),
            SD_BUS_PROPERTY("ToolTip", "(sa(iiay)ss)", Property, 0, 0),
            SD_BUS_PROPERTY("ItemIsMenu", "b", Property, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_PROPERTY("Menu", "o", Property, 0, SD_BUS_VTABLE_PROPERTY_CONST),
            SD_BUS_METHOD("Activate", "ii", "", Pressed, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("SecondaryActivate", "ii", "", Pressed, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("ContextMenu", "ii", "", Pressed, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_METHOD("Scroll", "is", "", Scrolled, SD_BUS_VTABLE_UNPRIVILEGED),
            SD_BUS_SIGNAL("NewTitle", "", 0),
            SD_BUS_SIGNAL("NewIcon", "", 0),
            SD_BUS_SIGNAL("NewToolTip", "", 0),
            SD_BUS_SIGNAL("NewStatus", "s", 0),
            SD_BUS_VTABLE_END,
        };
        static std::atomic<unsigned> serial{0};
        name = std::string(kInterface) + "-" + std::to_string(getpid()) + "-" + std::to_string(serial.fetch_add(1) + 1);
        const auto good = [&](int code, const char* call) {
            if (code >= 0) return true;
            if (error != nullptr) *error = std::string("the tray icon: ") + call + ": " + std::strerror(-code);
            return false;
        };
        const std::string owner = std::string("type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='") + kWatcher + "'";
        if (!good(sd_bus_open_user(&bus), "the session bus") || !good(sd_bus_add_object_vtable(bus, nullptr, kPath, kInterface, kItem, this), "sd_bus_add_object_vtable") ||
            !good(sd_bus_request_name(bus, name.c_str(), 0), "sd_bus_request_name") || !good(sd_bus_add_match(bus, nullptr, owner.c_str(), Owner, this), "sd_bus_add_match"))
            return false;
        Register();
        return true;
    }

    //@own: a change told to the bars
    void Tell(const char* signal) {
        if (bus != nullptr) sd_bus_emit_signal(bus, kPath, kInterface, signal, "");
    }

    //@own: what came, answered
    void Work() override {
        int code = 0;
        while ((code = sd_bus_process(bus, nullptr)) > 0) {}
        if (code < 0) lost = true;
    }
    //@own: the session's bus is gone
    bool Ended() const override { return lost; }
    //@own: its file, and until when
    int Prepare(std::vector<pollfd>& files) override {
        const int events = sd_bus_get_events(bus);
        files.push_back({sd_bus_get_fd(bus), static_cast<short>(events < 0 ? POLLIN : events), 0});
        std::uint64_t until = 0;
        if (sd_bus_get_timeout(bus, &until) < 0 || until == UINT64_MAX) return -1;
        timespec now{};
        clock_gettime(CLOCK_MONOTONIC, &now);
        const std::uint64_t at = static_cast<std::uint64_t>(now.tv_sec) * 1000000u + static_cast<std::uint64_t>(now.tv_nsec) / 1000u;
        return until <= at ? 0 : static_cast<int>(std::min<std::uint64_t>((until - at + 999u) / 1000u, 86400000u));
    }
    //@own: the next Work takes what came
    void Answer(std::span<const pollfd>) override {}
};

//@own: defined where Impl is complete
TrayIcon::TrayIcon() : impl_(std::make_unique<Impl>()) {}
//@own: it leaves the bar
TrayIcon::~TrayIcon() = default;

//@own: see the header
std::unique_ptr<TrayIcon> TrayIcon::Create(Options options, std::string* error) {
    std::unique_ptr<TrayIcon> tray(new TrayIcon());
    tray->impl_->options = std::move(options);
    return tray->impl_->Open(error) ? std::move(tray) : nullptr;
}

//@own: see the header
void TrayIcon::Update() { impl_->Tell("NewIcon"); }
//@own: see the header
void TrayIcon::SetTitle(std::string title) {
    impl_->options.title = std::move(title);
    impl_->Tell("NewTitle"), impl_->Tell("NewToolTip");
}
//@own: no bar tells it
std::optional<Rect> TrayIcon::Frame() const { return std::nullopt; }

} // namespace Glassier::Platform
