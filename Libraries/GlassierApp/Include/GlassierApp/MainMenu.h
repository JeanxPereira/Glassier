#pragma once

#include <GlassierApp/Commands.h>

#include <Glassier/Components/Menu.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A program's main menu, handed to whoever draws the menu bar: macOS's programs push theirs to MenuBarAgent, which draws the titles of the
// one in front and sends back what was chosen. Here a program publishes its menu under its process, and the bar finds the front one's.
namespace Glassier::App {

struct AppMenus {
    struct Menu {
        std::string title;
        std::vector<Components::MenuItem> items;
        std::function<std::vector<Components::MenuItem>()> refresh = {};   // the items as they are now, asked for when the menu opens
    };
    std::vector<Menu> menus;   // the app's own first, named as the app
};

// The menus as text for another process (a property list). An item is known by its place, counted through every menu and submenu in order.
std::string WriteMenus(const AppMenus& app);
// The menus of such a text, each item's action `choose` with its number; none when it is not one.
std::optional<AppMenus> ReadMenus(std::string_view text, std::function<void(std::size_t item)> choose);
// The item of a number; null past the last.
const Components::MenuItem* ItemAt(const AppMenus& app, std::size_t item);

// What the standard menus of a program with one window do; an item without its action is shown and not live, as one no responder takes.
struct StandardActions {
    std::function<void()> settings;   // without it there is no Settings item, as without a Settings scene
    std::function<void()> newWindow;   // a scene that has many windows (a WindowGroup)
    std::function<void()> close, minimize, zoom, fullScreen, front, quit;
    bool inFullScreen = false;
};
// The menus SwiftUI gives a program (Notes: SwiftUI\DefaultMainMenu26B131.md) with what it writes in them, in the person's language; none with *error when a table is missing.
//
// Seams: MenuAlternates (the items the Option key swaps in), MenuGlobeKey (Enter Full Screen's key is drawn with none), MenuWindowTiling
// (AppKit's Fill, Center, Move & Resize, Full Screen Tile and the list of windows), MenuTextInput (AutoFill, Dictation, Emoji & Symbols,
// Writing Tools). Not live for want of what they open or do here: About, Services, Hide, Hide Others, Show All, the Edit menu, Help.
std::optional<AppMenus> StandardMenus(const std::filesystem::path& assets, const std::string& program, const StandardActions& actions, std::string* error,
                                      const Commands& commands = {});

// This process's menu, published while the object lives. The actions run on a thread of its own, never on the window's.
class MainMenu {
public:
    explicit MainMenu(AppMenus app);
    ~MainMenu();
    MainMenu(const MainMenu&) = delete;
    MainMenu& operator=(const MainMenu&) = delete;
    // Another menu in its place. Any thread, an action of the menu's own included.
    void Set(AppMenus app);

private:
    struct State;
    std::unique_ptr<State> state_;
};

// While it lives this process is one without a menu bar of its own (macOS's LSUIElement): in front, the bar keeps the menus of the program before.
class AccessoryProgram {
public:
    AccessoryProgram();
    ~AccessoryProgram();
    AccessoryProgram(const AccessoryProgram&) = delete;
    AccessoryProgram& operator=(const AccessoryProgram&) = delete;

private:
    [[maybe_unused]] void* mark_ = nullptr;
};

// The menus a process publishes, their actions run there; none when it publishes none.
std::optional<AppMenus> MenusOfProcess(std::uint32_t process);

} // namespace Glassier::App
