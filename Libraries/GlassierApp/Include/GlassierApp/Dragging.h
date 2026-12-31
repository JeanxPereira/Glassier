#pragma once

#include <Glassier/Components/HostingView.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/WindowRenderer.h>
#include <Glassier/Runtime/Transfer.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

// The drags out of a window's views (Element::Draggable): the system's, to every program's windows, where the platform has them, and within the
// window elsewhere. The view goes along under the pointer. All calls from the thread of the window.
//
// Where nobody takes it, it goes back to where it was in 0.3 s and is gone in 0.25; not on Linux, nor within the window (seam DragBack).
namespace Glassier::App {

class Dragging {
public:
    // `drop` is what the window's views do with a drag over them.
    explicit Dragging(std::function<Runtime::DropOperation(Runtime::DropPhase, Point, const Runtime::Transfer&)> drop);
    ~Dragging();
    void SetHost(Platform::WindowHost* host);
    void SetWake(std::function<void()> wake);
    // After a view was told of the pointer: the drag it began, if one did. `offset` is where the view's body is in the window's.
    bool Take(Components::HostingView& view, Point offset = {});
    // A drag within the window takes the pointer, and Escape gives it up.
    bool Holds() const;
    void Pointer(const Platform::PointerEvent& event);
    void Cancel();
    // The image in the window's tree, over everything; none when it has a window of its own.
    std::vector<Render::Layer*> Layers(Platform::WindowRenderer& renderer, Size body, double scale);
    // What was made on the renderers' contexts, given back.
    void Release();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::App
