#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/Shortcut.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// A menu as AppKit's NSContextMenuImpl lays one out on 26B131 (Notes: AppKit\ContextMenu.md) over DesignLibrary's menu glass
// (Material/Recipe/MenuRecipe.h). It knows no window: a host gives it one, the body behind it and the events.
//
// The selection is the plain accent: the visual effect material 36, emphasized, is NSVisualEffectViewColorMatrixImpl's fill of
// controlAccentColor with no filter.
//
// An item's image (Notes: AppKit\MenuItemImage26B131.md): a symbol at the menu font's size, semibold, small scale, in the title's
// colour, centred in the row in a column as wide as the menu's widest symbol; the title starts 6 past the column. The titles of the
// items without one are indented alike only in a section (between separators) where more items have a symbol than not.
//
// A section's header (_NSMenuItemSectionHeaderFontForFont): the emphasized header font, at 11/13 of the menu's size, in the tertiary
// label colour. That the emphasis is the semibold is not read (seam MenuHeaderWeight).
//
// A palette (an item whose submenu is presented inline, NSInlineMenuItemView; Notes: AppKit\ZoomButtonMenu26B131.md, section 7): the items of
// one, side by side in a row of their own, each its symbol at 17 points, medium, in a box of 30.
//
// Seams: MenuPaletteSymbol (the palette's view sets a symbol configuration of its own over the item's, and which one wins is not read: the
// item's is taken), MenuPaletteKeys (left and right go along a palette, up and down leave it: AppKit's keys in one are not read),
// MenuTitleColour (CoreUI's menu effect is taken as the label colour), MenuStateImage (the mark is the SF Symbol checkmark at
// the font's size), MenuSelectionCorner (a circular corner of 7 where AppKit's is continuous).
namespace Glassier::Components {

struct MenuItem {
    std::string title = {};
    bool enabled = true;
    bool checked = false;
    std::shared_ptr<const Image> mark = {};   // a mark in the tick's place, its alpha drawn in the title's colour at `markSize` points
    Size markSize{};
    std::string markKey = {};
    // An alternate (isAlternate) shares the row of the item before it: of those together the one that asks for the most of the modifiers held
    // shows, the first when none of them are.
    bool alternate = false;
    Runtime::KeyModifiers modifiers{};
    bool separator = false;
    // The item's keys: of its own, or those a command of the program's has now (Glassier/Runtime/KeyBindings.h). In a program's menus
    // (GlassierApp/Commands.h) and in a MenuButton's they do what the item does while no menu is open; in a menu elsewhere they are shown.
    std::optional<Runtime::KeyboardShortcut> shortcut = {};
    std::string command = {};
    std::string keyEquivalent = {};   // or a text shown in their place
    std::string symbol = {};          // the item's image, a symbol's name, shown (preferredImageVisibility visible)
    std::function<std::shared_ptr<const Image>()> picture = {};   // or a picture, 16 by 16 (a file's icon), null until it is there; its key tells it from others
    std::string pictureKey = {};
    bool palette = false;        // one of a palette's: it stands beside the palette items next to it, by its symbol alone
    bool hierarchical = false;   // its symbol's layers at their levels' opacities (configurationPreferringHierarchical)
    bool header = false;         // a section's header (sectionHeaderWithTitle:), which cannot be chosen
    std::function<void()> action = {};
    std::function<void(bool)> highlight = {};   // told when the highlight comes to the item, and when it leaves it or the menu closes
    std::vector<MenuItem> submenu = {};
    std::function<std::vector<MenuItem>()> opens = {};   // or one made each time it opens (a folder's files)
    bool Marked() const { return checked || mark; }
    bool HasSubmenu() const { return !submenu.empty() || opens; }
    std::optional<Runtime::KeyboardShortcut> Keys() const;
    // What the item shows at its end, as the person has shortcuts written.
    std::string KeyText() const;

    static MenuItem Header(std::string title) {
        MenuItem item;
        item.title = std::move(title), item.header = true, item.enabled = false;
        return item;
    }
    static MenuItem Separator() {
        MenuItem item;
        item.separator = true;
        return item;
    }
};
// The first live item with the keys, its submenus' too; null when there is none.
const MenuItem* ItemWithKeys(const std::vector<MenuItem>& items, const Runtime::KeyboardShortcut& pressed);

// A program's own selection in place of the accent and its white content (Glassier's, no AppKit counterpart).
struct MenuSelection {
    Color fill, content;
};

// A control's or a view's wish to show a menu. `owner` is the handler whose leaf `at` is a point of.
struct MenuRequest {
    std::vector<MenuItem> items;
    ControlSize controlSize = ControlSize::Regular;
    double minWidth = 0.0;
    // A pop-up menu puts this item's title at `at` (its leading edge and the middle of its line); a pull-down menu is under `below`, a
    // submenu beside `beside`, its parent's item (the space's rectangles); none of them puts the menu's top-left at `at`.
    std::optional<std::size_t> positioned;
    std::optional<Rect> below, beside;
    Point at;
    const Runtime::InputHandler* owner = nullptr;
    bool pressed = true;         // a pointer press opened it, and its release may choose
    // The pointer resting here opened it: off this rectangle and off every menu for MenuLeaveSeconds, it closes.
    std::optional<Rect> hovered = {};
    std::function<void()> closed;
    std::optional<MenuSelection> selection;   // its submenus' too
    std::optional<Color> tint = {};           // the selection's colour in place of the program's accent, its submenus' too
    bool rightToLeft = false;                 // the menu, its submenus and where they open are the mirror's; `at` is then its top-right
};

struct MenuPresenterKey {
    using Value = std::shared_ptr<const std::function<void(MenuRequest)>>;
    static Value DefaultValue() { return nullptr; }
};

double MenuLineHeight(ControlSize size);
double MenuOuterPadding(ControlSize size);
inline constexpr double MenuCornerRadius = 12.0;
inline constexpr double MenuFadeSeconds = 0.236;
inline constexpr double MenuLeaveSeconds = 0.2;   // NSZoomButtonMenuDismissalTimeout

// One menu laid out and placed. A menu that does not fit the screen shows a part of itself: its frame is what of it is on the screen,
// grows as it scrolls until it fills the screen, and an arrow stands for the rows past each end.
class Menu {
public:
    Menu(MenuRequest request, const LabelMeasure& measure, double scale);

    // The whole menu's size, and its place over the request's point, moved into `available` (the screen's work area there).
    Size Extent() const { return size_; }
    Rect Place(const Rect& available) const;
    Rect PlaceFrom(const Rect& available, Point at, const std::optional<Rect>& below, const std::optional<Rect>& beside) const;
    void Open(const Rect& available);
    // The window's frame, after Open.
    const Rect& Frame() const { return frame_; }

    const std::vector<Rect>& Rows() const { return rows_; }   // in the whole menu
    double TitleX() const { return titleX_; }
    // Where an item's title starts: after the image column when the item has an image or its section indents its titles.
    double TitleX(std::size_t item) const { return titleX_ + indents_[item]; }
    const MenuRequest& Request() const { return request_; }
    bool Selectable(std::size_t item) const { return !request_.items[item].separator && request_.items[item].enabled && !hidden_[item]; }

    // The row under a point of the window, and a row's rectangle in the space of the frame.
    std::optional<std::size_t> ItemAt(Point point) const;
    Rect RowFrame(std::size_t item) const;

    std::optional<std::size_t> Highlighted() const { return highlighted_; }
    // False when nothing changed. An item that cannot be chosen takes the highlight away.
    bool Highlight(std::optional<std::size_t> item);
    // The next item that can be chosen, around the ends, scrolled into view.
    void Step(bool forward);
    // The next item beside the highlighted one in its palette; false when it is in none.
    bool StepAcross(bool forward);

    // The modifiers held now, which say what of the alternates shows; false when nothing changed. A highlight stays on its row.
    bool Hold(Runtime::KeyModifiers held);
    bool Shows(std::size_t item) const { return !hidden_[item]; }

    double LineHeight() const { return line_; }
    bool HiddenAbove() const { return frame_.y > natural_.y + 0.5; }
    bool HiddenBelow() const { return frame_.y + frame_.height < natural_.y + natural_.height - 0.5; }
    // Rows brought in from below (positive) or above; false at the end.
    bool Scroll(double points);

    // The selection, the separators, the marks, the titles, the key equivalents and the arrows, in the window.
    std::vector<ControlOverlay> Parts(Appearance appearance) const;

private:
    void Cut();

    MenuRequest request_;
    std::vector<Rect> rows_;
    std::vector<Size> titles_, keys_, images_;
    std::vector<std::string> keyTexts_;
    std::vector<double> indents_;
    std::vector<bool> hidden_;   // the alternates that do not show, on the row of the one that does
    double sharedImage_ = 0.0;   // the widest symbol of the menu (_sharedImageWidth)
    Size size_;
    Rect natural_{}, frame_{}, available_{};
    double titleX_ = 0.0, markWidth_ = 0.0, pointSize_ = 13.0, line_ = 24.0;
    std::optional<std::size_t> highlighted_;
};

// The glass of a menu of a size at a point of its parent.
GlassShape MenuGlass(Size menu, Point origin, Appearance appearance, double scale, double radius = MenuCornerRadius);

// The menu's layers under Root(), in points of the menu: the body behind it, the glass, the parts.
class MenuLayers {
public:
    bool Prepare(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error);
    void Release();
    // `backdrop` is what lies behind the window, its size in pixels; `key` names it.
    void Update(Render::LayerContext& layers, const Menu& menu, const Image& backdrop, const std::string& key, Appearance appearance, double scale);
    // The glass alone over the backdrop in a parent of `parent` points, the menu's top-left at `origin` (its shadow is made of it).
    void UpdateGlass(Render::LayerContext& layers, Size menu, Size parent, Point origin, const Image& backdrop, const std::string& key, Appearance appearance, double scale);
    Render::Layer& Root() { return root_; }

private:
    Render::Layer root_;
    std::unique_ptr<ContentsLayer> behind_;
    std::unique_ptr<GlassGroupLayer> glass_;
    std::unique_ptr<ControlLayers> parts_;
};

// The pixels of `body` (premultiplied, its corners cut) at `frame` (points of the body) over `screen`, what the screen shows there, the
// frame's size; without it the body's edge repeated where the frame leaves it.
Image MenuBackdrop(const Image& body, const Rect& frame, double scale, const Image* screen = nullptr);
// Whether a frame leaves the body or lies over its corners.
bool MenuLeavesBody(const Image& body, const Rect& frame, double scale);

} // namespace Glassier::Components
