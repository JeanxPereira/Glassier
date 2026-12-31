#pragma once
// The title bar's wide button in the form of AppKit's screen-sharing control (DesignLibrary's WindowControlVariant.screenSharing,
// role host): the 66 x 20 element (sub_195E3C438, control size regular), the Sharing body bitmap centred on it (74 x 28 pt, the
// disc filling the frame), a glyph in white at 0.7 composited plusLighter (sub_195E3C790), always shown, and the press capsule of
// white 64/255 in colorDodge, on at once while held and fading out (sub_195E3B728, the traffic lights' spring). No flex: the
// window-control flex is off for the sharing and recording variants. Notes: DesignLibrary\WindowControl.md.
//
// Glassier's own: the button carries a program's settings (a gear), and stands after the zoom button at the traffic lights'
// spacing, centred on their row; no client of the variant is in the corpus to read a place from.
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Runtime/Spring.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Metrics.h>

#include <string>

namespace Glassier::Window {

inline constexpr double SharingButtonWidth = 66.0;
inline constexpr double SharingButtonHeight = 20.0;
// The body bitmap in points (148 x 56 px at 2x): the 66 x 20 disc and 4 pt about it.
inline constexpr double SharingBodyWidth = 74.0;
inline constexpr double SharingBodyHeight = 28.0;

// The element's frame in body points.
Rect SharingButtonFrame(const TitlebarToolbar& toolbar = {});
// The body bitmap's rect in body points, centred on the frame.
Rect SharingBodyFrame(const TitlebarToolbar& toolbar = {});
// Whether a point in body points is on the button: its content shape, a capsule over the frame.
bool SharingButtonHit(Point point, const TitlebarToolbar& toolbar = {});

// The Sharing body of the appearance at a scale (1x or 2x bitmaps, resampled between).
bool LoadSharingBody(const std::wstring& appleDir, Appearance appearance, double scale, Image* out, std::string* error);

// The button drawn into an image the size of the body bitmap at `scale`: the body, the glyph (premultiplied coverage, its alpha
// the mask) centred on the frame in white at 0.7 plusLighter, and the press capsule at `pressOpacity`.
Image PaintSharingButton(const Image& body, const Image& glyph, float pressOpacity, double scale);

// The button's press and click, as a traffic light's: a left press on it holds it, it shows pressed while the pointer is inside,
// and the release fires when the last move left the pointer inside.
class SharingButtonController {
public:
    SharingButtonController();
    // The title bar's toolbar the traffic lights, and so the button, are placed by.
    void SetToolbar(const TitlebarToolbar& toolbar) { toolbar_ = toolbar; }
    const TitlebarToolbar& Toolbar() const { return toolbar_; }
    // True when the event fired the button's action.
    bool OnPointer(const Platform::PointerEvent& event);
    void Advance(double seconds);
    bool Pressed() const { return held_ && inside_; }
    // Whether the last event went to the button (a press that held it, or the release that ends it).
    bool Consumed() const { return consumed_; }
    float PressOpacity() const;
    bool NeedsFrame() const;

private:
    bool held_ = false, inside_ = false, consumed_ = false;
    TitlebarToolbar toolbar_;
    Runtime::Spring press_;
};

} // namespace Glassier::Window
