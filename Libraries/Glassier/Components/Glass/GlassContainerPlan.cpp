#include <Glassier/Components/GlassContainerPlan.h>

#include <algorithm>
#include <utility>

// The container's frame to GlassLayers: the Effects (ResolvedStorage.Data.append over DisplayMaterial.id), each Effect's call. See
// GlassContainerPlan.h for the readings and the seams.
namespace Glassier::Components {

namespace {

using GlassContainer::FrameElement;

//@own: GlassID == as the container compares glasses (seam EffectGlassID): the variant ids and the smoothness option
bool SameGlassID(const GlassContainer::Glass& a, const GlassContainer::Glass& b) {
    return GlassContainer::VariantIDOf(a) == GlassContainer::VariantIDOf(b) && a.smoothness == b.smoothness;
}

//@own: whether a glass carries _Glass.identity()'s flag (the identity glass of a materialize)
bool IsIdentityGlass(const GlassContainer::Glass& glass) {
    return (glass.setOptions & GlassContainer::kIdentityOption) != 0;
}

//@own: the seams every plan takes (GlassContainerPlan.h)
std::vector<std::string> PlanSeams() {
    return {"EffectOrder", "EffectGeneration", "EffectGlassID", "EffectContent"};
}

//@own: a seam added once
void AddSeam(std::vector<std::string>& seams, const std::string& seam) {
    if (std::find(seams.begin(), seams.end(), seam) == seams.end()) seams.push_back(seam);
}

} // namespace

// The ID's glass is the storage's key 0 when present (the end glass of a materializing entry: FrameElement::glass), else the
// display material's glass (the entry's: FrameElement::glass); the storage's key 1 (the start glass) and key 2 (present with it)
// follow. Equal IDs have equal glasses, both or neither a start glass, and equal start glasses.
//@re D SwiftUICore GlassContainer.DisplayMaterial.id.getter
bool GlassDisplayMaterialIDEquals(const FrameElement& a, const FrameElement& b) {
    if (!SameGlassID(a.glass, b.glass)) return false;
    if (a.startGlass.has_value() != b.startGlass.has_value()) return false;
    return !a.startGlass || SameGlassID(*a.startGlass, *b.startGlass);
}

// Each entry in order goes to the first Effect made so far whose ID is == its own, else starts one; an Effect's material is its
// first entry's display material, for animation when it carries the two glasses.
//@re D SwiftUICore GlassContainer.ResolvedStorage.Data.append(entry:storage:cache:)
std::vector<GlassContainerEffect> GlassContainerEffectsOf(const GlassContainer::ContainerFrame& frame) {
    std::vector<GlassContainerEffect> effects;
    for (std::size_t i = 0; i < frame.elements.size(); ++i) {
        const FrameElement& e = frame.elements[i];
        bool appended = false;
        for (GlassContainerEffect& effect : effects) {
            if (!GlassDisplayMaterialIDEquals(frame.elements[effect.elements.front()], e)) continue;
            effect.elements.push_back(i);
            appended = true;
            break;
        }
        if (!appended) effects.push_back({{i}, e.startGlass.has_value()});
    }
    return effects;
}

// A still Effect's shapes are GlassShapesOf over its own elements (one ShapeMetrics per Effect's material); a materializing
// element's shape carries the glass that is not the identity glass (a materialize step mixes it with its identity glass), at the
// element's scaled frame.
//@own: each Effect's step (lone, container, materialize), in the Effects' order (seam EffectOrder)
GlassContainerPlan GlassContainerPlanOf(const GlassContainer::ContainerFrame& frame, Point origin, double scale,
                                        std::optional<double> spacing) {
    GlassContainerPlan plan;
    plan.seams = PlanSeams();
    for (const GlassContainerEffect& effect : GlassContainerEffectsOf(frame)) {
        GlassContainer::ContainerFrame part;
        part.smoothness = frame.smoothness;
        for (const std::size_t i : effect.elements) {
            FrameElement e = frame.elements[i];
            if (e.startGlass && IsIdentityGlass(e.glass)) e.glass = *e.startGlass;
            part.elements.push_back(std::move(e));
        }
        const std::vector<GlassShape> shapes = GlassContainer::GlassShapesOf(part, origin, scale);
        if (!effect.forAnimation) {
            GlassContainerStep step;
            step.kind = shapes.size() == 1 ? GlassContainerStep::Kind::Lone : GlassContainerStep::Kind::Container;
            step.elements = effect.elements;
            step.shapes = shapes;
            step.spacing = spacing;
            plan.steps.push_back(std::move(step));
            continue;
        }
        // The Effect's material is its first entry's: its progress for every element.
        const FrameElement& first = frame.elements[effect.elements.front()];
        const double p = first.materializeProgress;
        const double weight = IsIdentityGlass(first.glass) ? 1.0 - p : p;
        if (effect.elements.size() > 1) AddSeam(plan.seams, "MaterializeEffectField");
        for (std::size_t k = 0; k < effect.elements.size(); ++k) {
            const FrameElement& e = frame.elements[effect.elements[k]];
            GlassContainerStep step;
            step.kind = GlassContainerStep::Kind::Materialize;
            step.elements = {effect.elements[k]};
            step.shapes = {shapes[k]};
            step.progress = weight;
            step.effect.opacity = e.contentOpacity;
            step.effect.blurRadius = e.contentBlurRadius;
            step.effect.scaleX = e.contentScale[0];
            step.effect.scaleY = e.contentScale[4];
            plan.steps.push_back(std::move(step));
        }
    }
    return plan;
}

} // namespace Glassier::Components
