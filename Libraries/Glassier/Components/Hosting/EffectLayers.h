#pragma once

// The layers a leaf's, or a group's, are put in for what is around it (Runtime/Effects.h): a transform and a blur in one, the clip around that in
// another, and each effect in one of its own.
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/View.h>

#include "Components/Hosting/ExtensionLayers.h"

#include <memory>
#include <span>

namespace Glassier::Components {

struct LeafFrame;
class HostedLeaves;

class SpaceLayers {
public:
    // The layer that is `inside` in the space, the one of `inside` itself where the space is plain; `at` is the frame of the view inside.
    Render::Layer* Wrap(const LeafFrame& frame, const Runtime::DrawSpace& space, const Rect& at, std::span<Render::Layer* const> inside);

private:
    std::unique_ptr<Render::Layer> clip_, transform_, content_;
};

class EffectLayers {
public:
    EffectLayers();
    ~EffectLayers();
    // The layer of the effect over `inside`, in the space around it.
    Render::Layer* Wrap(const LeafFrame& frame, const Runtime::DrawEffect& effect, std::span<Render::Layer* const> inside);
    bool Moving() const;

private:
    Render::Layer layer_;
    std::unique_ptr<Render::Layer> content_;
    SpaceLayers space_;
    std::unique_ptr<ExtensionLayers> extension_;
    std::unique_ptr<HostedLeaves> mask_;
    std::unique_ptr<Render::Layer> maskRoot_;
    std::vector<Runtime::ColorFilter> filters_;
    std::optional<Runtime::BlendMode> blend_;
    Render::Layer* blended_ = nullptr;
};

// The effects of a leaf, or outside a group, up to the next group around: `inside` in all of them. What is around the last is left in `around`: a group, or null.
Render::Layer* WrapEffects(const LeafFrame& frame, const Runtime::DrawEffect*& around, std::vector<std::unique_ptr<EffectLayers>>& layers, std::span<Render::Layer* const> inside);

} // namespace Glassier::Components
