#pragma once

// How a process reaches an overlay of another by its name: a socket of the person's session for each, which goes with the overlay.
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace Glassier::Platform {

struct OverlayCall {
    enum class Kind : std::uint32_t { Summon, Dismiss, PressedOutside } kind = Kind::Summon;
    std::int32_t what = 0;   // Summon's
};

class OverlayCalls {
public:
    // Null when another overlay has the name, or when there is no session folder.
    static std::unique_ptr<OverlayCalls> Listen(const std::wstring& name);
    ~OverlayCalls();
    OverlayCalls(const OverlayCalls&) = delete;
    OverlayCalls& operator=(const OverlayCalls&) = delete;
    int Descriptor() const { return socket_; }
    // The next that came, none when all were taken.
    std::optional<OverlayCall> Next();
    // Whether there is one of that name to tell.
    static bool Tell(const std::wstring& name, const OverlayCall& call);

private:
    OverlayCalls() = default;
    int socket_ = -1;
    std::string path_;
};

} // namespace Glassier::Platform
