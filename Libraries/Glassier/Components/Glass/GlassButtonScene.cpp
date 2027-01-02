#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Material/GlassTint.h>

#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Text/FontFace.h>
#include <Glassier/Text/Rasterizer.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Text/SystemFont.h>
#include <Glassier/Window/Content.h>
#include <Glassier/Window/Title.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <optional>
#include <utility>

namespace Glassier::Components {

namespace R = Material::Recipe;

namespace {

//@own: a seam named once
void AddSeam(std::vector<std::string>& seams, const std::string& seam) {
    if (std::find(seams.begin(), seams.end(), seam) == seams.end()) seams.push_back(seam);
}

//@own: two values of a key alike bit for bit (a NaN alike to itself, -0 another value than +0)
template <class T>
bool SameBits(const T& a, const T& b) {
    return std::memcmp(&a, &b, sizeof(T)) == 0;
}

//@own: two optional values of a key alike: both absent, or both present and alike bit for bit
template <class T>
bool SameOptional(const std::optional<T>& a, const std::optional<T>& b) {
    return a.has_value() == b.has_value() && (!a || SameBits(*a, *b));
}

//@own: two configurations alike in every field ResolveGlass reads, bit for bit
bool SameConfiguration(const R::GlassConfiguration& a, const R::GlassConfiguration& b) {
    if (a.Variant != b.Variant || a.Appearance != b.Appearance || !SameBits(a.Width, b.Width) || !SameBits(a.Height, b.Height) ||
        !SameOptional(a.Tint, b.Tint) || !SameOptional(a.CornerRadius, b.CornerRadius) || a.CornerCurve != b.CornerCurve ||
        !SameBits(a.Diffusion.Amount, b.Diffusion.Amount) || a.Diffusion.IsCase != b.Diffusion.IsCase ||
        a.Tints.size() != b.Tints.size() || a.Look != b.Look)
        return false;
    if (a.Metrics.has_value() != b.Metrics.has_value()) return false;
    if (a.Metrics && (!SameBits(a.Metrics->MinimumDistance, b.Metrics->MinimumDistance) ||
                      !SameBits(a.Metrics->MinimumDistanceOfLargestArea, b.Metrics->MinimumDistanceOfLargestArea) ||
                      !SameBits(a.Metrics->MaximumDistance, b.Metrics->MaximumDistance)))
        return false;
    for (std::size_t i = 0; i < a.Tints.size(); ++i)
        if (a.Tints[i].Tags != b.Tints[i].Tags || !SameBits(a.Tints[i].Color, b.Tints[i].Color) ||
            !SameBits(a.Tints[i].Headroom, b.Tints[i].Headroom))
            return false;
    return true;
}

} // namespace

//@own: the recipe's answer for the configuration from the cache, resolved on its first use (see GlassButtonScene.h)
const GlassGate& GlassGateCache::Of(const R::GlassConfiguration& configuration) {
    for (auto it = entries_.begin(); it != entries_.end(); ++it) {
        if (!SameConfiguration(it->configuration, configuration)) continue;
        entries_.splice(entries_.begin(), entries_, it);
        return entries_.front().gate;
    }
    const R::ResolvedGlass glass = R::ResolveGlass(configuration);
    ++resolutions_;
    Entry entry;
    entry.configuration = configuration;
    entry.gate.drawn = !glass.GlassBackground.empty();
    entry.gate.seams = glass.Seams.Reached;
    entries_.push_front(std::move(entry));
    if (entries_.size() > kCapacity) entries_.pop_back();
    return entries_.front().gate;
}

//@own: the ResolveGlass calls made so far
std::size_t GlassGateCache::Resolutions() const {
    return resolutions_;
}

//@own: the configurations kept
std::size_t GlassGateCache::Size() const {
    return entries_.size();
}

//@own: a button's border shape under its flex (see GlassButtonScene.h): the path's FixedRoundedRect through resolvedPaths' matrix and FixedRoundedRect.applying, the radius a single-radius element takes from it
GlassButtonFlexedShape GlassButtonFlexedShapeOf(BorderShape shape, ControlSize controlSize, const Rect& frame, const GlassFlexTransform& flex, std::optional<double> radius) {
    GlassButtonFlexedShape result;
    result.frame = frame;
    const GlassFlexMatrix matrix = GlassFlexPathMatrix(flex, frame);
    // An identity matrix returns the path as it is (Path.applying's first test).
    const bool identity = GlassFlexMatrixIsIdentity(matrix);
    if (shape == BorderShape::Circle) {
        // The circle's path is an ellipse (Path storage not read): its bounds under the matrix, drawn as the capsule of them.
        if (!identity) result.frame = GlassFlexApplyToRect(frame, matrix);
        result.cornerRadius = std::min(result.frame.width, result.frame.height) * 0.5;
        result.elliptical = result.frame.width != result.frame.height;
        return result;
    }
    Material::SdfEffect::FixedRoundedRect path = BorderShapeRoundedRect(shape, controlSize, frame, radius);
    if (!identity) {
        const std::optional<Material::SdfEffect::FixedRoundedRect> applied = GlassFlexApplyToRoundedRect(path, matrix);
        if (applied) path = *applied;
        result.frame = {path.x, path.y, path.width, path.height};
    }
    if (path.kind == 1) {
        // Elliptical corners: setRoundedCorners(from:) hands the corner size to setCornerRadii, which Glassier does not draw
        // (seam FlexEllipticalCorners): the smaller side's radius, no more than half the shorter side.
        result.cornerRadius = std::min(std::min(path.cornerWidth, path.cornerHeight), std::min(path.width, path.height) * 0.5);
        result.elliptical = true;
        return result;
    }
    result.cornerRadius = Material::SdfEffect::SetRoundedCorners(path).cornerRadius;
    return result;
}

// A container's glasses are one material resolved over all its elements (GlassContainer's Effect, one per DisplayMaterial.ID): each shape's
// recipe takes the container's ShapeMetrics. The tint table (GlassContainerResolvedTintConfig) is the material's, every shape's, with each
// shape's tags, which its path carries for the tint group's shapeFilter. Tint is not in DisplayMaterial.ID.
//@own: see the header
void ResolveGroup(GlassButtonGroup& group, bool metrics) {
    if (!group.container) {
        // A lone glass effect is its own container: its tint, if any, has the table's first bit.
        for (GlassShape& shape : group.shapes) shape.tintTags = shape.configuration.Tint ? 1 : 0;
        return;
    }
    if (metrics) {
        std::vector<Material::Recipe::GlassShapeSize> sizes;
        for (const GlassShape& shape : group.shapes) sizes.push_back({shape.configuration.Width, shape.configuration.Height});
        const std::optional<Material::Recipe::GlassShapeMetrics> all = Material::Recipe::GlassShapeMetricsOf(sizes);
        for (GlassShape& shape : group.shapes) shape.configuration.Metrics = all;
    }
    std::vector<std::optional<Material::Recipe::ResolvedColor>> tints;
    for (const GlassShape& shape : group.shapes) tints.push_back(shape.configuration.Tint);
    std::vector<std::uint64_t> tags;
    const std::vector<Material::Recipe::GlassTintElement> table = Material::Recipe::ContainerTintTable(tints, tags);
    for (std::size_t i = 0; i < group.shapes.size(); ++i) {
        group.shapes[i].configuration.Tints = table;
        group.shapes[i].tintTags = tags[i];
    }
}

//@own: the bridge (see GlassButtonScene.h): each glass button's parts, the glass grouped by container, the rest as overlays
GlassButtonScene GlassButtonSceneOf(Runtime::DrawSpan list, Point origin, double scale, std::span<const GlassFlexTransform> flex,
                                    std::span<const Material::Glow::GlowValues> glow, std::span<const std::optional<Appearance>> adapted) {
    GlassButtonScene scene;
    AddSeam(scene.seams, "HostingRootPlacement");
    AddSeam(scene.seams, "PixelSnapping");
    std::vector<const int*> tags;   // the container of each group, null for a lone button
    // A toolbar group's platter is one glass over its items (ToolbarPlatterView: the glass effect on the HStack of items), so the items
    // are its content and take the scheme it adapted to.
    std::vector<std::pair<const int*, std::size_t>> platters;
    std::map<const int*, GlassFlexMatrix> carried;   // by group, its platter's flex
    if (!adapted.empty() || !flex.empty()) {
        std::size_t at = 0;
        for (const Runtime::DrawItem& item : list) {
            if (item.kind != GlassButtonKind || item.payload == nullptr) continue;
            const auto& drawing = *static_cast<const GlassButtonDrawing*>(item.payload.get());
            if (drawing.platter && drawing.toolbarGroup) {
                platters.emplace_back(drawing.toolbarGroup.get(), at);
                if (at < flex.size()) carried[drawing.toolbarGroup.get()] = GlassFlexPathMatrix(flex[at], {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height});
            }
            ++at;
        }
    }
    std::size_t index = 0;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != GlassButtonKind || item.payload == nullptr) continue;
        const auto& environment = *static_cast<const GlassButtonDrawing*>(item.payload.get());
        // What is on an adapted glass is drawn under the glass's scheme.
        std::optional<Appearance> scheme = index < adapted.size() ? adapted[index] : std::nullopt;
        if (!environment.platter && environment.toolbarGroup)
            for (const auto& [tag, platter] : platters)
                if (tag == environment.toolbarGroup.get() && platter < adapted.size() && adapted[platter]) scheme = adapted[platter];
        std::optional<GlassButtonDrawing> content;
        if (scheme && *scheme != environment.appearance) content = environment, content->appearance = *scheme;
        const GlassButtonDrawing& drawing = content ? *content : environment;
        const Rect frame {origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
        const std::optional<ContainerBounds> container = ContainerBoundsOf(item, origin);
        for (const std::string& seam : drawing.seams) AddSeam(scene.seams, seam);
        std::vector<std::string> partSeams;
        const std::vector<GlassButtonPart> parts = GlassButtonParts(drawing, {frame.width, frame.height}, &partSeams);
        for (const std::string& seam : partSeams) AddSeam(scene.seams, seam);
        GlassButtonHit hit {index, frame, drawing.shape, drawing.controlSize, {}, std::nullopt, drawing.cornerRadius};
        for (const GlassButtonPart& part : parts)
            if (part.kind == GlassButtonPart::Kind::Glass) {
                hit.glassFrame = Rect {frame.x + part.frame.x, frame.y + part.frame.y, part.frame.width, part.frame.height};
                hit.flex = part.flex;
            }
        scene.hits.push_back(hit);
        // The button's flex as the host steps it; a transform at the identity changes nothing.
        const GlassFlexTransform flexed = index < flex.size() ? flex[index] : GlassFlexTransform{};
        const bool flexing = !GlassFlexMatrixIsIdentity(GlassFlexPathMatrix(flexed, hit.glassFrame));
        if (flexing) AddSeam(scene.seams, "FlexContentRaster: the label and the symbol are their pictures at rest under the flex");
        // Its content goes the same way; a mirrored button's to the other side.
        GlassFlexMatrix way = GlassFlexPathMatrix(flexed, hit.glassFrame);
        if (item.mirrored) way.tx = (2.0 * frame.x + frame.width) * (1.0 - way.a) - way.tx;
        const auto platter = environment.platter || !environment.toolbarGroup ? carried.end() : carried.find(environment.toolbarGroup.get());
        const GlassFlexMatrix under = platter == carried.end() ? GlassFlexMatrix{} : platter->second;

        for (const GlassButtonPart& part : parts) {
            Rect at {frame.x + part.frame.x, frame.y + part.frame.y, part.frame.width, part.frame.height};
            double flexedRadius = part.cornerRadius;
            std::optional<float> glassRadius;   // the flexed glass's radius as the render layer holds it
            if (flexing && (part.kind == GlassButtonPart::Kind::Glass || part.kind == GlassButtonPart::Kind::Fill ||
                            part.kind == GlassButtonPart::Kind::Stroke)) {
                const GlassButtonFlexedShape shaped = GlassButtonFlexedShapeOf(part.shape, drawing.controlSize, at, flexed, drawing.cornerRadius);
                at = shaped.frame;
                flexedRadius = shaped.cornerRadius;
                if (shaped.elliptical) AddSeam(scene.seams, part.shape == BorderShape::Circle
                                                                ? "FlexEllipse: the circle's path is an ellipse; its bounds are drawn as a capsule"
                                                                : "FlexEllipticalCorners: the path's corners are elliptical; the smaller radius is drawn");
                glassRadius = Material::SdfEffect::CopyRenderLayerCorners({shaped.cornerRadius, Material::SdfEffect::CornerCurve::Circular})
                                  .cornerRadius;
            }
            if (item.mirrored) at.x = 2.0 * frame.x + frame.width - at.x - at.width;
            if (part.kind == GlassButtonPart::Kind::Glass && part.glass) {
                GlassShape shape;
                shape.configuration = *part.glass;
                shape.configuration.Appearance = environment.appearance == Appearance::Dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
                if (flexing) {
                    shape.configuration.Width = at.width;
                    shape.configuration.Height = at.height;
                    if (part.shape != BorderShape::Circle && glassRadius) shape.configuration.CornerRadius = *glassRadius;
                }
                shape.x = at.x * scale;
                shape.y = at.y * scale;
                shape.scale = scale;
                shape.container = container;
                const int* tag = drawing.container ? drawing.container->tag.get() : nullptr;
                std::size_t g = scene.groups.size();
                if (tag != nullptr)
                    for (std::size_t k = 0; k < tags.size(); ++k)
                        if (tags[k] == tag) g = k;
                if (g == scene.groups.size()) {
                    GlassButtonGroup group;
                    group.container = tag != nullptr;
                    if (drawing.container) group.spacing = drawing.container->spacing;
                    scene.groups.push_back(std::move(group));
                    tags.push_back(tag);
                }
                scene.groups[g].shapes.push_back(shape);
                scene.groups[g].buttons.push_back(index);
                // The glow's overlay is built when either opacity is positive (FlexEffectModifier.body), clipped to the glass.
                if (index < glow.size() && (glow[index].bigOpacity > 0.0 || glow[index].littleOpacity > 0.0)) {
                    GlassButtonGlow lit;
                    lit.button = index;
                    lit.group = g;
                    lit.shape = scene.groups[g].shapes.size() - 1;
                    lit.values = glow[index];
                    lit.dark = environment.appearance == Appearance::Dark;   // the glow is the host's overlay, outside the glass's content
                    lit.size = {shape.configuration.Width, shape.configuration.Height};
                    lit.cornerRadius = flexedRadius;
                    scene.glows.push_back(lit);
                }
                continue;
            }
            // A transparent fill or stroke draws nothing.
            if (!part.color || part.color->a <= 0.0f) continue;
            GlassButtonOverlay overlay;
            overlay.kind = part.kind;
            overlay.frame = at;
            overlay.container = container, overlay.mirrored = item.mirrored, overlay.button = index;
            overlay.shape = part.shape;
            overlay.cornerRadius = flexedRadius;
            overlay.color = *part.color;
            overlay.pointSize = part.kind == GlassButtonPart::Kind::Symbol ? drawing.SymbolSize() : drawing.PointSize();
            overlay.appearance = drawing.appearance;
            if (part.kind == GlassButtonPart::Kind::Label) overlay.text = drawing.title;
            if (part.kind == GlassButtonPart::Kind::Symbol) overlay.symbol = drawing.systemImage, overlay.symbolScalars = drawing.symbolScalars;
            if (part.kind == GlassButtonPart::Kind::Fill || part.kind == GlassButtonPart::Kind::Stroke) {
                AddSeam(scene.seams, "FillCorner");
                if (!GlassFlexMatrixIsIdentity(under)) overlay.frame = GlassFlexApplyToRect(overlay.frame, under), overlay.cornerRadius *= std::min(under.a, under.d);
            } else {
                overlay.flex = {way.a * under.a, 0.0, 0.0, way.d * under.d, under.a * way.tx + under.tx, under.d * way.ty + under.ty};
            }
            if (part.kind == GlassButtonPart::Kind::Label) AddSeam(scene.seams, "LabelRaster");
            scene.overlays.push_back(std::move(overlay));
        }
        ++index;
    }
    for (GlassButtonGroup& group : scene.groups) ResolveGroup(group);
    return scene;
}

} // namespace Glassier::Components
