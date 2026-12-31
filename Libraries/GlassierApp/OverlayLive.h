#pragma once

#include <Glassier/Window/OverlayHost.h>

#include <memory>

namespace Glassier::App {

// Whether everybody who sees the screen sees an overlay that follows the desktop.
bool LiveIsSeen();

// Keeps the overlay still while somebody would not see it live, for as long as what it returns is held; nothing when that never happens.
std::shared_ptr<void> FollowViewers(Platform::OverlayHost& host);

} // namespace Glassier::App
