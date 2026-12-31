#include "../OverlayLive.h"

#include <GlassierApp/RemoteView.h>

#include <Glassier/Window/ScreenCapture.h>

namespace Glassier::App {

bool LiveIsSeen() { return Platform::ScreenCapture::LeavesOut() || !ScreenSeenRemotely(); }

std::shared_ptr<void> FollowViewers(Platform::OverlayHost& host) {
    if (Platform::ScreenCapture::LeavesOut()) return nullptr;
    return std::make_shared<RemoteViewWatcher>([&host](bool seen) { host.SetLive(!seen); });
}

} // namespace Glassier::App
