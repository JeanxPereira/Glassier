#pragma once

#include <Glassier/Components/ColorPalettes.h>
#include <Glassier/Components/ColorSlider.h>
#include <Glassier/Components/ColorWheel.h>
#include <Glassier/Components/ColorPencils.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Metrics.h>

#include <array>
#include <cstdint>
#include <span>
#include <functional>
#include <memory>
#include <vector>

// NSColorPanel as macOS 27.2.1 (26B131) lays it out (Notes: AppKit\ColorPanel26B131.md, ColorPanelToolbar26B131.md, ColorPickerWheel26B131.md):
// a utility panel "Colors" with a transparent title bar of 24 over an expanded toolbar of 33 holding the five pickers' items, then
// NSColorPanel.nib's split view: the top stack (the picker, the opacity row, a 40 point spacer), a 20 point divider, the bottom stack (the
// well, the magnifier under it, the swatch strip). Points, the body's top-left origin, y down.
namespace Glassier::Components {

// The pickers in the toolbar's order (NSColorPanel _loadColorPickers): their modes 6, 1, 5, 4, 7.
enum class ColorPanelPicker { Wheel, Sliders, Palettes, Image, Pencils };
inline constexpr std::size_t ColorPanelPickerCount = 5;
// Each picker's toolbar image in SystemAppearance.bundle's Assets.car, 24 x 24 at 1x, drawn in its own colours: AppKit names it
// NSColorPickerWheel and so on; the catalog's facet is the name without NS (ColorPickerWheel).
const char* ColorPanelPickerImage(ColorPanelPicker picker);

// The window as the title bar sees it: a utility window, its toolbar shown, expanded (style 1), icon only (display mode 2).
Window::TitlebarToolbar ColorPanelTitlebar();
// The body on first open with the wheel (seam ColorPanelInitialSize: the default-frame step is unread; the width is the init's 266 and the
// height the stacks' fitting heights at it).
Size ColorPanelBody(ColorPanelPicker picker = ColorPanelPicker::Wheel, bool opacity = true);

struct ColorPanelLayout {
    std::array<Rect, ColorPanelPickerCount> viewers, icons, platters;   // the toolbar's items, their 24 x 24 images, the selection's glass
    Rect picker;              // the picker's container (the top stack's first row)
    Rect opacityRow, opacityLabel, opacitySlider, opacityField;
    Rect divider;
    Rect well, magnifier, swatches;
};
// Without `opacity` (setShowsAlpha: NO) the row takes no height and its parts are empty.
ColorPanelLayout ColorPanelLayoutOf(Size body, ColorPanelPicker picker = ColorPanelPicker::Wheel, bool opacity = true);

// The wheel picker in its container (NSColorPickerWheel.nib): the wheel's square, the brightness slider at the bottom.
struct ColorWheelPickerLayout {
    Rect wheel, brightness;
};
ColorWheelPickerLayout ColorWheelPickerLayoutOf(const Rect& container);

// The selected item's platter: a regular glass rounded rectangle of radius 8 (NSToolbarPlatterView representing a selection).
GlassShape ColorPanelPlatterGlass(const Rect& platter, Appearance appearance, double scale);

// The swatch strip's cells (NSColorPanelFavoriteSwatchLayout): 17 x 17, 2 apart, two rows shown; each filled one drawn with its colour.
std::vector<Rect> ColorPanelSwatchCells(const Rect& strip);
void AppendColorPanelSwatches(const Rect& strip, const std::vector<Color>& colors, Appearance appearance, std::vector<ControlOverlay>& parts);

// The split view's divider: a 1 point line centred in the 20 point gap, 20 in from each side, in _showBordersAwareDividerColor.
void AppendColorPanelDivider(const Rect& divider, Appearance appearance, std::vector<ControlOverlay>& parts);
// The panel's well (NSColorPanelColorWellVisualProvider): its colour over the rounded rectangle of radius 6 (drawSwatchInRect: over a
// white and black split when it is not opaque), a 2 point tertiaryLabelColor stroke of which the inner point shows.
void AppendColorPanelWell(const Rect& well, const Color& color, Appearance appearance, double scale, std::vector<ControlOverlay>& parts);

// The opacity field's bezel (NSTextFieldAquaduckVisualProvider over DesignLibrary's UniversalTextField, small): its fill and the 1 point
// stroke outside it.
void AppendColorPanelField(const Rect& field, Appearance appearance, std::vector<ControlOverlay>& parts);
// The magnifier: a regular push button with the eyedropper symbol.
// The sliders' grey wells (NSColorPanelGreyPickerWell, small): white at `white`, radius 2, a 2 pt stroke clipped to its inner point in
// quaternaryLabelColor, tertiaryLabelColor for the well that matches the appearance's background (black in dark, white in light).
struct ColorPanelGreyWellDrawing {
    double white = 0.0;
    Appearance appearance = Appearance::Light;
};
inline constexpr const char* ColorPanelGreyWellKind = "ColorPanelGreyWell";
void AppendColorPanelGreyWells(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

void AppendColorPanelMagnifier(const Rect& button, bool pressed, bool active, Appearance appearance, std::vector<ControlOverlay>& parts);

// The panel's colour: the wheel's hue, saturation and brightness, and the opacity slider's alpha.
struct ColorPanelValue {
    ColorHSB hsb;
    double alpha = 1.0;
    bool operator==(const ColorPanelValue&) const = default;
};
Color ColorOfPanel(const ColorPanelValue& value);

// The opacity slider's gradient (NSColorModel alphaGradient, not inverted): the colour at alpha 0 to the colour at alpha 1.
std::vector<ColorStop> ColorPanelAlphaGradient(const Color& color);
// The wheel's brightness slider's gradient (brightnessGradient, inverted by the wheel's model): the hue and saturation at full brightness at
// 0, black at 1.
std::vector<ColorStop> ColorPanelBrightnessGradient(const ColorHSB& hsb);

// The panel's colour from a colour another control set: its hue kept where the colour has none (a grey), its saturation where it is black.
ColorPanelValue ColorPanelValueWith(const ColorPanelValue& old, const Color& color);

// NSColorModel's gradients: a channel of RGB with the others held (redGradient, greenGradient, blueGradient), grey's black to white
// (grayGradient), and HSB's: the hue at 10 degree steps (37 stops), saturation and brightness from 0 to 1, each with the others held.
enum class ColorChannel : std::uint8_t { Red, Green, Blue, Gray, Hue, Saturation, Brightness };
std::vector<ColorStop> ColorChannelGradient(ColorChannel channel, const ColorPanelValue& value);
// The grey of a colour and its colour (seam GreyConversion: the generic grey space's conversion is not read; sRGB's luminance here).
double GreyOfColor(const Color& color);

// The pickers' fitting heights, as the top stack measures them (_topStackViewContentHeight), and their top inset (0 for Pencils).
double ColorPanelPickerHeight(ColorPanelPicker picker);
double ColorPanelPickerTopInset(ColorPanelPicker picker);

// The Sliders picker's sub-modes (currentMode, the pop-up's tags 1, 2, 4, 8) and the RGB fields' entry modes (8-bit 2, 16-bit 3, float 20).
enum class ColorSlidersMode : std::uint8_t { Gray = 0, RGB = 1, CMYK = 2, HSB = 3 };
enum class ColorEntryMode : std::uint8_t { Byte = 2, Word = 3, Float = 20 };

// The panel's controls below the toolbar, each in its nib rectangle of the body: the picker, the opacity label, slider and field. `changed`
// hears every value they set, `tracking` while a press holds; the Sliders picker's sub-mode and entry mode are told when chosen.
struct ColorPanelView {
    Runtime::State<ColorPanelValue> value = ColorPanelValue{};
    ColorPanelPicker picker = ColorPanelPicker::Wheel;
    bool opacity = true;   // showsAlpha
    Runtime::State<ColorSlidersMode> slidersMode = ColorSlidersMode::Gray;
    Runtime::State<ColorEntryMode> entryMode = ColorEntryMode::Byte;
    std::shared_ptr<const Image> pointer;
    std::shared_ptr<const std::vector<ColorPencil>> pencils;   // the list "Crayons" with the pencils' pictures
    std::shared_ptr<const Image> spectrum;                     // NSSpectrumUserImage at the display's scale
    std::shared_ptr<std::optional<Point>> imagePoint;          // the image palettes' crosshair, kept while the panel lives
    std::shared_ptr<const std::vector<ColorPalette>> palettes; // the colour lists, in the pop-up's order
    std::shared_ptr<const ColorPaletteLook> paletteLight, paletteDark;
    std::shared_ptr<ColorPalettesState> paletteState;          // the palettes picker's list, search, selection and scroll
    std::function<void(const std::string&)> paletteListChosen;
    std::function<void(ColorPanelValue, bool tracking)> changed;
    std::function<void(ColorSlidersMode)> slidersModeChosen;
    std::function<void(ColorEntryMode)> entryModeChosen;
    Runtime::Element body();
};

// Children at rectangles a function gives for the bounds (each child asked its size there first, then placed at it).
class ColorPanelRects final : public Runtime::LayoutSpec {
public:
    using Rects = std::function<std::vector<Rect>(Size bounds, std::span<Runtime::LayoutChild* const> children)>;
    explicit ColorPanelRects(Rects rects) : rects_(std::move(rects)) {}
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children,
                      const Runtime::LayoutContext& context) const override;
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children,
                                          const Runtime::LayoutContext& context) const override;
    Runtime::Spacing GetSpacing(std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const override { return Runtime::Spacing::Leaf(); }
    double LayoutPriority(std::span<Runtime::LayoutChild* const>) const override { return 0.0; }

private:
    Rects rects_;
};

// A label's text box with its baseline at `baseline` (11 points: the descent 3, the hhea descender 2.32 ceiled as the title cell's is).
Rect ColorPanelLabelBox(Runtime::LayoutChild& label, double x, double baseline, bool trailing = false);

} // namespace Glassier::Components
