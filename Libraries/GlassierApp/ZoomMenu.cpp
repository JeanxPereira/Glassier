#include <GlassierApp/ZoomMenu.h>

#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Symbol/Name.h>

#include <memory>
#include <utility>

namespace Glassier::App {

std::optional<std::vector<Components::MenuItem>> ZoomMenu(const std::filesystem::path& assets, const ZoomMenuActions& actions, std::string* error) {
    using Components::MenuItem;
    using enum Window::TilingPosition;
    const std::unique_ptr<Asset::Bundle> appKit = Asset::Bundle::Open(Asset::AppKitFramework(assets), error);
    if (!appKit) return std::nullopt;
    const auto words = [&](const char* key) { return appKit->Localized(key, {}, "MenuCommands").text; };
    const auto screen = [&](const char* title, const char* symbol) {
        MenuItem item;
        item.title = words(title), item.symbol = symbol, item.action = actions.fullScreen, item.enabled = static_cast<bool>(actions.fullScreen);
        return item;
    };
    // In full screen the menu is the full-screen submenu's items alone.
    if (actions.inFullScreen) return std::vector{screen("Exit Full Screen", "arrow.down.right.and.arrow.up.left.rectangle"_symbol)};

    std::vector<MenuItem> items;
    struct Cell {
        Window::TilingPosition position;
        const char* symbol;
        bool hierarchical = false;
    };
    // A palette's place shows its first position, with Option its second.
    const auto palette = [&](std::initializer_list<std::pair<Cell, Cell>> places) {
        for (const auto& [plain, held] : places)
            for (const Cell* cell : {&plain, &held}) {
                MenuItem item;
                item.palette = true, item.symbol = cell->symbol, item.hierarchical = cell->hierarchical;
                item.alternate = item.modifiers.option = cell == &held;
                item.enabled = actions.tile && (!actions.tiles || actions.tiles(cell->position));
                item.action = [tile = actions.tile, position = cell->position] { tile(position); };
                items.push_back(std::move(item));
            }
    };
    items.push_back(MenuItem::Header(words("Move & Resize")));
    palette({{{Left, "rectangle.lefthalf.inset.filled"_symbol}, {TopLeft, "rectangle.inset.topleft.filled"_symbol}},
             {{Right, "rectangle.righthalf.inset.filled"_symbol}, {TopRight, "rectangle.inset.topright.filled"_symbol}},
             {{Top, "rectangle.tophalf.inset.filled"_symbol}, {BottomLeft, "rectangle.inset.bottomleft.filled"_symbol}},
             {{Bottom, "rectangle.bottomhalf.inset.filled"_symbol}, {BottomRight, "rectangle.inset.bottomright.filled"_symbol}}});
    items.push_back(MenuItem::Separator());
    items.push_back(MenuItem::Header(words("Fill & Arrange")));
    const Cell quarters{Quarters, "inset.filled.topleft.topright.bottomleft.bottomright.rectangle"_symbol};
    palette({{{Fill, "rectangle.inset.filled"_symbol}, {Center, "rectangle.center.inset.fill"_symbol}},
             {{LeftAndRight, "inset.filled.lefthalf.righthalf.rectangle"_symbol, true}, {RightAndLeft, "inset.filled.righthalf.lefthalf.rectangle"_symbol, true}},
             {{LeftThreeUp, "inset.filled.lefthalf.topright.bottomright.rectangle"_symbol, true}, {RightThreeUp, "inset.filled.topleft.bottomleft.righthalf.rectangle"_symbol, true}},
             {quarters, quarters}});
    items.push_back(MenuItem::Separator());
    MenuItem full;
    full.title = words("Full Screen"), full.symbol = "rectangle.split.2x1"_symbol, full.enabled = static_cast<bool>(actions.fullScreen);
    full.submenu = {screen("Entire Screen", "arrow.up.left.and.arrow.down.right.rectangle"_symbol)};
    items.push_back(std::move(full));
    return items;
}

} // namespace Glassier::App
