#include <Glassier/Window/TitleBarMaterial.h>

#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <cmath>

namespace Glassier::Window {

//@re D AppKit -[NSVisualEffectViewCoreUIImpl makeMaterialLayerWithParameters:appearance:]
Color TitleBarFillColor(Appearance appearance, ActiveState state) {
    const bool dark = appearance == Appearance::Dark;
    const float fill = state == ActiveState::Inactive ? (dark ? TitleBarFillDarkInactive : TitleBarFillLightInactive)
                                                      : (dark ? TitleBarFillDarkActive : TitleBarFillLightActive);
    return {fill, fill, fill, 1.0f};
}

//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
float TitleBarFillOpacity(ActiveState state) { return state == ActiveState::Active ? TitleBarFillOpacityActive : 1.0f; }

//@own: the bar's rows in device pixels, the title bar height rounded to the pixel so the bar and the body below meet on a row boundary
int TitleBarPixels(double scale, const TitlebarToolbar& toolbar) {
    return static_cast<int>(std::lround(TitleBarHeightOf(toolbar) * scale));
}

//@re D CoreUI -[CUIThemeFacet updateLayer:effects:]
TitleSeparatorImage MakeTitleSeparatorImage(double scale, Appearance appearance) {
    //@own: Windows' fractional scales have no CoreUI key scale; the 2x image where the line takes two device rows, so none is an average
    const bool twoX = std::lround(scale) > 1;
    const bool dark = appearance == Appearance::Dark;
    TitleSeparatorImage made;
    made.image = Image::Make(twoX ? 24 : 16, twoX ? 2 : 1);
    for (int row = 0; row < made.image.height; ++row) {
        // Aqua: opaque gray; DarkAqua: black at the row's alpha (premultiplied, so the colour is 0).
        const float gray = twoX ? TitleSeparatorGrayLight2x[row] : TitleSeparatorGrayLight1x;
        const float alpha = dark ? (twoX ? TitleSeparatorAlphaDark2x[row] : TitleSeparatorAlphaDark1x) : 1.0f;
        for (int x = 0; x < made.image.width; ++x) {
            float* p = made.image.Pixel(x, row);
            p[0] = p[1] = p[2] = dark ? 0.0f : gray;
            p[3] = alpha;
        }
    }
    // Slices w 4, 8, 4 of 16 and 8, 8, 8 of 24, the whole height.
    made.center = twoX ? Rect{8.0 / 24.0, 0.0, 8.0 / 24.0, 1.0} : Rect{4.0 / 16.0, 0.0, 8.0 / 16.0, 1.0};
    return made;
}

} // namespace Glassier::Window
