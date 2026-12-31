#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/TextField.h>
#include <Glassier/Runtime/View.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// NSColorPickerSelectingTextField as the colour panel uses it (Notes: AppKit\ColorPanelParts26B131.md section 1, ColorPickerSliders26B131.md
// sections 4 and 9): a small bezeled field holding a 0..1 value shown through a formatter, all its text selected when it takes the focus, the
// arrows stepping it, a typed value set when Return is pressed or the focus leaves.
namespace Glassier::Components {

// The formatters the panel's fields carry.
enum class ColorValueFormat : std::uint8_t {
    Percent,    // "#,##0%", 0..1 shown 0 to 100
    Degrees,    // "#°", 0..1 shown 0 to 360
    Byte,       // NSRGBColorValueFormatter entry mode 2: 0 to 255
    Word,       // entry mode 3: 0 to 65535
    Float,      // entry mode 20: 0.000 to 1.000
};

// A value as its formatter shows it, and a text read back (nothing when it is not a number).
std::string ColorValueText(double value, ColorValueFormat format);
std::optional<double> ColorValueOfText(const std::string& text, ColorValueFormat format);
// _adjustValue:byDelta: of the formatter: `delta` steps of the shown unit, clamped to 0..1.
double ColorValueStep(double value, double delta, ColorValueFormat format);

// The six hexadecimal digits of an sRGB colour (each channel round(v * 255), a half rounding down), and a text read back.
std::string ColorHexText(const Color& color);
std::optional<Color> ColorOfHexText(const std::string& text);

enum class ColorValueAlignment : std::uint8_t { Centre, Trailing };

struct ColorValueFieldView {
    double value = 0.0;
    ColorValueFormat format = ColorValueFormat::Percent;
    ColorValueAlignment alignment = ColorValueAlignment::Centre;
    std::function<void(double)> changed;
    // A field whose text is not a formatted value (the hex field): its text, and what a typed text gives; `changed` is not used.
    std::optional<std::string> text = std::nullopt;
    std::function<void(std::string)> typed;
    Runtime::State<std::uint64_t> revision = std::uint64_t{0};
    Runtime::State<bool> focused = false;
    Runtime::State<std::shared_ptr<TextFieldModel>> model = std::make_shared<TextFieldModel>();
    Runtime::Element body();
};

inline constexpr const char* ColorValueFieldKind = "ColorValueField";
// The bezels of the fields in a list (their text is the hosted fields' line).
void AppendColorValueFields(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
