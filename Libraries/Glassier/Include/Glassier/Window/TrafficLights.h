#pragma once

#include <Glassier/Types.h>
#include <Glassier/Window/Metrics.h>

#include <array>
#include <cstddef>
#include <string>

// The three traffic lights of the template window as a pure function of state: the body bitmap, the
// glyph, the press capsule, bottom to top, each centered on the 14 x 14 button frame. Notes:
// DesignLibrary\WindowControl.md (Layers, State tuple, Glyph images, Glyph foreground style, Layers
// of a regular Close button), Assets\WindowAssets.md, AppKit\TrafficLights.md, and
// DesignLibrary\WindowControlOpen26B131.md (the capsule, Show Borders' stroke, increased contrast, graphite). Not drawn: the recording
// button, the legacy element, the keyboard's focus ring. Open: the GPU path and colour space of the blends (TrafficLights.cpp).
namespace Glassier::Window {

// Index of each glyph image in TrafficLightAssets::glyphs; the names are the catalog's
// WindowControls/<name> (regular-size set).
enum class Glyph { Close, CloseUnsaved, Minimize, Zoom, FullScreenEnter, FullScreenExit };
inline constexpr std::size_t GlyphCount = 6;

// The settings of the system the buttons are drawn for.
struct TrafficLightStyle {
    bool increasedContrast = false;   // Increase contrast: bodies of its own, white glyphs
    bool graphite = false;            // the Graphite accent: the three buttons grey
    bool borders = false;             // Show borders: a stroke on each button's outline
    bool operator==(const TrafficLightStyle&) const = default;
};

struct TrafficLightAssets {
    TrafficLightStyle style;     // what the bodies were loaded for, and the rest is drawn by
    std::array<Image, 3> active; // Close, Minimize, Expand
    Image inactive;              // Inactive, used for all three
    // 14 x 14 points each, indexed by Glyph. Gray + alpha in the catalog; premultiplied here.
    std::array<Image, GlyphCount> glyphs;
};

// What the third button shows: Zoom, FullScreenEnter or FullScreenExit (AppKit's widget type 2, 4, 5).
enum class ZoomVariant { Expand, FullScreenEnter, FullScreenExit };

// The flex matrix of one button (Notes\SwiftUICore\FlexInteraction.md, "Geometry of the output"): a point p of the
// 14 x 14 frame maps to (p - a) * (scaleX, scaleY) + a + (translateX, translateY), a the frame's centre.
// Points; the identity by default.
struct TrafficLightTransform {
    double scaleX = 1.0;
    double scaleY = 1.0;
    double translateX = 0.0;
    double translateY = 0.0;
    bool operator==(const TrafficLightTransform&) const = default;
    bool IsIdentity() const { return *this == TrafficLightTransform{}; }
};

// One button. interactionState is InteractionState's raw value: 0 idle, 1 disabled, 2 group hover,
// 3 pressed. glyphOpacity is the glyph layer's opacity as animated by the caller (its target is 0 when
// TrafficLightGlyphHidden, else titlebarRevealAmount); the painter draws the glyph at this opacity alone; pressOpacity is the press capsule's opacity, 0 to 1.
struct TrafficLightVisual {
    int interactionState = 0;
    double glyphOpacity = 0.0;
    double pressOpacity = 0.0;
    TrafficLightTransform transform; // the flex matrix, applied to body, glyph and press capsule together
    bool operator==(const TrafficLightVisual&) const = default;
};

// What the window decides for all three buttons.
struct TrafficLightWindowState {
    ActiveState active = ActiveState::Active;
    Appearance appearance = Appearance::Light;
    bool edited = false; // the close button is close(true): the CloseUnsaved glyph
    ZoomVariant zoom = ZoomVariant::Expand;
    TitlebarToolbar toolbar;   // where the buttons sit (Metrics.h)
};

// Loads the four bodies and the six glyphs of (appearance, scale) from
// <appleDir>\DesignLibrary\WindowControlBodies\<Name>-<appearance 0|1>-<scale 1|2>.png and
// <appleDir>\DesignLibrary\WindowControls\<Name>-<scale 1|2>.png (the glyphs have one appearance),
// where appleDir is the Resources\Apple directory. Scale 1 loads the 1x files, scale 2 the 2x ones,
// any other scale the 2x files resampled by scale / 2. False and *error (the file or the reason) on
// failure. `small`: a utility window's, the <Name>Small bodies and the glyphs at 10 points.
bool LoadTrafficLightAssets(const std::wstring& appleDir, Appearance appearance, double scale,
                            TrafficLightAssets* out, std::string* error, bool small = false, const TrafficLightStyle& style = {});

// The three 22 x 22 point body rectangles in device pixels (body points times scale).
std::array<Rect, 3> TrafficLightBitmapRectsPx(double scale, const TitlebarToolbar& toolbar = {});

// The state tuple's `inactive` for an ordinary button: disabled, or idle in a window that is not
// active. It selects the Inactive body and the inactive glyph style.
bool TrafficLightInactive(int interactionState, ActiveState active);

// Whether the glyph layer is hidden, which sets the opacity's target to 0: an ordinary button below interaction state 2, never for the
// edited close button. `index` is 0 close, 1 minimize, 2 zoom.
bool TrafficLightGlyphHidden(int index, bool edited, int interactionState);

// One button as an image of its body bitmap's own size, transparent where nothing is drawn: the body (Inactive by TrafficLightInactive),
// the glyph at its opacity and the press capsule at its opacity, bottom to top: the contents of the button's layer, whose
// transform the flex matrix is.
Image PaintTrafficLightButton(const TrafficLightAssets& assets, const TrafficLightWindowState& window, const TrafficLightVisual& button,
                              int index, double scale);

} // namespace Glassier::Window
