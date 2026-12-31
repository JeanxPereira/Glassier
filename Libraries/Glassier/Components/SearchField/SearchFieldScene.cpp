#include <Glassier/Components/SearchFieldScene.h>

#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/SliderScene.h>
#include <Glassier/Material/RoundedCorners.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Symbol/Outline.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Rasterizer.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/SystemFont.h>
#include <Glassier/Window/Content.h>
#include <Glassier/Window/Title.h>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Components {

namespace R = Material::Recipe;

namespace {

//@own: a seam named once
void AddSeam(std::vector<std::string>& seams, const std::string& seam) {
    if (std::find(seams.begin(), seams.end(), seam) == seams.end()) seams.push_back(seam);
}

} // namespace

//@own: the bridge (see SearchFieldScene.h): each field's glass as a shape, its other parts with a read colour as overlays
SearchFieldScene SearchFieldSceneOf(Runtime::DrawSpan list, Point origin, double scale) {
    SearchFieldScene scene;
    AddSeam(scene.seams, "HostingRootPlacement");
    AddSeam(scene.seams, "PixelSnapping");
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != SearchFieldKind || item.payload == nullptr) continue;
        const auto& drawing = *static_cast<const SearchFieldDrawing*>(item.payload.get());
        const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        scene.frames.push_back(frame);
        const std::optional<ContainerBounds> container = ContainerBoundsOf(item, origin);
        for (const std::string& seam : drawing.seams) AddSeam(scene.seams, seam);
        std::vector<std::string> partSeams;
        const std::vector<SearchFieldPart> parts = SearchFieldParts(drawing, {frame.width, frame.height}, &partSeams);
        for (const std::string& seam : partSeams) AddSeam(scene.seams, seam);
        for (const SearchFieldPart& part : parts) {
            const Rect at{item.mirrored ? frame.x + frame.width - part.frame.x - part.frame.width : frame.x + part.frame.x, frame.y + part.frame.y, part.frame.width, part.frame.height};
            if (part.kind == SearchFieldPart::Kind::Glass) {
                if (!part.glass) continue;
                // _glassEffect(.regular, in: capsule): the regular glass of the field's size, its capsule's corners as the glass
                // button's capsule gives them to the SDF element.
                GlassShape shape;
                shape.configuration.Variant =
                    part.glass->variant == Glass::Variant::Clear ? R::GlassVariant::Clear : R::GlassVariant::Regular;
                shape.configuration.Appearance =
                    drawing.appearance == Appearance::Dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
                // The regular glass adapts; it is behind the field, so the fill, the text and the symbols keep the field's own scheme
                // (GlassContentAppearance26B131.md 3).
                if (shape.configuration.Variant == R::GlassVariant::Regular) shape.configuration.Options |= R::GlassOptionAdaptive;
                shape.configuration.Width = at.width;
                shape.configuration.Height = at.height;
                const Material::SdfEffect::RenderLayerCorners corners = Material::SdfEffect::CopyRenderLayerCorners(
                    Material::SdfEffect::SetRoundedCorners(BorderShapeRoundedRect(BorderShape::Capsule, drawing.controlSize,
                                                                                  Rect{0.0, 0.0, at.width, at.height})));
                shape.configuration.CornerRadius = corners.cornerRadius;
                shape.configuration.CornerCurve = corners.cornerCurve;
                shape.x = at.x * scale;
                shape.y = at.y * scale;
                shape.scale = scale;
                shape.container = container;
                scene.glass.push_back(shape);
                AddSeam(scene.seams, "GlassDiffusionRecipe");
                continue;
            }
            if (!part.color) continue; // its colour is not read: a seam of SearchFieldParts
            SearchFieldOverlay overlay;
            overlay.kind = part.kind;
            overlay.frame = at;
            overlay.container = container, overlay.mirrored = item.mirrored;
            overlay.cornerRadius = part.cornerRadius;
            overlay.color = *part.color;
            overlay.opacity = part.opacity;
            overlay.text = part.symbol;
            overlay.pointSize = part.pointSize;
            overlay.weight = part.weight;
            if (part.kind == SearchFieldPart::Kind::Fill) AddSeam(scene.seams, "CapsuleCorner");
            if (part.kind == SearchFieldPart::Kind::SearchSymbol || part.kind == SearchFieldPart::Kind::CancelSymbol) {
                AddSeam(scene.seams, "SearchSymbolPlacement");
            }
            if (part.kind == SearchFieldPart::Kind::Placeholder || part.kind == SearchFieldPart::Kind::Text) {
                AddSeam(scene.seams, "LabelRaster");
                if (part.weight == SymbolWeight::Medium) AddSeam(scene.seams, "SearchFieldPlaceholderWeight");
            }
            scene.overlays.push_back(std::move(overlay));
        }
    }
    return scene;
}

} // namespace Glassier::Components
