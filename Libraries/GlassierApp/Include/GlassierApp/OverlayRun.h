#pragma once

#include <GlassierApp/App.h>

#include <Glassier/Window/OverlayHost.h>
#include <Glassier/Types.h>

#include <optional>
#include <string>

// How a surface over the desktop runs. A program leaves all of it as it is; a check says some of it.
namespace Glassier::App {

struct OverlayRun {
    std::optional<Appearance> theme;    // else the one that was chosen, else the system's
    std::optional<bool> live;           // else live; on a Windows where captures do not see a live one, still while somebody sees the screen from another computer
    std::optional<double> seconds;      // how long it runs, else until it ends by itself
    bool activates = true;              // for one that takes the focus

    // --dark or --light, --live or --still, --for <seconds>, --no-activate.
    static OverlayRun Of(const Arguments& arguments);
    Appearance Theme() const;
    bool StartsLive() const;
};

// The host's Run, live or still and as long as `run` says.
int RunOverlay(Platform::OverlayHost& host, const OverlayRun& run, std::string* error);

} // namespace Glassier::App
