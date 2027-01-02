#pragma once

#include <Glassier/Components/HostingView.h>
#include <Glassier/Components/Presentation.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Window/WindowRenderer.h>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// What the views of a window present over it (Glassier/Components/Presentation.h), shown, given their events and ended: a popover as a popup of
// the window where the platform has popups (Glassier/Platform/PopoverHost.h) and in the window's tree elsewhere; a sheet and an alert in the
// window's tree, one at a time, the content under them without events. What a sheet's views present goes through a presenter of its own. All
// calls from the thread of the window.
namespace Glassier::App {

class ViewPresenter {
public:
    struct Frame {
        Platform::WindowRenderer& renderer;
        Size body;
        double scale = 1.0, now = 0.0;
        Components::HostingEnvironment environment;
        std::filesystem::path font, resources;
        double top = 0.0;   // the title bar's height, which a sheet does not cover
        // The sheet the views are in, which one over it dims; the whole window without one.
        std::optional<Rect> sheet = {};
    };

    ViewPresenter();
    ~ViewPresenter();
    void SetHost(Platform::WindowHost* host);
    // What asks the window for a frame, from any thread.
    void SetWake(std::function<void()> wake);
    // Lays the window's views out again when a state of theirs was written since their last layout, and says what they present now; none when
    // nothing was. A popup is drawn apart from the window's frames, and what it holds is described by those views.
    void SetDescribe(std::function<std::optional<std::vector<Components::PresentationAt>>()> describe);

    // Told after each pointer event that a popover's own window had, at its point of the body.
    void SetPopoverPointer(std::function<void(const Platform::PointerEvent&)> told);

    // After the layout of the window's views, whose presentations these are: opens, follows and ends them. False and *error when one cannot be
    // drawn.
    bool Update(const Frame& frame, const std::vector<Components::PresentationAt>& wanted, std::string* error);
    // The layers over the window's content, from the back.
    std::vector<Render::Layer*> Layers();

    // Whether the pointer, the keys and the text are what is presented's; and whether a press at a point is, rather than the title bar's.
    bool TakesPointer() const;
    // The same at a point: a search field's suggestions have the pointer over them alone.
    bool TakesPointer(Point point) const;
    // A sheet or an alert, until it has gone.
    bool Modal() const;
    bool Covers(Point point) const;
    // Whether an open sheet leaves the toolbar, down to `height`, the pointer there (Presentation::toolbar).
    bool LeavesToolbar() const;
    bool LeavesToolbar(Point point, double height) const;
    bool TakesKeys() const;
    // False for an event that is the window's: outside the suggestions, which a press there ends.
    bool Pointer(const Platform::PointerEvent& event);
    void Key(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers);
    void Text(const std::string& utf8);
    void Compose(const std::string& utf8, std::size_t caret);
    std::optional<Rect> Caret() const;
    bool Scroll(const Platform::ScrollEvent& event);
    // What there is for a finger there; none where it is what is under what is presented that has it. And two fingers, true when they are not for that.
    std::optional<Runtime::TouchTarget> Touched(Point point);
    bool Transform(const Runtime::TransformEvent& event);
    bool OverText(Point point) const;
    // The help text of the view of a sheet, an alert or a popover in the window's tree there.
    std::optional<Runtime::InputRouter::HelpAt> Help(Point point) const;
    // The view of an open sheet or alert, and where its corner is in the body.
    Components::HostingView* ModalView(Point* corner) const;
    // The view of an open popover, over the window or over its sheet, and where its corner is in the body.
    Components::HostingView* PopoverView(Point* corner) const;
    // What is presented for a screen reader, after the window's own elements, or in their place under a sheet or an alert; the spaces of its ids
    // from `space` on. Acted follows an action of one of them.
    void Accessibility(std::vector<Runtime::AccessibilityNode>& tree, std::uint64_t space);
    void Acted();
    std::optional<Runtime::ResizeCursor> Resizes(Point point) const;
    bool Moving() const;
    std::optional<double> Wake() const;
    // What was made on the renderers' contexts, given back.
    void Release();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::App
