#pragma once

#include <Glassier/Components/CanvasDotGrid.h>
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Layer.h>

#include <deque>
#include <memory>
#include <string>

namespace Glassier::Components {

// Freeform's canvas with its dot grid on the render tree: the canvas colour under the dot tile, the tile repeated as the two replicator
// layers repeat it, at a view scale of 1 and an origin that does not move.
class CanvasDotGridLayers {
public:
    explicit CanvasDotGridLayers(Render::Context& context);
    // The canvas over `bounds`; the tile is drawn again only when the scale or the appearance changes. False and *error on a failure.
    bool Update(Size bounds, double scale, bool dark, std::string* error);
    Render::Layer& Root() { return root_; }

private:
    Render::Context& context_;
    std::unique_ptr<Render::Contents> contents_;
    Render::Texture* texture_ = nullptr;
    CanvasDotTile tile_;
    double scale_ = 0.0;
    bool dark_ = false;
    Render::Layer root_, outer_;
    std::deque<Render::Layer> tiles_;
};

} // namespace Glassier::Components
