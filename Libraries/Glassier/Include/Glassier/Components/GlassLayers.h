#pragma once

// The glass as layers on a Render::LayerContext (Glassier-Evidence Docs/Plans/2026-12-12-glassier-render-stage4-window.md,
// Task 8): the backdrop layer with the recipe's glassBackground over its "sdf" field, the tint group when the shape has a tint, the
// highlight's SDF layer over its elements, siblings under one parent in that order (KeyFillHighlightLayer26B131.md, The parent target;
// TintGroup26B131.md). Created on first use; an update changes only the fields that differ, so an unchanged scene commits nothing.
//
// What the scene builder takes that is not read, thrown as NOT VERIFIED where a draw would need it:
//   a tint of two shapes      a tint element whose shapeFilter meets two shapes or more ; one that meets one shape takes
//                             its gradient there and its fill over every shape
// The layers are in points under a parent in points; at a body scale other than 1 the renderer's device scale takes them to pixels (R15).
//
// The free functions below are the recipe's glass as a tree carries it (GlassLayerValues.cpp).
#include <Glassier/Material/KeyValueArray.h>
#include <Glassier/Material/SdfPadding.h>
#include <Glassier/Material/GlassMix.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Material/HighlightGroup.h>
#include <Glassier/Material/ColorMap.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Render/PathField.h>
#include <Glassier/Types.h>

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace Glassier::Components {

// The recipe's filter inputs as the key-value array the filters' render reads (CA::Render::copy_render_value): numbers as they
// are, a colour's RGB multiplied by its alpha, then the alpha; an absent colour and a sublayer name are absent keys.
Material::Filter::KeyValueArray GlassFilterKeys(const std::vector<Material::Recipe::FilterInput>& inputs);

// A recipe's group's colour matrix as the filter a layer takes.
std::shared_ptr<Render::Filter> VibrantFilterOf(const Material::SdfEffect::VibrantColorMatrixFilter& matrix);

// The bounds of the container a control is in (a scroll view, a clipped view), in the body's points, and their corners.
struct ContainerBounds {
    Rect frame;
    double cornerRadius = 0.0;
};

// One glass shape over a body: the recipe's configuration (its size in points), where the shape's top-left sits in the body
// (device pixels, the body's top-left the origin) and the body's scale (device pixels per point).
struct GlassShape {
    Material::Recipe::GlassConfiguration configuration;
    double x = 0.0, y = 0.0;
    double scale = 1.0;
    // The element turned about its middle by this many radians (a layer's transform, CATransform3DMakeRotation about z).
    double rotation = 0.0;
    // The _ShapeSet tags its path carries (GlassEffectAnimatedPathSet, +40): the bit of its tint in the container's table, 0
    // untinted; a lone tinted glass's is 1.
    std::uint64_t tintTags = 0;
    // The shape as a path that is no rounded rectangle (SDFLayer.update(shape:)'s contents route, SdfPathElement26B131.md): its field
    // image (Render::PathField over GlassPathFieldRange), whose rectangle is in points from the shape's top-left. The configuration's
    // size is the path's bounding rectangle; its corner radius is not read. Every SDF layer of the glass takes this one image, at the
    // Output style's range (SwiftUI makes one for each style at that style's range: seam PathFieldPerStyle).
    std::optional<Render::PathFieldImage> field = {};
    // What cuts the glass, which whoever orders its layer puts it under (CutLayers, LayerParts.h); GlassLayers itself does not read it.
    std::optional<ContainerBounds> container = {};
};

// The distances a glass's field image spans (SDFLayer.update(shape:)): lo = min(lower, 0) and hi = max(smoothness, upper) over the
// Output style's range, hi raised by 4 in a set of more than one element.
struct GlassFieldRange {
    float lo = 0.0f, hi = 0.0f;
};
GlassFieldRange GlassPathFieldRange(const Material::Recipe::GlassConfiguration& configuration, std::optional<double> spacing = std::nullopt,
                                    std::size_t elements = 1);

// Whether two configurations resolve alike (every field of GlassConfiguration).
bool SameGlassConfiguration(const Material::Recipe::GlassConfiguration& a, const Material::Recipe::GlassConfiguration& b);

// The SDFLayer record sdf_padding reads for the glass's field: the recipe's outputSDF layer, an Output effect whose minimum and
// maximum (+0x18, +0x1C) are the recipe's range (ExtentLower, ExtentUpper). See FieldPadding above for what it lacks.
Material::Filter::SdfLayer GlassFieldLayerOf(const Material::Recipe::ResolvedGlass& glass);

// The shape's key/fill highlight as the draw takes it: the recipe's SDFLayer.glassKeyFillHighlight through updateSDFEffects,
// configureLayer and SDFNode::apply (KeyFillHighlightLayer.h, KeyFillHighlight.h; the field flag of its owner, the
// highlight's own SDF layer of `elementCount` elements: false for one, true for two or more), its group's colour matrix
// reduced to compositing filter 780 (HighlightGroup.h: blend 43 and the Layer+88 record), and sdf_padding of the
// highlight's SDF layer (its record, `smoothing`, which SDFLayer.update(shape:) sets on every CASDFLayer of the shape: a
// lone effect's GlassEffectLocalSmoothing, a container's spacing; its effect offset). Throws std::logic_error where the
// readings stop: a group opacity other than 1, a blend mode, a backdrop-aware matrix, a layer that would not take
// prepare_layer's plain path.
// The highlight's CASDFLayer as a tree carries it: its SDF layer record (effect 8, the smoothing and the effect offset
// set) and the one vibrantColorMatrix filter its group puts on it (updateSDFEffects), with GlassHighlightOf's throws.
struct GlassHighlightLayer {
    Material::Filter::SdfLayer sdf;
    Material::SdfEffect::VibrantColorMatrixFilter filter;
    float gain = 1.0f;   // the group's, the highlight's brightness above white
};
GlassHighlightLayer GlassHighlightLayerOf(const Material::Recipe::ResolvedGlass& glass,
                                          const Material::SdfEffect::SdfShapeSmoothing& smoothing =
                                              Material::SdfEffect::GlassEffectLocalSmoothing());

// The tint element `element`'s layers as a tree carries them (makeSDFEffects, updateSDFEffects): the gradient's CASDFLayer
// (effect 3, `smoothing`; its Gradient goes on the layer through Render::Layer::SetSdfGradient), the backdrop-aware
// vibrantColorMatrix on it, and the destIn fill's CASDFLayer (effect 2: its colour at +0x18, its headroom at +0x28, the
// inset as its effect offset), with GlassTintOf's throws.
struct GlassTintLayers {
    Material::Tint::Gradient gradient;
    Material::Filter::SdfLayer gradientSdf;
    Material::SdfEffect::VibrantColorMatrixFilter gradientFilter;
    Material::Filter::SdfLayer fillSdf;
    std::array<float, 4> fillColor {};
    bool fills = false;   // false in a group that only passes through: the gradient alone
};
GlassTintLayers GlassTintLayersOf(const Material::Recipe::ResolvedGlass& glass, std::size_t element,
                                  const Material::SdfEffect::SdfShapeSmoothing& smoothing);
// The contour gradient of a recipe with layers bit 27 (GlassRecipe.cpp ContourContentLayers): the SDF layer of effect 4 as
// CASDFGradientContourEffect configureLayer: fills it, and its GroupLayer's opacity; none without it.
struct GlassContourLayer {
    Material::Filter::SdfLayer sdf;
    double opacity = 1.0;
};
std::optional<GlassContourLayer> GlassContourLayerOf(const Material::Recipe::ResolvedGlass& glass,
                                                     const Material::SdfEffect::SdfShapeSmoothing& smoothing);
// The second lens of a recipe with a backdrop lensing (the backdrop group of ContourContentLayers): the field its glassForeground
// samples, an Output effect over the lensing's range, and the filter's inputs; none for a nil lensing.
struct GlassForegroundLayer {
    Material::Filter::SdfLayer field;
    Material::Filter::KeyValueArray inputs;
};
std::optional<GlassForegroundLayer> GlassForegroundLayerOf(const Material::Recipe::ResolvedGlass& glass,
                                                           const Material::SdfEffect::SdfShapeSmoothing& smoothing);
// The Siri wave's mask: SDFLayer.color(white, inset 0) as a CASDFLayer with a CASDFFillEffect (setEffectOffset 0, setColor white) over
// the shape's elements (SwiftUICore updateSDFEffects case 9).
Material::Filter::SdfLayer GlassWaveMaskOf(const Material::SdfEffect::SdfShapeSmoothing& smoothing);
// The shapes each of the recipe's tint elements meets by its shapeFilter (TintShapeFilter), in the recipe's order; empty without a
// tint group.
std::vector<std::vector<std::size_t>> GlassTintShapes(const Material::Recipe::ResolvedGlass& glass, std::span<const GlassShape> shapes);
// Whether a container's shapes resolve to different filter inputs, range or scale, so each is composed alone (seam ContainerGlass).
bool GlassContainerDiffers(std::span<const GlassShape> shapes);

// What a GlassLayers shows: the shapes (one is a lone glass, two or more a container whose smoothness is `spacing`'s) in the parent's
// pixels.
struct GlassScene {
    std::vector<GlassShape> shapes;
    std::optional<double> spacing;
    // A lone glass materializing: the weight of the glass against its identity glass (ResolveGlassMixed, GlassMaterialAnimation26B131.md).
    // A glass that asks for no blur draws nothing (seam MaterializeNoBlur), a highlight group of opacity 0 is left out
    // (HighlightGroupHidden).
    std::optional<double> progress = {};
    // An adaptive glass on its way to its shapes' appearance from the other one: the weight of that appearance's glass
    // (ResolveGlassAdapting). Not with `progress`.
    std::optional<double> adapting = {};
    // The opacity of the whole, which GlassGroupLayer gives the layer that holds the glass: its layers composited, then faded as one. Each
    // faded apart, the dark ones go before what they darken and the glass turns white.
    double opacity = 1.0;
    // The Siri wave over the shapes (the composer's sub_195EB4B40 as SwiftUI realizes it): its drawable's texture over
    // the bounds of them all, in a group of the wave's opacity, blended plusL, masked by GlassWaveMaskOf over them.
    struct Wave {
        Render::Texture* texture = nullptr;
        int width = 0, height = 0;
        double opacity = 1.0;
    };
    std::optional<Wave> wave = {};
    // The glasses mixed from the identity glass by this much (ResolveGlassMix), as an app's _Glass.mix gives them; a container's all alike.
    std::optional<double> mix = {};
    // A Siri glass between its subvariants (ResolveGlassSubvariants), every shape alike; empty outside a change.
    std::vector<Material::Recipe::GlassSubvariantWeight> subvariants = {};
    // Glasses on their way under the focus of Apple TV: the weight of the rollover state's against the idle one's (ResolveGlassRollover).
    std::optional<double> rollover = {};
};

class GlassLayers {
public:
    GlassLayers();
    ~GlassLayers();
    GlassLayers(const GlassLayers&) = delete;
    GlassLayers& operator=(const GlassLayers&) = delete;

    // Brings the layers under `parent` (whose bounds origin is 0) to `scene`: made on first use or when a shape's recipe, the number
    // of shapes or the spacing changes (the old layers leave the parent), else only the geometry that differs is set.
    void Update(Render::LayerContext& context, Render::Layer& parent, const GlassScene& scene);
    // The glass's backdrop layer, the first of the layers Update puts under the parent.
    Render::Layer& Root();
    // Whether Root is there: an Update was made and its glass is drawn.
    bool Drawn() const;
    // The layer over the glass where the item's label or symbol goes: the item's shape rectangle, after the highlight.
    Render::Layer& ContentOf(std::size_t item);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Components
