#pragma once

#include <functional>

// The message pump of a thread, shared by a window that runs alone and an EventLoop.
namespace Glassier::Platform {

// The messages of the thread until `ended`, asked between two of them, answers true.
void PumpUntil(const std::function<bool()>& ended);

} // namespace Glassier::Platform
