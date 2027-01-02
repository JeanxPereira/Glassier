#include <Glassier/Symbol/Name.h>
#include <Glassier/Symbol/SymbolCatalog.h>
#include <Glassier/Asset/Bundle.h>
#include <Glassier/Asset/Locations.h>
#include <Glassier/Asset/Strings.h>
#include <GlassierApp/SettingsSurface.h>
#include <GlassierApp/App.h>
#include <GlassierApp/ColorPanelWindow.h>
#include <GlassierApp/GlassPreference.h>

#include <Glassier/Components/ContentUnavailableView.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/GlassPreference.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/ColorWell.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/Switch.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/Components/SidebarList.h>
#include <Glassier/Components/TitlebarAccessory.h>
#include <Glassier/Components/NavigationSplitView.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>
#include <GlassierApp/WallpaperGroups.h>
#include <Glassier/Components/WindowToolbar.h>
#include <Glassier/Platform/FileChooser.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Material/GlassTint.h>
#include <Glassier/Material/RoundedCorners.h>
#include <Glassier/Material/RegularRecipe.h>
#include <Glassier/Render/Filter.h>
#include <Glassier/Window/SharingButton.h>
#include <Glassier/Window/ToolbarLayout.h>
#include <GlassierAppWords/Strings.h>

#include "Inspector.h"

#include <array>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <thread>
#include <tuple>
#include <vector>

namespace Glassier::App {

using namespace GlassierAppWords;

namespace {

// The sidebar's width (sub_1001650B4): the app asks _NSSidebarMetricsForRowSize without Solarium for the row size (medium) and adds
// m[1] + m[2] + m[4] + m[5] to 180 (232 for medium); the detail's width and the window's height are the scene's default size (section 2).
//@re D SystemSettings sub_1001650B4
double SidebarWidth() {
    const Components::SidebarMetricsRow m = Components::SidebarMetrics(Components::SidebarRowSize::Medium, false);
    return m[1] + m[2] + m[4] + m[5] + 180.0;
}
constexpr double kDetailWidth = 508.0, kDefaultHeight = 625.0;

// The content's top under the unified toolbar: its height (defaultUnifiedMetrics[5], 52).
//@own: the toolbar's height as the list's and the detail's top
double ContentTop() { return UnifiedToolbarHeight(); }

// The window's columns: the sidebar at its width, which is fixed (fixedSidebar: no divider to drag, no collapse), and the detail.
//@re D SwiftUI sub_19B567674
std::vector<Components::SplitColumn> SettingsColumns() {
    Components::SplitColumn sidebar = Components::NavigationColumn(Components::SplitBehavior::Sidebar, SidebarWidth());
    sidebar.canCollapse = sidebar.collapsesWithWindow = sidebar.revealsAtEdge = false;
    return {sidebar, Components::NavigationColumn(Components::SplitBehavior::Plain)};
}

//@own: a sidebar of Settings' width that collapses, beside a detail no narrower than Settings' own
std::vector<Components::SplitColumn> CollapsingColumns() {
    Components::SplitColumn detail = Components::NavigationColumn(Components::SplitBehavior::Plain);
    detail.minimum = kDetailWidth;
    return {Components::NavigationColumn(Components::SplitBehavior::Sidebar, SidebarWidth()), detail};
}

// What the sidebar shows: the panes listed, the one chosen, the search's text.
struct SidebarContent {
    std::vector<int> listed;
    int pane = 0;
    bool focused = false;
    std::string query;
    int searches = 0;   // a cleared search is another field
    bool none = false;  // the search found nothing
    bool operator==(const SidebarContent&) const = default;
};
struct ToolbarContent {
    std::string title;
    bool back = false, forward = false;
    bool collapses = false;             // the sidebar has its button
    double divider = 0.0, leading = 0.0;   // the sidebar's edge, and what the window's buttons take
    bool operator==(const ToolbarContent&) const = default;
};

} // namespace

// The surface's side of the views below: what they show, set before a layout, and what they tell.
struct SettingsSurface::Chrome {
    std::filesystem::path resources;
    std::optional<std::unique_ptr<Asset::Bundle>> words;   // AppearancePreferencesFramework's, opened when the sidebar is first shown
    std::vector<SidebarPane> panes;
    std::shared_ptr<Components::ScrollModel> scroll;   // the list's
    std::function<void(SidebarContent)> showSidebar;
    std::function<void(ToolbarContent)> showToolbar;
    std::function<void(std::string)> searched;
    std::function<void(int)> chosen;
    std::function<void(bool)> went;   // back, or forward
    std::function<void()> toggled;    // the sidebar's button

    //@own: the empty search field's text in the person's language, a word of the framework whose picker the panes show
    std::string Prompt() {
        std::string ignored;
        if (!words) words = Asset::Bundle::Open(Asset::AppearancePreferences(resources), &ignored);
        return *words ? (*words)->Localized("Search").text : "Search";
    }

    // The sidebar List at the medium row size (SidebarRowSize.current with no system preference), under the search field
    // (.searchable(text:isPresented:placement: .sidebar) with a nil prompt, section 37). The rows' icons are IconServices' icon stacks (section 39),
    // 24 points, the adaptive sidebar's icon size.
    struct Sidebar {
        std::shared_ptr<Chrome> chrome;
        Runtime::State<SidebarContent> content = SidebarContent{};
        //@own: Settings' sidebar list over its panes
        Runtime::Element body() {
            using namespace Components;
            chrome->showSidebar = [state = std::make_shared<Runtime::State<SidebarContent>>(content)](SidebarContent next) {
                if (!(**state == next)) *state = std::move(next);
            };
            const bool dark = Runtime::Env<AppearanceKey>() == Appearance::Dark;
            SidebarListView list;
            std::string section;
            for (const int pane : content->listed) {
                const SidebarPane& p = chrome->panes[static_cast<std::size_t>(pane)];
                if (p.section != section && !(section = p.section).empty()) list.rows.push_back({{}, section, Runtime::HStack({}, std::vector<Runtime::Element>{}), {}, {}, true});
                list.rows.push_back({std::to_string(pane), p.title, GraphicIcon(p.symbol, dark ? p.enclosureDark : p.enclosureLight, 24.0)});
            }
            list.selection = std::to_string(content->pane), list.focused = content->focused;
            list.select = [chrome = chrome.get()](const std::string& id) { chrome->chosen(std::stoi(id)); };
            Runtime::Element field = EditedSearchField(chrome->Prompt(), content->query, [chrome = chrome.get()](std::string text) { chrome->searched(std::move(text)); }, false)
                                         .Id("search." + std::to_string(content->searches));
            // The empty search's view lies over the list, in the middle of the column (0x100172f48, 0x100176b38).
            Runtime::FlexFrameOptions column;
            column.maxWidth = column.maxHeight = std::numeric_limits<double>::infinity(), column.alignment = Runtime::Alignment::TopLeading();
            return SidebarSearchable(ScrollContainer{{.model = chrome->scroll}, Runtime::Element(std::move(list)).Id("list")}, std::move(field))
                .Environment<SidebarColumnKey>(true)
                .Frame(column)
                .Overlay(content->none ? Runtime::Element(ContentUnavailableView::Search(content->query)) : Runtime::HStack({}, std::vector<Runtime::Element>{}));
        }
    };

    // The unified toolbar (sections 33, 36, 38): the sidebar's tracking separator, the detail's navigation group (two Menus with chevron labels,
    // glassBehavior 2 with the indicator hidden, navigational; ExtensionHistoryNavigationControls 0x10006a8ac), each disabled where the history
    // ends, and the detail's title inline. The menu each opens when it is held (0x10006b234) is not read.
    struct Toolbar {
        std::shared_ptr<Chrome> chrome;
        Runtime::State<ToolbarContent> content = ToolbarContent{};
        //@own: Settings' toolbar over the chosen pane
        Runtime::Element body() {
            using namespace Components;
            chrome->showToolbar = [state = std::make_shared<Runtime::State<ToolbarContent>>(content)](ToolbarContent next) {
                if (!(**state == next)) *state = std::move(next);
            };
            const auto go = [chrome = chrome.get()](bool can, bool back) {
                return can ? std::function<void()>([chrome, back] { chrome->went(back); }) : std::function<void()>();
            };
            std::vector<WindowToolbarItem> items;
            if (content->collapses) items = {ToolbarFlexibleSpace(), ToolbarToggleSidebar([chrome = chrome.get()] { chrome->toggled(); })};
            WindowToolbarItem back = ToolbarSymbolItem("chevron.backward"_symbol, go(content->back, true)), forward = ToolbarSymbolItem("chevron.forward"_symbol, go(content->forward, false));
            back.content = std::move(back.content).AccessibilityLabel("Back"_localized), forward.content = std::move(forward.content).AccessibilityLabel("Forward"_localized);
            for (WindowToolbarItem& item : std::vector<WindowToolbarItem>{ToolbarSidebarTracking(), std::move(back), std::move(forward), ToolbarTitle(content->title)})
                items.push_back(std::move(item));
            return WindowToolbarView{std::move(items), content->divider, content->leading};
        }
    };
};

namespace {

// The leaf that holds the Liquid Glass picker's place in the Appearance pane's Form; the surface draws the picker there.
constexpr const char* kGlassPickerKind = "LiquidGlassPicker";
// GlassStylePicker style .settings without its title: VStack(spacing 0) { card .padding(.bottom, 12); slider row 12 tall }
// .frame(width: 268) (0x2612da21c).
constexpr Size kGlassPickerColumn{kLiquidGlassCardWidth, kLiquidGlassCardHeight + kLiquidGlassCardBottomPadding + kLiquidGlassSliderRowHeight};

// The Appearance pane's GlassStyleRow (0x100013570): GlassStylePicker(model:, style: .settings) alone in its cell, which is
// HStack(alignment: .top, spacing: nil) { Text("Liquid Glass"), the card and slider column } (0x2612da848).
//@re D Appearance sub_100013570
Runtime::Element GlassStyleRow(std::string title) {
    Runtime::LeafOptions column;
    column.kind = kGlassPickerKind;
    column.sizing = [](const Runtime::ProposedSize&) { return kGlassPickerColumn; };
    return Runtime::HStack({Runtime::VerticalAlignment::Top, std::nullopt}, Components::Text(std::move(title)), Runtime::Leaf(std::move(column)));
}

} // namespace

// The pane's thumbnails: each photograph decoded once, its longest side at most 512 (ThumbnailImageManager asks ImageIO for a thumbnail no
// larger, 0x10008c750).
class WallpaperThumbnails {
public:
    explicit WallpaperThumbnails(std::filesystem::path resources) : resources_(std::move(resources)) {}
    //@re D WallpaperApp sub_10008C750
    std::shared_ptr<const Image> Of(const PhotoSource& source) {
        const std::string key = source.file.empty() ? source.name : "file:" + source.file;
        std::lock_guard<std::mutex> lock(mutex_);
        if (const auto found = images_.find(key); found != images_.end()) return found->second;
        std::string ignored;
        Image image = LoadStagePhoto(resources_, source, kThumbnailLargest, &ignored);
        auto made = image.width > 0 ? std::make_shared<const Image>(std::move(image)) : nullptr;
        images_.emplace(key, made);
        return made;
    }
    static constexpr int kThumbnailLargest = 512;

private:
    std::filesystem::path resources_;
    std::mutex mutex_;
    std::map<std::string, std::shared_ptr<const Image>> images_;
};

namespace {

// WallpaperGradientExtension's built-in colours in allCases' order (sub_100003D58): CGColor.black, then sRGB with alpha 1.
//@re D WallpaperGradientExtension sub_100003D58
constexpr std::array<std::array<int, 3>, 19> kWallpaperColors = {{{0, 0, 0},       {104, 103, 175}, {20, 175, 208},  {224, 110, 121}, {65, 84, 214},
                                                                 {252, 219, 202}, {244, 222, 201}, {212, 166, 87},  {205, 75, 147},  {234, 62, 35},
                                                                 {246, 211, 206}, {227, 228, 229}, {252, 221, 229}, {122, 123, 128}, {190, 191, 197},
                                                                 {84, 85, 84},    {0, 121, 116},   {106, 196, 162}, {253, 184, 19}}};

//@own: a built-in colour as a Glassier colour
Color WallpaperColor(std::size_t i) {
    return {kWallpaperColors[i][0] / 255.0f, kWallpaperColors[i][1] / 255.0f, kWallpaperColors[i][2] / 255.0f, 1.0f};
}

// The item ids: a photograph's name, "file" for the person's, "color.<n>", "grid", "blueprint".
constexpr const char* kGridItem = "grid";
constexpr const char* kBlueprintItem = "blueprint";

// The colour a well of the pane edits through the colour panel: none, the colour around a picture, the blueprint's paper or its lines.
enum class ColourTarget : int { None = 0, Fill = 1, BlueprintPaper = 2, BlueprintLines = 3 };

//@own: the blueprint's thumbnail, its paper and lines at the tile's size
std::shared_ptr<const Image> BlueprintThumbnail(const Components::BlueprintStyle& style) {
    return std::make_shared<const Image>(Components::BlueprintImage(style, {Components::WallpaperTileWidth, Components::WallpaperTileHeight}, 2.0));
}

//@own: an item's thumbnail key for the blueprint's style
std::string BlueprintKey(const Components::BlueprintStyle& style) {
    const auto hex = [](const Color& c) {
        char text[16];
        std::snprintf(text, sizeof text, "%02x%02x%02x", static_cast<int>(c.r * 255.0f), static_cast<int>(c.g * 255.0f), static_cast<int>(c.b * 255.0f));
        return std::string(text);
    };
    return "blueprint:" + hex(style.paper) + hex(style.lines) + std::to_string(static_cast<int>(style.spacing));
}

//@own: the item the stage's choices show, for the preview
Components::WallpaperItem ShownItem(const StageChoices& now, WallpaperThumbnails& thumbnails, bool dark) {
    Components::WallpaperItem item;
    switch (now.backdrop) {
    case BackdropKind::Photograph: {
        const bool file = now.photograph == kStagePhotoFile;
        const PhotoSource source{now.photograph, file ? now.file : std::string()};
        item.id = now.photograph, item.image = thumbnails.Of(source), item.imageKey = file ? "file:" + now.file : now.photograph;
        break;
    }
    case BackdropKind::Colour: item.id = "color", item.kind = Components::WallpaperThumbnailKind::SolidColor, item.color = now.colour; break;
    case BackdropKind::Grid: item.id = kGridItem; break;
    case BackdropKind::Blueprint: item.id = kBlueprintItem, item.image = BlueprintThumbnail(now.BlueprintFor(dark)), item.imageKey = BlueprintKey(now.BlueprintFor(dark)); break;
    }
    return item;
}

// Glassier's groups: the person's photographs (the add-photo tile first, labels hidden, as WallpaperImageExtension's Your Photos), the
// system's pictures (labels shown, as its Pictures), the built-in colours (WallpaperGradientExtension's Colors; its shuffle and custom
// colour buttons are not drawn), and Freeform's canvas, Glassier's own, filed under other; in WallpaperAgent's order.
//@own: the stage's backdrops as the pane's groups
std::vector<Components::WallpaperGroup> WallpaperGroupsOf(const StageChoices& now, WallpaperThumbnails& thumbnails, bool dark) {
    using Components::WallpaperItem;
    using Components::WallpaperThumbnailKind;
    const bool photo = now.backdrop == BackdropKind::Photograph;
    Components::WallpaperGroup yours{"yourPhotos", "Your Photos", Components::WallpaperSortID::YourPhotos, 0, true, {}};
    WallpaperItem add;
    add.id = Components::WallpaperAddPhotoId, add.kind = WallpaperThumbnailKind::AddPhoto;
    yours.items.push_back(add);
    if (!now.file.empty()) {
        WallpaperItem mine;
        mine.id = kStagePhotoFile, mine.image = thumbnails.Of({kStagePhotoFile, now.file}), mine.imageKey = "file:" + now.file;
        mine.selected = photo && now.photograph == kStagePhotoFile;
        yours.items.push_back(mine);
    }
    Components::WallpaperGroup pictures{"system_pictures", "Pictures", Components::WallpaperSortID::SystemPictures, 0, false, {}};
    for (std::size_t i = 0; i < std::size(StagePhotoNames); ++i) {
        WallpaperItem item;
        item.id = StagePhotoNames[i], item.name = StagePhotoCaptions[i];
        item.image = thumbnails.Of({StagePhotoNames[i], {}}), item.imageKey = StagePhotoNames[i];
        item.selected = photo && now.photograph == StagePhotoNames[i];
        pictures.items.push_back(item);
    }
    Components::WallpaperGroup colors{"colors", "Colors", Components::WallpaperSortID::Colors, 0, true, {}};
    for (std::size_t i = 0; i < kWallpaperColors.size(); ++i) {
        WallpaperItem item;
        item.id = "color." + std::to_string(i), item.kind = WallpaperThumbnailKind::SolidColor, item.color = WallpaperColor(i);
        const Color c = now.colour;
        item.selected = now.backdrop == BackdropKind::Colour && c.r == item.color.r && c.g == item.color.g && c.b == item.color.b && c.a == item.color.a;
        colors.items.push_back(item);
    }
    Components::WallpaperGroup canvas{"freeform", "Freeform", Components::WallpaperSortID::Other, 0, false, {}};
    WallpaperItem grid;
    grid.id = kGridItem, grid.name = "Canvas", grid.selected = now.backdrop == BackdropKind::Grid;
    canvas.items.push_back(grid);
    // Glassier's own paper for testing components on, filed under other after Freeform.
    Components::WallpaperGroup glassier{"glassier", "Glassier", Components::WallpaperSortID::Other, 1, false, {}};
    WallpaperItem blueprint;
    blueprint.id = kBlueprintItem, blueprint.name = "Blueprint", blueprint.selected = now.backdrop == BackdropKind::Blueprint;
    blueprint.image = BlueprintThumbnail(now.BlueprintFor(dark)), blueprint.imageKey = BlueprintKey(now.BlueprintFor(dark));
    glassier.items.push_back(blueprint);
    std::vector<Components::WallpaperGroup> groups{std::move(yours), std::move(pictures), std::move(colors), std::move(canvas), std::move(glassier)};
    Components::SortWallpaperGroups(groups);
    return groups;
}

//@own: the stage's choices with the item of this id shown
StageChoices ChoicesWith(StageChoices next, const std::string& id) {
    if (id == kGridItem) next.backdrop = BackdropKind::Grid;
    else if (id == kBlueprintItem) next.backdrop = BackdropKind::Blueprint;
    else if (id.starts_with("color.")) next.backdrop = BackdropKind::Colour, next.colour = WallpaperColor(std::stoul(id.substr(6)));
    else next.backdrop = BackdropKind::Photograph, next.photograph = id;
    return next;
}

// The placement Picker's items in their order and the raw value each sends (WallpaperImageExtension sub_100047A28).
constexpr std::array<const char*, 5> kPlacementTitles = {"Fill Screen", "Fit to Screen", "Stretch to Fill Screen", "Center", "Tile"};

constexpr std::array<PhotoPlacement, 5> kPlacements = {PhotoPlacement::Crop, PhotoPlacement::SizeToFit, PhotoPlacement::FillScreen, PhotoPlacement::Centered,
                                                       PhotoPlacement::Tile};

// GroupItemDetailContainerView (sub_1000470F8): HStack(.center, spacing 10) { VStack { the preview 160 wide; Spacer }, VStack(spacing 10) {
// the options' Form, grouped, formInsets 10 and padded -10 } }, under ContentView's .padding() of the default length. The options of a
// picture are the placement Picker, its label the picture's name (YOUR_PHOTOS for the person's), and for Fit to Screen and Center the
// Color option's ColorPicker (its default systemDesktopBackground); a colour's only option is
// Toggle("Gradient").toggleStyle(.switch), off by default (WallpaperGradientExtension sub_100004B88). Not drawn, what Glassier has no part for: "Show on all Spaces" (no Spaces), the Screen
// Saver button (no screen saver). A program's own button, at the trailing end under the Form, is there when it has one.
//@re D WallpaperApp sub_1000470F8
Runtime::Element WallpaperTop(const StageChoices& now, WallpaperThumbnails& thumbnails, std::function<void(StageChoices)> set,
                              std::function<void(ColourTarget)> pickColour, ColourTarget picking, bool dark, const std::string& button, std::function<void()> press) {
    // A well of the pane: active while the panel edits its colour, and while it does, the others do not open it.
    const auto well = [&](const Color& colour, ColourTarget target) {
        const bool active = picking == target;
        return Runtime::Element(Components::ColorWellView{colour, active, picking != ColourTarget::None ? std::function<void()>() : [pickColour, target] { pickColour(target); }});
    };
    using namespace Components;
    std::vector<FormRowSpec> rows;
    if (now.backdrop == BackdropKind::Photograph) {
        std::string label = "Your Photos";
        for (std::size_t i = 0; i < std::size(StagePhotoNames); ++i)
            if (now.photograph == StagePhotoNames[i]) label = StagePhotoCaptions[i];
        const auto at = std::ranges::find(kPlacements, now.placement);
        PopUpButtonView picker;
        picker.titles.assign(kPlacementTitles.begin(), kPlacementTitles.end());
        picker.selection = at == kPlacements.end() ? 0 : static_cast<int>(at - kPlacements.begin());
        picker.action = [set, now](int index) {
            StageChoices next = now;
            next.placement = kPlacements[static_cast<std::size_t>(index)];
            set(next);
        };
        rows.push_back(FormRow(std::move(label), Runtime::Element(std::move(picker))));
        // ColorOption "Color", shown for SizeToFit and Centered (sub_1000473A8): ColorPicker(label, selection:, supportsOpacity: true).
        if (now.placement == PhotoPlacement::SizeToFit || now.placement == PhotoPlacement::Centered)
            rows.push_back(FormRow("Color", well(now.fill, ColourTarget::Fill)));
    } else if (now.backdrop == BackdropKind::Blueprint) {
        // Glassier's own options: the paper's and the lines' colours, and the grid's spacing.
        constexpr std::array<double, 4> spacings = {10.0, 20.0, 40.0, 80.0};
        PopUpButtonView size;
        size.titles = {"10 pt", "20 pt", "40 pt", "80 pt"};
        // The appearance's paper and lines; the spacing is the same in both.
        const Components::BlueprintStyle& style = now.BlueprintFor(dark);
        const auto at = std::ranges::find(spacings, style.spacing);
        size.selection = at == spacings.end() ? 1 : static_cast<int>(at - spacings.begin());
        size.action = [set, now, spacings](int index) {
            StageChoices next = now;
            next.blueprint.spacing = next.blueprintDark.spacing = spacings[static_cast<std::size_t>(index)];
            set(next);
        };
        rows.push_back(FormRow("Paper", well(style.paper, ColourTarget::BlueprintPaper)));
        rows.push_back(FormRow("Lines", well(style.lines, ColourTarget::BlueprintLines)));
        rows.push_back(FormRow("Grid", Runtime::Element(std::move(size))));
    } else if (now.backdrop == BackdropKind::Colour) {
        rows.push_back(FormRow("Gradient", Switch(now.gradient, [set, now](bool on) {
                                   StageChoices next = now;
                                   next.gradient = on;
                                   set(next);
                               })));
    }
    std::vector<FormSectionSpec> sections;
    if (!rows.empty()) sections.push_back(FormSection(std::nullopt, std::move(rows)));
    Runtime::Element options = GroupedFormView(std::move(sections), 10.0).Padding(-10.0);
    std::vector<Runtime::Element> right;
    right.push_back(std::move(options));
    if (press) right.push_back(Runtime::HStack({}, Runtime::Spacer(), PushButton(button, std::move(press))));
    return Runtime::HStack({Runtime::VerticalAlignment::Center, 10.0},
                           Runtime::VStack({Runtime::HorizontalAlignment::Center, std::nullopt}, WallpaperPreview(ShownItem(now, thumbnails, dark)).Frame(WallpaperPreviewWidth, std::nullopt),
                                           Runtime::Spacer()),
                           Runtime::VStack({Runtime::HorizontalAlignment::Center, 10.0}, std::move(right)))
        .FixedSize(false, true)
        .Padding(Runtime::EdgeSet::All);
}

// The selected pane's Form, its values the stage's choices.
struct SettingsPane {
    int pane = 0;
    std::shared_ptr<Stage> stage;
    std::string glassTitle;
    std::shared_ptr<WallpaperThumbnails> thumbnails;
    std::shared_ptr<Components::WallpaperShelves> shelves;
    std::shared_ptr<StageChoices> shown;           // what the pane shows, kept for its surface
    std::function<void()> addPhoto;                // opens the file dialog
    std::function<void(ColourTarget)> pickColour;  // opens the colour dialog for a colour of the stage
    ColourTarget picking = ColourTarget::None;     // the colour the open dialog edits
    bool dark = false;                             // the appearance drawn: the blueprint's paper and lines are its
    std::string button;                            // the program's own button, and its press; none without one
    std::function<void()> press;
    Runtime::State<StageChoices> choices = StageChoices{};
    Runtime::State<std::string> expanded = std::string();

    Runtime::Element body() {
        using namespace Components;
        const StageChoices now = *choices;
        *shown = now;
        auto set = [stage = stage, shown = shown, state = std::make_shared<Runtime::State<StageChoices>>(choices)](StageChoices next) {
            *shown = next;
            stage->Choose(next);
            state->Set(next);
        };
        if (pane == 0) {
            auto action = [set, now](int index) {
                StageChoices next = now;
                next.appearance = static_cast<AppearanceChoice>(index);
                set(next);
            };
            // AppearanceSection (0x100013AD0): no header, the Appearance row, then the Liquid Glass row.
            return GroupedFormView({FormSection(std::nullopt, {FormRow("Appearance", SegmentedControl({"Automatic", "Light", "Dark"}, static_cast<int>(now.appearance), action)),
                                                               FormCellRow(GlassStyleRow(glassTitle))})});
        }
        // ContentView (0x100091708): VStack(spacing 0) { the top, Divider, GroupList padded 20 }.
        WallpaperActions actions;
        actions.shelves = shelves;
        actions.chosen = [set, now, addPhoto = addPhoto](const std::string& id) {
            if (id == WallpaperAddPhotoId) {
                if (addPhoto) addPhoto();
                return;
            }
            set(ChoicesWith(now, id));
        };
        actions.toggled = [state = std::make_shared<Runtime::State<std::string>>(expanded), open = *expanded](const std::string& group) {
            state->Set(open == group ? std::string() : group);
        };
        return Runtime::VStack({Runtime::HorizontalAlignment::Center, 0.0}, WallpaperTop(now, *thumbnails, set, pickColour, picking, dark, button, press), FormDivider(),
                               WallpaperGroupList(WallpaperGroupsOf(now, *thumbnails, dark), *expanded, {}, std::move(actions)).Padding(WallpaperContentMargin));
    }
};

double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

} // namespace

Size SettingsWindowBody() { return {SidebarWidth() + kDetailWidth, kDefaultHeight}; }

// The scene sets no windowToolbarStyle (SplitWindow.cpp).
//@own: the toolbar of a window of columns
Window::TitlebarToolbar SettingsWindowToolbar() { return UnifiedToolbar(); }

// The panes' icons (section 39): each appex's CFBundleIcons > ISGraphicIconConfiguration. Appearance: symbol appearance
// (alias appearance.darkmode), enclosure Black; Wallpaper: photos (alias apple.photos), enclosure Cyan
// (systemCyan: light 0, 192, 232; dark 60, 211, 254); both symbols White.
//@re D SettingsHostUI sub_2A716DB70
std::vector<SidebarPane> SettingsPanes() {
    SidebarPane appearance{"Appearance", "appearance.darkmode"_symbol, {0.0f, 0.0f, 0.0f, 1.0f}, {0.0f, 0.0f, 0.0f, 1.0f}, {}, 0};
    SidebarPane wallpaper{"Wallpaper", "apple.photos"_symbol, {0.0f, 192 / 255.0f, 232 / 255.0f, 1.0f}, {60 / 255.0f, 211 / 255.0f, 254 / 255.0f, 1.0f}, {}, 1};
    return {appearance, wallpaper};
}

// -[NSWindow _setUpFirstResponderBeforeBecomingVisible] -> _setUpFirstResponder: the initial first responder is the content view and
// _selectFirstKeyView makes the first valid key view of the loop first responder; the window's only key view is the list.
bool SettingsSidebarFocusedAtOpen() { return true; }

// SettingsSidebarListState._searchState: 0 while the field is not presented (isPresented is state != 0, 0x100162220); 1 presented with
// no text (0x100166524); after a search's results stream ends, 3 when it gave nothing, else 2 (0x1001630b4).
//@re D SystemSettings sub_1001630B4
SettingsSearchState SettingsSearchStateOf(bool presented, const std::string& query, std::size_t matches) {
    if (!presented) return SettingsSearchState::Idle;
    if (query.empty()) return SettingsSearchState::Empty;
    return matches == 0 ? SettingsSearchState::NoResults : SettingsSearchState::Results;
}

// performSearch (0x100162744) asks CoreSpotlight's Settings index (CSUserQuery.settingsSearchResults); Glassier has its own two panes
// and no index, so a pane matches when its title holds the text.
//@own: Glassier's panes matched by their titles in place of the Settings index
std::vector<int> SettingsSearchMatches(const std::string& query) { return SettingsSearchMatches(query, SettingsPanes()); }

//@own: the panes whose titles or sections hold the text, case ignored
std::vector<int> SettingsSearchMatches(const std::string& query, const std::vector<SidebarPane>& list) {
    const auto lower = [](std::string text) {
        for (char& c : text) c = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        return text;
    };
    std::vector<int> panes;
    for (std::size_t i = 0; i < list.size(); ++i)
        if (query.empty() || lower(list[i].title).find(lower(query)) != std::string::npos || lower(list[i].section).find(lower(query)) != std::string::npos) panes.push_back(static_cast<int>(i));
    return panes;
}

SettingsSurface::SettingsSurface(std::filesystem::path resources, std::shared_ptr<Stage> stage, const std::string& pane, std::vector<SidebarPane> panes,
                                 bool contentBackground, WallpaperButton button)
    : resources_(std::move(resources)), stage_(std::move(stage)), panes_(std::move(panes)), window_(SettingsColumns()), contentBackground_(contentBackground), button_(std::move(button)) {
    if (const std::vector<int> found = SettingsSearchMatches(pane, panes_); !pane.empty() && !found.empty()) pane_ = found.front();
    history_ = SettingsHistory(pane_);
    presenter_.SetDescribe([this] { return Describe(); });
    inspector_ = std::make_shared<ViewInspector>();
    chrome_ = std::make_shared<Chrome>();
    chrome_->resources = resources_, chrome_->panes = panes_;
    chrome_->scroll = sidebarScroll_;
    chrome_->searched = [this](std::string text) { query_ = std::move(text); };
    // A click in the list makes it first responder, its selection emphasized.
    chrome_->chosen = [this](int next) {
        sidebarFocused_ = true;
        Choose(next);
    };
    chrome_->went = [this](bool back) { Go(back); };
    chrome_->toggled = [this] { ToggleSidebar(); };
    sidebar_ = std::make_unique<Components::HostingView>(Components::UnderToolbar(Runtime::Element(Chrome::Sidebar{chrome_}), ContentTop(), Runtime::Alignment::TopLeading()), [this](Size body) { return window_.ContentFrame(0, body.height); });
    toolbar_ = std::make_unique<Components::HostingView>(Runtime::Element(Chrome::Toolbar{chrome_}), [](Size body) { return Rect{0.0, 0.0, body.width, ContentTop()}; });
    measuring_ = std::async(std::launch::async, [resources = resources_] {
        std::string why;
        std::shared_ptr<const Components::LabelMeasure> made = Components::MakeSystemLabelMeasure(Glassier::Asset::SystemFont(resources), &why, resources);
        return std::pair(std::move(made), std::move(why));
    });
    // The photographs are decoded while the window and its GPU are made.
    if (panes_[static_cast<std::size_t>(pane_)].builtIn >= 0) glassPicker_.Preload(resources_);
}

//@own: the columns changed for ones whose sidebar collapses
void SettingsSurface::SetSidebarCollapses() {
    collapses_ = true;
    window_.SetColumns(CollapsingColumns());
}

//@own: the sidebar shown or hidden
void SettingsSurface::ToggleSidebar() {
    window_.ToggleSidebar();
    moving_ = true;
}

//@own: the pointer to the columns' reveal at the screen's edge; whether a frame is wanted
bool SettingsSurface::PointAtEdge(const Platform::PointerEvent& event) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!collapses_) return false;
    if (window_.PointAtEdge(event)) moving_ = true;
    return moving_;
}

//@own: a key typed while the focus is not in the sidebar, for the one that came out at the edge; whether it went
bool SettingsSurface::TypedElsewhere(Runtime::KeyModifiers modifiers) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (sidebarFocused_ || sidebar_->Input().FocusTakesText() || !window_.Typed(modifiers)) return false;
    return moving_ = true;
}

WindowContent SettingsSurface::Content() {
    WindowContent content;
    // The callbacks run on the window's thread while RunWindow holds the content; the surface outlives them through `self`.
    content.layers = [this](Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
        return Layers(renderer, parent, body, scale, appearance, error);
    };
    content.active = [this](bool active) {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        active_ = active;
        if (!active) tips_.Abort(Now());
    };
    content.moving = [this] { return moving_; };
    // The caret's next blink step is a frame asked for at its time, not frames on end until it.
    content.wake = [this]() -> std::optional<double> {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        std::optional<double> next = sidebar_->NextBlink();
        if (const std::optional<double> pane = detail_ ? detail_->NextBlink() : std::nullopt; pane && (!next || *pane < *next)) next = pane;
        // The preview's peek between its steps, likewise.
        if (const std::optional<double> peek = pickerFrame_.width > 0.0 ? glassPicker_.NextStep() : std::nullopt; peek && (!next || *peek < *next)) next = peek;
        if (const std::optional<double> presented = presenter_.Wake(); presented && (!next || *presented < *next)) next = presented;
        if (const std::optional<double> tip = tips_.Wake(Now()); tip && (!next || *tip < *next)) next = tip;
        return next;
    };
    content.pointer = [this](const Platform::PointerEvent& event) {
        if (PointDrag(event)) return true;
        const bool edge = PointAtEdge(event), told = Pointer(event) || edge, wanted = PointTips(event) || LiftDrag() || told;
        if (std::exchange(*buttonAsked_, false)) ShowButtonPopover();
        return wanted;
    };
    content.scroll = [this](const Platform::ScrollEvent& event) { Scroll(event); };
    content.touch = [this](Point point) { return Touched(point); };
    content.key = [this](Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
        if (key == Runtime::Key::Escape && CancelDrag()) return true;
        if (std::lock_guard<std::recursive_mutex> lock(mutex_); presenter_.TakesKeys()) return presenter_.Key(key, phase, modifiers), moving_ = true;
        const bool went = phase == Runtime::KeyPhase::Down && TypedElsewhere(modifiers);
        return Key(key, phase, modifiers) || went;
    };
    content.text = [this](const std::string& utf8) {
        if (std::lock_guard<std::recursive_mutex> lock(mutex_); presenter_.TakesKeys()) return presenter_.Text(utf8), static_cast<void>(moving_ = true);
        TypedElsewhere({});
        Text(utf8);
    };
    content.composition = [this](const std::string& utf8, std::size_t caret) {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (presenter_.TakesKeys()) return presenter_.Compose(utf8, caret), static_cast<void>(moving_ = true);
        if (sidebar_->Input().Composition(utf8, caret) || (detail_ && detail_->Input().Composition(utf8, caret))) moving_ = true;
    };
    content.caret = [this]() -> std::optional<Rect> {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        if (presenter_.TakesKeys()) return presenter_.Caret();
        if (menus_.Open()) return std::nullopt;
        const std::optional<Rect> search = sidebar_->Input().Caret();
        return search || !detail_ ? search : detail_->Input().Caret();
    };
    content.transfer = [this](Platform::DropPhase phase, Point point, const Runtime::Transfer& transfer) {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        return Drop(phase, point, transfer);
    };
    content.accessibility = [this] {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        std::vector<Runtime::AccessibilityNode> tree;
        std::uint64_t space = 0;
        for (Components::HostingView* view : {toolbar_.get(), sidebar_.get(), detail_.get()}) {
            ++space;
            if (view != nullptr) std::ranges::move(view->Accessibility(space), std::back_inserter(tree));
        }
        if (std::vector<Runtime::AccessibilityNode> menus = menus_.Accessibility(space + 1, Now()); !menus.empty()) {
            Runtime::Unfocus(tree);
            std::ranges::move(menus, std::back_inserter(tree));
        }
        presenter_.Accessibility(tree, space + 2);
        return tree;
    };
    content.acts = [this](const std::function<void()>& run) {
        {
            std::lock_guard<std::recursive_mutex> lock(mutex_);
            run();
            presenter_.Acted();
        }
        if (std::exchange(*buttonAsked_, false)) ShowButtonPopover();
    };
    content.overText = [this](Point point) { return OverText(point); };
    // A sidebar that collapses does so by its divider too.
    content.columnResize = [this](Point point) {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        return collapses_ ? window_.ResizeAt(point) : std::nullopt;
    };
    content.takesPointer = [this](Point point) { return TakesPointer(point); };
    content.wakes = [this](std::function<void()> request) {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        wake_ = std::move(request), presenter_.SetWake(wake_), dragging_.SetWake(wake_);
        for (Components::HostingView* view : {sidebar_.get(), toolbar_.get(), detail_.get()})
            if (view != nullptr) view->SetWake(wake_);
    };
    content.released = [this] { Release(); };
    return content;
}

Components::HostingView& SettingsSurface::Detail() {
    if (!detail_) {
        if (!thumbnails_) thumbnails_ = std::make_shared<WallpaperThumbnails>(resources_);
        // Add Photo's Choose File… (fileImporter, image files) on a thread of its own, the chosen file shown as the person's photograph.
        auto addPhoto = [stage = stage_, choosing = choosing_] {
            if (choosing->exchange(true)) return;
            std::thread([stage, choosing] {
                std::string error;
                if (const std::optional<std::filesystem::path> file = Platform::ChooseImageFile(&error)) {
                    const std::u8string utf8 = file->u8string();
                    StageChoices next = stage->Choices();
                    next.backdrop = BackdropKind::Photograph, next.photograph = kStagePhotoFile, next.file.assign(utf8.begin(), utf8.end());
                    stage->Choose(next);
                }
                choosing->store(false);
            }).detach();
        };
        // The Color well's activation (NSColorWell activate:): the shared colour panel with the well's colour, the well active while it is
        // open; the panel is continuous for it, each colour it sets is the colour around the picture at once and written when it closes.
        auto pickColour = [stage = stage_, picking = picking_, resources = resources_, dark = dark_](ColourTarget target) {
            const auto slot = [target, dark](StageChoices& choices) -> Color& {
                return target == ColourTarget::BlueprintPaper   ? choices.BlueprintFor(dark).paper
                       : target == ColourTarget::BlueprintLines ? choices.BlueprintFor(dark).lines
                                                                : choices.fill;
            };
            picking->store(static_cast<int>(target));
            StageChoices now = stage->Choices();
            SharedColorPanel(resources).Open(
                slot(now),
                [stage, slot](Color colour) {
                    StageChoices next = stage->Choices();
                    slot(next) = colour;
                    stage->Set(next);
                },
                [stage, picking] {
                    picking->store(0);
                    stage->Choose(stage->Choices());
                });
        };
        *shown_ = stage_->Choices();
        pickingShown_ = picking_->load();
        const SidebarPane& chosen = panes_[static_cast<std::size_t>(pane_)];
        std::function<void()> press;
        if (button_.popover) press = [asked = buttonAsked_] { *asked = true; };
        Runtime::Element body = chosen.detail ? chosen.detail()
                                              : Runtime::Element(SettingsPane{chosen.builtIn, stage_, glassPicker_.Text(kLiquidGlassHeading), thumbnails_, shelves_, shown_, std::move(addPhoto),
                                                                              std::move(pickColour), static_cast<ColourTarget>(pickingShown_), dark_, button_.title, std::move(press), stage_->Choices()});
        // The Form scrolls in its column, under the toolbar: the column's whole width, whatever the width of what is in it.
        body = std::move(body).Frame({.maxWidth = std::numeric_limits<double>::infinity(), .alignment = Runtime::Alignment::TopLeading()});
        detail_ = std::make_unique<Components::HostingView>(Runtime::Element(Components::ScrollContainer{{.model = detailScroll_}, std::move(body)}), [this](Size body) { return window_.Frame(1, body.height); });
        // The Wallpaper pane's pictures go between the boxes and the controls.
        detail_->SetDrawsFormBoxes(false);
        detail_->SetWake(wake_);
    }
    return *detail_;
}

// A visit to the pane shown is no visit; one elsewhere drops what is after it in the history, then goes to its end.
//@re D SystemSettings sub_100073254
void SettingsHistory::Visit(int pane) {
    if (panes_[at_] == pane) return;
    panes_.resize(at_ + 1);
    panes_.push_back(pane);
    ++at_;
}

//@re D SystemSettings sub_10006DF98
std::optional<int> SettingsHistory::Back() {
    if (!CanGoBack()) return std::nullopt;
    return panes_[--at_];
}

//@re D SystemSettings sub_10006E360
std::optional<int> SettingsHistory::Forward() {
    if (!CanGoForward()) return std::nullopt;
    return panes_[++at_];
}

//@own: a pane chosen, which the history records
void SettingsSurface::Choose(int pane) {
    history_.Visit(pane);
    Show(pane);
}

//@own: a step in the history, which records nothing
void SettingsSurface::Go(bool back) {
    if (const std::optional<int> pane = back ? history_.Back() : history_.Forward()) Show(*pane);
}

//@own: another pane in the detail
void SettingsSurface::Show(int pane) {
    if (pane == pane_) return;
    pane_ = pane;
    if (detail_) detail_->ReleaseLayers();
    inspector_->Forget(), detail_.reset();
    detailScroll_ = std::make_shared<Components::ScrollModel>(), shelves_->clear();
}

// The cancel button and Escape empty the field (-[NSSearchFieldCell _searchFieldCancel:] 0x18a6c2b20: select all and delete, the
// focus kept; AppKitSearchFieldCoordinator.textFieldDidCancel 0x19b8f7eb8 sets the text to ""); Command-F empties a field that holds
// text and presents the search (SettingsAppCommands 0x10002e268). The field is made again with no text and focused once laid out.
//@re D SystemSettings sub_10002E268
void SettingsSurface::ClearSearch(bool focus) {
    query_.clear();
    ++searches_;
    focusSearch_ = focus;
    if (focus) searching_ = true, sidebarFocused_ = false;
}

//@own: the panes the list shows in the search's state
std::vector<int> SettingsSurface::Listed() const {
    const std::vector<int> matches = SettingsSearchMatches(query_, panes_);
    switch (SettingsSearchStateOf(searching_, query_, matches.size())) {
    case SettingsSearchState::Results: return matches;
    case SettingsSearchState::NoResults: return {};
    // With no text the list holds the recent navigation records (0x100091a38), whose rows are not read: the panes stay.
    default: {
        std::vector<int> all;
        for (std::size_t i = 0; i < panes_.size(); ++i) all.push_back(static_cast<int>(i));
        return all;
    }
    }
}

// Command-F (SettingsAppCommands, KeyEquivalent "F" with .command, 0x10002cf84; Control here); in the field, the down arrow moves the
// focus to the list's first selectable row (AppKitSearchFieldCoordinator.moveFocusToSidebarList 0x19b8fb97c), Escape empties it; its
// other keys are its own.
//@re D SwiftUI AppKitSearchField.textView(_:doCommandBy:)
bool SettingsSurface::Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (inspector_->Key(key, phase, modifiers)) return moving_ = true;
    if (menus_.Open()) {
        menus_.OnKey(key, phase, Now());
        moving_ = true;
        return true;
    }
    // Toggle Sidebar (SwiftUI's hidden menu item, Option-Command-S 0x19a952340; Control here).
    if (collapses_ && key == Runtime::Key::S && modifiers.control && modifiers.option) {
        if (phase == Runtime::KeyPhase::Down) ToggleSidebar();
        return true;
    }
    if (key == Runtime::Key::F && modifiers.control) {
        // What it does with the sidebar hidden is not read: nothing.
        if (phase == Runtime::KeyPhase::Down && !window_.Columns().Collapsed(0)) {
            if (!query_.empty()) ClearSearch(true);
            else if (sidebar_->Input().FocusText()) searching_ = true, sidebarFocused_ = false;
            else ClearSearch(true);
            moving_ = true;
        }
        return true;
    }
    // Back and Forward (KeyEquivalent "[" and "]" with .command, 0x10006a8ac; Control here).
    if ((key == Runtime::Key::LeftBracket || key == Runtime::Key::RightBracket) && modifiers.control) {
        if (phase == Runtime::KeyPhase::Down) Go(key == Runtime::Key::LeftBracket), moving_ = true;
        return true;
    }
    if (!sidebar_->Input().FocusTakesText()) {
        // A pane's own fields take the keys the search does not.
        const bool taken = detail_ && detail_->OnKey(key, phase, modifiers);
        if (taken) moving_ = true;
        return taken;
    }
    if (key == Runtime::Key::Down) {
        if (phase == Runtime::KeyPhase::Down) {
            const std::vector<int> listed = Listed();
            if (!listed.empty()) {
                sidebar_->Input().Focus(std::nullopt);
                sidebarFocused_ = true;
                Choose(listed.front());
            }
            moving_ = true;
        }
        return true;
    }
    if (key == Runtime::Key::Escape) {
        if (phase == Runtime::KeyPhase::Down) ClearSearch(true), moving_ = true;
        return true;
    }
    const bool taken = sidebar_->Input().KeyEvent(key, phase, modifiers);
    if (taken) moving_ = true;
    return taken;
}

//@own: typed text to the search field, else to a pane's focused field
bool SettingsSurface::Text(const std::string& utf8) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const bool taken = sidebar_->Input().Text(utf8) || (detail_ && detail_->Input().Text(utf8));
    if (taken) moving_ = true;
    return taken;
}

//@own: the I-beam over the search field's line or a pane's field
bool SettingsSurface::OverText(Point point) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (presenter_.TakesPointer(point)) return presenter_.OverText(point);
    return sidebar_->Input().OverText(point) || (detail_ && detail_->Input().OverText(point));
}

//@own: the search field, the toolbar's buttons, and everything while a menu is open; what scrolls under the title bar leaves it to the window
bool SettingsSurface::TakesPointer(Point point) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (presenter_.TakesPointer(point)) return presenter_.Covers(point);
    return menus_.Open() || sidebar_->Input().OverText(point) || toolbar_->Input().Takes(point);
}

//@own: the popovers are made over a window and go with it
void SettingsSurface::SetHost(Platform::WindowHost* host) {
    window_.SetHost(host), presenter_.SetHost(host), tips_.SetHost(host), dragging_.SetHost(host);
    buttonPopover_.reset();
    if (host != nullptr && button_.popover) buttonPopover_ = button_.popover(*host);
}

//@own: the popover about the button as the last layout placed it, outside the surface's lock: it reads the window's picture
void SettingsSurface::ShowButtonPopover() {
    if (!buttonPopover_ || !detail_) return;
    for (const Runtime::DrawItem& item : detail_->List()) {
        if (item.kind != Components::PushButtonKind || static_cast<const Components::PushButtonDrawing*>(item.payload.get())->title != button_.title) continue;
        const Rect button{detail_->Origin().x + item.frame.x, detail_->Origin().y + item.frame.y, item.frame.width, item.frame.height};
        std::string error;
        if (!buttonPopover_->Show(button, dark_ ? Appearance::Dark : Appearance::Light, measure_, &error)) std::fprintf(stderr, "%s: %s\n", button_.title.c_str(), error.c_str());
        return;
    }
}

void SettingsSurface::Scroll(const Platform::ScrollEvent& event) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const double now = Now();
    if (presenter_.Scroll(event)) return static_cast<void>(moving_ = true);
    if (menus_.Open()) {
        menus_.OnWheel(event.position, event.lines, now);
        moving_ = true;
        return;
    }
    const bool sidebar = window_.ColumnAt(event.position.x) == 0;
    // Over the card the picker's own ScrollView scrolls (it never forwards its wheel to the Form: _scrollInputForwardingBehavior(.never)).
    if (!sidebar && pickerFrame_.width > 0.0) {
        Platform::ScrollEvent local = event;
        local.position = {event.position.x - pickerFrame_.x, event.position.y - pickerFrame_.y};
        const std::optional<Rect> card = glassPicker_.CardFrame();
        const bool overCard = card && local.position.x >= card->x && local.position.x < card->x + card->width && local.position.y >= card->y &&
                              local.position.y < card->y + card->height;
        if (glassPicker_.OnScroll(local, now) || overCard) {
            moving_ = true;
            return;
        }
    }
    if (sidebar ? sidebar_->OnScroll(event, now) : detail_ && detail_->OnScroll(event, now)) moving_ = true;
}

//@own: as Scroll sends them
Runtime::TouchTarget SettingsSurface::Touched(Point point) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (const std::optional<Runtime::TouchTarget> over = presenter_.Touched(point)) return *over;
    if (menus_.Open() || toolbar_->Input().Takes(point)) return {};
    if (window_.ColumnAt(point.x) == 0) return sidebar_->Touched(point);
    if (!detail_) return {};
    Runtime::TouchTarget at = detail_->Touched(point);
    const Point in{point.x - pickerFrame_.x, point.y - pickerFrame_.y};
    if (const std::optional<Rect> card = pickerFrame_.width > 0.0 ? glassPicker_.CardFrame() : std::nullopt;
        card && in.x >= card->x && in.y >= card->y && in.x < card->x + card->width && in.y < card->y + card->height)
        at.down = true;
    return at;
}

//@own: a drag within the window takes the pointer
bool SettingsSurface::PointDrag(const Platform::PointerEvent& event) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!dragging_.Holds()) return false;
    dragging_.Pointer(event);
    return moving_ = true;
}

//@own: a drag that a press in the pane has begun
bool SettingsSurface::LiftDrag() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!detail_ || !dragging_.Take(*detail_)) return false;
    tips_.Abort(Now());
    return moving_ = true;
}

//@own: a drag within the window given up; false without one
bool SettingsSurface::CancelDrag() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!dragging_.Holds()) return false;
    dragging_.Cancel();
    return moving_ = true;
}

//@own: a drag over the pane, of this window or from another; the lock is the caller's
Runtime::DropOperation SettingsSurface::Drop(Runtime::DropPhase phase, Point point, const Runtime::Transfer& transfer) {
    if (!detail_) return Runtime::DropOperation::None;
    moving_ = true;
    return detail_->Input().Drop(toolbar_->Input().Takes(point) ? Runtime::DropPhase::Leave : phase, point, transfer);
}

//@own: the tool tip of the pane's view under the pointer; a press ends it
bool SettingsSurface::PointTips(const Platform::PointerEvent& event) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    using Type = Platform::PointerEvent::Type;
    if (event.type == Type::Down) return tips_.Abort(Now()), false;
    const bool over = active_ && detail_ && !menus_.Open() && event.type != Type::Leave && event.type != Type::Cancel && !toolbar_->Input().Takes(event.position);
    return tips_.Over(over ? detail_->Input().Help(event.position) : std::nullopt, event.position, Now());
}

bool SettingsSurface::Pointer(const Platform::PointerEvent& event) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (inspector_->Pointer(event)) return moving_ = true;
    if (inspector_->Shows()) moving_ = true;
    using Type = Platform::PointerEvent::Type;
    const Runtime::PointerPhase phase = Platform::PhaseOf(event.type);
    if (presenter_.Pointer(event)) return moving_ = true;
    // An open menu takes every event (a Picker's, NSPopUpButtonCell's tracking).
    if (menus_.Open()) {
        menus_.OnPointer(phase, event.position, Now());
        moving_ = true;
        return true;
    }
    // The other button asks the pane for its context menu.
    if (Platform::OtherButton(event)) {
        if (event.button != 1 || event.type != Type::Down || !Detail().OnSecondaryPress(event.position)) return false;
        return moving_ = true;
    }
    // The toolbar's buttons are over everything else.
    const bool held = toolbar_->Input().Pressing(), over = toolbar_->Input().Takes(event.position);
    const bool toolbar = toolbar_->OnPointer(phase, event.position, event.clicks, event.modifiers);
    if (toolbar) moving_ = true;
    if (held || (over && event.type == Type::Down)) return true;
    if (collapses_ && window_.PointDivider(event)) return moving_ = true;
    // The sidebar: a press in its search field makes that first responder (the list's selection then unemphasized) and presents the search, one
    // on a row chooses it; a press elsewhere takes the field's focus away, the search staying presented while it holds text.
    if (event.type == Type::Down) {
        const bool inField = sidebar_->Input().OverText(event.position), inSidebar = window_.ColumnAt(event.position.x) == 0;
        if (!inField) {
            sidebar_->Input().Focus(std::nullopt);
            if (query_.empty()) searching_ = false;
        }
        if (inField) {
            if (detail_) detail_->Input().Focus(std::nullopt);
            searching_ = true, sidebarFocused_ = false;
        } else if (!inSidebar) {
            sidebarFocused_ = false;
        }
        const bool taken = sidebar_->Input().Takes(event.position);
        sidebar_->OnPointer(phase, event.position, event.clicks, event.modifiers);
        if (taken) return true;
    } else {
        sidebar_->OnPointer(phase, event.position, event.clicks, event.modifiers);
    }
    // The picker's buttons and slider take the pointer in its own coordinates; a press on the picker stays its own.
    if (pickerFrame_.width > 0.0) {
        Platform::PointerEvent local = event;
        local.position = {event.position.x - pickerFrame_.x, event.position.y - pickerFrame_.y};
        const LiquidGlassState before = glassPicker_.State();
        if (glassPicker_.OnPointer(local)) moving_ = true;
        // The slider is the preference (GlassStyleModel, 0x2612d1d30 and 0x2612d1f3c): previewTintAmount while it moves, every glass of
        // this program with it; commitTintAmount when the knob is let go, the default written for every program.
        const LiquidGlassState after = glassPicker_.State();
        if (after.amount != before.amount) PreviewGlassTintAmount(static_cast<float>(after.amount));
        if (before.slider == Components::InteractionState::Pressed && after.slider != Components::InteractionState::Pressed) {
            std::string reason;
            if (!CommitGlassTintAmount(static_cast<float>(after.amount), &reason)) std::fprintf(stderr, "Settings: %s\n", reason.c_str());
        }
        const bool over = local.position.x >= 0.0 && local.position.x < pickerFrame_.width && local.position.y >= 0.0 &&
                          local.position.y < pickerFrame_.height;
        if (event.type == Type::Down && over) return true;
    }
    return Detail().OnPointer(phase, event.position, event.clicks, event.modifiers, Now()) || toolbar;
}

bool SettingsSurface::Layers(Platform::WindowRenderer& renderer, Render::Layer& parent, Size body, double scale, Appearance appearance, std::string* error) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const double now = Now();
    window_.SetDirection(Asset::ProgramRightToLeft() ? Runtime::LayoutDirection::RightToLeft : Runtime::LayoutDirection::LeftToRight);
    window_.Step(body.width, now);
    const std::filesystem::path font = Glassier::Asset::SystemFont(resources_), symbols = resources_;
    if (!measure_) {
        std::string why;
        if (measuring_.valid()) std::tie(measure_, why) = measuring_.get();
        else measure_ = Components::MakeSystemLabelMeasure(font, &why, symbols);
        if (!measure_) {
            if (error != nullptr) *error = std::move(why);
            return false;
        }
    }
    if (!fonts_) {
        if (!form_.SetFonts(renderer.Context(), font, symbols, error) || !wallpaper_.SetFonts(renderer.Context(), font, symbols, error) ||
            !menus_.Prepare(renderer.Context(), font, symbols, error))
            return false;
        fonts_ = true;
    }
    if (panes_[static_cast<std::size_t>(pane_)].builtIn >= 0 && !glassPicker_.PrepareFiles(resources_, error)) return false;
    // The stage changed under the pane (another program's choice, a file chosen on the dialog's thread): the pane is made again on it.
    const bool dark = appearance == Appearance::Dark;
    const bool stale = stale_.exchange(false);
    if (detail_ && (stale || stage_->Choices() != *shown_ || picking_->load() != pickingShown_ || dark != dark_)) detail_->ReleaseLayers(), inspector_->Forget(), detail_.reset();
    dark_ = dark;
    Components::HostingView& detail = Detail();
    // A menu a control asked for, its place taken from the leaf that asked before the layout makes the leaves again.
    std::optional<Components::MenuRequest> asked = detail.TakeMenu();
    if (!detail.PrepareLayers(renderer.Context(), font, symbols, error)) return false;
    Components::HostingEnvironment environment{appearance, active_, scale, measure_, App::SystemClipboard()};
    environment.fullKeyboardAccess = fullKeyboardAccess_;
    environment.safeArea.top = ContentTop();
    detail.Layout(body, environment);
    detail.UpdateLayers(renderer.Layers(), body, scale, now);

    // The Form's boxes and dividers under its texts and controls.
    std::vector<Components::ControlOverlay> formParts;
    Components::AppendGroupedFormParts(detail.List(), detail.Origin(), formParts);
    form_.Update(renderer.Layers(), formParts, {}, body, scale);
    // The Wallpaper pane's pictures, discs and rings over the Form's boxes, under its texts; Freeform's canvas in a tile cut at its corners.
    std::vector<Components::ControlOverlay> wallpaperParts;
    Components::AppendWallpaperParts(detail.List(), detail.Origin(), appearance, wallpaperParts);
    wallpaper_.Update(renderer.Layers(), wallpaperParts, {}, body, scale);
    std::vector<Render::Layer*> gridTiles;
    for (const Runtime::DrawItem& item : detail.List()) {
        const bool preview = item.kind == Components::WallpaperPreviewLeaf;
        if ((!preview && item.kind != Components::WallpaperThumbnailLeaf) || item.payload == nullptr) continue;
        if (static_cast<const Components::WallpaperItem*>(item.payload.get())->id != kGridItem) continue;
        const std::size_t i = gridTiles.size();
        if (i == grids_.size()) {
            gridHolders_.push_back(std::make_unique<Render::Layer>());
            grids_.push_back(std::make_unique<Components::CanvasDotGridLayers>(renderer.Context()));
            gridHolders_.back()->SetMasksToBounds(true), gridHolders_.back()->SetCornerCurve(1);
        }
        Render::Layer& holder = *gridHolders_[i];
        Components::SetLayerFrame(holder, {detail.Origin().x + item.frame.x, detail.Origin().y + item.frame.y, item.frame.width, item.frame.height});
        const double corner = preview ? Components::WallpaperPreviewCorner : Components::WallpaperTileCorner;
        if (holder.Fields().cornerRadius != corner) holder.SetCornerRadius(corner);
        if (!grids_[i]->Update({item.frame.width, item.frame.height}, scale, appearance == Appearance::Dark, error)) return false;
        Render::Layer* const child[] = {&grids_[i]->Root()};
        Components::ArrangeSublayers(holder, child);
        gridTiles.push_back(&holder);
    }

    // The sidebar's list and the toolbar over the detail, as the surface's state has them.
    const bool none = SettingsSearchStateOf(searching_, query_, SettingsSearchMatches(query_, panes_).size()) == SettingsSearchState::NoResults;
    chrome_->showSidebar({Listed(), pane_, sidebarFocused_, query_, searches_, none});
    // The window's buttons with the settings button beside them; that one stays in full screen.
    const Rect buttons = Window::SharingBodyFrame(SettingsWindowToolbar());
    const double leading = collapses_ ? buttons.x + buttons.width : 0.0;
    chrome_->showToolbar({panes_[static_cast<std::size_t>(pane_)].title, history_.CanGoBack(), history_.CanGoForward(), collapses_, window_.SidebarEdge(), leading});
    for (Components::HostingView* view : {sidebar_.get(), toolbar_.get()}) {
        if (!view->PrepareLayers(renderer.Context(), font, symbols, error)) return false;
        view->Layout(body, environment);
        if (view == sidebar_.get() && focusSearch_) focusSearch_ = !view->Input().FocusText();
        if (view == sidebar_.get()) view->SetEdgeEffect(window_.EdgeEffect(0, *view, body.height));
        view->UpdateLayers(renderer.Layers(), body, scale, now);
    }

    Components::SetLayerFrame(form_.Root(), {0.0, 0.0, body.width, body.height});
    Components::SetLayerFrame(wallpaper_.Root(), {0.0, 0.0, body.width, body.height});
    SplitWindow::Contents contents;
    contents.columns.resize(2);
    SplitWindow::Column &listed = contents.columns[0], &shown = contents.columns[1];
    listed.layers = {&sidebar_->Root()}, listed.scrolls = {{.away = sidebarScroll_->Offset() > Components::ScrollPocketThreshold}};
    const Rect list = window_.ContentFrame(0, body.height);
    const Components::TitlebarBars bars = Components::TitlebarAccessoryEdge(sidebar_->List(), sidebar_->Origin(), list);
    listed.edge = window_.EdgeEffect(0, *sidebar_, body.height) != nullptr;
    listed.scrolls.front().bars = bars.edge, listed.scrolls.front().soft = bars.soft;
    contents.toolbar = &toolbar_->Root();
    if (!contentBackground_) contents.ground = SplitWindow::Ground::Stage;   // without it (a window over the stage's backdrop) the glass and the detail sit over what the stage shows
    const Rect column = window_.Frame(1, body.height);
    shown.scrolls = {{column.x, column.width, detailScroll_->Offset() > Components::ScrollPocketThreshold}};
    shown.layers = {&form_.Root()};
    shown.layers.insert(shown.layers.end(), gridTiles.begin(), gridTiles.end());
    shown.layers.push_back(&wallpaper_.Root()), shown.layers.push_back(&detail.Root());
    // The Liquid Glass picker in its row's place, its own heading left to the Form's text.
    pickerFrame_ = {};
    for (const Runtime::DrawItem& item : detail.List())
        if (item.kind == kGlassPickerKind)
            pickerFrame_ = {detail.Origin().x + item.frame.x, detail.Origin().y + item.frame.y, item.frame.width, item.frame.height};
    if (pickerFrame_.width > 0.0) {
        if (!glassPicker_.PrepareLayers(renderer.Context(), resources_, error)) return false;
        glassPicker_.SetPlacement({0.0, false});
        // The slider shows the preference as the process holds it, another program's write included.
        glassPicker_.SetAmount(Components::GlassDiffusionKey::DefaultValue().amount);
        glassPicker_.SetPeek(true);
        glassPicker_.Advance(now);
        Components::SetLayerFrame(glassPickerRoot_, pickerFrame_);
        glassPicker_.UpdateLayers(renderer.Layers(), glassPickerRoot_, {pickerFrame_.width, pickerFrame_.height}, scale, appearance);
        shown.layers.push_back(&glassPickerRoot_);
    }
    std::vector<Render::Layer*> order = window_.Update(renderer, contents, body, scale, appearance, now);
    laid_ = {body, environment};
    if (!presenter_.Update({renderer, body, scale, now, environment, font, symbols, 0.0}, Components::PresentationsOf(detail.List(), detail.Origin()), error)) return false;
    std::ranges::copy(presenter_.Layers(), std::back_inserter(order));
    // A menu a control asked for, over everything in the window.
    if (asked) menus_.Show(std::move(*asked), *measure_, {0.0, 0.0, body.width, body.height}, appearance, scale, now);
    menus_.Step(now);
    menus_.Update(renderer.Layers(), body, scale);
    order.push_back(&menus_.Root());
    std::ranges::copy(dragging_.Layers(renderer, body, scale), std::back_inserter(order));
    if (menus_.Open() || dragging_.Holds()) tips_.Abort(now);
    if (!tips_.Update(renderer, body, scale, now, appearance, measure_, font, symbols, error)) return false;
    std::ranges::copy(tips_.Layers(), std::back_inserter(order));
    if (ViewInspector::Enabled()) {
        std::vector<ViewInspector::Tree> trees{{&detail}, {sidebar_.get()}, {toolbar_.get()}};
        Point corner{};
        if (Components::HostingView* const modal = presenter_.ModalView(&corner)) trees.push_back({modal, corner});
        if (!inspector_->Update(renderer, trees, body, scale, now, environment, font, symbols, error)) return false;
        if (inspector_->Shows()) order.push_back(&inspector_->Root());
    }
    Components::ArrangeSublayers(parent, order);
    moving_ = window_.Moving() || menus_.NeedsFrame() || presenter_.Moving() || detail.NeedsFrame() || sidebar_->NeedsFrame() || toolbar_->NeedsFrame() || (pickerFrame_.width > 0.0 && glassPicker_.Moving());
    return true;
}

//@own: the pane laid out again when a state of it was written, and what it presents now; none when nothing was
std::optional<std::vector<Components::PresentationAt>> SettingsSurface::Describe() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!detail_ || !detail_->Stale() || !laid_.second.measure) return std::nullopt;
    detail_->Layout(laid_.first, laid_.second);
    return Components::PresentationsOf(detail_->List(), detail_->Origin());
}

void SettingsSurface::Release() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (buttonPopover_) buttonPopover_->Release();
    if (detail_) detail_->ReleaseLayers();
    sidebar_->ReleaseLayers(), toolbar_->ReleaseLayers();
    glassPicker_.ReleaseLayers();
    window_.Release();
    grids_.clear(), gridHolders_.clear();
    menus_.Release(), presenter_.Release(), tips_.Release(), dragging_.Release(), inspector_->Release();
    for (Components::ControlLayers* layers : {&form_, &wallpaper_}) layers->Release();
    fonts_ = false;
}

} // namespace Glassier::App
