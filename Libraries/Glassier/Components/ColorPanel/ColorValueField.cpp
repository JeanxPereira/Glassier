#include <Glassier/Components/ColorValueField.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ColorPanel.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LabelMeasure.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace Glassier::Components {

namespace {

// The small field's text: the system font at 11 (the nib's NSFont size 11, small).
//@own: NSColorPickerSliders.nib's and NSColorPanel.nib's field font, a resource with no function behind it
constexpr double FieldPointSize = 11.0;
// UniversalTextField's horizontal padding.
//@re D DesignLibrary sub_195E53058
constexpr double FieldPadding = 6.0;
// NSTextFieldAquaduckVisualProvider's alignment rect insets: 2 on the left and the right, so the hosted field (its bezel and its text) is 4
// wider than the 50 its constraints place.
//@re D AppKit -[NSTextFieldAquaduckVisualProvider alignmentRectInsets]
constexpr double FieldOutset = 2.0;
// The nib's field: 50 x 22.
//@own: NSColorPickerSliders.nib's field size, a resource with no function behind it
constexpr double FieldWidth = 50.0, FieldHeight = 22.0;

// NSNumberFormatter's default rounding (and the hue formatter's NSDecimalNumberHandler mode 3, bankers): a half to the even neighbour.
//@own: round half to even, the formatters' rounding
double HalfEven(double x) {
    const double f = std::floor(x), d = x - f;
    if (d > 0.5) return f + 1.0;
    if (d < 0.5) return f;
    return std::fmod(f, 2.0) == 0.0 ? f : f + 1.0;
}

// What one shown unit is of the 0..1 value.
//@re D AppKit -[NSRGBColorValueFormatter _adjustValue:byDelta:]
double UnitOf(ColorValueFormat format) {
    switch (format) {
    case ColorValueFormat::Percent: return 0.01;
    case ColorValueFormat::Degrees: return 1.0 / 360.0;
    case ColorValueFormat::Byte: return 0.00392156862745098;
    case ColorValueFormat::Word: return 0.000015259021896696422;
    case ColorValueFormat::Float: return 1.0;
    }
    return 1.0;
}

struct FieldDrawing {
    Appearance appearance = Appearance::Light;
};

// The input of one description of a field, over its node's model.
class Input final : public LineInput {
public:
    //@own: a field's input
    Input(const ColorValueFieldView& view, TextFieldLook look, std::shared_ptr<const Clipboard> clipboard)
        : LineInput(std::move(look), std::move(clipboard), true, view.revision, view.focused), view_(view) {}

    //@own: the field's rounded rectangle
    FocusShape Focus(Size size) const override { return {{0.0, 0.0, size.width, size.height}, 5.0}; }

    //@own: the line's, but for the click that gives the focus
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int clicks, Runtime::KeyModifiers modifiers) override {
        // becomeFirstResponder's selectText: runs after the click (a delay of 0), so all the text ends selected.
        if (phase == Runtime::PointerPhase::Down && focusing_) {
            focusing_ = false;
            Editor().SelectAll();
            Moved();
            return;
        }
        LineInput::OnPointer(phase, point, size, clicks, modifiers);
    }

    // textView:doCommandBySelector: (moveUp: +1, moveDown: -1, the AndModifySelection forms +10 and -10, moveToBeginningOfParagraph: the
    // maximum, moveToEndOfParagraph: the minimum; Option with an arrow is the paragraph pair in the standard key bindings); Return sends the
    // typed value; the rest edits the line.
    //@re D AppKit -[NSColorPickerSelectingTextField textView:doCommandBySelector:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        using Runtime::Key;
        if (phase == Runtime::KeyPhase::Up) return false;
        if (key == Key::Return) return Commit();
        if ((key == Key::Up || key == Key::Down) && !view_.text) {
            const bool up = key == Key::Up;
            double next = view_.value;
            if (modifiers.option) next = up ? 1.0 : 0.0;
            else next = ColorValueStep(view_.value, (up ? 1.0 : -1.0) * (modifiers.shift ? 10.0 : 1.0), view_.format);
            Show(ColorValueText(next, view_.format));
            look_.model->editor.SelectAll();
            Moved();
            if (view_.changed) view_.changed(next);
            return true;
        }
        return !modifiers.option && LineInput::OnKey(key, phase, modifiers);
    }

    // becomeFirstResponder selects all the text (selectText: after a delay of 0); the focus leaving ends the editing, which sends the value.
    //@re D AppKit -[NSColorPickerSelectingTextField becomeFirstResponder]
    void OnFocus(bool focused) override {
        focusing_ = focused;
        if (focused) Editor().SelectAll();
        else Editor().Compose({}, 0), Commit();
        LineInput::OnFocus(focused);
    }

private:
    //@own: the line as the given text
    void Show(const std::string& text) {
        look_.model->given = text;
        look_.model->editor.SetText(text);
    }
    // The typed text through the formatter; a text it does not read goes back to the value's.
    //@own: the field's action with its parsed value
    bool Commit() {
        const std::string typed = look_.model->editor.Text();
        if (view_.text) {
            if (view_.typed) view_.typed(typed);
            return Moved();
        }
        const std::optional<double> value = ColorValueOfText(typed, view_.format);
        Show(ColorValueText(value.value_or(view_.value), view_.format));
        look_.model->editor.SelectAll();
        Moved();
        if (value && view_.changed) view_.changed(*value);
        return true;
    }

    ColorValueFieldView view_;
    bool focusing_ = false;
};

} // namespace

//@own: the value through the nib's NSNumberFormatter or NSRGBColorValueFormatter's display factor
std::string ColorValueText(double value, ColorValueFormat format) {
    const double v = std::clamp(value, 0.0, 1.0);
    char text[32];
    switch (format) {
    case ColorValueFormat::Percent: std::snprintf(text, sizeof text, "%.0f%%", HalfEven(v * 100.0)); break;
    case ColorValueFormat::Degrees: std::snprintf(text, sizeof text, "%.0f\xC2\xB0", HalfEven(v * 360.0)); break;
    case ColorValueFormat::Byte: std::snprintf(text, sizeof text, "%.0f", HalfEven(v * 255.0)); break;
    case ColorValueFormat::Word: std::snprintf(text, sizeof text, "%.0f", HalfEven(v * 65535.0)); break;
    case ColorValueFormat::Float: std::snprintf(text, sizeof text, "%.3f", v); break;
    }
    return text;
}

// A number with the format's sign (%, °) or without it, then the parse factor, clamped to 0..1.
//@re D AppKit -[NSRGBColorValueFormatter getObjectValue:forString:errorDescription:]
std::optional<double> ColorValueOfText(const std::string& text, ColorValueFormat format) {
    std::string digits;
    for (const char c : text)
        if (c != ' ' && c != '%' && c != ',' && static_cast<unsigned char>(c) < 0x80) digits.push_back(c);
    if (digits.empty()) return std::nullopt;
    char* end = nullptr;
    const double number = std::strtod(digits.c_str(), &end);
    if (end == digits.c_str() || *end != '\0') return std::nullopt;
    switch (format) {
    case ColorValueFormat::Percent: return std::clamp(number / 100.0, 0.0, 1.0);
    case ColorValueFormat::Degrees: return std::clamp(number, 0.0, 360.0) * 0.002777777777777778;
    case ColorValueFormat::Byte: return std::clamp(number * 0.00392156862745098, 0.0, 1.0);
    case ColorValueFormat::Word: return std::clamp(number * 0.000015259021896696422, 0.0, 1.0);
    case ColorValueFormat::Float: return std::clamp(number, 0.0, 1.0);
    }
    return std::nullopt;
}

// _adjustValue:byDelta:: clamp(value + delta * unit) with no rounding; the unit 0.01 for a percent, one degree for the hue field (maximum 360,
// no multiplier), and NSRGBColorValueFormatter's 1/255 and 1/65535 through its inner formatter, 0.01 in floating point (maximum 1.0).
//@re D AppKit -[NSNumberFormatter(NSColorPickerAdditions) _adjustValue:byDelta:]
double ColorValueStep(double value, double delta, ColorValueFormat format) {
    const double unit = format == ColorValueFormat::Float ? 0.01 : UnitOf(format);
    return std::clamp(value + delta * unit, 0.0, 1.0);
}

// "%02lX%02lX%02lX" of each channel times 255, rounded down at a half (x <= floor(x) + 0.5 ? floor : ceil).
//@re D AppKit -[NSRGBSliders _adjustControls:andSetColor:]
std::string ColorHexText(const Color& color) {
    const auto byte = [](float c) {
        const double x = std::clamp(static_cast<double>(c), 0.0, 1.0) * 255.0;
        return static_cast<unsigned>(x <= std::floor(x) + 0.5 ? std::floor(x) : std::ceil(x));
    };
    char text[8];
    std::snprintf(text, sizeof text, "%02X%02X%02X", byte(color.r), byte(color.g), byte(color.b));
    return text;
}

// +[NSColor colorWithHex:alpha:colorSpace:]'s reading is not read: six hexadecimal digits, a leading # allowed (seam ColorWithHex).
//@own: six hexadecimal digits as an opaque sRGB colour
std::optional<Color> ColorOfHexText(const std::string& text) {
    std::string digits = text;
    if (!digits.empty() && digits.front() == '#') digits.erase(0, 1);
    if (digits.size() != 6) return std::nullopt;
    unsigned value = 0;
    for (const char c : digits) {
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return std::nullopt;
        value = value * 16 + static_cast<unsigned>(d);
    }
    return Color{static_cast<float>((value >> 16) / 255.0), static_cast<float>(((value >> 8) & 0xff) / 255.0), static_cast<float>((value & 0xff) / 255.0), 1.0f};
}

// The field takes the proposal (the nib's 50 x 22 without one); its line is the value's text unless it is being typed in, centred or at the
// trailing padding while it fits, the text in the primary label colour.
//@re D AppKit -[NSColorPickerSelectingTextField initWithCoder:]
Runtime::Element ColorValueFieldView::body() {
    TextFieldModel& kept = **model;
    const std::string shown = text ? *text : ColorValueText(value, format);
    if (!*focused && kept.given != shown) kept.given = shown, kept.editor.SetText(shown);
    const std::string& line = kept.editor.Text();
    auto drawing = std::make_shared<FieldDrawing>();
    drawing->appearance = Runtime::Env<AppearanceKey>();
    TextFieldLook look;
    look.model = *model;
    look.pointSize = FieldPointSize;
    look.focused = *focused;
    look.appearance = drawing->appearance;
    look.color = HierarchicalColor(HierarchicalLevel::Primary, drawing->appearance);
    look.appearsActive = Runtime::Env<AppearsActiveKey>();
    if (const auto measure = Runtime::Env<LabelMeasureKey>()) {
        std::vector<std::string> seams;
        look.lineHeight = measure->Measure("x", look.pointSize, Runtime::Env<DisplayScaleKey>(), seams).height;
        look.offsets = measure->CaretOffsets(line, look.pointSize, Runtime::Env<DisplayScaleKey>());
    } else {
        look.offsets.assign(line.size() + 1, 0.0);
    }
    const ColorValueAlignment align = alignment;
    auto input = std::make_shared<Input>(*this, look, Runtime::Env<ClipboardKey>());
    auto placed = input;
    Runtime::LeafOptions leaf;
    leaf.kind = ColorValueFieldKind, leaf.mirrors = false;
    leaf.sizing = [placed, align](const Runtime::ProposedSize& proposed) {
        const Size size{proposed.width.value_or(FieldWidth), proposed.height.value_or(FieldHeight)};
        TextFieldLook& l = const_cast<TextFieldLook&>(placed->Look());
        const double inset = FieldPadding - FieldOutset;
        const double width = l.offsets.empty() ? 0.0 : l.offsets.back(), room = size.width - 2.0 * inset;
        const double lead = width >= room ? 0.0 : align == ColorValueAlignment::Centre ? (room - width) * 0.5 : room - width;
        l.leading = inset + lead, l.trailing = inset;
        return size;
    };
    leaf.input = std::move(input);
    leaf.payload = std::move(drawing);
    return Runtime::Leaf(std::move(leaf));
}

//@own: each field's bezel at its frame
void AppendColorValueFields(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ColorValueFieldKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const FieldDrawing*>(item.payload.get());
        AppendColorPanelField({origin.x + item.frame.x - FieldOutset, origin.y + item.frame.y, item.frame.width + 2.0 * FieldOutset, item.frame.height},
                              d.appearance, parts);
    }
}

} // namespace Glassier::Components
