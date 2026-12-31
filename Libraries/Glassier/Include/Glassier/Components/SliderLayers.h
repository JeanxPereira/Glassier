#pragma once

// A SliderScene as layers (SliderScene.h has the scene and its seams): the track and the fill as background colours, the knob at rest
// white over its two layer shadows (Render/Shadow.h, shadowRadius the Gaussian's sigma, as SliderShadowRadius takes it), the pressed
// knob's glass in its motion's pose.
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/SliderKnobMotion.h>
#include <Glassier/Components/SliderScene.h>

#include <memory>
#include <vector>

namespace Glassier::Components {

class SliderLayers {
public:
    // The scene's layers under Root(), which takes `size` (points) of its parent; `scale` the backing scale.
    void Update(Render::LayerContext& context, const SliderScene& scene, Size size, double scale, std::optional<double> mirror = std::nullopt);
    Render::Layer& Root() { return layers_.Root(); }
    // Whether a knob's motion still moves.
    bool NeedsFrame() const;

private:
    ControlLayers layers_;
    std::vector<SliderKnobMotion> motions_;   // by slider index
    bool valueMoving_ = false;
};

} // namespace Glassier::Components
