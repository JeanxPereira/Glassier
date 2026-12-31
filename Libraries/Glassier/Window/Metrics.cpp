#include <Glassier/Window/Metrics.h>

#include <cmath>

namespace Glassier::Window {

namespace {

// Own call O1: shadow margins in points, sized for the active state.
constexpr double ShadowMarginLeft = 56.0;
constexpr double ShadowMarginTop = 38.0;
constexpr double ShadowMarginRight = 56.0;
constexpr double ShadowMarginBottom = 74.0;

// Own call O2: minimum body size in points.
constexpr double MinBodyExtent = 161.0;

} // namespace

//@re D AppKit -[NSThemeFrame titlebarRect]
Rect TitleBarRect(Size body, const TitlebarToolbar& toolbar) {
    return {0.0, 0.0, body.width, TitleBarHeightOf(toolbar)};
}

//@re D AppKit +[NSThemeFrame _titlebarHeight:hasSolariumAppearance:]
double TitleBarHeightOf(const TitlebarToolbar& toolbar) { return toolbar.utility ? UtilityTitleBarHeight : TitleBarHeight; }

//@re D AppKit +[NSThemeFrame sizeOfTitlebarButtons:hasSolariumAppearance:]
double TrafficLightSizeOf(const TitlebarToolbar& toolbar) { return toolbar.utility ? UtilityTrafficLightSize : TrafficLightSize; }

//@re D DesignLibrary MacWindowControlElement.body
double BodyBitmapSizeOf(const TitlebarToolbar& toolbar) { return toolbar.utility ? SmallBodyBitmapSize : BodyBitmapSize; }

//@re D AppKit -[NSThemeFrame _windowTitlebarButtonSpacingWidth]
static double TrafficLightSpacingOf(const TitlebarToolbar& toolbar) { return toolbar.utility ? UtilityTrafficLightSpacing : TrafficLightSpacing; }

//@re D AppKit -[NSThemeFrame _shouldCenterTrafficLights]
static bool ShouldCenterTrafficLights(const TitlebarToolbar& toolbar) {
    // Title hidden or inline, a toolbar shown, not style 1, and not Solarium (always here) with style 3 and display mode 1.
    return toolbar.titleHiddenOrInline && toolbar.shown && toolbar.effectiveStyle != 1 &&
           !(toolbar.effectiveStyle == 3 && toolbar.displayMode == 1);
}

//@re D AppKit -[NSThemeFrame _minXTitlebarWidgetInset]
static double MinXTitlebarWidgetInset(const TitlebarToolbar& toolbar) {
    if (ShouldCenterTrafficLights(toolbar)) return toolbar.effectiveStyle == 4 ? 12.0 : toolbar.effectiveStyle == 3 ? 19.0 : 20.0;
    if (toolbar.utility) return UtilityTrafficLightLeadingInset;
    if (toolbar.shown && toolbar.effectiveStyle == 3 && toolbar.displayMode == 1) return 19.0;
    return TrafficLightLeadingInset;
}

//@re D AppKit -[NSThemeFrame _minYTitlebarButtonsOffset]
static double MinYTitlebarButtonsOffset(const TitlebarToolbar& toolbar) {
    if (toolbar.utility) return UtilityTrafficLightVerticalOffset;
    if (toolbar.shown && toolbar.effectiveStyle == 3 && toolbar.displayMode == 1) return 2.0;
    return TrafficLightVerticalOffset;
}

//@re D AppKit -[NSThemeFrame _closeButtonOrigin]
std::array<Rect, 3> TrafficLightFrames(const TitlebarToolbar& toolbar) {
    // AppKit\TrafficLights.md Origin: x of the first is the leading inset, each next is x + size + spacing. Not centred: y from the
    // title bar's bottom (y-up) is 1.0 - vertical offset. Centred: in titlebarRectIncludingToolbar, (height - size) / 2, backing
    // aligned (whole points at every scale for the read heights).
    const double size = TrafficLightSizeOf(toolbar);
    double y = 0.0;
    if (ShouldCenterTrafficLights(toolbar)) {
        y = (toolbar.height - size) / 2.0;
    } else {
        const double yUp = 1.0 - MinYTitlebarButtonsOffset(toolbar);
        y = TitleBarHeightOf(toolbar) - (yUp + size);
    }
    std::array<Rect, 3> frames{};
    double x = MinXTitlebarWidgetInset(toolbar);
    for (Rect& frame : frames) {
        frame = {x, y, size, size};
        x = x + size + TrafficLightSpacingOf(toolbar);
    }
    // _shouldFlipTrafficLightsForRTL: from the right edge.
    if (toolbar.mirroredIn > 0.0)
        for (Rect& frame : frames) frame.x = toolbar.mirroredIn - frame.x - frame.width;
    return frames;
}

//@re D AppKit -[NSThemeFrame _minXTitlebarButtonsWidth]
double TitlebarButtonsWidth(const TitlebarToolbar& toolbar) {
    return 3.0 * (TrafficLightSizeOf(toolbar) + TrafficLightSpacingOf(toolbar)) + MinXTitlebarWidgetInset(toolbar);
}

//@re D DesignLibrary MacWindowControlElement.body
Rect TrafficLightBodyBitmapFrame(int index, const TitlebarToolbar& toolbar) {
    const Rect frame = TrafficLightFrames(toolbar)[static_cast<std::size_t>(index)];
    const double side = BodyBitmapSizeOf(toolbar);
    const double inset = (side - TrafficLightSizeOf(toolbar)) / 2.0;
    return {frame.x - inset, frame.y - inset, side, side};
}

//@re D AppKit -[NSAppearance _canonicalSystemCatalogColorName:]
Color WindowBackground(Appearance appearance) {
    // CoreUI\WindowFrameLayer.md: Solarium remap to controlBackgroundColor, Aqua ff ff ff ff,
    // DarkAqua 1e 1e 1e ff.
    if (appearance == Appearance::Dark) {
        constexpr float dark = 30.0f / 255.0f;
        return {dark, dark, dark, 1.0f};
    }
    return {1.0f, 1.0f, 1.0f, 1.0f};
}

//@own: shadow margin sized for the active state (O1)
Margins ShadowMargins(double scale) {
    return {std::ceil(ShadowMarginLeft * scale), std::ceil(ShadowMarginTop * scale),
            std::ceil(ShadowMarginRight * scale), std::ceil(ShadowMarginBottom * scale)};
}

//@own: minimum body size for the nine-part shadow fast path (O2)
Size MinBodySize() {
    return {MinBodyExtent, MinBodyExtent};
}

} // namespace Glassier::Window
