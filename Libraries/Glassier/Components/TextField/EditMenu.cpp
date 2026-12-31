#include "EditMenu.h"

#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ControlArt.h>

#include <map>
#include <mutex>
#include <string>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a title of AppKit's MenuCommands table
std::string EditTitle(const std::filesystem::path& resources, const char* title) {
    static std::mutex mutex;
    static std::map<std::filesystem::path, std::unique_ptr<Asset::Bundle>> roots;
    if (resources.empty()) return title;
    const std::lock_guard<std::mutex> lock(mutex);
    const auto [at, added] = roots.try_emplace(resources);
    std::string why;
    if (added) at->second = Asset::Bundle::Open(Asset::AppKitFramework(resources), &why);
    return at->second ? at->second->Localized(title, {}, "MenuCommands").text : title;
}

} // namespace

// Seam TextMenuItems: a text view's menu has more (Look Up, Translate, fonts, spelling), which its default menu's reading would tell.
//@re D AppKit -[NSSecureTextView menuForEvent:]
std::function<std::vector<MenuItem>()> EditMenu(EditMenuKind kind, std::shared_ptr<Runtime::InputHandler> input, std::function<bool()> selected) {
    const auto art = Runtime::Env<ControlArtKey>();
    const std::shared_ptr<const Clipboard> clipboard = Runtime::Env<ClipboardKey>();
    return [kind, input = std::move(input), selected = std::move(selected), clipboard, enabled = Runtime::Env<IsEnabledKey>(), resources = art ? art->Resources() : std::filesystem::path()] {
        std::vector<MenuItem> items;
        const auto of = [&](const char* title, Runtime::Key key, bool command, bool can) {
            MenuItem item;
            item.title = EditTitle(resources, title), item.enabled = can;
            item.action = [input, key, command] { input->OnKey(key, Runtime::KeyPhase::Down, {.control = command}); };
            return item;
        };
        const auto add = [&](const char* title, Runtime::Key key, bool command, bool can) { items.push_back(of(title, key, command, can)); };
        using Runtime::Key;
        const bool any = selected(), writes = clipboard && clipboard->write && any && kind != EditMenuKind::Secure, edits = enabled && kind != EditMenuKind::Shown;
        if (kind != EditMenuKind::Shown) add("Cut", Key::X, true, writes && edits);
        add("Copy", Key::C, true, writes);
        if (kind == EditMenuKind::Shown) return items;
        add("Paste", Key::V, true, edits && clipboard && clipboard->read);
        if (kind == EditMenuKind::Rich) {
            MenuItem font;
            font.title = EditTitle(resources, "Font"), font.enabled = edits;
            font.submenu = {of("Bold", Key::B, true, edits), of("Italic", Key::I, true, edits), of("Underline", Key::U, true, edits)};
            items.push_back(MenuItem::Separator()), items.push_back(std::move(font));
        }
        if (kind != EditMenuKind::Secure) return items;
        add("Delete", Key::Delete, false, edits && any);
        add("Select All", Key::A, true, edits);
        return items;
    };
}

} // namespace Glassier::Components
