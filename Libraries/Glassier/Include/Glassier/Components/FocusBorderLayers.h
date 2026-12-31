#pragma once

// The rim of what has the focus on Apple TV as layers (FocusBorderRecipe.h): an app's icon and a poster take it over their picture. It has
// no backdrop, so it is not a GlassLayers: under Root, back to front, the inner glow in a group of its own, the key and the fill highlights
// and the contrast edge, each an SDF layer over the one shape. Frames are points.
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <memory>

namespace Glassier::Components {

class FocusBorderLayers {
public:
    FocusBorderLayers();
    ~FocusBorderLayers();
    FocusBorderLayers(const FocusBorderLayers&) = delete;
    FocusBorderLayers& operator=(const FocusBorderLayers&) = delete;

    // The rim of a shape at `frame` in its parent: its corner radius and curve, the scheme, and where the finger leans it, -1 to 1 on each
    // axis (0 at rest). Only what differs is set; a new lean alone turns the two highlights.
    void Show(const Rect& frame, double cornerRadius, bool continuous, bool dark, double focusX = 0.0, double focusY = 0.0);
    // The layer that holds the rim, for the caller to put over its picture.
    Render::Layer& Root();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Components
