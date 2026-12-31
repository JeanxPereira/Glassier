#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <Glassier/Window/Presenter.h>
#include <Glassier/Types.h>

namespace Glassier::Platform {

// The graphics device and a surface of it, whose headers name Vulkan's types: Render/GpuDevice.h and Render/GpuSurface.h.
class GpuDevice;
class GpuSurface;

// The whole-window effect of a target: its pieces scaled about (pivotX, pivotY), faded together and blurred together by a
// Gaussian of `blurDeviation` (standard deviation, device pixels; 0 is no blur) whose edges fade to transparent.
struct RootEffect {
    double pivotX = 0.0, pivotY = 0.0;
    double scaleX = 1.0, scaleY = 1.0;
    double opacity = 1.0;
    double blurDeviation = 0.0;
};

// Where a retained piece is shown in a window: the piece's pixels stretched with nearest-pixel sampling to (width, height), at
// (x, y) of the window's client area, in device pixels. A piece is shown whole.
struct PlacedPiece {
    int piece;
    int x, y, width, height;
    // The piece's own opacity, and linear sampling instead of nearest-pixel for a piece scaled smoothly (a snapshot in motion).
    double opacity = 1.0;
    bool smooth = false;
    // Above 0, the piece is clipped to its placed rectangle with circular corners of this radius, in device pixels on the screen
    // (a layer's cornerRadii with masksToBounds), whatever the stretch.
    double cornerRadius = 0.0;
    // Above 0 in width and height: the placed rectangle in fractional device pixels, used in place of x, y, width and height (a
    // layer in motion is not held to whole pixels: rounded, a slow end of a move steps a whole pixel at a time, some refreshes
    // changing nothing).
    double exactX = 0.0, exactY = 0.0, exactWidth = 0.0, exactHeight = 0.0;
    bool operator==(const PlacedPiece&) const = default;
};

// Windows' compositor shows a window as a tree of visuals whose content is kept between frames. A window shown through this class
// holds pieces (small images that change rarely) and says where each goes; a frame that changes only sizes and places moves and
// scales visuals and does not draw a pixel. Every window of one Compositor is on one DirectComposition device, so one Commit changes
// all of them together. All calls from the thread that created it.
class Compositor {
public:
    static std::unique_ptr<Compositor> Create(std::string* error);
    // On a GPU device's D3D11 device, so its pieces can also be GpuSurfaces Vulkan renders.
    static std::unique_ptr<Compositor> Create(const std::shared_ptr<GpuDevice>& gpu, std::string* error);
    ~Compositor();

    // Where the standard white of the windows' monitor is, in scRGB (MonitorColor::white): the pixels given from then on, as images or in tiles,
    // are brought to it. The pieces keep the ones they have.
    void SetWhite(double white);

    // A window the compositor shows content in. Returns -1 and sets *error on failure.
    int AddTarget(NativeWindow hwnd, std::string* error);
    // A piece with `image`'s pixels (premultiplied, sRGB encoded as the painters make it). Returns -1 and sets *error on failure.
    int AddPiece(const Image& image, std::string* error);
    // Replaces a piece's pixels; a piece of another size than before is re-created.
    bool UpdatePiece(int piece, const Image& image, std::string* error);
    // The rectangle (0, 0, width, height) of a GpuSurface's last Render copied into the piece at (toX, toY), inside an update of that
    // rectangle alone: the piece keeps its other pixels (a damaged rectangle handed off from a window's destination).
    bool UpdatePieceRegion(int piece, GpuSurface& from, int width, int height, int toX, int toY, std::string* error);
    // A piece of a size with no pixels yet, and an existing one made so when its size changes (its pixels are then to be given whole).
    int AddPiece(int width, int height, std::string* error);
    bool SizePiece(int piece, int width, int height, std::string* error);
    // The rectangle of a piece given in tiles of at most `tile`'s size, inside one update of the whole rectangle (the first update of a piece
    // must be the whole of it): `fill` renders each part, in the piece's pixels, at the tile's (0, 0).
    bool UpdatePieceTiled(int piece, int x, int y, int width, int height, GpuSurface& tile,
                          const std::function<bool(int x, int y, int width, int height)>& fill, std::string* error);
    // A piece with the pixels of a GpuSurface's last Render, and the same for an existing piece. The compositor must have been
    // created on the surface's GPU device; the copy waits on the GPU for the Render, never on the CPU.
    int AddPiece(GpuSurface& surface, std::string* error);
    bool UpdatePiece(int piece, GpuSurface& surface, std::string* error);
    // The pieces a target shows, replacing the earlier ones; takes effect at the next Commit. A piece later in the list is shown over
    // the earlier ones where they overlap.
    bool Place(int target, const std::vector<PlacedPiece>& pieces, std::string* error);
    // What a window shows as a whole, applied to its root visual and so to every piece in it: a scale about a pivot (client
    // coordinates, device pixels) and an opacity. Takes effect at the next Commit; pieces are not touched. The identity (scale 1,
    // opacity 1) is the default.
    bool SetRootEffect(int target, const RootEffect& effect, std::string* error);
    // The effect last set on a target, for a verification run.
    RootEffect RootEffectOf(int target) const;
    // Hands everything changed since the last Commit to the compositor, and waits until it has taken it up unless `wait` is false
    // (a caller paced by WaitForClock). With nothing changed it does neither: the desktop is not composed again for it.
    bool Commit(std::string* error, bool wait = true);
    // Whether anything was changed since the last Commit.
    bool Changed() const;
    // Waits until the compositor has taken up every Commit made so far (the wait of Commit with `wait` true, made later: the caller
    // works in between).
    bool WaitForCommits(std::string* error);
    // Waits for the compositor's next frame to begin. A window geometry change and a Commit made together right after it are taken
    // up by the same frame; made apart, a frame can show the window's new geometry with its old content.
    void WaitForClock();

private:
    Compositor();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
