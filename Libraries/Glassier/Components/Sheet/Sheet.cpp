#include <Glassier/Components/Sheet.h>

#include <Glassier/Material/WindowShadow.h>
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/WindowTransform.h>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

namespace Glassier::Components {

namespace {

// -[NSSheetMoveHelper _animateSheet] 0x18ae53ee0's.
constexpr double kSlide = 32.0, kAlertFrom = 0.9, kAlertBy = 0.1;

//@re D AppKit -[NSWindow _centerSheetFrame:forParent:inParentFrame:]
double Snapped(double value) {
    const double near = std::round(value);
    return std::abs(value - near) < 0.125 ? near : std::floor(value);
}

//@re D AppKit -[NSSheetMoveHelper _animateSheet]
double Eased(double progress) {
    const double s = std::sin(progress * std::numbers::pi * 0.5);
    return s * s;
}

} // namespace

// AppKit's y goes up: the snapped half there is taken from the bottom.
//@re D AppKit -[NSWindow _centerSheetFrame:forParent:inParentFrame:]
Rect PlaceSheet(Size sheet, Size body, double top) {
    const double bottom = -Snapped((sheet.height - body.height) * 0.5);   // over the window's bottom edge
    const double line = body.height - top;
    const double y = bottom + sheet.height > line ? top : body.height - bottom - sheet.height;
    return {-Snapped((sheet.width - body.width) * 0.5), y, sheet.width, sheet.height};
}

//@re D AppKit -[NSSheetMoveHelper _animateSheet]
SheetMotion SheetShowMotion(double seconds, SheetStyle style) {
    const double p = std::clamp(seconds / SheetSeconds, 0.0, 1.0);
    SheetMotion motion;
    if (p >= 1.0) return motion;
    motion.done = false, motion.alpha = std::min(2.0 * p, 1.0), motion.dimming = p;
    if (style == SheetStyle::Alert) motion.scale = kAlertFrom + kAlertBy * Window::PopInScale(p);
    else motion.rise = (1.0 - Eased(p)) * kSlide;
    return motion;
}

//@re D AppKit -[NSSheetMoveHelper _animateSheet]
SheetMotion SheetCloseMotion(double seconds, SheetStyle style, bool reduceMotion) {
    const double p = reduceMotion ? 1.0 : std::clamp(seconds / SheetSeconds, 0.0, 1.0);
    SheetMotion motion;
    motion.done = p >= 1.0, motion.alpha = 1.0 - p, motion.dimming = 1.0 - p;
    if (style == SheetStyle::Alert) motion.scale = 1.0 - kAlertBy * p;
    else motion.rise = Eased(p) * kSlide;
    return motion;
}

// Mica: SheetUnderlay, Aqua 9061 and DarkAqua 9031: a fill at half and a tint of black at a fifth over it.
//@re D AppKit NSVisualEffectViewCoreUIOptionsForParameters
std::vector<ControlOverlay> SheetUnderlay(const Rect& covered, double cornerRadius, Appearance appearance) {
    ControlOverlay fill;
    fill.frame = covered, fill.cornerRadius = cornerRadius, fill.continuous = cornerRadius > 0.0;
    fill.color = Window::WindowBackground(appearance), fill.opacity = 0.5;
    ControlOverlay tint = fill;
    tint.color = {0.0f, 0.0f, 0.0f, 1.0f}, tint.opacity = 0.2;
    return {std::move(fill), std::move(tint)};
}

//@own: the shadow record's layers as the parts of a tree, over the window's colour
std::vector<ControlOverlay> SheetWindow(Size size, Appearance appearance, double scale) {
    const Material::ShadowLayerProperties p = Material::ShadowProperties(Material::ShadowRecordFor(appearance, ActiveState::Active, scale, Material::ShadowType::Sheet), scale);
    const Rect frame{0.0, 0.0, size.width, size.height};
    std::vector<ControlOverlay> out;
    const auto shape = [&](const Rect& at, double radius, Color color, double opacity) -> ControlOverlay& {
        ControlOverlay part;
        part.frame = at, part.cornerRadius = radius, part.color = color, part.opacity = opacity, part.continuous = true;
        return out.emplace_back(std::move(part));
    };
    const auto grey = [](bool white) { return white ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.0f, 0.0f, 0.0f, 1.0f}; };
    if (p.rimWidth > 0.0 && p.rimOpacity > 0.0) {
        const double w = p.rimWidth;
        shape({-w, -w, size.width + 2.0 * w, size.height + 2.0 * w}, SheetCornerRadius + w, grey(p.rimWhite), p.rimOpacity).ring = w;
    }
    shape(frame, SheetCornerRadius, Window::WindowBackground(appearance), 1.0).shadows = {{{0.0f, 0.0f, 0.0f, static_cast<float>(p.shadowOpacity)}, p.shadowRadius, 0.0, p.shadowOffsetDown.y}};
    if (p.borderWidth > 0.0 && p.borderAlpha > 0.0) shape(frame, SheetCornerRadius, grey(p.borderWhite), p.borderAlpha).ring = p.borderWidth;
    return out;
}

} // namespace Glassier::Components
