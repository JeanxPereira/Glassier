#include <Glassier/Components/ShareLink.h>

#include <Glassier/Components/ControlGroup.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <cstdio>
#include <iterator>
#include <memory>
#include <optional>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

struct ShareLinkView {
    std::optional<std::string> title;
    SharedItems items;
    std::vector<MenuItem> services;
    //@re D AppKit -[NSSharingServicePicker _updateRolloverMenu:]
    Runtime::Element body() const {
        ControlGroupItem button;
        button.title = title.value_or(std::string("Share…"_localized)), button.symbol = "square.and.arrow.up"_symbol;
        button.menu = ShareMenu(items, services), button.menuIndicator = false, button.enabled = !button.menu.empty();
        return ControlGroup({std::move(button)});
    }
};

} // namespace

//@own: the system's services that take what is shared, then the program's
std::vector<MenuItem> ShareMenu(SharedItems items, std::vector<MenuItem> services) {
    std::vector<MenuItem> rows;
    const std::string words = items.text.empty() || items.address.empty() ? items.text + items.address : items.text + "\n" + items.address;
    if (const std::shared_ptr<const Clipboard> clipboard = Runtime::Env<ClipboardKey>(); clipboard && clipboard->write && !words.empty())
        rows.push_back({.title = "Copy"_localized, .symbol = "document.on.document"_symbol, .action = [clipboard, words] { clipboard->write(words); }});
    if (!words.empty())
        rows.push_back({.title = "Mail"_localized, .symbol = "envelope"_symbol, .action = [title = items.title, words] {
            std::string error;
            if (!Platform::ComposeMail(title, words, &error)) std::fprintf(stderr, "Glassier: a message was not begun: %s\n", error.c_str());
        }});
    rows.insert(rows.end(), std::make_move_iterator(services.begin()), std::make_move_iterator(services.end()));
    if (Platform::HasShareSheet() && !items.Empty()) {
        if (!rows.empty()) rows.push_back(MenuItem::Separator());
        rows.push_back({.title = "More…"_localized, .symbol = "ellipsis"_symbol, .action = [items] {
            Platform::OpenShareSheet(items, [](const std::string& why) { std::fprintf(stderr, "Glassier: the system's sheet: %s\n", why.c_str()); });
        }});
    }
    return rows;
}

//@own: see the header
Runtime::Element ShareLink(SharedItems items, std::vector<MenuItem> services) { return ShareLinkView{std::nullopt, std::move(items), std::move(services)}; }
//@own: see the header
Runtime::Element ShareLink(std::string title, SharedItems items, std::vector<MenuItem> services) { return ShareLinkView{std::move(title), std::move(items), std::move(services)}; }

} // namespace Glassier::Components
