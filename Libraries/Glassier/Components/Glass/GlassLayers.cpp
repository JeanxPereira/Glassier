#include <Glassier/Components/GlassLayers.h>

#include <Glassier/Material/BlurPyramid.h>
#include <Glassier/Material/GlassTint.h>
#include <Glassier/Material/GlassMix.h>
#include <Glassier/Material/SdfElementGroup.h>
#include <Glassier/Render/Filter.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace Glassier::Components {

namespace F = Material::Filter;
namespace R = Material::Recipe;
using Render::Layer;

namespace {

//@own: a layer's frame in its parent's pixels with the bounds origin at the frame's origin (the children are placed in the parent's coordinates), set only where it differs
void PlaceLike(Layer& layer, double x, double y, double w, double h) {
    const Render::LayerFields& f = layer.Fields();
    if (f.bounds.x != x || f.bounds.y != y || f.bounds.w != w || f.bounds.h != h) layer.SetBounds({x, y, w, h});
    const double px = x + w * 0.5, py = y + h * 0.5;
    if (f.position[0] != px || f.position[1] != py) layer.SetPosition(px, py);
}

//@own: an element's frame: bounds (0, 0, w, h) and the centre as position, the corner radius, each set only where it differs
void PlaceElement(Layer& layer, double x, double y, double w, double h, double radius) {
    const Render::LayerFields& f = layer.Fields();
    if (f.bounds.x != 0.0 || f.bounds.y != 0.0 || f.bounds.w != w || f.bounds.h != h) layer.SetBounds({0.0, 0.0, w, h});
    const double px = x + w * 0.5, py = y + h * 0.5;
    if (f.position[0] != px || f.position[1] != py) layer.SetPosition(px, py);
    if (f.cornerRadius != radius) layer.SetCornerRadius(radius);
}

//@own: an element turned about its middle (its anchor) by the angle, set only where it differs
void TurnElement(Layer& layer, double radians) {
    const double c = std::cos(radians), s = std::sin(radians);
    const std::array<double, 16> turned{c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const std::array<double, 16> flat{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const std::array<double, 16>& want = radians == 0.0 ? flat : turned;
    if (layer.Fields().transform != want) layer.SetTransform(want);
}

//@own: whether a mixed glass's background asks for a blur, what capture_backdrop builds a pyramid from (MaterializeNoBlur), over any surface
bool AsksForBlur(const R::ResolvedGlass& glass) {
    Material::BackdropGroupBlur group;
    Material::AccumulateGlassBackgroundBlur(group, GlassFilterKeys(glass.GlassBackground));
    F::Transform identity;
    identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
    return Material::PrepareBlurMipmap(group, {256, 256, 0, 0, 256, 256}, identity, 1.0f).has_value();
}

//@own: whether the key-fill highlight's group has opacity 0 (HighlightGroupHidden)
bool HighlightHidden(const R::ResolvedGlass& glass) {
    for (const R::GlassLayer& layer : glass.Layers) {
        if (layer.Kind != "GroupLayer" || layer.Detail != "the key-fill highlight") continue;
        for (const R::LayerProperty& property : layer.Properties)
            if (property.Name == "opacity" && !property.Values.empty() && property.Values[0] == 0.0) return true;
    }
    return false;
}

} // namespace

//@own: whether two configurations resolve alike (every field of GlassConfiguration)
bool SameGlassConfiguration(const R::GlassConfiguration& a, const R::GlassConfiguration& b) {
    const bool sameTint = a.Tint.has_value() == b.Tint.has_value() &&
                          (!a.Tint || (a.Tint->Red == b.Tint->Red && a.Tint->Green == b.Tint->Green &&
                                       a.Tint->Blue == b.Tint->Blue && a.Tint->Opacity == b.Tint->Opacity));
    bool sameTints = a.Tints.size() == b.Tints.size();
    for (std::size_t i = 0; sameTints && i < a.Tints.size(); ++i) {
        const R::GlassTintElement& x = a.Tints[i];
        const R::GlassTintElement& y = b.Tints[i];
        sameTints = x.Tags == y.Tags && x.Color.Red == y.Color.Red && x.Color.Green == y.Color.Green &&
                    x.Color.Blue == y.Color.Blue && x.Color.Opacity == y.Color.Opacity;
    }
    const bool sameMetrics = a.Metrics.has_value() == b.Metrics.has_value() &&
                             (!a.Metrics || (a.Metrics->MinimumDistance == b.Metrics->MinimumDistance &&
                                             a.Metrics->MinimumDistanceOfLargestArea == b.Metrics->MinimumDistanceOfLargestArea &&
                                             a.Metrics->MaximumDistance == b.Metrics->MaximumDistance));
    const bool sameText = a.TextDimensions.has_value() == b.TextDimensions.has_value() &&
                          (!a.TextDimensions || (a.TextDimensions->Weight == b.TextDimensions->Weight && a.TextDimensions->Height == b.TextDimensions->Height &&
                                                 a.TextDimensions->PointSize == b.TextDimensions->PointSize));
    return a.Variant == b.Variant && a.Subvariant == b.Subvariant && a.Idiom == b.Idiom && a.Interaction == b.Interaction && a.Options == b.Options && sameText && a.Appearance == b.Appearance && a.Width == b.Width && a.Height == b.Height && sameTint &&
           sameTints && a.CornerRadius == b.CornerRadius && a.CornerCurve == b.CornerCurve &&
           a.Diffusion.Amount == b.Diffusion.Amount && a.Diffusion.IsCase == b.Diffusion.IsCase && sameMetrics &&
           a.TextFrost == b.TextFrost && a.Look == b.Look && a.FocusX == b.FocusX && a.FocusY == b.FocusY;
}

struct GlassLayers::Impl {
    using Owned = std::unique_ptr<Layer>;
    bool built = false;
    Layer* parent = nullptr;
    Layer* host = nullptr;   // the parent, in points (the renderer's device scale takes them to pixels, R15)
    GlassScene key;
    // One tint element's group: the gradient over the shape its shapeFilter meets, the destIn fill over every shape. A group
    // that only passes through (a tint of no width, a text's) has no fill and blends as no group.
    struct TintGroup {
        std::size_t shape = 0;
        Owned group, gradient, gradientSubset, gradientElement, fill, fillSubset;
        std::vector<Owned> fillElements;
    };
    std::vector<TintGroup> tints;
    Owned contour, contourSubset;
    std::vector<Owned> contourElements;
    Owned waveGroup, wave, waveMask, waveSubset;
    std::vector<Owned> waveElements;
    Owned lens, lensSdf;   // the second lens, over the contour and the wave
    std::vector<Owned> lensElements;
    Material::SdfEffect::SdfShapeSmoothing smoothing {};
    Owned g, sdf, h, hSubset;
    std::vector<Owned> glassElements, highlightElements, contents;
    std::vector<R::SDFShape> shapes;

    //@own: whether the layers a scene needs are the ones made: the same shapes' recipes, tags and scales, the same spacing
    bool Matches(const GlassScene& scene) const {
        if (!built || key.shapes.size() != scene.shapes.size() || key.spacing != scene.spacing || key.progress != scene.progress || key.mix != scene.mix || key.adapting != scene.adapting || key.subvariants != scene.subvariants || key.rollover != scene.rollover) return false;
        for (std::size_t i = 0; i < scene.shapes.size(); ++i) {
            const GlassShape& a = key.shapes[i];
            const GlassShape& b = scene.shapes[i];
            if (!SameGlassConfiguration(a.configuration, b.configuration) || a.tintTags != b.tintTags || a.scale != b.scale) return false;
            if (a.field.has_value() != b.field.has_value()) return false;
            if (a.field && (a.field->texture != b.field->texture || a.field->width != b.field->width || a.field->height != b.field->height ||
                            a.field->scale != b.field->scale || a.field->zero != b.field->zero || a.field->one != b.field->one))
                return false;
        }
        return true;
    }

    //@own: the layers taken off their parent and given back
    void Reset() {
        tints.clear();
        contourElements.clear(), contourSubset.reset(), contour.reset();
        waveElements.clear(), waveSubset.reset(), waveMask.reset(), wave.reset(), waveGroup.reset();
        lensElements.clear(), lensSdf.reset(), lens.reset();
        h.reset(), hSubset.reset(), sdf.reset();
        glassElements.clear(), highlightElements.clear();
        g.reset();
        host = nullptr;
    }

    //@own: the layers a recipe of this structure has, empty, put under `under` at `index`: the backdrop layer over its field, the tint groups, the contour, the second lens, the highlight
    void Make(Layer& under, std::size_t index, std::size_t count, const std::vector<GlassTintLayers>& tinted, const std::vector<std::size_t>& tintedShape, bool around, bool second, bool lit) {
        const auto fill = [count](std::vector<Owned>& elements, Layer& over) {
            for (std::size_t i = 0; i < count; ++i) over.AddSublayer(elements.emplace_back(std::make_unique<Layer>()).get());
        };
        g = std::make_unique<Layer>(), sdf = std::make_unique<Layer>();
        sdf->SetName("sdf");
        fill(glassElements, *sdf);
        g->AddSublayer(sdf.get());

        for (std::size_t k = 0; k < tinted.size(); ++k) {
            TintGroup& t = tints.emplace_back();
            t.shape = tintedShape[k];
            for (Owned* layer : {&t.group, &t.gradient, &t.gradientSubset, &t.gradientElement}) *layer = std::make_unique<Layer>();
            t.gradientSubset->AddSublayer(t.gradientElement.get());
            t.gradient->AddSublayer(t.gradientSubset.get());
            t.group->AddSublayer(t.gradient.get());
            t.gradient->SetName("@0");
            if (!tinted[k].fills) continue;
            t.fill = std::make_unique<Layer>(), t.fillSubset = std::make_unique<Layer>();
            fill(t.fillElements, *t.fillSubset);
            t.fill->AddSublayer(t.fillSubset.get());
            t.group->AddSublayer(t.fill.get());
            t.fill->SetName("@1");
            t.fill->SetCompositingFilter(Render::Filter::Make(Render::Filter::kDestIn));
        }

        // The contour gradient (layers bit 27): its GroupLayer's opacity on an SDF layer of effect 4 over the shapes.
        if (around) {
            contour = std::make_unique<Layer>(), contourSubset = std::make_unique<Layer>();
            contour->SetName("@contour");
            fill(contourElements, *contourSubset);
            contour->AddSublayer(contourSubset.get());
        }

        // The backdrop group: a backdrop layer of its own, so it takes in what the glass, the contour and the wave have drawn, seen
        // through glassForeground.
        if (second) {
            lens = std::make_unique<Layer>(), lensSdf = std::make_unique<Layer>();
            Render::BackdropRecord behind;
            behind.flags = Render::BackdropRecord::kEnabled;
            lens->SetBackdrop(behind);
            lensSdf->SetName("sdf");
            fill(lensElements, *lensSdf);
            lens->AddSublayer(lensSdf.get());
        }

        h = std::make_unique<Layer>(), hSubset = std::make_unique<Layer>();
        fill(highlightElements, *hSubset);
        h->AddSublayer(hSubset.get());

        host = &under;
        host->InsertSublayer(g.get(), index);
        for (TintGroup& t : tints) host->InsertSublayer(t.group.get(), ++index);
        if (contour) host->InsertSublayer(contour.get(), ++index);
        if (lens) host->InsertSublayer(lens.get(), ++index);
        if (lit) host->InsertSublayer(h.get(), ++index);
    }

    //@own: the wave's mask over the shapes as they are resolved now
    void DressWave() {
        waveMask->SetSdfLayer(GlassWaveMaskOf(smoothing));
        for (std::size_t i = 0; i < waveElements.size() && i < shapes.size(); ++i) {
            waveElements[i]->SetCornerCurve(static_cast<std::uint8_t>(shapes[i].CornerCurve));
            Render::SdfElement element;
            element.gradientOvalization = shapes[i].Ovalization;
            waveElements[i]->SetSdfElement(element);
        }
    }

    //@own: the scene's recipes resolved and set on their layers, which are made again only when the recipe's structure is another
    void Build(Layer& under, std::size_t index, const GlassScene& scene) {
        const bool container = scene.shapes.size() > 1;
        smoothing =
            container ? Material::SdfEffect::SdfShapeSmoothing {Material::SdfEffect::GlassEffectContainerSmoothness(scene.spacing), 0}
                      : Material::SdfEffect::GlassEffectLocalSmoothing();
        std::vector<R::ResolvedGlass> own;
        if (scene.progress && container) throw std::invalid_argument("GlassLayers: a container at a progress (MaterializeEffectField)");
        for (const GlassShape& shape : scene.shapes)
            own.push_back(scene.progress   ? R::ResolveGlassMixed(shape.configuration, *scene.progress)
                          : scene.mix      ? R::ResolveGlassMix(shape.configuration, *scene.mix)
                          : scene.adapting ? R::ResolveGlassAdapting(shape.configuration, *scene.adapting)
                          : scene.rollover ? R::ResolveGlassRollover(shape.configuration, *scene.rollover)
                          : !scene.subvariants.empty() ? R::ResolveGlassSubvariants(shape.configuration, scene.subvariants)
                                           : R::ResolveGlass(shape.configuration));
        const R::ResolvedGlass& glass = own[0];
        if ((scene.progress || scene.mix) && !AsksForBlur(glass)) {
            Reset();
            shapes.clear();
            host = parent = &under;
            key = scene;
            built = true;
            return;
        }
        // A highlight group at opacity 0 (a mix's end, or a recipe's DisableHighlights) draws nothing: no highlight layer. A glass without its foreground
        // effects has none in its recipe.
        const bool lit = (scene.shapes[0].configuration.Options & R::GlassOptionExcludeForegroundEffects) == 0 && !HighlightHidden(glass);
        GlassHighlightLayer highlight;
        if (lit) highlight = GlassHighlightLayerOf(glass, smoothing);
        const std::vector<std::vector<std::size_t>> matched = GlassTintShapes(glass, scene.shapes);
        for (const std::vector<std::size_t>& m : matched)
            if (m.size() > 1)
                throw std::logic_error("NOT VERIFIED: a tint element over two shapes or more (the gradient's SDF layer draws a field), TintGradientField, TintGroup26B131.md");

        std::vector<GlassTintLayers> tinted;
        std::vector<std::size_t> tintedShape;
        for (std::size_t k = 0; k < matched.size(); ++k)
            if (!matched[k].empty()) tinted.push_back(GlassTintLayersOf(glass, k, smoothing)), tintedShape.push_back(matched[k][0]);
        const std::optional<GlassContourLayer> around = GlassContourLayerOf(glass, smoothing);
        const std::optional<GlassForegroundLayer> second = GlassForegroundLayerOf(glass, smoothing);

        // A glass that grows is resolved again at every size: its layers stay and only what they hold is set, or the ones that go would have every
        // backdrop of the window capture again.
        bool stays = g != nullptr && parent == &under && glassElements.size() == scene.shapes.size() && key.shapes.size() == scene.shapes.size() &&
                     tints.size() == tinted.size() && (h->Superlayer() != nullptr) == lit && (contour != nullptr) == around.has_value() && (lens != nullptr) == second.has_value();
        for (std::size_t i = 0; stays && i < scene.shapes.size(); ++i) stays = !key.shapes[i].field && !scene.shapes[i].field;
        for (std::size_t i = 0; stays && i < tinted.size(); ++i) stays = (tints[i].fill != nullptr) == tinted[i].fills && tints[i].shape == tintedShape[i];
        shapes.clear();
        for (const R::ResolvedGlass& r : own) shapes.push_back(r.Shape);
        if (!stays) {
            Reset();
            Make(under, index, scene.shapes.size(), tinted, tintedShape, around.has_value(), second.has_value(), lit);
        }

        const auto element = [&](Layer& l, std::size_t i) {
            Render::SdfElement sdfElement;
            if (const std::optional<Render::PathFieldImage>& field = scene.shapes[i].field) {
                // The contents route: the image, contentsScale, the two distances, the mode; no corner, no ovalization.
                l.SetContentsScale(field->scale);
                l.SetContents(field->texture, field->width, field->height);
                sdfElement.mode = 1;
                sdfElement.zeroValueDistance = field->zero, sdfElement.oneValueDistance = field->one;
                l.SetSdfElement(sdfElement);
                return;
            }
            l.SetCornerCurve(static_cast<std::uint8_t>(shapes[i].CornerCurve));
            sdfElement.gradientOvalization = shapes[i].Ovalization;
            l.SetSdfElement(sdfElement);
        };

        Render::BackdropRecord record;
        record.flags = Render::BackdropRecord::kEnabled;
        // SDFLayer.updateSDFEffects: setTracksLuma for a style that adapts (and has an observer).
        if ((scene.shapes[0].configuration.Options & R::GlassOptionAdaptive) != 0) record.flags |= Render::BackdropRecord::kTracksLuma;
        record.marginWidth = static_cast<float>(R::BackgroundFilterSdfBackdropMargin(glass.Background));
        if (const Render::BackdropRecord& had = g->Fields().backdrop; !stays || had.flags != record.flags || had.marginWidth != record.marginWidth) g->SetBackdrop(record);
        auto background = Render::Filter::Make(Render::Filter::kGlassBackground);
        background->values = GlassFilterKeys(glass.GlassBackground);
        background->SetSourceSublayerName("sdf");
        g->SetFilters({background});
        F::SdfLayer field = GlassFieldLayerOf(glass);
        if (container) Material::SdfEffect::ApplySdfShapeSmoothing(smoothing, field);
        sdf->SetSdfLayer(field);
        for (std::size_t k = 0; k < tints.size(); ++k) {
            const GlassTintLayers& tint = tinted[k];
            TintGroup& t = tints[k];
            t.group->SetAllowsGroupBlending(tint.fills);
            element(*t.gradientElement, t.shape);
            t.gradient->SetSdfLayer(tint.gradientSdf);
            t.gradient->SetSdfGradient(tint.gradient);
            t.gradient->SetFilters({VibrantFilterOf(tint.gradientFilter)});
            if (t.fill) t.fill->SetSdfLayer(tint.fillSdf);
        }
        if (around) contour->SetSdfLayer(around->sdf), contour->SetOpacity(static_cast<float>(around->opacity));
        if (second) {
            auto foreground = Render::Filter::Make(Render::Filter::kGlassForeground);
            foreground->values = second->inputs;
            foreground->SetSourceSublayerName("sdf");
            lens->SetFilters({foreground});
            lensSdf->SetSdfLayer(second->field);
        }
        if (lit) h->SetSdfLayer(highlight.sdf), h->SetFilters({VibrantFilterOf(highlight.filter)}), h->SetGain(highlight.gain);
        for (std::size_t i = 0; i < scene.shapes.size(); ++i) {
            for (std::vector<Owned>* of : {&glassElements, &contourElements, &lensElements, &highlightElements})
                if (i < of->size()) element(*(*of)[i], i);
            for (TintGroup& t : tints)
                if (t.fill) element(*t.fillElements[i], i);
        }
        if (waveGroup) DressWave();
        parent = &under;
        key = scene;
        built = true;
    }

    //@own: the frames of every layer for the scene's shapes, in points under the parent (the shapes' x and y are device pixels over their scale), each set only where it differs
    void Place(const GlassScene& scene) {
        if (!g) return;   // a materialize whose glass is not drawn
        const double scale = scene.shapes[0].scale;
        const auto at = [&](const GlassShape& shape) { return std::array<double, 4> {shape.x / scale, shape.y / scale, shape.configuration.Width, shape.configuration.Height}; };
        // A contents element's rectangle is its image's: the path's bounding rectangle grown by the range's end, made integral.
        const auto elementAt = [&](const GlassShape& shape) {
            if (!shape.field) return at(shape);
            return std::array<double, 4> {shape.x / scale + shape.field->frame.x, shape.y / scale + shape.field->frame.y, shape.field->frame.width, shape.field->frame.height};
        };
        std::array<double, 4> first = at(scene.shapes[0]);
        double x = first[0], y = first[1], right = first[0] + first[2], bottom = first[1] + first[3];
        for (const GlassShape& shape : scene.shapes) {
            const std::array<double, 4> r = at(shape);
            x = std::min(x, r[0]), y = std::min(y, r[1]);
            right = std::max(right, r[0] + r[2]);
            bottom = std::max(bottom, r[1] + r[3]);
        }
        const double w = right - x, hh = bottom - y;
        const Render::Rect pb = parent->Fields().bounds;
        const double gw = pb.w, gh = pb.h;
        for (Layer* l : {g.get(), sdf.get(), h.get(), hSubset.get()}) PlaceLike(*l, x, y, w, hh);
        if (contour) PlaceLike(*contour, x, y, w, hh), PlaceLike(*contourSubset, x, y, w, hh);
        if (lens) PlaceLike(*lens, x, y, w, hh), PlaceLike(*lensSdf, x, y, w, hh);
        for (TintGroup& t : tints) {
            PlaceLike(*t.group, 0.0, 0.0, gw, gh);
            for (Layer* l : {t.gradient.get(), t.gradientSubset.get(), t.fill.get(), t.fillSubset.get()})
                if (l != nullptr) PlaceLike(*l, x, y, w, hh);
            const std::array<double, 4> r = elementAt(scene.shapes[t.shape]);
            PlaceElement(*t.gradientElement, r[0], r[1], r[2], r[3], shapes[t.shape].CornerRadius);
        }
        for (std::size_t i = 0; i < scene.shapes.size(); ++i) {
            const std::array<double, 4> r = at(scene.shapes[i]), e = elementAt(scene.shapes[i]);
            const double radius = shapes[i].CornerRadius;
            PlaceElement(*glassElements[i], e[0], e[1], e[2], e[3], radius);
            PlaceElement(*highlightElements[i], e[0], e[1], e[2], e[3], radius);
            if (i < contourElements.size()) PlaceElement(*contourElements[i], e[0], e[1], e[2], e[3], radius);
            if (i < lensElements.size()) PlaceElement(*lensElements[i], e[0], e[1], e[2], e[3], radius);
            for (TintGroup& t : tints)
                if (t.fill) PlaceElement(*t.fillElements[i], e[0], e[1], e[2], e[3], radius);
            if (scene.shapes[i].rotation != 0.0 || glassElements[i]->Fields().transform[0] != 1.0) {
                TurnElement(*glassElements[i], scene.shapes[i].rotation);
                TurnElement(*highlightElements[i], scene.shapes[i].rotation);
                if (i < contourElements.size()) TurnElement(*contourElements[i], scene.shapes[i].rotation);
                if (i < lensElements.size()) TurnElement(*lensElements[i], scene.shapes[i].rotation);
                for (TintGroup& t : tints)
                    if (t.fill) TurnElement(*t.fillElements[i], scene.shapes[i].rotation);
            }
            if (i < contents.size() && contents[i]) {
                const Render::LayerFields& f = contents[i]->Fields();
                if (f.bounds.x != 0.0 || f.bounds.y != 0.0 || f.bounds.w != r[2] || f.bounds.h != r[3]) contents[i]->SetBounds({0.0, 0.0, r[2], r[3]});
                if (f.position[0] != r[0] + r[2] * 0.5 || f.position[1] != r[1] + r[3] * 0.5) contents[i]->SetPosition(r[0] + r[2] * 0.5, r[1] + r[3] * 0.5);
            }
        }
        key = scene;
        PlaceWave(scene, x, y, w, hh);
    }

    // The wave's layers: a GroupLayer of blend 0 at the wave's opacity holding the pass-through group, whose
    // `@0` is the wave's layer: its contents the drawable over the shape's bounds, compositingFilter plusL (raw blend 27), gain 1
    // (the mask's update passes 1.0), and as mask a CASDFLayer filling white over the elements of every shape: its filter is (0, 0), the subset
    // the highlight and the contour have (makeSDFSubset, KeyFillHighlightLayer26B131.md). In the content step, over the contour gradient.
    //@re D DesignLibrary sub_195EB4B40
    void PlaceWave(const GlassScene& scene, double x, double y, double w, double hh) {
        if (!scene.wave || scene.wave->texture == nullptr) {
            if (waveGroup) waveGroup->RemoveFromSuperlayer();
            waveElements.clear(), waveSubset.reset(), waveMask.reset(), wave.reset(), waveGroup.reset();
            return;
        }
        if (!waveGroup) {
            for (Owned* l : {&waveGroup, &wave, &waveMask, &waveSubset}) *l = std::make_unique<Layer>();
            wave->SetName("@0");
            wave->SetCompositingFilter(Render::Filter::Make(Render::Filter::kPlusL));
            for (std::size_t i = 0; i < shapes.size(); ++i) waveSubset->AddSublayer(waveElements.emplace_back(std::make_unique<Layer>()).get());
            DressWave();
            waveMask->AddSublayer(waveSubset.get());
            wave->SetMask(waveMask.get());
            waveGroup->AddSublayer(wave.get());
            Layer* below = contour ? contour.get() : !tints.empty() ? tints.back().group.get() : g.get();
            const std::vector<Layer*>& list = host->Sublayers();
            const auto at = std::find(list.begin(), list.end(), below);
            host->InsertSublayer(waveGroup.get(), static_cast<std::size_t>(at - list.begin()) + 1);
        }
        for (Layer* l : {waveGroup.get(), wave.get(), waveMask.get(), waveSubset.get()}) PlaceLike(*l, x, y, w, hh);
        for (std::size_t i = 0; i < waveElements.size() && i < scene.shapes.size(); ++i) {
            const GlassShape& shape = scene.shapes[i];
            PlaceElement(*waveElements[i], shape.x / shape.scale, shape.y / shape.scale, shape.configuration.Width, shape.configuration.Height, shapes[i].CornerRadius);
        }
        if (std::abs(waveGroup->Fields().opacity / 255.0 - scene.wave->opacity) > 0.5 / 255.0) waveGroup->SetOpacity(static_cast<float>(scene.wave->opacity));
        wave->SetContents(scene.wave->texture, scene.wave->width, scene.wave->height);
    }
};

//@own: no layers until the first Update
GlassLayers::GlassLayers() : impl_(std::make_unique<Impl>()) {}

//@own: the layers leave their parent with it
GlassLayers::~GlassLayers() = default;

//@own: the scene's layers made or changed under `parent`; resolved again when a shape's recipe, scale or the shapes' number or spacing changed, else only the frames that moved are set
void GlassLayers::Update(Render::LayerContext&, Layer& parent, const GlassScene& scene) {
    if (scene.shapes.empty()) throw std::invalid_argument("GlassLayers::Update: a scene without a shape");
    Impl& d = *impl_;
    if (!d.Matches(scene) || d.parent != &parent) {
        std::size_t index = parent.Sublayers().size();
        if (d.built && d.g && d.parent == &parent) {
            const std::vector<Layer*>& list = d.parent->Sublayers();
            const Layer* first = d.g.get();
            const auto at = std::find(list.begin(), list.end(), first);
            if (at != list.end()) index = static_cast<std::size_t>(at - list.begin());
        }
        const GlassScene previous = d.key;
        const bool wasBuilt = d.built;
        Layer* oldParent = d.parent;
        try {
            d.built = false;
            d.Build(parent, index, scene);
        } catch (...) {
            d.built = wasBuilt, d.key = previous, d.parent = oldParent;
            throw;
        }
    }
    d.Place(scene);
}

//@own: whether the backdrop layer is there
bool GlassLayers::Drawn() const {
    return impl_->built && impl_->g != nullptr;
}

//@own: the backdrop layer
Layer& GlassLayers::Root() {
    if (!impl_->built || !impl_->g) throw std::logic_error("GlassLayers::Root: no Update yet, or a materialize whose glass is not drawn");
    return *impl_->g;
}

//@own: the item's content layer over the glass, made on first use and put after the highlight
Layer& GlassLayers::ContentOf(std::size_t item) {
    Impl& d = *impl_;
    if (!d.built || item >= d.key.shapes.size()) throw std::out_of_range("GlassLayers::ContentOf: no such item");
    if (d.contents.size() <= item) d.contents.resize(d.key.shapes.size());
    if (!d.contents[item]) {
        d.contents[item] = std::make_unique<Layer>();
        d.host->AddSublayer(d.contents[item].get());
        const GlassShape& shape = d.key.shapes[item];
        const double w = shape.configuration.Width, h = shape.configuration.Height;
        d.contents[item]->SetBounds({0.0, 0.0, w, h});
        d.contents[item]->SetPosition(shape.x / shape.scale + w * 0.5, shape.y / shape.scale + h * 0.5);
    }
    return *d.contents[item];
}

} // namespace Glassier::Components
