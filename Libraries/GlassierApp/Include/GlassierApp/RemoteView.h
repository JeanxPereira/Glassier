#pragma once

#include <functional>
#include <memory>

// Whether somebody sees this screen from another computer. Remote access shows the screen by capturing it, and on a Windows without
// ScreenCapture::LeavesOut an overlay that follows the desktop is out of every capture: it has to stand still over a picture for them to see it.
namespace Glassier::App {

// A Remote Desktop session, or a connection in RustDesk. What AnyDesk and Sunshine show of one that is open is not known (seam RemoteViewOthers).
bool ScreenSeenRemotely();

// Tells when that changes, from a thread of its own that looks every two seconds.
class RemoteViewWatcher {
public:
    explicit RemoteViewWatcher(std::function<void(bool seen)> changed);
    ~RemoteViewWatcher();
    RemoteViewWatcher(const RemoteViewWatcher&) = delete;
    RemoteViewWatcher& operator=(const RemoteViewWatcher&) = delete;

private:
    struct State;
    std::unique_ptr<State> state_;
};

} // namespace Glassier::App
