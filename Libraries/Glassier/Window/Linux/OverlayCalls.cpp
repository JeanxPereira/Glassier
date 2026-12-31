#include "OverlayCalls.h"

#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <utility>

#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

namespace Glassier::Platform {

namespace {

//@own: the address of an overlay's name; none without a session folder, or when it is too long for one
std::optional<sockaddr_un> AddressOf(const std::wstring& name) {
    const char* const folder = std::getenv("XDG_RUNTIME_DIR");
    if (folder == nullptr || folder[0] != '/' || name.empty() || name.find(L'/') != std::wstring::npos) return std::nullopt;
    const std::string path = (std::filesystem::path(folder) / ("glassier-" + std::filesystem::path(name).string())).string();
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    if (path.size() >= sizeof address.sun_path) return std::nullopt;
    std::memcpy(address.sun_path, path.c_str(), path.size() + 1);
    return address;
}

//@own: a socket for whole messages that waits for nothing
int MakeSocket() { return socket(AF_UNIX, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0); }

//@own: whether somebody listens at an address
bool Answers(const sockaddr_un& address) {
    const int file = MakeSocket();
    const bool there = file >= 0 && connect(file, reinterpret_cast<const sockaddr*>(&address), sizeof address) == 0;
    if (file >= 0) close(file);
    return there;
}

} // namespace

//@own: the name's socket, in the place of one that a process left behind
std::unique_ptr<OverlayCalls> OverlayCalls::Listen(const std::wstring& name) {
    const std::optional<sockaddr_un> address = AddressOf(name);
    if (!address || Answers(*address)) return nullptr;
    unlink(address->sun_path);
    std::unique_ptr<OverlayCalls> calls(new OverlayCalls());
    calls->socket_ = MakeSocket();
    if (calls->socket_ < 0 || bind(calls->socket_, reinterpret_cast<const sockaddr*>(&*address), sizeof *address) < 0) return nullptr;
    calls->path_ = address->sun_path;
    return calls;
}

//@own: the name free again
OverlayCalls::~OverlayCalls() {
    if (!path_.empty()) unlink(path_.c_str());
    if (socket_ >= 0) close(socket_);
}

//@own: a message of another size is no call
std::optional<OverlayCall> OverlayCalls::Next() {
    OverlayCall call;
    ssize_t got = 0;
    while ((got = recv(socket_, &call, sizeof call, 0)) >= 0)
        if (got == static_cast<ssize_t>(sizeof call) && call.kind <= OverlayCall::Kind::PressedOutside) return call;
    return std::nullopt;
}

//@own: see the header
bool OverlayCalls::Tell(const std::wstring& name, const OverlayCall& call) {
    const std::optional<sockaddr_un> address = AddressOf(name);
    const int file = address ? MakeSocket() : -1;
    if (file < 0) return false;
    const bool told = sendto(file, &call, sizeof call, MSG_NOSIGNAL, reinterpret_cast<const sockaddr*>(&*address), sizeof *address) == static_cast<ssize_t>(sizeof call);
    close(file);
    return told;
}

} // namespace Glassier::Platform
