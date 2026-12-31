#pragma once

// The glow of an interactive glass as layers (Glow.h has the readings; FlexGlow26B131.md): GlowContainer's two CALayers under a layer that
// clips to the glass's shape. FlexInteraction.BigGlow is white over the whole view at the big glow's opacity; FlexInteraction.LittleGlow a
// circle of the glow's diameter about its position, scaled about its centre, drawing only its shadow (white, offset 0, radius half the
// diameter); each carries a backdrop-aware vibrantColorMatrix, which the graph reduces to blend 42. The shadow is the render tree's own
// (Render/Shadow.h), which closes GlowShadowCoverage but for that file's seams. Kept by name: GlowClipCoverage (the clip is the shape's
// rounded rectangle as a layer's corners; ClipEffect's coverage is not read).
#include <Glassier/Material/Glow.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Types.h>

#include <optional>

namespace Glassier::Material::Glow {

class GlowTreeLayers {
public:
    GlowTreeLayers();
    // The glow of `values` over a shape at `frame` (the parent's points) with circular corners of `cornerRadius`; `scale` is the backing
    // scale. With both opacities 0 nothing is drawn.
    void Update(const GlowValues& values, bool dark, const Rect& frame, double cornerRadius, double scale);
    Render::Layer& Root() { return clip_; }

private:
    Render::Layer clip_, big_, little_;
    std::optional<bool> dark_;
};

} // namespace Glassier::Material::Glow
