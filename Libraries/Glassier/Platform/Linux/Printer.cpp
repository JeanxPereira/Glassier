#include <Glassier/Platform/Printer.h>

#include "Platform/Linux/PortalBus.h"
#include "Platform/PdfPages.h"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <utility>

#include <sys/mman.h>
#include <unistd.h>

namespace Glassier::Platform {

namespace {

constexpr const char* kPrint = "org.freedesktop.portal.Print";

struct Response {
    bool come = false;
    std::uint32_t code = 2;
    std::uint32_t token = 0;
    PageSetup setup;
};

//@own: each entry of a dictionary of variants, read or skipped by `take`
void EachEntry(sd_bus_message* message, const std::function<bool(const std::string&)>& take) {
    if (sd_bus_message_enter_container(message, 'a', "{sv}") < 0) return;
    while (sd_bus_message_enter_container(message, 'e', "sv") > 0) {
        const char* key = nullptr;
        if (sd_bus_message_read(message, "s", &key) < 0) return;
        if (!take(key)) sd_bus_message_skip(message, "v");
        sd_bus_message_exit_container(message);
    }
    sd_bus_message_exit_container(message);
}

//@own: a request's Response: its code, and what PreparePrint tells of the paper
int OnResponse(sd_bus_message* message, void* data, sd_bus_error*) {
    auto& response = *static_cast<Response*>(data);
    response.come = true;
    if (sd_bus_message_read(message, "u", &response.code) < 0) return 0;
    EachEntry(message, [&](const std::string& key) {
        if (key == "token") return sd_bus_message_read(message, "v", "u", &response.token) >= 0;
        if (key != "page-setup") return false;
        if (sd_bus_message_enter_container(message, 'v', "a{sv}") < 0) return false;
        PageSetup& setup = response.setup;
        EachEntry(message, [&](const std::string& name) {
            const std::pair<const char*, double*> lengths[] = {{"Width", &setup.width}, {"Height", &setup.height}, {"MarginTop", &setup.top}, {"MarginLeft", &setup.left}, {"MarginBottom", &setup.bottom}, {"MarginRight", &setup.right}};
            for (const auto& [length, value] : lengths)
                if (name == length) return sd_bus_message_read(message, "v", "d", value) >= 0;
            const char* turned = nullptr;
            if (name != "Orientation" || sd_bus_message_read(message, "v", "s", &turned) < 0) return false;
            setup.landscape = std::strstr(turned, "landscape") != nullptr;
            return true;
        });
        sd_bus_message_exit_container(message);
        return true;
    });
    return 0;
}

// The request's object is known before the call by the sender's name and a token, so its answer cannot come before it is listened to.
//@own: a call of the Print portal and its Response waited for; none and *error when it failed
std::optional<Response> Ask(const char* method, const std::string& title, const std::function<int(sd_bus_message*)>& arguments, const std::function<int(sd_bus_message*)>& options, std::string* error) {
    const auto fail = [&](const char* what, int code, const sd_bus_error* why = nullptr) -> std::optional<Response> {
        if (error != nullptr) *error = std::string(what) + ": " + (why != nullptr && why->message != nullptr ? why->message : std::strerror(-code));
        return std::nullopt;
    };
    const Bus bus = OpenBus();
    if (!bus) return fail("the session bus", -ENOTCONN);
    static std::atomic<unsigned> serial{0};
    const std::string token = "glassierprint" + std::to_string(getpid()) + "x" + std::to_string(serial.fetch_add(1));
    const char* unique = nullptr;
    int code = sd_bus_get_unique_name(bus.get(), &unique);
    if (code < 0) return fail("sd_bus_get_unique_name", code);
    std::string sender(unique + 1);
    for (char& c : sender)
        if (c == '.') c = '_';
    Response response;
    code = sd_bus_match_signal(bus.get(), nullptr, kPortal, ("/org/freedesktop/portal/desktop/request/" + sender + "/" + token).c_str(), "org.freedesktop.portal.Request", "Response", OnResponse, &response);
    if (code < 0) return fail("sd_bus_match_signal", code);
    sd_bus_message* made = nullptr;
    if ((code = sd_bus_message_new_method_call(bus.get(), &made, kPortal, kPortalPath, kPrint, method)) < 0) return fail("sd_bus_message_new_method_call", code);
    const BusMessage call(made);
    const auto put = [&](int result) {
        if (code >= 0) code = result;
    };
    put(sd_bus_message_append(call.get(), "ss", "", title.c_str()));
    put(arguments(call.get()));
    put(sd_bus_message_open_container(call.get(), 'a', "{sv}"));
    put(sd_bus_message_append(call.get(), "{sv}", "handle_token", "s", token.c_str()));
    put(options(call.get()));
    put(sd_bus_message_close_container(call.get()));
    if (code < 0) return fail("the print dialog's request", code);
    BusErrorScope scope;
    if ((code = sd_bus_call(bus.get(), call.get(), 0, &scope.error, nullptr)) < 0) return fail("the desktop portal's print dialog", code, &scope.error);
    while (!response.come) {
        if ((code = sd_bus_process(bus.get(), nullptr)) < 0) return fail("sd_bus_process", code);
        if (code == 0 && !response.come && (code = sd_bus_wait(bus.get(), UINT64_MAX)) < 0 && code != -EINTR) return fail("sd_bus_wait", code);
    }
    return response;
}

//@own: a file's bytes in memory for the portal, from its start; -1 when there is no room
int Descriptor(const std::string& bytes) {
    const int file = memfd_create("print.pdf", MFD_CLOEXEC);
    if (file < 0) return -1;
    for (std::size_t written = 0; written < bytes.size();) {
        const ssize_t some = write(file, bytes.data() + written, bytes.size() - written);
        if (some < 0 && errno == EINTR) continue;
        if (some <= 0) return close(file), -1;
        written += static_cast<std::size_t>(some);
    }
    lseek(file, 0, SEEK_SET);
    return file;
}

//@own: the pages to the portal's printer of a token
bool PrintPdf(std::uint32_t token, const std::string& title, const std::string& pdf, std::string* error) {
    const auto fail = [error](const char* why) {
        if (error != nullptr) *error = why;
        return false;
    };
    const int descriptor = Descriptor(pdf);
    if (descriptor < 0) return fail("no memory for the printed pages");
    const std::optional<Response> response = Ask("Print", title, [&](sd_bus_message* call) { return sd_bus_message_append(call, "h", descriptor); },
                                                 [&](sd_bus_message* call) { return sd_bus_message_append(call, "{sv}", "token", "u", token); }, error);
    close(descriptor);
    return response && (response->code == 0 || fail("the desktop did not print the pages"));
}

} // namespace

//@own: PreparePrint, whose token the pages are printed with
std::unique_ptr<Printer> Printer::Choose(const std::string& title, bool landscape, std::string* error) {
    const auto dictionaries = [&](sd_bus_message* call) {
        const char* const turned = landscape ? "landscape" : "portrait";
        const int settings = sd_bus_message_append(call, "a{sv}", 1, "orientation", "s", turned);
        return settings < 0 ? settings : sd_bus_message_append(call, "a{sv}", 1, "Orientation", "s", turned);
    };
    const std::optional<Response> response = Ask("PreparePrint", title, dictionaries, [](sd_bus_message*) { return 0; }, error);
    if (!response || response->code != 0) {
        if (response && response->code != 1 && error != nullptr) *error = "the desktop portal's print dialog ended without a printer";
        return nullptr;
    }
    return std::make_unique<PdfPrinter>(response->setup, [token = response->token](const std::string& named, const std::string& pdf, std::string* why) { return PrintPdf(token, named, pdf, why); });
}

//@own: see PdfFile
std::unique_ptr<Printer> Printer::ToFile(const std::filesystem::path& pdf, bool landscape, std::string*) { return PdfFile(pdf, landscape); }

} // namespace Glassier::Platform
