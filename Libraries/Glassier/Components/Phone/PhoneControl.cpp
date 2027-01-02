#include "PhoneControl.h"

#include <Glassier/Runtime/Accessibility.h>

#include <algorithm>
#include <cstddef>

namespace Glassier::Components {

//@own: each control drawn by its own function, inside what cuts it
bool AppendPhoneControls(Runtime::DrawSpan list, Point origin, double scale, std::optional<double> time, std::vector<ControlOverlay>& parts, std::vector<ControlGlass>& glasses) {
    bool moving = false;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != PhoneControlKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts, &glasses);
        const auto& drawing = *static_cast<const PhoneDrawing*>(item.payload.get());
        const std::size_t first = parts.size();
        moving = drawing.append({{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height}, scale, time, parts, glasses}) || moving;
        for (std::size_t i = first; i < parts.size(); ++i) parts[i].opacity *= drawing.opacity;
    }
    return moving;
}

//@re D UIKitCore +[UIColor secondarySystemFillColor]
Color PhoneSystemColor(PhoneColor color, Appearance appearance) {
    const bool dark = appearance == Appearance::Dark;
    switch (color) {
    case PhoneColor::SecondarySystemFill: return {0.47058823529411764f, 0.47058823529411764f, 0.5019607843137255f, dark ? 0.32f : 0.16f};
    case PhoneColor::TertiarySystemFill: return {0.4627450980392157f, 0.4627450980392157f, 0.5019607843137255f, dark ? 0.24f : 0.12f};
    case PhoneColor::ControlForeground: break;
    case PhoneColor::SystemBackground: return dark ? Color{0.0f, 0.0f, 0.0f, 1.0f} : Color{1.0f, 1.0f, 1.0f, 1.0f};
    case PhoneColor::ElevatedBackground: return dark ? Color{0.10980392156862745f, 0.10980392156862745f, 0.11764705882352941f, 1.0f} : Color{1.0f, 1.0f, 1.0f, 1.0f};
    }
    return dark ? Color{0.9215686274509803f, 0.9215686274509803f, 0.9607843137254902f, 0.3f} : Color{1.0f, 1.0f, 1.0f, 1.0f};
}

//@re D UIKitCore sub_1862D6C54
double RubberBand(double value, double least, double most, double range) {
    const double end = std::clamp(value, least, most), over = value - end;
    if (over == 0.0 || range <= 0.0) return end;
    const double held = range * (1.0 - 1.0 / (std::abs(over) / range * 0.55 + 1.0));
    return over < 0.0 ? end - held : end + held;
}

//@own: none at the first time and at rest
double PhoneClock::Step(std::optional<double> time) {
    const double step = time && last_ ? std::max(0.0, *time - *last_) : 0.0;
    last_ = time;
    return step;
}

// setLifted:animated:: up on a spring of 0.27 at 0.625, down on one of 0.5 at 0.7. Lifted it has an inner shadow (black at 0.12, radius 3, 7 down),
// which the glass it is drawn with here has not.
//@re D UIKitCore -[_UILiquidLensView setLifted:animated:alongsideAnimations:completion:]
void PhoneLens::Append(const PhoneCanvas& canvas, const Rect& rest, const Look& look, bool lifted, double step) {
    const double target = lifted ? 1.0 : 0.0;
    lift_.Advance(step);
    if (!started_ || !canvas.time) lift_.Jump(target), started_ = true;
    else if (lift_.Target() != target) lift_.SetTarget(target, lifted ? Runtime::ValueAnimation::Spring(0.27, 0.625) : Runtime::ValueAnimation::Spring(0.5, 0.7));
    const double grown = lift_.Value(), held = std::clamp(grown, 0.0, 1.0);
    const double width = rest.width + (look.lifted.width - rest.width) * grown, height = rest.height + (look.lifted.height - rest.height) * grown;
    const Rect at{rest.x + (rest.width - width) * 0.5, rest.y + (rest.height - height) * 0.5, width, height};
    const ControlOverlay opaque{at, std::min(width, height) * 0.5, look.fill, 1.0 - held, look.shadows};
    if (held <= 0.0) return canvas.parts.push_back(opaque);
    ControlGlass glass{CapsuleGlass(at, ControlSize::Regular, look.appearance, canvas.scale, Material::Recipe::GlassVariant::Slider), std::nullopt, {}};
    if (held < 1.0) glass.over = opaque;
    canvas.glasses.push_back(std::move(glass));
}

} // namespace Glassier::Components
