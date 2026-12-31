#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The colour panel's Color Palettes picker as macOS 27.2.1 (26B131) draws it (Notes: AppKit\ColorPickerPalettes26B131.md,
// ColorPickersOpen26B131.md section 5, ColorPaletteTable26B131.md): NSColorPickerPageableNameList's nib, the list pop-up and the action
// pop-up on the first line, the search field 10 below, the table 10 below that to the bottom. The table is a cell-based NSTableView of the
// inset style: 20 point rows from y 10, the selection a continuous rounded rectangle of radius 8 inset 10 from each side, each row an
// NSColorSwatchCell (an 18 x 18 swatch of radius 3 with its tertiaryLabelColor rim, the name 34 to its right). Points, y down.
namespace Glassier::Components {

// A colour of a list: its key, the name shown, and its colour in light and dark (a list's own colours are the same in both; the list
// "System" re-resolves each key to the system colour of that name). None where the colour is not known.
struct ColorPaletteEntry {
    std::string key, title;
    std::optional<Color> light, dark;
};

// A list: its name (the file's, what the defaults keep), the title its pop-up item shows (the loctable's), its colours in order.
struct ColorPalette {
    std::string name, title;
    std::vector<ColorPaletteEntry> colors;
};

// The system colours the table draws with, in light and dark, as the appearance catalogs hold them.
struct ColorPaletteLook {
    Color background, unemphasized, text, emphasizedText, rim;
    Color emphasized;   // the accent selection fill (alternateSelectedControlColor)
};

// What outlives a rebuild of the picker: the list shown, the search text, the selected row (an index into the list's colours), the
// table's scroll, whether the table is the first responder.
struct ColorPalettesState {
    int list = 0;
    std::string filter;
    std::optional<int> selected;
    std::shared_ptr<ScrollModel> scroll = std::make_shared<ScrollModel>();
    std::optional<int> reveal;   // a row of the table to scroll into view at the next layout
    bool focused = false;
};

// The nib's rectangles in a root of `bounds` (the root's top-left origin): the list pop-up (24 high, to the action pop-up's standard space
// of 8), the 25 x 24 action pop-up at the trailing edge, the search field 10 below (to the add and remove control's standard space when
// the list can be edited, else the whole row: refreshUI slides that control out and hides it), the table 10 below that to the bottom.
struct ColorPalettesLayout {
    Rect listPopUp, actionPopUp, search, addRemove, table;
};
ColorPalettesLayout ColorPalettesLayoutOf(Size bounds, bool editable = false);

// alternateSelectedControlColor: the accent through CoreUI's effect preset for it (rendition element 197, part 178), its colour overlays
// composited in order over the tint.
Color AlternateSelectedControlColor(const Color& accent, Appearance appearance);
// The picker's least height: the two 24 point lines, their two gaps of 10 and the scroll view's least 150.
inline constexpr double ColorPalettesFittingHeight = 24.0 + 10.0 + 24.0 + 10.0 + 150.0;

// The colours a search shows, in the list's order: those whose title holds `filter`, case ignored (all of them for an empty filter).
std::vector<int> ColorPaletteRows(const ColorPalette& palette, const std::string& filter);
// The row of the table at a y of its content, among `count` rows; none between and past them.
std::optional<int> ColorPaletteRowAt(double y, int count);
// The table's content height for `count` rows: the rows and the inset style's 10 above and below.
double ColorPaletteContentHeight(int count);
// The colour of an entry in an appearance.
std::optional<Color> ColorPaletteColor(const ColorPaletteEntry& entry, Appearance appearance);
// The row of the panel's colour: the current one while its colour is the panel's, else the first one that is (isEqual:'s match). The match of
// a colour near but not equal to one of the list (a CIE Lab distance under 20) is not ported (seam PaletteNearMatch).
std::optional<int> ColorPaletteMatch(const ColorPalette& palette, const std::vector<int>& rows, std::optional<int> current, const Color& color,
                                     Appearance appearance);

struct ColorPalettesView {
    std::shared_ptr<const std::vector<ColorPalette>> palettes;
    std::shared_ptr<const ColorPaletteLook> light, dark;
    std::shared_ptr<ColorPalettesState> state;
    Color color;                                          // the panel's colour
    std::function<void(Color)> changed;                   // a row chose a colour
    std::function<void(const std::string&)> listChosen;   // the list pop-up chose a list (its name)
    Runtime::State<std::uint64_t> revision = std::uint64_t{0};
    Runtime::Element body();
};

inline constexpr const char* ColorPaletteTableKind = "ColorPaletteTable";

void AppendColorPaletteTables(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
