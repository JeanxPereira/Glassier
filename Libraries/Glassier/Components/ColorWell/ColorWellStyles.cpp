#include "ColorWellStyles.h"

#include "ColorPopover.h"

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/Canvas.h>
#include <Glassier/Components/ColorPanel.h>
#include <Glassier/Components/ColorWell.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <memory>
#include <numbers>
#include <utility>
#include <vector>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

// By MacSizeClass: mini, small, medium, large, extraLarge, then the three compat.
using BySize = std::array<double, 8>;
//@re D DesignLibrary sub_195E0B664
constexpr BySize kSplit{4.0, 5.0, 6.0, 7.0, 9.0, 3.25, 4.0, 5.0};
//@re D DesignLibrary sub_195E0BE98
constexpr BySize kChevronInset{5.5, 7.0, 9.0, 8.0, 12.0, 4.5, 5.5, 7.0};
// The two largest are .footnote, 10.
//@re D DesignLibrary sub_195E0BD00
constexpr BySize kChevronSize{7.0, 8.0, 8.0, 10.0, 10.0, 6.0, 7.0, 8.0};
//@re D DesignLibrary sub_195E095D8
constexpr BySize kExpandedWidth{48.0, 60.0, 72.0, 84.0, 108.0, 39.0, 48.0, 60.0};
//@re D DesignLibrary sub_195E093E8
constexpr BySize kExpandedRadius{4.0, 5.0, 6.0, 7.0, 9.0, 3.25, 4.0, 5.0};
//@re D DesignLibrary sub_195E081AC
constexpr BySize kWheel{10.0, 12.0, 16.0, 18.0, 24.0, 9.0, 10.0, 12.0};
//@re D DesignLibrary sub_195E095D8
constexpr double kSpacing = 1.0;

//@own: the environment's size class as the tables' index
std::size_t SizeIndex() { return static_cast<std::size_t>(MacSizeClassOf(Runtime::Env<ControlSizeKey>())); }

// It shows while the pointer is over the well or presses it. Its colour is not read (seam ColorWellChevronColor): the primary label's, which a view
// has that is given none.
//@re D DesignLibrary sub_195E0B664
Runtime::Element Chevron(std::size_t size) {
    const bool large = size == 3 || size == 4;
    return SymbolImage("chevron.down"_symbol, kChevronSize[size], large ? Symbol::MediumBoldScalars : Symbol::MediumHeavyScalars,
                       HierarchicalColor(HierarchicalLevel::Primary, Runtime::Env<AppearanceKey>()))
        .Padding(Runtime::EdgeSet::Trailing, kChevronInset[size]);
}

// Six colours around, from the right and back, and white that is gone 7.5 points from the middle; at half the opacity where it is disabled.
//@re D DesignLibrary sub_195DFDA1C
std::shared_ptr<const Image> Wheel(double diameter, bool enabled) {
    constexpr int kPixels = 4;   // to a point
    const int side = static_cast<int>(diameter) * kPixels;
    const auto image = std::make_shared<Image>(Image::Make(side, side));
    const std::array<Color, 6> around{Color{1.0f, 0.0f, 0.0f, 1.0f}, ColorFromHSB({0.16, 1.0, 1.0}, 1.0f), ColorFromHSB({0.29, 1.0, 1.0}, 1.0f),
                                      ColorFromHSB({0.56, 1.0, 1.0}, 1.0f), ColorFromHSB({0.83, 1.0, 1.0}, 1.0f), Color{1.0f, 0.0f, 0.0f, 1.0f}};
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const double dx = (x + 0.5 - side * 0.5) / kPixels, dy = (y + 0.5 - side * 0.5) / kPixels;
            const double turn = std::atan2(dy, dx) / (2.0 * std::numbers::pi), at = (turn < 0.0 ? turn + 1.0 : turn) * 5.0;
            const std::size_t from = std::min<std::size_t>(static_cast<std::size_t>(at), 4);
            const float part = static_cast<float>(at - static_cast<double>(from)), opacity = enabled ? 1.0f : 0.5f;
            const float white = static_cast<float>(std::max(1.0 - std::hypot(dx, dy) / (50.0 * 0.15), 0.0));
            const auto mix = [&](float a, float b) { return (a + (b - a) * part) * opacity * (1.0f - white) + white; };
            float* const pixel = image->Pixel(x, y);
            pixel[0] = mix(around[from].r, around[from + 1].r), pixel[1] = mix(around[from].g, around[from + 1].g), pixel[2] = mix(around[from].b, around[from + 1].b);
            pixel[3] = opacity * (1.0f - white) + white;
        }
    return image;
}

struct SwatchPart {
    Color color;
    double width = 0.0, height = 0.0, radius = 0.0;
    std::function<void(Runtime::KeyModifiers)> press;
    Runtime::State<bool> highlighted = false;
    Runtime::State<bool> hovered = false;
    //@re D DesignLibrary sub_195E09870
    Runtime::Element body() {
        const std::size_t size = SizeIndex();
        const bool enabled = Runtime::Env<IsEnabledKey>();
        Runtime::Element well = ColorSwatch(color, kSplit[size], radius);
        if (enabled && (*hovered || *highlighted)) well = std::move(well).Overlay(Chevron(size), Runtime::Alignment::Trailing());
        return std::move(well).Frame({.width = width, .height = height})
            .Overlay(Area(ColorWellPress(highlighted, press, enabled, {{0.0, 0.0, width, height}, radius})))
            .OnHover([hovered = hovered](bool over) { hovered.Set(over); })
            .Accessibility(ColorWellSaid(color, enabled ? std::function<void()>([press = press] { press({}); }) : nullptr));
    }
};

struct WheelButton {
    bool active = false;
    double side = 0.0, radius = 0.0;
    std::function<void(Runtime::KeyModifiers)> press;
    Runtime::State<bool> highlighted = false;
    //@re D DesignLibrary sub_195E081AC
    Runtime::Element body() {
        const bool enabled = Runtime::Env<IsEnabledKey>(), tinted = active && Runtime::Env<AppearsActiveKey>();
        const InteractionState state = !enabled ? InteractionState::Disabled : *highlighted ? InteractionState::Pressed : InteractionState::Idle;
        const double diameter = kWheel[SizeIndex()];
        const Size size{side, side};
        DrawnLeaf fill{[state, tinted, filled = active, radius = radius, appearance = Runtime::Env<AppearanceKey>()](const Runtime::DrawItem& item, Point origin, std::optional<double>, double, std::vector<ControlOverlay>& parts) {
            const std::size_t first = parts.size();
            AppendControlFill(parts, {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height}, radius, tinted ? ControlFillKind::Tint : ControlFillKind::Hierarchical, state, filled, appearance);
            for (std::size_t i = first; i < parts.size(); ++i) parts[i].continuous = true;
            return false;
        }};
        return Drawn(std::move(fill), [size](const Runtime::ProposedSize&) { return size; })
            .Overlay(Picture(Wheel(diameter, enabled), diameter * 0.5).Frame({.width = diameter, .height = diameter}))
            .Overlay(Area(ColorWellPress(highlighted, press, enabled, {{0.0, 0.0, side, side}, radius})))
            .Accessibility({.label = "Color Panel"_localized, .role = Runtime::AccessibilityRole::Button, .press = [press = press] { press({}); }});
    }
};

} // namespace

// The opacity of a disabled one is on each of its layers (seam ColorSwatchGroup: they are one group, whose colours with an alpha differ a little).
//@re D DesignLibrary DesignLibrary.MacColorSwatchEngineering.body_getter
Runtime::Element ColorSwatch(const Color& color, double split, double radius) {
    const bool dark = Runtime::Env<AppearanceKey>() == Appearance::Dark, enabled = Runtime::Env<IsEnabledKey>();
    std::vector<Runtime::Element> layers;
    if (IsEmptyColor(color)) {
        layers.push_back(Canvas([line = EmptyColorLine()](GraphicsContext& context, Size size) {
            if (line) context.Stroke(Path().MoveTo({0.0, size.height}).LineTo({size.width, 0.0}), *line, {.width = 2.0, .roundCap = true});
        }).Clipped(radius));
    } else {
        if (color.a < 1.0f)
            layers.push_back(Canvas([split, radius](GraphicsContext& context, Size size) {
                context.Clip({0.0, 0.0, size.width, size.height}, radius);
                const Color white{1.0f, 1.0f, 1.0f, 1.0f};
                context.Fill(Path::Rectangle({0.0, 0.0, size.width, size.height}), Color{0.0f, 0.0f, 0.0f, 1.0f});
                context.Fill(Path().MoveTo({split, size.height}).LineTo({size.width - split, size.height}).LineTo({size.width - split, 0.0}).Close(), white);
                context.Fill(Path::Rectangle({size.width - split, 0.0, split, size.height}), white);
            }));
        ControlOverlay fill;
        fill.cornerRadius = radius, fill.continuous = true, fill.color = color;
        layers.push_back(Shape(ShapeKind::RoundedRectangle, std::move(fill)));
    }
    ControlOverlay border;
    border.cornerRadius = radius, border.continuous = true, border.ring = 1.0;
    border.color = dark ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.0f, 0.0f, 0.0f, 1.0f};
    border.opacity = 0.125 * (enabled ? 1.0 : 0.5), border.plusLighter = dark, border.plusDarker = !dark;
    return Runtime::ZStack({}, std::move(layers)).Opacity(enabled ? 1.0 : ColorWellDisabledOpacity).Overlay(Shape(ShapeKind::RoundedRectangle, std::move(border)));
}

// A radius a view gives is kept, which a glass button's is not; a circle's frame is the height's square.
//@re D DesignLibrary DesignLibrary.MacColorWellBasicEngineering.body_getter
double ColorWellRadius(Size& size) {
    const auto controlSize = Runtime::Env<ControlSizeKey>();
    const ButtonBorderShape chosen = Runtime::Env<ButtonBorderShapeKey>();
    const BorderShape shape = GlassButtonBorderShape(controlSize, false, DesignLibraryBorderShapeOf(chosen));
    if (shape == BorderShape::Circle) size.width = size.height;
    const double radius = chosen.kind == ButtonBorderShape::Kind::RoundedRectangleRadius ? chosen.radius : BorderShapeCornerRadius(shape, controlSize, {0.0, 0.0, size.width, size.height});
    return std::min(radius, std::min(size.width, size.height) * 0.5);
}

// It is all colour, and looks the same while it is active.
//@re D DesignLibrary sub_195E0BEB4
Runtime::Element MinimalColorWell(const Color& color, ColorWellPresses presses, std::function<Runtime::Element(Runtime::Element)> around) {
    const std::size_t index = SizeIndex();
    Size size{ColorWellWidths[index], ColorWellHeights[index]};
    const double radius = ColorWellRadius(size);
    return around(SwatchPart{color, size.width, size.height, radius, std::move(presses.color)});
}

// The colour takes what the button and the point between them leave. Its corners are the control size's whatever the border shape is.
//@re D DesignLibrary sub_195E095D8
Runtime::Element ExpandedColorWell(const Color& color, bool active, ColorWellPresses presses, std::function<Runtime::Element(Runtime::Element)> around) {
    const std::size_t index = SizeIndex();
    const double side = ColorWellHeights[index], radius = kExpandedRadius[index];
    return Runtime::HStack({Runtime::VerticalAlignment::Center, kSpacing}, around(SwatchPart{color, kExpandedWidth[index] - kSpacing - side, side, radius, std::move(presses.color)}),
                           WheelButton{active, side, radius, std::move(presses.button)});
}

} // namespace Glassier::Components
