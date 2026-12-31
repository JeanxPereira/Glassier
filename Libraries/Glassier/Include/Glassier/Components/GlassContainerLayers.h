#pragma once

// A glass container's frame as layers (GlassContainerPlan.h has the plan, its readings and its seams): each step's glass in the plan's
// order, a materializing element's at its progress, and that element's content over it with its Appearance: the opacity as the layer's,
// the scale as its transform about its centre, the blur as a gaussianBlur filter (none at radius 0).
#include <Glassier/Components/GlassContainerPlan.h>
#include <Glassier/Components/LayerParts.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Components {

class GlassContainerLayers {
public:
    explicit GlassContainerLayers(Render::Context& context) : context_(context) {}
    // The container's top-left at `origin` in Root(), which takes `size` (points) of its parent. `content` gives an element's views
    // while it materializes, as PaintGlassContainer takes them; `contentKey` changes when their pixels do.
    void Update(Render::LayerContext& context, const GlassContainer::ContainerFrame& frame, Point origin, double scale,
                std::optional<double> spacing, const GlassContainerContent& content, const std::string& contentKey, Size size);
    Render::Layer& Root() { return root_; }

private:
    Render::Context& context_;
    Render::Layer root_;
    std::vector<std::unique_ptr<GlassGroupLayer>> glass_;
    std::vector<std::unique_ptr<ContentsLayer>> contents_;
};

// An Appearance's effect on a contents layer, each field set only where it differs. The scale is about `from` the layer's middle.
void SetContentEffect(Render::Layer& layer, const GlassContentEffect& effect, Point shift = {});

} // namespace Glassier::Components
