#pragma once

#include <Glassier/Types.h>
#include <Glassier/Window/Metrics.h>

// The title bar's material of the template window (Solarium, style mask 0x800F, no toolbar): one NSVisualEffectView section of
// material 3, within-window blending, state following the window, drawing CoreUI's "Mica: Titlebar" layer tree (element 134).
// Active: a backdrop of what lies behind the bar within the window, blurred, then a grey fill at opacity 0.8. Inactive: the fill
// alone at opacity 1. Notes: AppKit\TitleBarMaterial.md.
//
// Not drawn: the tree's chameleon layer (opacity 0.05, 0.10 for dark inactive), whose colour the window server supplies (the desktop
// tint) and is not read. Content under the bar is not blurred into it: nothing of the window is drawn under the bar, and the blur of
// the plain window colour is that colour.
namespace Glassier::Window {

// The fill of each rendition, a grey level of 255.
//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
inline constexpr float TitleBarFillLightActive = 253.0f / 255.0f;   // Aqua.car rendition 6460
//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
inline constexpr float TitleBarFillLightInactive = 240.0f / 255.0f; // Aqua.car rendition 6461
//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
inline constexpr float TitleBarFillDarkActive = 60.0f / 255.0f;     // DarkAqua.car rendition 6430
//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
inline constexpr float TitleBarFillDarkInactive = 40.0f / 255.0f;   // DarkAqua.car rendition 6431

// The fill's opacity over the backdrop when active (6460, 6430); the inactive fill has the default opacity 1.
//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
inline constexpr float TitleBarFillOpacityActive = 0.8f;

// The fill layer of the bar's material (rendition 6460, 6461, 6430, 6431), opaque grey; its layer opacity is TitleBarFillOpacity. Under it is
// the window colour (R8: the backdrop beneath it is the identity there).
Color TitleBarFillColor(Appearance appearance, ActiveState state);

// The fill layer's opacity: 0.8 active, the default 1 inactive.
float TitleBarFillOpacity(ActiveState state);

// How many rows of a body at `scale` the bar covers.
int TitleBarPixels(double scale, const TitlebarToolbar& toolbar = {});

// The title separator, the one line the title bar's decoration view draws (CoreUI part 182, CUIWindowSeparatorBarLayer): the
// bar's bottom point, over the material, the same active and inactive. Aqua: gray with plusDarker; DarkAqua: black, normal
// blending. Each a 1x image of one row and a 2x image of two, image row 0 the upper device row. Notes: CoreUI\WindowFrameLayer.md.
//@re D CoreUI UpdateTitlebarSeparatorLayer
inline constexpr float TitleSeparatorGrayLight1x = 217.0f / 255.0f;
//@re D CoreUI UpdateTitlebarSeparatorLayer
inline constexpr float TitleSeparatorGrayLight2x[2] = {217.0f / 255.0f, 242.0f / 255.0f};
//@re D CoreUI UpdateTitlebarSeparatorLayer
inline constexpr float TitleSeparatorAlphaDark1x = 1.0f;
//@re D CoreUI UpdateTitlebarSeparatorLayer
inline constexpr float TitleSeparatorAlphaDark2x[2] = {1.0f, 64.0f / 255.0f};

// The separator's facet image, premultiplied, one row of 16 pixels at scale 1 and two rows of 24 above it (the 2x image is used above
// 1x), and its slices as the unit rectangle contentsCenter takes: the three slices of the image's width, 4 / 8 / 4 and 8 / 8 / 8 pixels,
// spanning its whole height. Aqua's gray is opaque (plusDarker over the layer beneath); DarkAqua's is black at the rows' alpha.
struct TitleSeparatorImage {
    Image image;
    Rect center;
};
TitleSeparatorImage MakeTitleSeparatorImage(double scale, Appearance appearance);

} // namespace Glassier::Window
