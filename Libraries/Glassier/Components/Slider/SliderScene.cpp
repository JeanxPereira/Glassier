#include <Glassier/Components/SliderScene.h>

#include <Glassier/Runtime/Timing.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <utility>

namespace Glassier::Components {

namespace R = Material::Recipe;

namespace {

//@own: a seam named once
void AddSeam(std::vector<std::string>& seams, const std::string& seam) {
    if (std::find(seams.begin(), seams.end(), seam) == seams.end()) seams.push_back(seam);
}

} // namespace

//@own: the bridge (see SliderScene.h): each slider's parts, the painted ones as overlays and the pressed knob as a glass shape
SliderScene SliderSceneOf(Runtime::DrawSpan list, Point origin, double scale, std::optional<double> time) {
    SliderScene scene;
    AddSeam(scene.seams, "HostingRootPlacement");
    AddSeam(scene.seams, "PixelSnapping");
    std::size_t index = 0;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != SliderKind || item.payload == nullptr) continue;
        SliderDrawing drawing = *static_cast<const SliderDrawing*>(item.payload.get());
        const double described = drawing.value;
        if (drawing.motion && time) {
            drawing.value = drawing.motion->Step(drawing.value, *time);
            scene.valueMoving = scene.valueMoving || drawing.motion->NeedsFrame();
        }
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        for (const std::string& seam : drawing.seams) AddSeam(scene.seams, seam);
        std::vector<std::string> partSeams;
        const std::vector<SliderPart> parts = SliderParts(drawing, {frame.width, frame.height}, &partSeams);
        for (const std::string& seam : partSeams) AddSeam(scene.seams, seam);
        const double knobLength = SliderKnobLength(drawing.sizeClass, drawing.tickMarks != 0);
        scene.hits.push_back({index, frame, knobLength, described});
        // The knob's motion input: the flex's view is the knob's unscaled frame (the flex modifier sits outside
        // MacLinearSliderKnob's frame(width: along, height: across)), centred on the value.
        SliderKnob knob;
        knob.container = ContainerBoundsOf(item, origin);
        knob.slider = index;
        knob.controlSize = drawing.controlSize, knob.appearance = drawing.appearance;
        knob.rest = {knobLength, SliderBreadth(drawing.sizeClass, drawing.tickMarks != 0)};
        knob.input.pressed = drawing.interaction == InteractionState::Pressed || drawing.interaction == InteractionState::DeeplyPressed;
        knob.input.view = {frame.x + SliderKnobCenter(drawing.value, frame.width, knobLength) - knobLength * 0.5,
                           frame.y + (frame.height - knob.rest.height) * 0.5, knobLength, knob.rest.height};
        for (const SliderPart& part : parts)
            if (part.kind == SliderPart::Kind::KnobGlass && part.flex) knob.input.flex = *part.flex;
        for (const SliderPart& part : parts) {
            const Rect at{frame.x + part.frame.x, frame.y + part.frame.y, part.frame.width, part.frame.height};
            if (part.opacity <= 0.0) continue;
            if (part.kind == SliderPart::Kind::KnobGlass) {
                if (!part.glass) continue;
                // The knob's material at the knob's size, its capsule's corners as the
                // glass button's capsule gives them to the SDF element.
                GlassShape shape = CapsuleGlass(at, drawing.controlSize, part.glass->appearance, scale, R::GlassVariant::Slider);
                shape.container = knob.container;
                knob.glass = scene.glass.size();
                scene.glass.push_back(shape);
                AddSeam(scene.seams, "SliderKnobFlexGeometry");
                AddSeam(scene.seams, "SliderKnobGrowthFrame");
                AddSeam(scene.seams, "KnobGlassOpacity");
                AddSeam(scene.seams, "GlassDiffusionRecipe");
                continue;
            }
            if (!part.color) continue; // a seam of its own (the knob's border), recorded by SliderParts
            if (part.color->a <= 0.0f) continue;
            scene.under.push_back({part.kind, at, part.cornerRadius, *part.color, part.opacity, part.shadows, knob.container});
            AddSeam(scene.seams, "CapsuleCorner");
            if (!part.shadows.empty()) AddSeam(scene.seams, "SliderShadowRadius");
        }
        scene.knobs.push_back(knob);
        ++index;
    }
    return scene;
}

// Both looks are in the tree, their opacities 1 and 0 at rest, 0 and 1 pressed, under the pressed value's spring.
//@re D DesignLibrary sub_195E5063C
SliderKnobLook SliderKnobLookOf(const SliderKnob& knob, const SliderKnobPose& pose, double scale) {
    const double grown = 1.0 + (SliderKnobPressedScale - 1.0) * pose.growth, press = std::clamp(pose.growth, 0.0, 1.0);
    const double width = knob.rest.width * grown * pose.flex.scaleX, height = knob.rest.height * grown * pose.flex.scaleY;
    const Rect at{knob.input.view.x + (knob.input.view.width - width) * 0.5 + pose.flex.translateX,
                  knob.input.view.y + (knob.input.view.height - height) * 0.5 + pose.flex.translateY, width, height};
    ControlOverlay opaque{at, std::min(width, height) * 0.5, {1.0f, 1.0f, 1.0f, 1.0f}, 1.0 - press, KnobShadows()};
    if (knob.container) CutPart(opaque, *knob.container);
    if (press <= 0.0) return {std::nullopt, opaque};
    ControlGlass glass{CapsuleGlass(at, knob.controlSize, knob.appearance, scale, R::GlassVariant::Slider), std::nullopt, {}};
    glass.shape.container = knob.container;
    if (press < 1.0) glass.over = opaque;
    return {glass, std::nullopt};
}

} // namespace Glassier::Components
