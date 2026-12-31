#include "Inotify.h"
#include "MenuChannel.h"

#include <GlassierApp/App.h>
#include <GlassierApp/MainMenu.h>

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include <sys/socket.h>
#include <sys/un.h>

// Every program over Glassier keeps its menus' text in a file of the session's own folder, named by its process and by the name its windows give
// themselves, which is all a compositor tells of a window; what is chosen in the bar comes to a socket beside it.
namespace Glassier::App {

using namespace MenuChannel;

namespace {

fs::path Own(std::string_view kind, bool named) {
    const fs::path folder = Folder();
    if (folder.empty()) return {};
    return folder / (std::string(kind) + std::to_string(getpid()) + (named ? "." + ExecutableFile().filename().string() : ""));
}

bool AddressOf(const fs::path& file, sockaddr_un& address) {
    address = {};
    address.sun_family = AF_UNIX;
    if (file.empty() || file.native().size() >= sizeof address.sun_path) return false;
    std::memcpy(address.sun_path, file.c_str(), file.native().size() + 1);
    return true;
}

void Choose(std::uint32_t process, std::size_t item) {
    sockaddr_un to;
    if (!AddressOf(Folder() / (std::string(kChoose) + std::to_string(process)), to)) return;
    const int from = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    const std::uint64_t number = item;
    sendto(from, &number, sizeof number, 0, reinterpret_cast<const sockaddr*>(&to), sizeof to);
    close(from);
}

} // namespace

struct MainMenu::State {
    std::mutex mutex;
    AppMenus app;
    fs::path menus, choose;
    int socket = -1;
    Event end;
    std::thread thread;

    // The text whole or as it was: written beside and put in its place.
    void Publish() const {
        if (menus.empty()) return;
        const fs::path beside = menus.parent_path() / ("new." + std::to_string(getpid()));
        std::error_code ignored;
        {
            std::ofstream out(beside, std::ios::binary | std::ios::trunc);
            out << WriteMenus(app);
            if (!out.flush()) return;
        }
        fs::rename(beside, menus, ignored);
    }
    void Listen() {
        for (;;) {
            pollfd files[] = {{end.File(), POLLIN, 0}, {socket, POLLIN, 0}};
            poll(files, 2, -1);
            if (files[0].revents != 0) return;
            std::uint64_t number = 0;
            if (recv(socket, &number, sizeof number, 0) != static_cast<ssize_t>(sizeof number)) continue;
            // Run with the menu let go of: what it does may set another.
            std::function<void()> action;
            {
                const std::lock_guard<std::mutex> lock(mutex);
                if (const Components::MenuItem* const item = ItemAt(app, static_cast<std::size_t>(number)); item != nullptr && item->enabled) action = item->action;
            }
            if (action) action();
        }
    }
};

MainMenu::MainMenu(AppMenus app) : state_(std::make_unique<State>()) {
    State& state = *state_;
    state.app = std::move(app);
    state.menus = Own(kMenus, true), state.choose = Own(kChoose, false);
    sockaddr_un here;
    if (!AddressOf(state.choose, here)) {
        state.menus.clear();
        return;
    }
    state.socket = socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
    unlink(state.choose.c_str());
    if (bind(state.socket, reinterpret_cast<const sockaddr*>(&here), sizeof here) != 0) {
        state.menus.clear();
        return;
    }
    state.thread = std::thread([&state] { state.Listen(); });
    state.Publish();
}

MainMenu::~MainMenu() {
    state_->end.Set();
    if (state_->thread.joinable()) state_->thread.join();
    if (state_->socket >= 0) close(state_->socket);
    if (state_->menus.empty()) return;
    unlink(state_->menus.c_str()), unlink(state_->choose.c_str());
}

void MainMenu::Set(AppMenus app) {
    const std::lock_guard<std::mutex> lock(state_->mutex);
    state_->app = std::move(app);
    state_->Publish();
}

AccessoryProgram::AccessoryProgram() {
    if (const fs::path mark = Own(kAccessory, true); !mark.empty()) std::ofstream(mark).flush();
}
AccessoryProgram::~AccessoryProgram() {
    if (const fs::path mark = Own(kAccessory, true); !mark.empty()) unlink(mark.c_str());
}

std::optional<AppMenus> MenusOfProcess(std::uint32_t process) {
    for (const Published& one : AllOf(kMenus)) {
        if (one.process != static_cast<pid_t>(process)) continue;
        std::ifstream in(one.file, std::ios::binary);
        return ReadMenus(std::string(std::istreambuf_iterator<char>(in), {}), [process](std::size_t item) { Choose(process, item); });
    }
    return std::nullopt;
}

} // namespace Glassier::App
