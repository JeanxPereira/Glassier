#pragma once

#include <cstdint>

#include <Glassier/Types.h>

// The window shadow of the macOS 27 template window (type 1, standard contrast, gamut 0).
// Notes: AppKit\WindowShadowParameters.md, SkyLight\WindowShadowRendering.md.
namespace Glassier::Material {

// One standard-titled-window entry of _NSWindowDefaultShadowSpec after the 2-or-3 rim rule.
struct ShadowRecord {
    double density{}, sigma{}, verticalOffset{};
    bool rimHard{};
    double rimDensity{}, rimRadiusSent{};
    bool rimWhite{};
    double innerDensity{}, innerRadiusSent{};
    bool innerWhite{};
};

// The window's shadow type (shadowOptions without its activity bits): 1 a titled window, 2 a utility or HUD window, a popup menu, a
// popover, a combo box's list; 4 a tool tip; 8 a sheet.
enum class ShadowType : std::uint8_t { Titled = 1, Panel = 2, ToolTip = 4, Sheet = 8 };
// Entry e = typeIndex + 4 * dark + 8 * inactive of the table; `scale` is device pixels per point.
ShadowRecord ShadowRecordFor(Appearance appearance, ActiveState state, double scale, ShadowType type = ShadowType::Titled);

// The CALayer properties the window server sets from a record (y down: the shadow is shifted
// down on screen by shadowOffsetDown.y points).
struct ShadowLayerProperties {
    double shadowRadius{}, shadowOpacity{};
    std::uint8_t shadowOpacityByte{};
    Point shadowOffsetDown;
    double rimOpacity{}, rimWidth{};
    bool softRim{}, rimWhite{};
    double borderAlpha{}, borderWidth{};
    bool borderWhite{};
    double cornerRadius{};   // the window's corner, points: the template window's from ShadowProperties, a caller's own for another window
};

ShadowLayerProperties ShadowProperties(const ShadowRecord& record, double scale);

// Adds the shadow, premultiplied, source-over, to `target`. `bodyPx` is the body rectangle in
// target pixels; `scale` is device pixels per point. Only the nine-part fast path is built:
// when 2 E is not below both sides, or the corner ratio is above 20, it throws
// std::runtime_error whose message starts with "NOT VERIFIED:". `fastPathOnly` says the caller
// accepts no other path; the other path (ShadowCache) is unread, so false behaves the same.
void PaintShadow(Image& target, Rect bodyPx, const ShadowLayerProperties& properties,
                 double scale, bool fastPathOnly);

} // namespace Glassier::Material
