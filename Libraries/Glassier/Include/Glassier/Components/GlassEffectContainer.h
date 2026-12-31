#pragma once

#include <Glassier/Runtime/View.h>

#include <memory>
#include <optional>

// GlassEffectContainer(spacing:) on the Runtime (M3 Stage 6.3 and 6.4): the glass shapes below it are composed through one SDF
// field (Components::GlassLayers), smoothed by the spacing as read (Material/SdfEffect/SdfElementGroup.h). How
// SwiftUI carries the container to its glass effects (GlassContainer.Storage through UpdatedContainerStorage) is not ported:
// here the container is an environment value its glass buttons copy into their drawings, and the bridge
// (GlassButtonScene.h) groups the shapes by it.
namespace Glassier::Components {

// One container: a tag that tells it from any other (compared by address) and its spacing (nil: Spacing.defaultValue's).
struct GlassContainerScope {
    std::shared_ptr<const int> tag;
    std::optional<double> spacing;
    bool operator==(const GlassContainerScope&) const = default;
};

struct GlassContainerKey {
    using Value = std::optional<GlassContainerScope>;
    static Value DefaultValue();
};

// GlassEffectContainer(spacing:) { content }.
Runtime::Element GlassEffectContainer(std::optional<double> spacing, Runtime::Element content);

} // namespace Glassier::Components
