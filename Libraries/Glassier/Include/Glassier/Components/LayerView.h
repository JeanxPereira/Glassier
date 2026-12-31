#pragma once

// A view whose picture is layers of its owner's own (SwiftUI's NSViewRepresentable, for what nothing else in the kit draws): a kernel's image, a film,
// a scene. What a program draws of paths, texts and pictures is a Canvas (Canvas.h). It is no part of UI.h, as it brings the layers with it.
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <optional>
#include <typeindex>
#include <utility>

namespace Glassier::Components {

inline constexpr const char* LayerViewKind = "LayerView";

// What the layers are made up to date for.
struct LayerFrame {
    Render::Context& context;
    Render::LayerContext& layers;
    const std::shared_ptr<ControlFonts>& fonts;
    Point origin;                 // where the view is in its window's body, in points
    Size size;                    // the view's, in points; its root has it, from (0, 0)
    double scale = 1.0;           // pixels to a point
    std::optional<double> time;   // the host's, in seconds; none for a picture at rest
    double now = 0.0;             // the same, or the last one there was
    Appearance appearance = Appearance::Light;
};

// What an update answers: true while the picture moves, and the window is then drawn again on the next frame; or the host's time to draw it again at.
struct NextFrame {
    NextFrame(bool moves) : moving(moves) {}
    static NextFrame At(double time) {
        NextFrame next(false);
        next.at = time;
        return next;
    }
    bool moving = false;
    std::optional<double> at;
};

struct LayerViewOptions {
    std::function<Size(const Runtime::ProposedSize&)> sizing = {};   // none: as large as it is proposed, 10 where nothing is
    std::shared_ptr<Runtime::InputHandler> input = {};               // what takes the pointer and the keys
};

// The same without the type of what holds the layers.
struct LayerViewDrawing {
    std::type_index type;
    std::function<std::shared_ptr<void>(Render::Context&)> make;
    std::function<Render::Layer&(void*)> root;
    std::function<NextFrame(void*, const LayerFrame&)> update;
};
Runtime::Element LayerViewOf(LayerViewDrawing drawing, LayerViewOptions options = {});

// `make` gives the L that holds the layers, once for a view's life in a window (and once more for its picture under a drag), and `L::Root()` is the layer
// they are under. `update` is called each time the window is drawn, and says when it wants to be again. The layers are cut, faded and turned with the view, and let go of before the device is.
template <class L>
Runtime::Element LayerView(std::function<std::unique_ptr<L>(Render::Context&)> make, std::function<NextFrame(L&, const LayerFrame&)> update, LayerViewOptions options = {}) {
    return LayerViewOf({typeid(L), [make = std::move(make)](Render::Context& context) -> std::shared_ptr<void> { return std::shared_ptr<L>(make(context)); },
                        [](void* held) -> Render::Layer& { return static_cast<L*>(held)->Root(); },
                        [update = std::move(update)](void* held, const LayerFrame& frame) { return update(*static_cast<L*>(held), frame); }},
                       std::move(options));
}

} // namespace Glassier::Components
