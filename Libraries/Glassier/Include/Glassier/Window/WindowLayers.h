#pragma once

#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>
#include <Glassier/Window/Title.h>
#include <Glassier/Window/TrafficLights.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// The frame of the template window as layers of the render tree (Glassier-Evidence Docs/Plans/2026-12-12-glassier-render-stage4-window.md,
// Task 7; Notes CoreUI\WindowFrameLayer.md "Layers of the template window", AppKit\TitleBarMaterial.md R8). Bottom to top, in the root's
// space: the root's background colour (the window's colour), the title bar (the material's fill at its opacity, and under it the title
// separator, a 3-slice contents layer with the facet's compositing filter), the three traffic lights, the title line, and the layer the
// window's content goes under. The window's own corner is not a layer's: the hand-off applies it (plan decision 5).
//
// The layers are in points and their contents images in device pixels; the window renderer's device scale is the backing scale factor
// (R15, Notes/AppKit/LocallyRenderedLayerSurface26B131.md).
//
// Seams, by name:
//   The title bar's backdrop  R8 reads the section's backdrop (SDRNormalize, a Gaussian of 30 points at capture scale 0.125) as the
//                   identity over the flat window colour, and capture_backdrop at a scale other than 1 is unread (Render/Backdrop.cpp), so
//                   the backdrop draws nothing: the window colour beneath the fill stands for it. Over anything but the flat colour it throws
//                   (WindowLayerState::titleBarBacksContent).
namespace Glassier::Window {

//@own: what the layers of the window are made from; the appearance, the state and the scale, the traffic lights and the title
struct WindowLayerState {
    Size sizePt {};
    double scale = 1.0;
    bool active = true, dark = false;
    // Full screen: no corner, no shadow and no title bar in the window; the companion bar is over it only when shown, its material
    // without the separator and without lights or title (AppKit\FullScreen.md).
    bool fullScreen = false, titleBarShown = false;
    std::string title;
    TitleRenderer* titleRenderer = nullptr;   // null, or an empty title: no title layer
    // Null: no traffic lights. With no `lights` the bodies alone (the plain window); with it the whole static drawing.
    const TrafficLightAssets* lightAssets = nullptr;
    std::optional<std::pair<TrafficLightWindowState, std::array<TrafficLightVisual, 3>>> lights;
    TitlebarToolbar toolbar;   // where the lights sit (Metrics.h)
    // The title bar's backdrop sees something other than the flat window colour: unread (R8, Open).
    bool titleBarBacksContent = false;
    // NSWindowStyleMaskFullSizeContentView with a transparent title bar: the content is the whole body and lies under the lights and the
    // title; the bar draws neither its material nor its separator.
    bool fullSizeContent = false;
};

// One window's layers, created on first Update and changed afterwards only where the state differs. All calls from one thread.
class WindowLayers {
public:
    explicit WindowLayers(Render::Context& context);
    ~WindowLayers();
    WindowLayers(const WindowLayers&) = delete;
    WindowLayers& operator=(const WindowLayers&) = delete;

    // The layers of `state` committed to `context`, whose root they become.
    void Update(Render::LayerContext& context, const WindowLayerState& state);
    // How much of the traffic lights and the title is there, 0 to 1; all of them until it is told.
    void SetReveal(double amount);
    Render::Layer& Root();
    // The layer the components and the glass go under: the window's whole body, over the title bar and the lights (under the lights with
    // fullSizeContent).
    Render::Layer& Content();
    // How many contents textures were uploaded since the start (tests: a frame that changes nothing uploads none).
    int UploadCount() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Window
