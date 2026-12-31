#pragma once

#include <Glassier/Types.h>

#include <array>

// Numbers of the macOS 27 template window (Solarium, style mask 0x800F), in points, top-left
// origin, y down. Notes: AppKit\TitleBar.md, AppKit\WindowFrame.md, AppKit\TrafficLights.md,
// AppKit\WindowBehavior.md, DesignLibrary\WindowControl.md, CoreUI\WindowFrameLayer.md.
namespace Glassier::Window {

// std::ceil is not constant-evaluable in this toolchain.
constexpr int CeilToInt(double value) {
    const int truncated = static_cast<int>(value);
    return static_cast<double>(truncated) < value ? truncated + 1 : truncated;
}

//@re D AppKit +[NSThemeFrame _titlebarHeight:hasSolariumAppearance:]
inline constexpr double TitleBarHeight = 32.0;

//@re D AppKit -[NSThemeFrame _getCachedDefaultWindowCornerRadius]
inline constexpr double CornerRadius = 16.0;

//@re D QuartzCore +[CALayer cornerCurveExpansionFactor:]
inline constexpr double ContinuousCornerFactor = 1.528665;

//@re D AppKit -[NSThemeFrame _cornerMask]
inline constexpr int CornerCapInset = CeilToInt(CornerRadius * ContinuousCornerFactor);

//@re D AppKit +[NSThemeFrame sizeOfTitlebarButtons:hasSolariumAppearance:]
inline constexpr double TrafficLightSize = 14.0;

//@re D AppKit -[NSThemeFrame _windowTitlebarButtonSpacingWidth]
inline constexpr double TrafficLightSpacing = 9.0;

//@re D AppKit -[NSThemeFrame _minXTitlebarWidgetInset]
inline constexpr double TrafficLightLeadingInset = 9.0;

//@re D AppKit -[NSThemeFrame _minYTitlebarButtonsOffset]
inline constexpr double TrafficLightVerticalOffset = -8.0;

//@re D DesignLibrary MacWindowControlElement.body
inline constexpr double BodyBitmapSize = 22.0;

// A utility window (style mask 0x10) under Solarium (AppKit\TitleBar.md, AppKit\TrafficLights.md).
//@re D AppKit +[NSThemeFrame _titlebarHeight:hasSolariumAppearance:]
inline constexpr double UtilityTitleBarHeight = 24.0;

//@re D AppKit +[NSThemeFrame sizeOfTitlebarButtons:hasSolariumAppearance:]
inline constexpr double UtilityTrafficLightSize = 10.0;

//@re D AppKit -[NSThemeFrame _windowTitlebarButtonSpacingWidth]
inline constexpr double UtilityTrafficLightSpacing = 7.0;

//@re D AppKit -[NSThemeFrame _minXTitlebarWidgetInset]
inline constexpr double UtilityTrafficLightLeadingInset = 8.0;

//@re D AppKit -[NSThemeFrame _minYTitlebarButtonsOffset]
inline constexpr double UtilityTrafficLightVerticalOffset = -5.0;

// The small bodies (WindowControlBodies/<name>Small): 18 x 18 points, the 10 point disc in the middle.
//@re D DesignLibrary MacWindowControlElement.body
inline constexpr double SmallBodyBitmapSize = 18.0;

//@re D AppKit +[NSWindow _getResizeEdgeAndCornerThicknesses:forStyleMask:forTouch:]
inline constexpr double ResizeEdgeInside = 3.0;

//@re D AppKit +[NSWindow _getExteriorResizeEdgeThicknesses:forStyleMask:forTouch:]
inline constexpr double ResizeEdgeOutside = 4.0;

//@re D AppKit +[NSWindow _getResizeEdgeAndCornerThicknesses:forStyleMask:cornerRadius:forTouch:]
inline constexpr double ResizeCornerInside = 16.0;

//@re D AppKit +[NSWindow _getExteriorResizeEdgeThicknesses:forStyleMask:forTouch:]
inline constexpr double ResizeCornerOutside = 4.0;

// The rounded resize paths (`NSWindowUseRoundedResizeTarget`, on by default): a point resizes only inside
// the outer path and outside the inner one.
//@re D AppKit -[NSWindow _interiorResizeRect]
inline constexpr double InteriorResizeBorder = 3.0; // AppleEdgeResizeBorderSize; the inner rect is inset by it plus 1.0

//@re D AppKit -[NSWindow _interiorResizeCornerRadius]
inline constexpr double InnerResizeRadiusOffset = 6.0; // NSWindowRoundedResizeInnerRadiusOffset, added to the corner radius

//@re D AppKit -[NSWindow _updateRoundRectEventPaths]
inline constexpr double OuterResizeRadiusOffset = 6.0; // NSWindowRoundedResizeOuterRadiusOffset, taken from the corner radius


// The window's title bar as its buttons and title see it (AppKit\TrafficLights.md): a utility window or not, and its toolbar; the
// default is the template, no toolbar.
struct TitlebarToolbar {
    bool utility = false;              // the style mask's 0x10 (NSWindowStyleMaskUtilityWindow): the small buttons, the 24 point bar
    bool shown = false;
    int effectiveStyle = 0;            // NSWindowToolbarStyle after -[NSWindow _effectiveToolbarStyle]: 3 unified, 4 unified compact
    int displayMode = 0;               // NSToolbarDisplayMode
    bool titleHiddenOrInline = false;  // the title's visibility hidden, or its position inline
    double height = 0.0;               // titlebarRectIncludingToolbar's height, the toolbar's (52 unified)
    double mirroredIn = 0.0;           // the window's width when it is written from right to left: the buttons and the title begin at its right; 0 else
};

Rect TitleBarRect(Size body, const TitlebarToolbar& toolbar = {});
double TitleBarHeightOf(const TitlebarToolbar& toolbar);
// A button's side: 14, or 10 in a utility window.
double TrafficLightSizeOf(const TitlebarToolbar& toolbar);
// The body bitmap's side: 22, or 18 in a utility window.
double BodyBitmapSizeOf(const TitlebarToolbar& toolbar);
// The width of the three buttons and their spacings plus the leading inset (_minXTitlebarButtonsWidth): 78, or 59 in a utility window.
double TitlebarButtonsWidth(const TitlebarToolbar& toolbar);

// Close, minimize, zoom: the 14 x 14 (10 x 10 in a utility window) frames in body points.
std::array<Rect, 3> TrafficLightFrames(const TitlebarToolbar& toolbar = {});

// The 22 x 22 (18 x 18) body bitmap rect centered on the frame of button `index` (0 to 2).
Rect TrafficLightBodyBitmapFrame(int index, const TitlebarToolbar& toolbar = {});

Color WindowBackground(Appearance appearance);

// Shadow margins in device pixels: ceil(value * scale).
Margins ShadowMargins(double scale);

Size MinBodySize();

} // namespace Glassier::Window
