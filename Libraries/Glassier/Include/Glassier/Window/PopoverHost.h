#pragma once

#include <Glassier/Components/Popover.h>
#include <Glassier/Window/WindowHost.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// An NSPopover over a window: a popup of the host in the popover's shape, placed about a rectangle of the body, its glass over the
// body and the screen as they were when it came (seam MenuBackdropLive), coming and going on the window transform's springs about the
// arrow. Transient: a press outside it closes it, and so does Escape. All calls from the thread of Run.
namespace Glassier::Platform {

struct PopoverRequest {
    Rect positioning;   // what the popover points at, in body points
    Size content;
    Material::PopoverEdge preferred = Material::PopoverEdge::Top;   // the side of the popover its arrow is on
    // The content's layer brought to its state on the popover's renderer: its frame is `content` (in the popover's frame), under the
    // scheme the glass has. None draws the glass alone.
    std::function<Render::Layer*(WindowRenderer&, const Rect& content, Appearance scheme, double scale, std::string* error)> layers;
    // Pointer events inside the popover, the position in the content's points; a wheel there; a key the popover does not take itself
    // (true: taken).
    std::function<void(const PointerEvent& event)> pointer;
    std::function<void(Point position, double lines)> wheel;
    std::function<bool(Runtime::Key key, Runtime::KeyPhase phase)> key;
    // The keys go to the window's own callbacks instead, whose owner hands them to the content and closes the popover for Escape.
    bool windowKeys = false;
    // Whether the content is still moving (a scroll's momentum, a fading scroller): it is drawn again at each tick while it is.
    std::function<bool()> moving;
    // When it is not, the seconds until it changes again (a caret's blink): it is drawn again then.
    std::function<std::optional<double>()> wake;
    // The content let go of its layers (before the renderer goes), and the popover gone.
    std::function<void()> closed;
};

class PopoverHost {
public:
    explicit PopoverHost(WindowHost& host);
    ~PopoverHost();
    // `perform` runs the request's `closed`, in the caller's lock when it has one.
    bool Show(PopoverRequest request, Appearance appearance, std::function<void(const std::function<void()>&)> perform, std::string* error);
    bool Open() const { return open_; }
    // The content changed: the popover drawn again.
    void Invalidate();
    // The content is of another size: the popover placed again about the same rectangle, at once (seam PopoverResizeMotion: NSPopover's own
    // animation of a new contentSize is not read).
    void Resize(Size content);
    // What it points at has moved: placed again about it, at once.
    void Move(Rect positioning);
    // The content's rectangle in body points: none while it is closed or going.
    std::optional<Rect> Content() const;
    // Closes on its spring.
    void Close();
    // What is made on the popup's renderer, given back before it goes (HostCallbacks::layersReleased).
    void Release();

private:
    void Place();
    void PlaceAgain();
    bool Draw(std::string* error);
    void Tick();
    void End();

    WindowHost& host_;
    std::unique_ptr<Components::PopoverLayers> layers_;
    PopoverRequest request_;
    std::function<void(const std::function<void()>&)> perform_;
    Components::PopoverPlacement placement_{};
    std::vector<std::array<float, 4>> outline_;   // the popover's path in its frame, flattened
    Image body_, screen_, behind_;   // the body and the screen at `screenFrame_` as the popover came, and what of them is behind it
    Rect screenFrame_{};
    std::string key_;
    Appearance appearance_ = Appearance::Light;
    double since_ = 0.0;   // when it began to come, or to go
    bool open_ = false, going_ = false, moving_ = false, pressed_ = false, inside_ = false, woken_ = false;   // woken_: the next tick is the content's own
    std::uint64_t pictures_ = 0;
};

} // namespace Glassier::Platform
