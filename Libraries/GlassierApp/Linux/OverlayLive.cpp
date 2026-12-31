#include "../OverlayLive.h"

namespace Glassier::App {

// An overlay is a surface like any other there: every capture has it.
bool LiveIsSeen() { return true; }

std::shared_ptr<void> FollowViewers(Platform::OverlayHost&) { return nullptr; }

} // namespace Glassier::App
