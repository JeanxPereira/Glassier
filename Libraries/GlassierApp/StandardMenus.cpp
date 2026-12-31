#include <GlassierApp/MainMenu.h>

#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Symbol/Name.h>

#include <algorithm>
#include <iterator>
#include <map>
#include <memory>
#include <string_view>
#include <utility>

namespace Glassier::App {

namespace {

using Components::MenuItem;
using Place = CommandPlacement;

struct Template {
    const char* title;   // null for the program's own
    std::vector<Place> places;
};

// The menus before the program's own ones, then those after them.
//@re D SwiftUI SwiftUI._ResolvedCommands.mainMenuItems
const std::vector<Template> kBefore = {
    {nullptr, {Place::AppInfo, Place::AppSettings, Place::SystemServices, Place::AppVisibility, Place::AppTermination}},
    {"File", {Place::NewItem, Place::SaveItem, Place::ImportExport, Place::PrintItem}},
    {"Edit", {Place::UndoRedo, Place::Pasteboard, Place::TextEditing}},
    {"Format", {Place::TextFormatting}},
    {"View", {Place::Toolbar, Place::Sidebar}},
};
//@re D SwiftUI SwiftUI._ResolvedCommands.mainMenuItems
const std::vector<Template> kAfter = {
    {"Window", {Place::WindowSize, Place::WindowList, Place::WindowArrangement}},
    {"Help", {Place::Help}},
};

//@own: whether the program writes something in a place
bool Writes(const Commands& commands, Place place) {
    return std::ranges::any_of(commands.groups, [&](const CommandGroup& group) { return group.placement == place && !group.items.empty(); });
}

} // namespace

//@own: the standard items in their places, with the program's
std::optional<AppMenus> StandardMenus(const std::filesystem::path& assets, const std::string& program, const StandardActions& actions, std::string* error, const Commands& commands) {
    const std::unique_ptr<Asset::Bundle> swiftUI = Asset::Bundle::Open(Asset::SwiftUIFramework(assets), error);
    const std::unique_ptr<Asset::Bundle> appKit = swiftUI ? Asset::Bundle::Open(Asset::AppKitFramework(assets), error) : nullptr;
    if (!appKit) return std::nullopt;
    const auto words = [&](const char* key) { return swiftUI->Localized(key, {}, "MainMenu").text; };
    const Asset::FormatArgument name = program;
    const auto named = [&](const char* key) { return Asset::Format(swiftUI->Localized(key, {}, "MainMenu"), {&name, 1}); };
    const auto item = [](std::string title, std::optional<Runtime::KeyboardShortcut> keys = {}, std::function<void()> action = {}, const char* symbol = "") {
        MenuItem made;
        made.title = std::move(title), made.shortcut = keys, made.symbol = symbol;
        made.enabled = static_cast<bool>(action), made.action = std::move(action);
        return made;
    };
    using Runtime::Key, Runtime::Command, Runtime::Shift, Runtime::Option;
    const auto keys = [](Key key, Runtime::KeyModifiers more = {}) { return Runtime::KeyboardShortcut{key, Command | more}; };

    std::map<Place, std::vector<MenuItem>> at;
    at[Place::AppInfo] = {item(named("About %@"))};
    // Of the standard images only those AppKit always shows are drawn: the gear and the tips.
    if (actions.settings) at[Place::AppSettings] = {item(words("Settings\u2026"), keys(Key::Comma), actions.settings, "gear"_symbol)};
    at[Place::SystemServices] = {item(words("Services"))};
    at[Place::AppVisibility] = {item(named("Hide %@"), keys(Key::H)), item(words("Hide Others"), keys(Key::H, Option)), item(words("Show All"))};
    at[Place::AppTermination] = {item(named("Quit %@"), keys(Key::Q), actions.quit)};
    if (actions.newWindow) at[Place::NewItem] = {item(words("New Window"), keys(Key::N), actions.newWindow)};
    at[Place::UndoRedo] = {item(words("Undo"), keys(Key::Z)), item(words("Redo"), keys(Key::Z, Shift))};
    at[Place::Pasteboard] = {item(words("Cut"), keys(Key::X)), item(words("Copy"), keys(Key::C)), item(words("Paste"), keys(Key::V)), item(words("Delete")),
                             item(words("Select All"), keys(Key::A))};
    at[Place::WindowSize] = {item(words("Minimize"), keys(Key::M), actions.minimize), item(words("Zoom"), {}, actions.zoom)};
    at[Place::WindowList] = {item(words("Bring All to Front"), {}, actions.front)};
    at[Place::Help] = {item(named("%@ Help"), keys(Key::Slash, Shift), {}, "tips"_symbol)};
    // Without a File menu, which would hold nothing but Close, Close is the Window menu's.
    const bool file = actions.newWindow || std::ranges::any_of(kBefore[1].places, [&](Place place) { return Writes(commands, place); });
    std::vector<MenuItem>& closes = at[file ? Place::SaveItem : Place::WindowSize];
    closes.insert(closes.begin(), item(words("Close"), keys(Key::W), actions.close));

    for (const CommandGroup& group : commands.groups) {
        std::vector<MenuItem>& there = at[group.placement];
        if (group.way == CommandGroup::Way::Replacing) there.clear();
        there.insert(group.way == CommandGroup::Way::Before ? there.begin() : there.end(), group.items.begin(), group.items.end());
    }
    AppMenus app;
    const auto add = [&](const Template& menu) {
        std::vector<MenuItem> items;
        for (const Place place : menu.places) {
            if (at[place].empty()) continue;
            if (!items.empty()) items.push_back(MenuItem::Separator());
            std::ranges::move(at[place], std::back_inserter(items));
        }
        const bool view = menu.title != nullptr && std::string_view(menu.title) == "View";
        if (view) {
            if (!items.empty()) items.push_back(MenuItem::Separator());
            items.push_back(item(appKit->Localized(actions.inFullScreen ? "Exit Full Screen" : "Enter Full Screen", {}, "MenuCommands").text, {}, actions.fullScreen));
        }
        if (!items.empty()) app.menus.push_back({menu.title != nullptr ? words(menu.title) : program, std::move(items)});
    };
    std::ranges::for_each(kBefore, add);
    for (const CommandMenu& menu : commands.menus) app.menus.push_back({menu.title, menu.items});
    std::ranges::for_each(kAfter, add);
    return app;
}

} // namespace Glassier::App
