#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/MenuMaterial.h>
#include <Glassier/Components/PanelShadow.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <deque>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The combo box's open list as layers in the window it belongs to: NSComboBoxWindow's content (an NSVisualEffectView of material 5 at a
// continuous radius of 13), the table's rows over it with the selected row's blur view, and the window's shadow of type 2 around it.
// Notes: AppKit\ComboDate26B131.md sections 3, 8.3, 9, 10.8.
namespace Glassier::Components {

// NSComboBoxWindow's content view: corner radius 13, continuous.
inline constexpr double ComboListCornerRadius = 13.0;

// The selected row's blur view under Solarium: material 4, emphasized (the window forces active controls and the table is first
// responder), so controlAccentColor; its radius the style's 8, continuous.
inline constexpr double ComboSelectionRadius = 8.0;

// One row as drawn: its text's frame in the list, the text, and whether it draws selected.
struct ComboListRow {
    Rect text;
    std::string title;
    bool selected = false;
};

// What the list shows, in the points of the layer it is drawn in.
struct ComboListPicture {
    Rect frame;                        // the window's frame
    Rect content;                      // the rows' clip, in the window
    std::vector<ComboListRow> rows;    // frames in the window
    bool rightToLeft = false;          // the texts end at the right and the knob is at the left: the rectangles are the left-to-right list's
    std::optional<Rect> selection;     // the selected row's blur view, in the window
    std::optional<Rect> knob;          // the overlay scroller's knob, in the window, and its alpha
    double knobAlpha = 0.0;
    double pointSize = 13.0;
    Appearance appearance = Appearance::Light;
    std::optional<Color> tint = {};    // its combo box's
};

// The row's text colour: controlTextColor, alternateSelectedControlTextColor (white) on the emphasized selection.
Color ComboRowTextColor(Appearance appearance, bool selected);

class ComboListLayers {
public:
    bool SetFonts(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error);
    void Release();
    void Update(Render::LayerContext& layers, const ComboListPicture& picture, Size parent, double scale);
    Render::Layer& Root() { return root_; }

private:
    Render::Context* context_ = nullptr;
    Render::Layer root_, window_, clip_;
    PanelShadow shadow_;
    MenuMaterial material_;
    ControlLayers rows_;
};

} // namespace Glassier::Components
