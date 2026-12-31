#pragma once

#include <Glassier/Components/Menu.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// What a program puts in the main menu beside the standard items: SwiftUI's CommandMenu and CommandGroup. Each item's keys are live in the
// program's windows whether a menu bar is there to show them or not, after those of the window's own views.
//
//     options.commands = [state] {
//         return Commands{.menus = {{"Note", {{.title = "Pin", .shortcut = {{Key::P}}, .action = [state] { state->Pin(); }}}}}};
//     };
namespace Glassier::App {

// The places of the standard menus, in their order: a menu without anything in its places is not there (View always is).
enum class CommandPlacement : std::uint8_t {
    AppInfo, AppSettings, SystemServices, AppVisibility, AppTermination,   // the program's own menu
    NewItem, SaveItem, ImportExport, PrintItem,                            // File
    UndoRedo, Pasteboard, TextEditing,                                     // Edit
    TextFormatting,                                                        // Format
    Toolbar, Sidebar,                                                      // View
    WindowSize, WindowList, WindowArrangement,                             // Window
    Help,
};

// A menu of the program's own, between View and Window.
struct CommandMenu {
    std::string title;
    std::vector<Components::MenuItem> items;
};

// Items of one of the standard places: after what is there, before it, or in place of it.
struct CommandGroup {
    enum class Way : std::uint8_t { After, Before, Replacing };
    CommandPlacement placement = CommandPlacement::NewItem;
    std::vector<Components::MenuItem> items;
    Way way = Way::After;
};

struct Commands {
    std::vector<CommandMenu> menus = {};
    std::vector<CommandGroup> groups = {};
};

// Asked on the program's thread whenever the menus are made and when keys are pressed, so that a title or an item's `enabled` is the present
// one. The actions run on that thread too.
using CommandsBuilder = std::function<Commands()>;

} // namespace Glassier::App
