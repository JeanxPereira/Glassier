#include <Glassier/Platform/DesktopPortal.h>
#include "Platform/Linux/PortalBus.h"
#include "Platform/UriList.h"
#include <Glassier/Platform/FileChooser.h>
#include <Glassier/Platform/OpenAddress.h>
#include <Glassier/Platform/ShareSheet.h>

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include <unistd.h>

namespace Glassier::Platform {

namespace {

constexpr const char* kPath = kPortalPath;
constexpr const char* kSettings = "org.freedesktop.portal.Settings";
constexpr std::uint64_t kSettingTimeout = 500'000;   // microseconds: a program's start does not wait longer on a desktop without a portal

using Message = BusMessage;
using ErrorScope = BusErrorScope;

//@own: a setting's reply; the older Read wraps its value in a second variant, which ReadOne does not
Message ReadSetting(sd_bus* bus, const char* space, const char* key) {
    sd_bus_message* made = nullptr;
    if (sd_bus_message_new_method_call(bus, &made, kPortal, kPath, kSettings, "ReadOne") < 0) return nullptr;
    const Message call(made);
    if (sd_bus_message_append(call.get(), "ss", space, key) < 0) return nullptr;
    ErrorScope scope;
    sd_bus_message* reply = nullptr;
    return Message(sd_bus_call(bus, call.get(), kSettingTimeout, &scope.error, &reply) < 0 ? nullptr : reply);
}

struct Answer {
    bool come = false;
    std::uint32_t code = 2;
    std::vector<std::string> uris;
};

//@own: a pattern for each extension, its letters in both cases
std::vector<std::string> GlobsOf(const std::vector<std::string>& extensions) {
    std::vector<std::string> globs;
    for (const std::string& extension : extensions) {
        std::string glob = "*.";
        for (const char c : extension) {
            if (c >= 'a' && c <= 'z') glob += {'[', c, static_cast<char>(c - 'a' + 'A'), ']'};
            else glob += c;
        }
        globs.push_back(std::move(glob));
    }
    if (globs.empty()) globs.emplace_back("*");
    return globs;
}

//@own: a request's Response: its code, 0 when the person chose, and the uris
int OnResponse(sd_bus_message* message, void* data, sd_bus_error*) {
    auto& answer = *static_cast<Answer*>(data);
    answer.come = true;
    if (sd_bus_message_read(message, "u", &answer.code) < 0 || sd_bus_message_enter_container(message, 'a', "{sv}") < 0) return 0;
    while (sd_bus_message_enter_container(message, 'e', "sv") > 0) {
        const char* key = nullptr;
        if (sd_bus_message_read(message, "s", &key) < 0) return 0;
        if (std::strcmp(key, "uris") == 0) {
            const char* uri = nullptr;
            if (sd_bus_message_enter_container(message, 'v', "as") < 0 || sd_bus_message_enter_container(message, 'a', "s") < 0) return 0;
            while (sd_bus_message_read(message, "s", &uri) > 0) answer.uris.emplace_back(uri);
            sd_bus_message_exit_container(message);
            sd_bus_message_exit_container(message);
        } else {
            sd_bus_message_skip(message, "v");
        }
        sd_bus_message_exit_container(message);
    }
    return 0;
}

// Nothing when it was cancelled, or failed with *error; without kinds it is for a folder.
//@own: one of the FileChooser portal's dialogs: the call, then its request's Response waited for
std::vector<std::filesystem::path> AskAll(const char* method, const char* title, const std::vector<FileKind>* kinds, const std::string* name, bool several, std::string* error) {
    const auto fail = [&](const char* what, int code, const sd_bus_error* why = nullptr) -> std::vector<std::filesystem::path> {
        if (error != nullptr) *error = std::string(what) + ": " + (why != nullptr && why->message != nullptr ? why->message : std::strerror(-code));
        return {};
    };
    const Bus bus = OpenBus();
    if (!bus) return fail("the session bus", -ENOTCONN);
    // The request's object is known before the call by the sender's name and a token, so its answer cannot come before it is listened to.
    static std::atomic<unsigned> serial{0};
    const std::string token = "glassier" + std::to_string(getpid()) + "x" + std::to_string(serial.fetch_add(1));
    const char* unique = nullptr;
    if (const int code = sd_bus_get_unique_name(bus.get(), &unique); code < 0) return fail("sd_bus_get_unique_name", code);
    std::string sender(unique + 1);
    for (char& c : sender)
        if (c == '.') c = '_';
    const std::string request = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
    Answer answer;
    if (const int code = sd_bus_match_signal(bus.get(), nullptr, kPortal, request.c_str(), "org.freedesktop.portal.Request", "Response", OnResponse, &answer); code < 0)
        return fail("sd_bus_match_signal", code);
    sd_bus_message* made = nullptr;
    int code = sd_bus_message_new_method_call(bus.get(), &made, kPortal, kPath, "org.freedesktop.portal.FileChooser", method);
    if (code < 0) return fail("sd_bus_message_new_method_call", code);
    const Message call(made);
    const auto put = [&](int result) {
        if (code >= 0) code = result;
    };
    put(sd_bus_message_append(call.get(), "ss", "", title));
    put(sd_bus_message_open_container(call.get(), 'a', "{sv}"));
    put(sd_bus_message_append(call.get(), "{sv}", "handle_token", "s", token.c_str()));
    if (name != nullptr) put(sd_bus_message_append(call.get(), "{sv}", "current_name", "s", name->c_str()));
    if (several) put(sd_bus_message_append(call.get(), "{sv}", "multiple", "b", 1));
    if (kinds == nullptr) {
        put(sd_bus_message_append(call.get(), "{sv}", "directory", "b", 1));
    } else {
        put(sd_bus_message_open_container(call.get(), 'e', "sv"));
        put(sd_bus_message_append(call.get(), "s", "filters"));
        put(sd_bus_message_open_container(call.get(), 'v', "a(sa(us))"));
        put(sd_bus_message_open_container(call.get(), 'a', "(sa(us))"));
        for (const FileKind& kind : *kinds) {
            put(sd_bus_message_open_container(call.get(), 'r', "sa(us)"));
            put(sd_bus_message_append(call.get(), "s", kind.name.c_str()));
            put(sd_bus_message_open_container(call.get(), 'a', "(us)"));
            for (const std::string& glob : GlobsOf(kind.extensions)) put(sd_bus_message_append(call.get(), "(us)", 0u, glob.c_str()));
            put(sd_bus_message_close_container(call.get()));
            put(sd_bus_message_close_container(call.get()));
        }
        for (int i = 0; i < 3; ++i) put(sd_bus_message_close_container(call.get()));
    }
    put(sd_bus_message_close_container(call.get()));
    if (code < 0) return fail("the file dialog's request", code);
    ErrorScope scope;
    if ((code = sd_bus_call(bus.get(), call.get(), 0, &scope.error, nullptr)) < 0) return fail("the desktop portal's file dialog", code, &scope.error);
    while (!answer.come) {
        if ((code = sd_bus_process(bus.get(), nullptr)) < 0) return fail("sd_bus_process", code);
        if (code == 0 && !answer.come && (code = sd_bus_wait(bus.get(), UINT64_MAX)) < 0 && code != -EINTR) return fail("sd_bus_wait", code);
    }
    if (answer.code == 1) return {};   // cancelled
    std::vector<std::filesystem::path> chosen;
    for (const std::string& uri : answer.uris)
        if (std::filesystem::path path = PathOfUri(uri); !path.empty()) chosen.push_back(std::move(path));
    if (answer.code == 0 && !chosen.empty()) return chosen;
    if (error != nullptr) *error = "the desktop portal's file dialog ended without a file";
    return {};
}

//@own: the dialog for one
std::optional<std::filesystem::path> Ask(const char* method, const char* title, const std::vector<FileKind>* kinds, const std::string* name, std::string* error) {
    const std::vector<std::filesystem::path> chosen = AskAll(method, title, kinds, name, false, error);
    return chosen.empty() ? std::nullopt : std::optional(chosen.front());
}

} // namespace

//@own: the Settings portal's colour scheme
std::optional<bool> PortalPrefersDark() {
    const Bus bus = OpenBus();
    const Message reply = bus ? ReadSetting(bus.get(), "org.freedesktop.appearance", "color-scheme") : nullptr;
    std::uint32_t scheme = 0;
    if (!reply || sd_bus_message_read(reply.get(), "v", "u", &scheme) < 0 || scheme == 0 || scheme > 2) return std::nullopt;
    return scheme == 1;
}

//@own: the Settings portal's animations
std::optional<bool> PortalAnimations() {
    const Bus bus = OpenBus();
    const Message reply = bus ? ReadSetting(bus.get(), "org.gnome.desktop.interface", "enable-animations") : nullptr;
    int enabled = 1;
    if (!reply || sd_bus_message_read(reply.get(), "v", "b", &enabled) < 0) return std::nullopt;
    return enabled != 0;
}

//@own: the open dialog
std::optional<std::filesystem::path> ChooseFile(const std::string& name, const std::vector<std::string>& extensions, std::string* error) {
    const std::vector<FileKind> kinds{{name, extensions}};
    return Ask("OpenFile", "Open", &kinds, nullptr, error);
}

//@own: the open dialog for several
std::vector<std::filesystem::path> ChooseFiles(const std::string& name, const std::vector<std::string>& extensions, std::string* error) {
    const std::vector<FileKind> kinds{{name, extensions}};
    return AskAll("OpenFile", "Open", &kinds, nullptr, true, error);
}

//@own: the image types LoadImageFile decodes here
std::optional<std::filesystem::path> ChooseImageFile(std::string* error) {
    return ChooseFile("Images", {"jpg", "jpeg", "png", "heic", "heif"}, error);
}

//@own: the open dialog for a folder
std::optional<std::filesystem::path> ChooseFolder(std::string* error) { return Ask("OpenFile", "Open", nullptr, nullptr, error); }

//@own: the save dialog, which asks before replacing a file
std::optional<std::filesystem::path> ChooseFileToSave(const std::string& name, const std::vector<FileKind>& kinds, std::string* error) {
    const std::vector<FileKind> any{{"*"}};
    std::optional<std::filesystem::path> chosen = Ask("SaveFile", "Save", kinds.empty() ? &any : &kinds, &name, error);
    if (chosen && !chosen->has_extension() && !kinds.empty() && !kinds.front().extensions.empty()) *chosen += "." + kinds.front().extensions.front();
    return chosen;
}

struct PortalSettingsWatch::Impl {
    std::function<void()> changed;
    Bus bus;
};

//@own: private constructor
PortalSettingsWatch::PortalSettingsWatch() : impl_(std::make_unique<Impl>()) {}

//@own: destructor defined where Impl is complete
PortalSettingsWatch::~PortalSettingsWatch() = default;

//@own: SettingChanged listened to on a connection of its own
std::unique_ptr<PortalSettingsWatch> PortalSettingsWatch::Create(std::function<void()> changed) {
    std::unique_ptr<PortalSettingsWatch> watch(new PortalSettingsWatch());
    watch->impl_->changed = std::move(changed);
    watch->impl_->bus = OpenBus();
    if (!watch->impl_->bus) return nullptr;
    const auto told = [](sd_bus_message*, void* data, sd_bus_error*) {
        static_cast<Impl*>(data)->changed();
        return 0;
    };
    if (sd_bus_match_signal(watch->impl_->bus.get(), nullptr, kPortal, kPath, kSettings, "SettingChanged", told, watch->impl_.get()) < 0) return nullptr;
    watch->Dispatch();
    return watch;
}

//@own: accessor
int PortalSettingsWatch::Descriptor() const { return sd_bus_get_fd(impl_->bus.get()); }

//@own: what has come handled
void PortalSettingsWatch::Dispatch() {
    while (sd_bus_process(impl_->bus.get(), nullptr) > 0) {}
}

//@own: org.freedesktop.portal.OpenURI, with no window named as its parent
bool OpenAddress(const std::string& address, std::string* error) {
    const auto failed = [error](const std::string& why) {
        if (error != nullptr) *error = why;
        return false;
    };
    if (!address.starts_with("https://") && !address.starts_with("http://")) return failed("the address is not http or https");
    const Bus bus = OpenBus();
    if (!bus) return failed("no session bus to open the address with");
    ErrorScope scope;
    const int code = sd_bus_call_method(bus.get(), kPortal, kPath, "org.freedesktop.portal.OpenURI", "OpenURI", &scope.error, nullptr, "ssa{sv}", "", address.c_str(), 0);
    return code >= 0 || failed("the desktop did not open the address: " + std::string(std::strerror(-code)));
}

//@own: the desktop portals have none
bool HasShareSheet() { return false; }
//@own: the desktop portals have none
void OpenShareSheet(SharedItems, std::function<void(std::string)> failed) {
    if (failed) failed("the desktop has no sheet to share with");
}

//@own: org.freedesktop.portal.Email, with no window named as its parent
bool ComposeMail(const std::string& subject, const std::string& text, std::string* error) {
    const auto failed = [error](const std::string& why) {
        if (error != nullptr) *error = why;
        return false;
    };
    const Bus bus = OpenBus();
    if (!bus) return failed("no session bus to write the message with");
    ErrorScope scope;
    const int code = sd_bus_call_method(bus.get(), kPortal, kPath, "org.freedesktop.portal.Email", "ComposeEmail", &scope.error, nullptr, "sa{sv}", "", 2, "subject", "s", subject.c_str(), "body", "s", text.c_str());
    return code >= 0 || failed("the desktop did not open a mail program: " + std::string(std::strerror(-code)));
}

} // namespace Glassier::Platform
