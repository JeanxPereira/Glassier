#pragma once

// A window's renderer: its Render::Context (on the compositor's GpuDevice), its layer tree's context, its Renderer and the
// destination, one persistent BGRA8 surface the window keeps from frame to frame (port map P10, U11, U12; Glassier-Evidence
// Docs/Plans/2026-12-12-glassier-render-stage4-window.md decisions 2 to 5 and 14). A frame commits the tree, builds the update
// at the host's time, takes the destination's pending damage from the Swap, draws inside it and answers the bounds of the damage
// to hand to the compositor; HandOff converts a rectangle of the destination to the linear premultiplied half floats every piece
// holds, the window's corner applied, into a tile the compositor copies into its piece. All calls from one thread.

#include <Glassier/Render/Context.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Render/Region.h>
#include <Glassier/Render/Types.h>
#include <Glassier/Types.h>
#include <Glassier/Window/FrameKit.h>

#include <memory>
#include <span>
#include <string>

namespace Glassier::Platform {

// The graphics device and a surface of it, whose headers name Vulkan's types: Render/GpuDevice.h and Render/GpuSurface.h.
class GpuDevice;
class GpuSurface;

class WindowRenderer {
public:
    // The tile every HandOff fits (the compositor's two half-float tiles).
    static constexpr int kTileWidth = 2048, kTileHeight = 512;

    // Null and *error when a call fails.
    static std::unique_ptr<WindowRenderer> Create(std::shared_ptr<GpuDevice> gpu, std::string* error);
    ~WindowRenderer();
    WindowRenderer(const WindowRenderer&) = delete;
    WindowRenderer& operator=(const WindowRenderer&) = delete;

    Render::Context& Context();
    // The device the context draws on: for a program that makes a GpuSurface of its own (a film's pictures, written by the decoder).
    const std::shared_ptr<GpuDevice>& Gpu() const;
    Render::LayerContext& Layers();
    // The destination, null before the first Resize.
    Render::Surface* Destination() const;
    const Render::Statistics& Stats() const;

    // A new destination of this size: a new buffer, so the whole of it is damage at the next Draw (RU: a new drawable unites the
    // infinite shape). The pixels of the old one are not kept.
    bool Resize(int widthPx, int heightPx, std::string* error);
    // The window's backing scale factor (R15: a locally rendered window's surface passes CAViewUpdate2 the flags 0xE00, with 0x800, and
    // the backing scale, so view_draw calls Renderer::set_device_scale with it). The layers are in points; the update's rectangle and
    // damage too; the destination stays `size * scale` pixels and the update's rectangle is its size over the scale rounded up. A new
    // scale damages the whole window.
    void SetDeviceScale(double scale);
    double DeviceScale() const;
    // The window's corner (decision 5): `mask` the corner mask image (Material::CornerMaskImage: coverage in channel 3), `capPx` its
    // inset, (side - 1) / 2; null for none (full screen). Applied by HandOff to the destination's corner squares.
    void SetCorner(const Image* mask, int capPx);
    // The window's inner rim for a state (`state` 0 inactive, 1 active): `coverage` Material::CornerBorderImage at the corner's scale
    // (channel 3), drawn over the window by HandOff in white or black at `alpha` (the Shadow layer's borderColor and borderWidth,
    // SkyLight\WindowShadowRendering.md); null for none. A coverage of another side than the corner's is not drawn.
    void SetBorder(int state, const Image* coverage, double alpha, bool white);
    // The state whose rim HandOff draws (HandOffShadowed draws its own state's).
    void SetActiveState(int state);

    // The window is seen through from then on: `under`, a texture of the destination's size the caller keeps, is what lies under it, and
    // `changed` where that is another than at the last frame, in pixels. The glass bends it; nothing else of the frame draws it, and the
    // hand-off gives the compositor the window alone, translucent where it is, for one that blends in linear light
    // (`linear`) or in the encoded values. Null: the window has nothing under it.
    void SetUnder(Render::Texture* under, std::span<const Render::Bounds> changed, bool linear);

    struct Drawn {
        Render::Bounds presented;   // the bounds of the frame's own damage: what the compositor is handed
        Render::Region parts;       // that damage itself, for a compositor that takes it in parts
        double nextTime = 0.0;      // Update::NextTime: the earliest time a throttled backdrop wants a frame; infinity when none
        bool drew = false;          // a frame was begun (the damage was not empty)
    };
    // A frame at the host's time: the tree committed, the update built (SetTime), the swap's pending damage united in, the layers
    // drawn inside it and submitted. An unchanged commit begins no frame. False or an exception (a path not read, named): nothing was
    // drawn, and the next frame draws the whole window.
    bool Draw(double timeSeconds, Drawn* drawn, std::string* error);
    // The next frame draws the whole window: what the last one changed never reached the compositor.
    void Invalidate();

    // The rectangle (at most kTileWidth x kTileHeight, inside the destination) converted into `tile` at (0, 0), by one frame with
    // the tile as its present surface: the destination's texels copied out, DestinationHalves, the half texels copied into the tile.
    bool HandOff(const Render::Bounds& rect, GpuSurface& tile, std::string* error);
    // A shadow layer for HandOffShadowed, one for each of the window's states (`state` 0 inactive, 1 active): its pieces, and how far it
    // reaches beyond the window on each side, in pixels.
    struct ShadowMargins {
        int left = 0, top = 0, right = 0, bottom = 0;
    };
    bool SetShadow(int state, const Window::NinePatch& patch, const ShadowMargins& margins, std::string* error);
    // HandOff's conversion of the window over the state's shadow, as one image: `rect` is in the shadow layer (the destination's size and the
    // margins). False when no shadow was set or the layer is smaller than the shadow's corners together.
    bool HandOffShadowed(int state, const Render::Bounds& rect, GpuSurface& tile, std::string* error);
    // The same into a surface of the screen's bytes (GpuSurface::Kind::Screen, WindowTexels): `rect` of the window (`state` -1) or of the
    // state's shadow layer, written at (x, y) of `window`. For a compositor that blends premultiplied sRGB bytes.
    bool HandOffAt(int state, const Render::Bounds& rect, GpuSurface& window, int x, int y, std::string* error);
    // The destination as RGBA floats, waited for (dumps and tests).
    bool ReadBack(Image& out, std::string* error);

private:
    WindowRenderer();
    bool PrepareMask(std::string* error);
    bool ConvertOver(const Render::Bounds& rect, GpuSurface& tile, std::string* error);
    bool Convert(const Render::Bounds& rect, GpuSurface& tile, int toX, int toY, int shadowState, std::string* error);
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
