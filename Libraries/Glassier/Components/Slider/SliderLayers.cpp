#include <Glassier/Components/SliderLayers.h>

#include <algorithm>

namespace Glassier::Components {

//@own: the scene's parts, then each knob in its motion's pose, or as the scene has it without a clock
void SliderLayers::Update(Render::LayerContext& context, const SliderScene& scene, Size size, double scale, std::optional<double> mirror) {
    valueMoving_ = scene.valueMoving;
    std::vector<ControlOverlay> parts;
    for (const SliderOverlay& part : scene.under)
        if (!scene.time || part.kind != SliderPart::Kind::KnobFill) {
            parts.push_back({part.frame, part.cornerRadius, part.color, part.opacity, part.shadows});
            if (part.container) CutPart(parts.back(), *part.container);
        }
    std::vector<ControlGlass> glasses;
    if (!scene.time)
        for (const GlassShape& shape : scene.glass) glasses.push_back({shape, std::nullopt, {}});
    else
        for (const SliderKnob& knob : scene.knobs) {
            if (motions_.size() <= knob.slider) motions_.resize(knob.slider + 1);
            const SliderKnobLook look = SliderKnobLookOf(knob, motions_[knob.slider].Step(knob.input, *scene.time), scale);
            if (look.opaque) parts.push_back(*look.opaque);
            if (look.glass) glasses.push_back(*look.glass);
        }
    if (mirror) {
        for (ControlOverlay& part : parts) MirrorPart(part, *mirror);
        for (ControlGlass& glass : glasses) MirrorGlass(glass, *mirror);
    }
    layers_.Update(context, parts, glasses, size, scale);
}

//@own: whether a value's press spring or a knob's growth or flex still moves
bool SliderLayers::NeedsFrame() const {
    return valueMoving_ || std::any_of(motions_.begin(), motions_.end(), [](const SliderKnobMotion& m) { return m.NeedsFrame(); });
}

} // namespace Glassier::Components
