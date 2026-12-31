#include "OverlayLive.h"

#include <GlassierApp/OverlayRun.h>
#include <GlassierApp/Theme.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <stop_token>
#include <thread>

namespace Glassier::App {

OverlayRun OverlayRun::Of(const Arguments& arguments) {
    OverlayRun run;
    if (arguments.Has("--dark") || arguments.Has("--light")) run.theme = arguments.Theme();
    if (arguments.Has("--live") || arguments.Has("--still")) run.live = arguments.Has("--live");
    if (const auto seconds = arguments.Value("--for")) run.seconds = std::stod(*seconds);
    run.activates = !arguments.Has("--no-activate");
    return run;
}

Appearance OverlayRun::Theme() const { return theme ? *theme : SavedAppearance().value_or(SystemAppearance()); }

bool OverlayRun::StartsLive() const { return live ? *live : LiveIsSeen(); }

int RunOverlay(Platform::OverlayHost& host, const OverlayRun& run, std::string* error) {
    const std::shared_ptr<void> viewers = run.live ? nullptr : FollowViewers(host);
    std::jthread ends;
    if (run.seconds)
        ends = std::jthread([&host, seconds = *run.seconds](std::stop_token stop) {
            std::mutex mutex;
            std::condition_variable_any waits;
            std::unique_lock<std::mutex> lock(mutex);
            if (!waits.wait_for(lock, stop, std::chrono::duration<double>(seconds), [] { return false; }) && !stop.stop_requested()) host.Close();
        });
    return host.Run(error);
}

} // namespace Glassier::App
