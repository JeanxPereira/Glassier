#include <Glassier/Components/ColorPanel.h>

#include "Components/ColorPanel/ColorImagePicker.h"
#include <Glassier/Components/ColorSlider.h>
#include <Glassier/Components/ColorValueField.h>
#include <Glassier/Components/ColorWheel.h>
#include <Glassier/Components/Menu.h>
#include <Glassier/Components/PopUpButton.h>
#include <Glassier/Components/Text.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <vector>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

using Set = std::function<void(ColorPanelValue, bool)>;

// NSColorPickerSliders.nib: the pop-up row 24 high, the profile pull-down 25 wide at the trailing edge, 8 after the mode pop-up; each
// row's field 50 x 22 at the trailing edge, the first 24 below the pane's top and each next 24 below the last; the slider from the leading
// edge to 8 before the field, centred on it; the label's baseline 4 above the slider; the hex row 24 below the last field, its label right
// aligned to the slider's end, 4 below the row's top.
//@own: NSColorPickerSliders.nib's constraints, a resource with no function behind it
constexpr double PopUpHeight = 24.0, ProfileWidth = 25.0, ProfileGap = 8.0, FieldWidth = 50.0, FieldHeight = 22.0, RowGap = 24.0, SliderGap = 8.0,
                 LabelAbove = 4.0, HexLabelTop = 4.0;
// The grey pane's strip of wells: an NSStackView 18 high right under the slider, from the pane's leading edge to the slider's end, equal
// spacing, 1 point insets at the sides; five wells 13 x 13, 3 below the strip's top.
//@own: NSColorPickerSliders.nib's constraints, a resource with no function behind it
constexpr double GreyStripInset = 1.0, GreyWellSide = 13.0, GreyWellTop = 3.0;
constexpr int GreyWells = 5;

// One slider row of a sub-mode: its label, the channel its track shows, its field's formatter, and how its value is read and set.
struct SliderRow {
    std::string label;
    ColorChannel channel;
    ColorValueFormat format;
};

// The sub-modes' rows: Brightness (grey, percent); Red, Green, Blue (the entry mode's formatter); Hue (degrees), Saturation and Brightness
// (percent). CMYK's are not built: its colour space's conversion and gradients are not read (seam SlidersCMYK).
//@own: NSColorPickerSliders.nib's labels and formatters, a resource with no function behind it
std::vector<SliderRow> RowsOf(ColorSlidersMode mode, ColorEntryMode entry) {
    const ColorValueFormat rgb = entry == ColorEntryMode::Word ? ColorValueFormat::Word : entry == ColorEntryMode::Float ? ColorValueFormat::Float : ColorValueFormat::Byte;
    switch (mode) {
    case ColorSlidersMode::Gray: return {{"Brightness"_localized, ColorChannel::Gray, ColorValueFormat::Percent}};
    case ColorSlidersMode::RGB:
        return {{"Red"_localized, ColorChannel::Red, rgb}, {"Green"_localized, ColorChannel::Green, rgb}, {"Blue"_localized, ColorChannel::Blue, rgb}};
    case ColorSlidersMode::HSB:
        return {{"Hue"_localized, ColorChannel::Hue, ColorValueFormat::Degrees},
                {"Saturation"_localized, ColorChannel::Saturation, ColorValueFormat::Percent},
                {"Brightness"_localized, ColorChannel::Brightness, ColorValueFormat::Percent}};
    case ColorSlidersMode::CMYK: return {};
    }
    return {};
}

// The panes' accessibility ranges (provideNewSubview:): grey, saturation and brightness 0..1 by 0.01, RGB 0..255 by 1, hue 0..359 by 1.
//@re D AppKit -[NSRGBSliders provideNewSubview:]
double StepOf(ColorChannel channel) {
    switch (channel) {
    case ColorChannel::Red:
    case ColorChannel::Green:
    case ColorChannel::Blue: return 1.0 / 255.0;
    case ColorChannel::Hue: return 1.0 / 359.0;
    default: return 0.01;
    }
}

//@own: a channel's 0..1 value in the panel's colour
double ChannelValue(ColorChannel channel, const ColorPanelValue& value) {
    const Color c = ColorFromHSB(value.hsb, 1.0f);
    switch (channel) {
    case ColorChannel::Red: return c.r;
    case ColorChannel::Green: return c.g;
    case ColorChannel::Blue: return c.b;
    case ColorChannel::Gray: return GreyOfColor(c);
    case ColorChannel::Hue: return value.hsb.hue;
    case ColorChannel::Saturation: return value.hsb.saturation;
    case ColorChannel::Brightness: return value.hsb.brightness;
    }
    return 0.0;
}

// The colour with a channel set (_adjustControls:andSetColor:): RGB's channels and grey build an sRGB colour whose hue the panel keeps when it
// has none; HSB's set their own component.
//@re D AppKit -[NSRGBSliders _adjustControls:andSetColor:]
ColorPanelValue WithChannel(ColorChannel channel, const ColorPanelValue& value, double v) {
    ColorPanelValue next = value;
    Color c = ColorFromHSB(value.hsb, static_cast<float>(value.alpha));
    const auto f = static_cast<float>(std::clamp(v, 0.0, 1.0));
    switch (channel) {
    case ColorChannel::Red: c.r = f; return ColorPanelValueWith(value, c);
    case ColorChannel::Green: c.g = f; return ColorPanelValueWith(value, c);
    case ColorChannel::Blue: c.b = f; return ColorPanelValueWith(value, c);
    case ColorChannel::Gray: return ColorPanelValueWith(value, {f, f, f, c.a});
    case ColorChannel::Hue: next.hsb.hue = v; return next;
    case ColorChannel::Saturation: next.hsb.saturation = v; return next;
    case ColorChannel::Brightness: next.hsb.brightness = v; return next;
    }
    return next;
}

// The wheel picker (NSColorPickerWheel.nib): the wheel and, at the container's bottom, its brightness slider, valued 1 - brightness
// (changeBrightness:) over the inverted brightness gradient, its knob that gradient's colour at its value.
//@re D AppKit -[NSColorPickerWheel changeBrightness:]
Runtime::Element WheelPicker(const ColorPanelValue& now, std::shared_ptr<const Image> pointer, const Set& set) {
    ColorWheelView wheel;
    wheel.hsb = now.hsb, wheel.pointer = std::move(pointer);
    wheel.changed = [set, now](ColorHSB hsb, bool tracking) {
        ColorPanelValue next = now;
        next.hsb.hue = hsb.hue, next.hsb.saturation = hsb.saturation;
        set(next, tracking);
    };
    ColorSliderView brightness;
    brightness.stops = ColorPanelBrightnessGradient(now.hsb);
    brightness.value = 1.0 - now.hsb.brightness;
    brightness.current = ColorSliderGradientAt(brightness.stops, brightness.value);
    brightness.changed = [set, now](double v, bool tracking) {
        ColorPanelValue next = now;
        next.hsb.brightness = 1.0 - v;
        set(next, tracking);
    };
    auto rects = [](Size bounds, std::span<Runtime::LayoutChild* const>) {
        const ColorWheelPickerLayout layout = ColorWheelPickerLayoutOf({0.0, 0.0, bounds.width, bounds.height});
        return std::vector<Rect>{layout.wheel, layout.brightness};
    };
    return Runtime::CustomLayout(std::make_shared<ColorPanelRects>(rects), {Runtime::Element(wheel), Runtime::Element(brightness)});
}

// The grey well: a press that ends inside it without having dragged 3 points takes its white (gestureRecognizerTrackingAction:, then
// performClick: and jumpSlider:). The colour drag a longer drag starts is not carried (seam WellColorDrag).
class GreyWellInput final : public Runtime::InputHandler {
public:
    GreyWellInput(double white, std::function<void(double)> chosen) : white_(white), chosen_(std::move(chosen)) {}
    //@re D AppKit -[NSColorPanelColorWell gestureRecognizerTrackingAction:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        using Phase = Runtime::PointerPhase;
        if (phase == Phase::Down) start_ = point, dragged_ = false;
        if (phase == Phase::Drag) {
            const double dx = point.x - start_.x, dy = point.y - start_.y;
            if (dx * dx + dy * dy > 9.0) dragged_ = true;
        }
        if (phase == Phase::Up && !dragged_ && point.x >= 0.0 && point.y >= 0.0 && point.x < size.width && point.y < size.height && chosen_) chosen_(white_);
    }

private:
    double white_;
    std::function<void(double)> chosen_;
    Point start_{};
    bool dragged_ = false;
};

//@re D AppKit -[NSColorPickerSliders _configureGreyButton:index:]
Runtime::Element GreyWell(double white, std::function<void(double)> chosen) {
    auto drawing = std::make_shared<ColorPanelGreyWellDrawing>();
    drawing->white = white, drawing->appearance = Runtime::Env<AppearanceKey>();
    Runtime::LeafOptions leaf;
    leaf.kind = ColorPanelGreyWellKind, leaf.mirrors = false;
    leaf.sizing = [](const Runtime::ProposedSize&) { return Size{GreyWellSide, GreyWellSide}; };
    leaf.payload = std::move(drawing);
    leaf.input = std::make_shared<GreyWellInput>(white, std::move(chosen));
    return Runtime::Leaf(std::move(leaf));
}

// The sliders picker: the mode pop-up (Grayscale Slider, RGB Sliders, CMYK Sliders, HSB Sliders, item = currentMode) and the colour-profile
// pull-down (its entry modes; the colour profiles' items are not built: seam ColorProfileItems), then the sub-mode's rows and, for RGB in
// 8-bit, the hex row. Each slider's track is its channel's gradient with the others held, its knob that gradient's colour at its value; a
// slider or a field sets the colour (adjustControls:), the fields showing it through their formatters.
//@re D AppKit -[NSColorPickerSliders replaceSubpaneWith:]
Runtime::Element SlidersPicker(const ColorPanelValue& now, ColorSlidersMode mode, ColorEntryMode entry, const Set& set,
                               const std::function<void(ColorSlidersMode)>& chooseMode, const std::function<void(ColorEntryMode)>& chooseEntry) {
    std::vector<Runtime::Element> children;
    children.push_back(PopUpButton({"Grayscale Slider"_localized, "RGB Sliders"_localized, "CMYK Sliders"_localized, "HSB Sliders"_localized}, static_cast<int>(mode),
                                   [chooseMode](int index) { chooseMode(static_cast<ColorSlidersMode>(index)); }));
    std::vector<MenuItem> items;
    MenuItem header;
    header.title = "Show color value as:"_localized, header.enabled = false;
    items.push_back(header);
    const auto entryItem = [&](std::string title, ColorEntryMode value) {
        MenuItem item;
        item.title = std::move(title), item.checked = entry == value;
        item.action = [chooseEntry, value] { chooseEntry(value); };
        items.push_back(item);
    };
    entryItem("8-bit (0–255)"_localized, ColorEntryMode::Byte);
    entryItem("Floating point (0.0–1.0)"_localized, ColorEntryMode::Float);
    children.push_back(ArrowlessPopUp(std::move(items)));
    const std::vector<SliderRow> rows = RowsOf(mode, entry);
    for (const SliderRow& row : rows) {
        children.push_back(Text(row.label, 11.0));
        const double v = ChannelValue(row.channel, now);
        ColorSliderView slider;
        slider.stops = ColorChannelGradient(row.channel, now);
        slider.value = v;
        slider.current = ColorSliderGradientAt(slider.stops, v);
        slider.step = StepOf(row.channel);
        slider.changed = [set, now, channel = row.channel](double x, bool tracking) { set(WithChannel(channel, now, x), tracking); };
        children.push_back(Runtime::Element(slider));
        ColorValueFieldView field;
        field.value = v, field.format = row.format, field.alignment = ColorValueAlignment::Centre;
        field.changed = [set, now, channel = row.channel](double x) { set(WithChannel(channel, now, x), false); };
        children.push_back(Runtime::Element(field));
    }
    const bool greys = mode == ColorSlidersMode::Gray;
    if (greys)
        for (int i = 0; i < GreyWells; ++i)
            children.push_back(GreyWell(i / 4.0, [set, now](double white) {
                const auto v = static_cast<float>(white);
                set(ColorPanelValueWith(now, {v, v, v, static_cast<float>(now.alpha)}), false);
            }));
    const bool hex = mode == ColorSlidersMode::RGB && entry == ColorEntryMode::Byte;
    if (hex) {
        children.push_back(Text("Hex Color #"_localized, 11.0));
        ColorValueFieldView field;
        field.text = ColorHexText(ColorFromHSB(now.hsb, 1.0f)), field.alignment = ColorValueAlignment::Centre;
        field.typed = [set, now](std::string text) {
            if (const std::optional<Color> c = ColorOfHexText(text)) set(ColorPanelValueWith(now, {c->r, c->g, c->b, static_cast<float>(now.alpha)}), false);
        };
        children.push_back(Runtime::Element(field));
    }
    auto rects = [count = rows.size(), hex, greys](Size bounds, std::span<Runtime::LayoutChild* const> placed) {
        const double w = bounds.width, fieldX = w - FieldWidth, sliderWidth = std::max(0.0, fieldX - SliderGap);
        std::vector<Rect> out{{0.0, 0.0, std::max(0.0, w - ProfileWidth - ProfileGap), PopUpHeight}, {w - ProfileWidth, 0.0, ProfileWidth, PopUpHeight}};
        double top = PopUpHeight + RowGap;
        std::size_t at = 2;
        for (std::size_t i = 0; i < count; ++i, at += 3) {
            const Rect slider{0.0, top + (FieldHeight - ColorSliderHeight) * 0.5, sliderWidth, ColorSliderHeight};
            out.push_back(ColorPanelLabelBox(*placed[at], 0.0, slider.y - LabelAbove));
            out.push_back(slider);
            out.push_back({fieldX, top, FieldWidth, FieldHeight});
            top += FieldHeight + RowGap;
        }
        if (greys && count > 0) {
            const Rect slider = out[3];
            const double gap = (sliderWidth - 2.0 * GreyStripInset - GreyWells * GreyWellSide) / (GreyWells - 1);
            for (int i = 0; i < GreyWells; ++i, ++at)
                out.push_back({GreyStripInset + i * (GreyWellSide + gap), slider.y + slider.height + GreyWellTop, GreyWellSide, GreyWellSide});
        }
        if (hex) {
            Rect label = ColorPanelLabelBox(*placed[at], sliderWidth, 0.0, true);
            label.y = top + HexLabelTop;
            out.push_back(label);
            out.push_back({fieldX, top, FieldWidth, FieldHeight});
        }
        return out;
    };
    return Runtime::CustomLayout(std::make_shared<ColorPanelRects>(rects), std::move(children));
}

// The pencil whose colour is the panel's (_pencilWithColor:: isEqual: after the panel's colour is put in the pencil's colour space, both sRGB
// here), and the panel told a chosen pencil's colour (-[NSColorPickerPencils changeColor:], _setColor:skipIfTracking: NO).
//@re D AppKit -[NSColorPickerPencilView _pencilWithColor:]
Runtime::Element PencilsPicker(const ColorPanelValue& now, const std::shared_ptr<const std::vector<ColorPencil>>& pencils, const Set& set) {
    ColorPencilsView view;
    view.pencils = pencils;
    if (pencils) {
        const Color c = ColorOfPanel(now);
        for (std::size_t i = 0; i < pencils->size(); ++i) {
            const Color& p = (*pencils)[i].color;
            if (p.r == c.r && p.g == c.g && p.b == c.b && p.a == c.a) {
                view.selected = static_cast<int>(i);
                break;
            }
        }
    }
    view.changed = [pencils, now, set](int index, bool tracking) {
        if (!pencils || index < 0 || index >= static_cast<int>(pencils->size())) return;
        set(ColorPanelValueWith(now, (*pencils)[index].color), tracking);
    };
    return Runtime::Element(view);
}

} // namespace

//@own: the whole proposal: the rectangles fill what they are offered
Size ColorPanelRects::SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const>, const Runtime::LayoutContext&) const {
    return {proposal.width.value_or(0.0), proposal.height.value_or(0.0)};
}

// Each child is asked its size at its rectangle (LayoutProxy.dimensions(in:)) before it is placed there.
//@own: each child at its rectangle, proposed its size
std::vector<Runtime::Placement> ColorPanelRects::Place(const Rect& bounds, const Runtime::ProposedSize&, std::span<Runtime::LayoutChild* const> children,
                                                       const Runtime::LayoutContext&) const {
    const std::vector<Rect> rects = rects_({bounds.width, bounds.height}, children);
    std::vector<Runtime::Placement> placed;
    for (std::size_t i = 0; i < children.size(); ++i) {
        const Rect r = i < rects.size() ? rects[i] : Rect{};
        children[i]->SizeThatFits({r.width, r.height});
        placed.push_back({{bounds.x + r.x, bounds.y + r.y, r.width, r.height}, {r.width, r.height}});
    }
    return placed;
}

//@own: the text box whose baseline is `baseline`, from `x` or ending at it
Rect ColorPanelLabelBox(Runtime::LayoutChild& label, double x, double baseline, bool trailing) {
    const Size size = label.SizeThatFits({std::nullopt, std::nullopt});
    return {trailing ? x - size.width : x, baseline + 3.0 - size.height, size.width, size.height};
}

// The picker at its container, then the opacity row: the label "Opacity" at 11 points, the slider over alphaGradient, its knob the colour
// over the checkerboard, and the percent field (monospaced digits are not drawn: seam MonospacedDigits), right aligned.
//@re D AppKit -[NSColorPanel _switchToPicker:]
Runtime::Element ColorPanelView::body() {
    const ColorPanelValue now = value.Get();
    const auto state = std::make_shared<Runtime::State<ColorPanelValue>>(value);
    const Set set = [state, changed = changed](ColorPanelValue next, bool tracking) {
        state->Set(next);
        if (changed) changed(next, tracking);
    };
    const auto modeState = std::make_shared<Runtime::State<ColorSlidersMode>>(slidersMode);
    const auto entryState = std::make_shared<Runtime::State<ColorEntryMode>>(entryMode);
    const std::function<void(ColorSlidersMode)> chooseMode = [modeState, told = slidersModeChosen](ColorSlidersMode m) {
        modeState->Set(m);
        if (told) told(m);
    };
    const std::function<void(ColorEntryMode)> chooseEntry = [entryState, told = entryModeChosen](ColorEntryMode m) {
        entryState->Set(m);
        if (told) told(m);
    };
    std::vector<Runtime::Element> children;
    switch (picker) {
    case ColorPanelPicker::Wheel: children.push_back(WheelPicker(now, pointer, set)); break;
    case ColorPanelPicker::Sliders: children.push_back(SlidersPicker(now, slidersMode.Get(), entryMode.Get(), set, chooseMode, chooseEntry)); break;
    case ColorPanelPicker::Pencils: children.push_back(PencilsPicker(now, pencils, set)); break;
    case ColorPanelPicker::Image: {
        ColorImagePickerView image;
        image.picture = spectrum, image.pointer = pointer, image.point = imagePoint;
        image.changed = [set, now](Color c, bool tracking) { set(ColorPanelValueWith(now, c), tracking); };
        children.push_back(Runtime::Element(image));
        break;
    }
    case ColorPanelPicker::Palettes: {
        ColorPalettesView view;
        view.palettes = palettes, view.light = paletteLight, view.dark = paletteDark, view.state = paletteState;
        view.color = ColorOfPanel(now);
        view.changed = [set, now](Color c) { set(ColorPanelValueWith(now, c), false); };
        view.listChosen = paletteListChosen;
        children.push_back(Runtime::Element(view));
        break;
    }
    }
    if (!opacity) {
        auto rect = [shown = picker](Size bounds, std::span<Runtime::LayoutChild* const>) { return std::vector<Rect>{ColorPanelLayoutOf(bounds, shown, false).picker}; };
        return Runtime::CustomLayout(std::make_shared<ColorPanelRects>(rect), std::move(children));
    }
    const Color colour = ColorOfPanel(now);
    ColorSliderView alpha;
    alpha.stops = ColorPanelAlphaGradient(colour);
    alpha.value = now.alpha;
    alpha.current = colour;
    alpha.checkerThroughKnob = true;
    alpha.changed = [set, now](double v, bool tracking) {
        ColorPanelValue next = now;
        next.alpha = v;
        set(next, tracking);
    };
    ColorValueFieldView field;
    field.value = now.alpha, field.format = ColorValueFormat::Percent, field.alignment = ColorValueAlignment::Trailing;
    field.changed = [set, now](double v) {
        ColorPanelValue next = now;
        next.alpha = v;
        set(next, false);
    };
    children.push_back(Text("Opacity"_localized, 11.0));
    children.push_back(Runtime::Element(alpha));
    children.push_back(Runtime::Element(field));
    auto rects = [shown = picker](Size bounds, std::span<Runtime::LayoutChild* const> placed) {
        const ColorPanelLayout layout = ColorPanelLayoutOf(bounds, shown);
        return std::vector<Rect>{layout.picker,
                                 ColorPanelLabelBox(*placed[1], layout.opacityLabel.x, layout.opacityLabel.y + layout.opacityLabel.height),
                                 layout.opacitySlider, layout.opacityField};
    };
    return Runtime::CustomLayout(std::make_shared<ColorPanelRects>(rects), std::move(children));
}

} // namespace Glassier::Components
