#pragma once

#include <Glassier/Components/Menu.h>
#include <Glassier/Window/Tiling.h>

#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// The menu of the zoom button (-[NSWindow _windowTilingMenu]; Notes: AppKit\ZoomButtonMenu26B131.md), its titles AppKit's.
namespace Glassier::App {

struct ZoomMenuActions {
    bool inFullScreen = false;
    std::function<void(Window::TilingPosition)> tile;
    std::function<bool(Window::TilingPosition)> tiles;   // whether a position can be asked for now
    std::function<void()> fullScreen;
};

// Nothing, and *error, when AppKit's titles are not among the assets. Left out: tiles inside a full-screen space (Left and Right of Screen,
// and a tile's own items), which Windows has none of, and the items of other displays and of Stage Manager's sets.
std::optional<std::vector<Components::MenuItem>> ZoomMenu(const std::filesystem::path& assets, const ZoomMenuActions& actions, std::string* error);

} // namespace Glassier::App
