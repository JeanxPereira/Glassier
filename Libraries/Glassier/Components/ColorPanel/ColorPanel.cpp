#include <Glassier/Components/ColorPanel.h>
#include <Glassier/Components/ColorSlider.h>
#include <Glassier/Components/ColorWheel.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Symbol/Name.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <string>

namespace Glassier::Components {

namespace {

// NSColorPanel.nib (section 10.1) and the toolbar (ColorPanelToolbar26B131.md section 4).
//@re D AppKit -[NSToolbarItemViewer _configurePositioningConstraints]
constexpr double ToolbarHeight = 33.0, ViewerWidth = 44.0, IconSide = 24.0, IconTop = 2.0;
// The platter: metrics[23] 0 and [24] 4 below and above in the unflipped viewer; glassRectInToolbarForFrame flips it to 0 from the top.
//@re D AppKit -[NSToolbarItemViewer glassBackedViewRectInSelf]
constexpr double PlatterTop = 0.0, PlatterHeight = 29.0;
//@own: NSColorPanel.nib's stacks and rows (ColorPanel26B131.md 10.1), a resource of AppKit with no function behind it
constexpr double StackInset = 20.0, TopStackBottomInset = 2.0, OpacityRowHeight = 50.0, SpacerHeight = 40.0, DividerThickness = 20.0;
//@own: NSColorPanel.nib's bottom stack (ColorPanel26B131.md 10.1)
constexpr double BottomStackTopInset = 2.0, WellRowHeight = 60.0, WellWidth = 32.0, WellHeight = 28.0, MagnifierGap = 4.0, SwatchGap = 5.0;
//@own: NSColorPanel.nib's opacity row (ColorPanel26B131.md 10.1)
constexpr double FieldWidth = 50.0, FieldHeight = 26.0, FieldTop = 24.0, LabelBaseline = 20.0, SliderToField = 8.0;
//@re D AppKit -[NSColorPanel init]
constexpr double InitWidth = 266.0;
//@re D AppKit -[NSColorPanelFavoritesList _commonInit]
constexpr double SwatchSide = 17.0, SwatchSpacing = 2.0;
//@re D AppKit +[NSColorPanel __numberOfVisibleRowsInColorSwatch]
constexpr int SwatchRows = 2;
//@re D AppKit -[NSColorPanelFavoriteSwatchView drawRect:]
constexpr double SwatchRadius = 4.0;
//@re D AppKit -[NSToolbarPlatterView _glassCornerRadius]
constexpr double PlatterRadius = 8.0;
//@re D AppKit -[NSColorPanelSplitView drawDividerInRect:]
constexpr double DividerInset = 20.0, DividerLine = 1.0;
//@re D AppKit -[NSColorPanelColorWellVisualProvider _drawWithStrokeColor:]
constexpr double WellRadius = 6.0;
//@re D DesignLibrary sub_195E53058
constexpr double FieldRadius = 5.0;
//@re D AppKit -[NSButtonCell _buttonStyleWithStyleInfo:]
constexpr double MagnifierRadius = 6.0;

// White 0 in light at 0.1, white 1 in dark at 0.12 (without show borders or increased contrast).
//@re D AppKit +[NSColor _showBordersAwareDividerColor]
Color DividerColor(Appearance appearance) {
    return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, 0.12f} : Color{0.0f, 0.0f, 0.0f, 0.1f};
}

// tertiaryLabelColor as Aqua.car and DarkAqua.car hold it: black at 0x42 / 255, white at 0x3f / 255 (the dynamic colour's live value is not
// read: seam TertiaryLabelLive).
// quaternaryLabelColor as Aqua.car and DarkAqua.car hold it: black and white at 0x19 / 255.
//@re D AppKit -[NSColorPanelGreyPickerWellVisualProvider drawColor]
Color QuaternaryLabel(Appearance appearance) {
    const float a = static_cast<float>(0x19 / 255.0);
    return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, a} : Color{0.0f, 0.0f, 0.0f, a};
}

//@re D AppKit -[NSColorPanelColorWellVisualProvider drawColor]
Color WellStroke(Appearance appearance) {
    return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, static_cast<float>(0x3f / 255.0)}
                                          : Color{0.0f, 0.0f, 0.0f, static_cast<float>(0x42 / 255.0)};
}

// drawSwatchInRect: for a colour with alpha: white, then a black triangle (x, y), (x, y + h), (x + w, y + h) in the view's unflipped space,
// the upper-left half on screen whatever the view's flip (drawSwatchInRect: reads the context's); a pixel is black when its centre is above the
// diagonal from the bottom-left to the top-right.
//@re D AppKit -[NSColor drawSwatchInRect:]
std::shared_ptr<const Image> SwatchSplit(double width, double height, double scale) {
    static std::mutex mutex;
    static std::map<std::tuple<double, double, double>, std::shared_ptr<const Image>> made;
    std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const Image>& image = made[{width, height, scale}];
    if (image) return image;
    const int w = std::max(1, static_cast<int>(std::lround(width * scale))), h = std::max(1, static_cast<int>(std::lround(height * scale)));
    Image split = Image::Make(w, h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double u = (x + 0.5) / w, v = (y + 0.5) / h;   // v from the top
            const float c = v < 1.0 - u ? 0.0f : 1.0f;
            float* const out = &split.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4];
            out[0] = out[1] = out[2] = c, out[3] = 1.0f;
        }
    image = std::make_shared<const Image>(std::move(split));
    return image;
}

} // namespace

//@re D AppKit -[_NSColorPanelToolbar initWithIdentifier:forColorPanel:]
const char* ColorPanelPickerImage(ColorPanelPicker picker) {
    switch (picker) {
    case ColorPanelPicker::Wheel: return "ColorPickerWheel";
    case ColorPanelPicker::Sliders: return "ColorPickerSliders";
    case ColorPanelPicker::Palettes: return "ColorPickerList";
    case ColorPanelPicker::Image: return "ColorPickerUser";
    case ColorPanelPicker::Pencils: return "ColorPickerCrayon";
    }
    return "";
}

//@re D AppKit -[NSWindow _effectiveToolbarStyle]
Window::TitlebarToolbar ColorPanelTitlebar() {
    Window::TitlebarToolbar toolbar;
    toolbar.utility = true, toolbar.shown = true, toolbar.effectiveStyle = 1, toolbar.displayMode = 2;
    toolbar.height = Window::UtilityTitleBarHeight + ToolbarHeight;
    return toolbar;
}

// The top stack's fitting height at the init's width: the picker's inset and fitting height, the opacity row, the spacer and the bottom inset.
//@own: the first open's size from the nib's constraints (seam ColorPanelInitialSize)
Size ColorPanelBody(ColorPanelPicker picker, bool opacity) {
    const double top = ColorPanelPickerTopInset(picker) + ColorPanelPickerHeight(picker) + (opacity ? OpacityRowHeight : 0.0) + SpacerHeight + TopStackBottomInset;
    const double bottom = BottomStackTopInset + WellRowHeight + StackInset;
    return {InitWidth, ColorPanelTitlebar().height + top + DividerThickness + bottom};
}

// The toolbar's five viewers abut in a group of 220 at the visual centre less half the group (no sidebar dividers: the bounds' middle;
// _standardCenterWidth and the viewers' rounding are not read); the icon 2 below the viewer's top, centred across; the platter 44 x 29 at the
// viewer's top. The split view's bottom stack keeps its height (holding priority 326 against the top's), the top
// stack's picker takes the rest; the opacity row's field 24 below its top, its label's baseline 4 above the field, its slider to the field's
// leading 8 (the nib's frames), centred on it.
//@re D AppKit -[NSToolbarView _layoutItems:withAttributes:supportsGlass:]
ColorPanelLayout ColorPanelLayoutOf(Size body, ColorPanelPicker picker, bool opacity) {
    ColorPanelLayout layout;
    const double toolbarTop = Window::UtilityTitleBarHeight;
    const double groupX = body.width * 0.5 - ViewerWidth * ColorPanelPickerCount * 0.5;
    for (std::size_t i = 0; i < ColorPanelPickerCount; ++i) {
        const double x = groupX + ViewerWidth * static_cast<double>(i);
        layout.viewers[i] = {x, toolbarTop, ViewerWidth, ToolbarHeight};
        layout.icons[i] = {x + (ViewerWidth - IconSide) * 0.5, toolbarTop + IconTop, IconSide, IconSide};
        layout.platters[i] = {x, toolbarTop + PlatterTop, ViewerWidth, PlatterHeight};
    }
    const double contentTop = toolbarTop + ToolbarHeight;
    const double inner = body.width - 2.0 * StackInset;
    const double bottomTop = body.height - (BottomStackTopInset + WellRowHeight + StackInset);
    layout.divider = {0.0, bottomTop - DividerThickness, body.width, DividerThickness};
    const double spacerTop = layout.divider.y - TopStackBottomInset - SpacerHeight;
    const double rowHeight = opacity ? OpacityRowHeight : 0.0;
    layout.opacityRow = {StackInset, spacerTop - rowHeight, inner, rowHeight};
    const double pickerTop = contentTop + ColorPanelPickerTopInset(picker);
    layout.picker = {StackInset, pickerTop, inner, std::max(0.0, layout.opacityRow.y - pickerTop)};
    if (opacity) {
        const Rect& row = layout.opacityRow;
        layout.opacityField = {row.x + row.width - FieldWidth, row.y + FieldTop, FieldWidth, FieldHeight};
        layout.opacityLabel = {row.x, row.y, row.width, LabelBaseline};   // the label's baseline is the rect's bottom
        const double sliderWidth = std::max(0.0, row.width - FieldWidth - SliderToField);
        layout.opacitySlider = {row.x, layout.opacityField.y + (FieldHeight - ColorSliderHeight) * 0.5, sliderWidth, ColorSliderHeight};
    }
    const double wellTop = bottomTop + BottomStackTopInset;
    layout.well = {StackInset, wellTop, WellWidth, WellHeight};
    layout.magnifier = {StackInset, wellTop + WellHeight + MagnifierGap, WellWidth, WellHeight};
    const double swatchX = StackInset + WellWidth + SwatchGap;
    layout.swatches = {swatchX, wellTop, std::max(0.0, body.width - StackInset - swatchX), WellRowHeight};
    return layout;
}

// The holder 10 below the container's top, its bottom 20 above the slider's top; the wheel the square of its smaller side, 180 at least,
// floor-centred; the slider the container's width at the bottom, its height the track's.
//@re D AppKit -[NSColorPickerWheelView setFrameSize:]
ColorWheelPickerLayout ColorWheelPickerLayoutOf(const Rect& container) {
    ColorWheelPickerLayout layout;
    layout.brightness = {container.x, container.y + container.height - ColorSliderHeight, container.width, ColorSliderHeight};
    const Rect holder{container.x, container.y + 10.0, container.width, std::max(0.0, layout.brightness.y - 20.0 - (container.y + 10.0))};
    const double side = std::max(ColorWheelMinimumSide, std::min(holder.width, holder.height));
    layout.wheel = {holder.x + std::max(0.0, std::floor((holder.width - side) * 0.5)), holder.y + std::max(0.0, std::floor((holder.height - side) * 0.5)), side,
                    side};
    return layout;
}

// An NSGlassEffectView of the toolbar view's variant 0 (regular), interactive, its corners 8 for a platter that represents a selection; the
// corner curve is not read (continuous, as the toolbar's other platters are drawn).
//@re D AppKit -[NSToolbarPlatterView setContainedItems:]
GlassShape ColorPanelPlatterGlass(const Rect& platter, Appearance appearance, double scale) {
    GlassShape shape;
    shape.configuration.Variant = Material::Recipe::GlassVariant::Regular;
    shape.configuration.Appearance = appearance == Appearance::Dark ? Material::Recipe::GlassAppearance::Dark : Material::Recipe::GlassAppearance::Light;
    shape.configuration.Width = platter.width, shape.configuration.Height = platter.height;
    shape.configuration.CornerRadius = PlatterRadius, shape.configuration.CornerCurve = 1;
    shape.x = platter.x * scale, shape.y = platter.y * scale, shape.scale = scale;
    return shape;
}

// A cell at ((17 + 2) * (index mod perRow) + inset, (17 + 2) * (index div perRow) + inset), perRow = max(1, floor((width + 2) / 19)); the
// section's inset is not read (0 here: seam SwatchInset).
//@re D AppKit -[NSColorPanelFavoriteSwatchLayout numberOfItemsFittingInBoundsWidth:]
std::vector<Rect> ColorPanelSwatchCells(const Rect& strip) {
    const int perRow = std::max(1, static_cast<int>(std::floor((strip.width + SwatchSpacing) / (SwatchSide + SwatchSpacing))));
    std::vector<Rect> cells;
    for (int r = 0; r < SwatchRows; ++r)
        for (int c = 0; c < perRow; ++c)
            cells.push_back({strip.x + (SwatchSide + SwatchSpacing) * c, strip.y + (SwatchSide + SwatchSpacing) * r, SwatchSide, SwatchSide});
    return cells;
}

// Each cell a rounded rectangle of radius 4, clipped, its colour (none for an empty slot), then a 2 point tertiaryLabelColor stroke of which
// the inner point shows.
//@re D AppKit -[NSColorPanelFavoriteSwatchView drawRect:]
void AppendColorPanelSwatches(const Rect& strip, const std::vector<Color>& colors, Appearance appearance, std::vector<ControlOverlay>& parts) {
    const std::vector<Rect> cells = ColorPanelSwatchCells(strip);
    for (std::size_t i = 0; i < cells.size(); ++i) {
        if (i < colors.size()) {
            ControlOverlay fill;
            fill.frame = cells[i], fill.cornerRadius = SwatchRadius, fill.color = colors[i];
            parts.push_back(fill);
        }
        ControlOverlay ring;
        ring.frame = cells[i], ring.cornerRadius = SwatchRadius, ring.ring = 1.0;
        ring.color = HierarchicalColor(HierarchicalLevel::Tertiary, appearance);
        parts.push_back(ring);
    }
}

//@re D AppKit -[NSColorPanelSplitView drawDividerInRect:]
void AppendColorPanelDivider(const Rect& divider, Appearance appearance, std::vector<ControlOverlay>& parts) {
    ControlOverlay line;
    line.frame = {divider.x + DividerInset, divider.y + (divider.height - DividerLine) * 0.5, std::max(0.0, divider.width - 2.0 * DividerInset), DividerLine};
    line.color = DividerColor(appearance);
    parts.push_back(line);
}

// The bounds' rounded rectangle (radius 6 at the regular size) as the clip; the colour over it (drawWellInside:); its stroke 2 wide, the
// inner half inside the clip.
//@re D AppKit -[NSColorPanelColorWellVisualProvider _drawWithStrokeColor:]
void AppendColorPanelWell(const Rect& well, const Color& color, Appearance appearance, double scale, std::vector<ControlOverlay>& parts) {
    if (color.a < 1.0f) {
        ControlOverlay split;
        split.frame = well, split.cornerRadius = WellRadius, split.picture = SwatchSplit(well.width, well.height, scale);
        split.pictureKey = "swatchSplit" + std::to_string(well.width) + "x" + std::to_string(well.height) + "@" + std::to_string(scale);
        parts.push_back(std::move(split));
    }
    ControlOverlay fill;
    fill.frame = well, fill.cornerRadius = WellRadius, fill.color = color;
    parts.push_back(fill);
    ControlOverlay stroke;
    stroke.frame = well, stroke.cornerRadius = WellRadius, stroke.ring = 1.0, stroke.color = WellStroke(appearance);
    parts.push_back(stroke);
}

// _drawWithStrokeColor: at control size 1: the rounded rectangle of radius 2 (6 only for sizes 0, 3 and 4) filled with the well's colour,
// then stroked 2 pt under its own clip; the grey provider's stroke colour.
//@re D AppKit -[NSColorPanelGreyPickerWellVisualProvider drawColor]
void AppendColorPanelGreyWells(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ColorPanelGreyWellKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const ColorPanelGreyWellDrawing*>(item.payload.get());
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        const auto v = static_cast<float>(d.white);
        ControlOverlay fill;
        fill.frame = frame, fill.cornerRadius = 2.0, fill.color = {v, v, v, 1.0f};
        parts.push_back(std::move(fill));
        const bool matches = d.appearance == Appearance::Dark ? d.white == 0.0 : d.white == 1.0;
        ControlOverlay stroke;
        stroke.frame = frame, stroke.cornerRadius = 2.0, stroke.ring = 1.0;
        stroke.color = matches ? WellStroke(d.appearance) : QuaternaryLabel(d.appearance);
        parts.push_back(std::move(stroke));
    }
}

// The field's shape: a rounded rectangle of radius 5 at the small size.
//@re D DesignLibrary DesignLibrary_PositionStrokeShapeView_body_getter
void AppendColorPanelField(const Rect& field, Appearance appearance, std::vector<ControlOverlay>& parts) {
    AppendTextFieldBezel(field, FieldRadius, appearance, true, parts);
}

// A push button (bezel 1, style 0) at the regular size, untinted: its fill (quinary, quaternary pressed) in a rounded rectangle of radius 6,
// the eyedropper symbol at 13 points, scale large, in the primary label colour, at the button's middle (its image rect is not read).
//@re D AppKit +[NSButtonCell _buttonStyleWithStyleInfo:]
void AppendColorPanelMagnifier(const Rect& button, bool pressed, bool active, Appearance appearance, std::vector<ControlOverlay>& parts) {
    const InteractionState state = pressed ? InteractionState::Pressed : InteractionState::Idle;
    AppendControlFill(parts, button, MagnifierRadius, PushButtonFillKind(TintProminence::None, active), state, false, appearance);
    ControlOverlay symbol;
    symbol.frame = button, symbol.symbol = "eyedropper"_symbol, symbol.pointSize = 13.0, symbol.weight = Symbol::LargeRegularScalars;
    symbol.color = PushButtonLabelColor(TintProminence::None, state, active, appearance);
    parts.push_back(std::move(symbol));
}

//@own: the panel's colour in straight sRGB
Color ColorOfPanel(const ColorPanelValue& value) { return ColorFromHSB(value.hsb, static_cast<float>(value.alpha)); }

//@re D AppKit sub_18B6AF03C
std::vector<ColorStop> ColorPanelAlphaGradient(const Color& color) {
    Color clear = color, opaque = color;
    clear.a = 0.0f, opaque.a = 1.0f;
    return {{clear, 0.0}, {opaque, 1.0}};
}

// Stops (h, s, 0) and (h, s, 1) at the inverted locations [1, 0], alpha 1.
//@re D AppKit sub_18B6AEB68
std::vector<ColorStop> ColorPanelBrightnessGradient(const ColorHSB& hsb) {
    return {{ColorFromHSB({hsb.hue, hsb.saturation, 1.0}, 1.0f), 0.0}, {ColorFromHSB({hsb.hue, hsb.saturation, 0.0}, 1.0f), 1.0}};
}

// The top stack's edge insets: 20 on top, 0 for Pencils (_switchToPicker:).
//@re D AppKit -[NSColorPanel _switchToPicker:]
double ColorPanelPickerTopInset(ColorPanelPicker picker) { return picker == ColorPanelPicker::Pencils ? 0.0 : StackInset; }

// The picker view's fitting height: the wheel's nib (10 over the 180 wheel, 20, the 22 point slider); the sliders' 24 point pop-up row over
// the pane _fittingHeightIncludingHexField makes as tall as RGB with its hex row (184); the image palettes' 24 point pop-up row, 10, and the
// view's least 150 (NSColorPickerUser.nib); the palettes' two 24 point lines, their gaps of 10 and the scroll view's least 150
// (NSColorPickerPageableNameList.nib). The pencils' grid has no least height in its nib and its intrinsic size is not read (seam
// PencilsFittingHeight): the wheel's height in its place.
//@re D AppKit -[NSColorPanel _topStackViewContentHeight]
double ColorPanelPickerHeight(ColorPanelPicker picker) {
    switch (picker) {
    case ColorPanelPicker::Wheel: return 10.0 + ColorWheelMinimumSide + 20.0 + ColorSliderHeight;
    case ColorPanelPicker::Sliders: return 24.0 + 184.0;
    case ColorPanelPicker::Image: return 24.0 + 10.0 + 150.0;
    case ColorPanelPicker::Palettes: return ColorPalettesFittingHeight;
    default: return 10.0 + ColorWheelMinimumSide + 20.0 + ColorSliderHeight;
    }
}

//@own: the colour's hue and saturation, the old ones kept where the colour has none
ColorPanelValue ColorPanelValueWith(const ColorPanelValue& old, const Color& color) {
    ColorPanelValue next = old;
    const ColorHSB hsb = HSBOfColor(color);
    next.hsb.brightness = hsb.brightness;
    if (hsb.saturation > 0.0 && hsb.brightness > 0.0) next.hsb.hue = hsb.hue;
    if (hsb.brightness > 0.0) next.hsb.saturation = hsb.saturation;
    next.alpha = color.a;
    return next;
}

//@own: sRGB's luminance (Rec. 709 weights over the decoded channels, encoded again) in place of the generic grey space's conversion
double GreyOfColor(const Color& color) {
    const auto linear = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
    const double y = 0.2126 * linear(color.r) + 0.7152 * linear(color.g) + 0.0722 * linear(color.b);
    return std::clamp(y <= 0.0031308 ? y * 12.92 : 1.055 * std::pow(y, 1.0 / 2.4) - 0.055, 0.0, 1.0);
}

// The RGB channels and grey (sub_18B6AE460): two colours at 0 and 1, the channel from 0 to 1 and the others held, grey black to white. HSB
// (sub_18B6AEB68): the hue at h = 0, 10 ... 360 degrees at h / 360 with the saturation and brightness held; saturation (h, 0, b) to (h, 1, b);
// brightness (h, s, 0) to (h, s, 1); the sliders picker's floors (brightness 0.01, saturation 0.05) on the colour the track is drawn from.
//@re D AppKit sub_18B6AE460
std::vector<ColorStop> ColorChannelGradient(ColorChannel channel, const ColorPanelValue& value) {
    const Color c = ColorFromHSB(value.hsb, 1.0f);
    const auto two = [](Color from, Color to) { return std::vector<ColorStop>{{from, 0.0}, {to, 1.0}}; };
    const double h = value.hsb.hue, s = std::max(value.hsb.saturation, 0.05), b = std::max(value.hsb.brightness, 0.01);
    switch (channel) {
    case ColorChannel::Red: return two({0.0f, c.g, c.b, 1.0f}, {1.0f, c.g, c.b, 1.0f});
    case ColorChannel::Green: return two({c.r, 0.0f, c.b, 1.0f}, {c.r, 1.0f, c.b, 1.0f});
    case ColorChannel::Blue: return two({c.r, c.g, 0.0f, 1.0f}, {c.r, c.g, 1.0f, 1.0f});
    case ColorChannel::Gray: return two({0.0f, 0.0f, 0.0f, 1.0f}, {1.0f, 1.0f, 1.0f, 1.0f});
    case ColorChannel::Hue: {
        std::vector<ColorStop> stops;
        for (int degrees = 0; degrees <= 360; degrees += 10)
            stops.push_back({ColorFromHSB({degrees / 360.0, s, b}, 1.0f), degrees / 360.0});
        return stops;
    }
    case ColorChannel::Saturation: return two(ColorFromHSB({h, 0.0, b}, 1.0f), ColorFromHSB({h, 1.0, b}, 1.0f));
    case ColorChannel::Brightness: return two(ColorFromHSB({h, s, 0.0}, 1.0f), ColorFromHSB({h, s, 1.0}, 1.0f));
    }
    return {};
}

} // namespace Glassier::Components
