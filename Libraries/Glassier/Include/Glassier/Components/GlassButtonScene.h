#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassContainerPlan.h>
#include <Glassier/Components/GlassFlexGeometry.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Material/Glow.h>
#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <filesystem>
#include <list>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The bridge from the Runtime to the glass (M3 Stage 6.4), Glassier's own: a Graph's draw list of glass buttons turned into the
// glass shapes (one group per GlassEffectContainer, a lone glass for a button outside any), and the parts the button draws
// over its glass (the interaction fill, the label, the symbol), placed in the body. What the bridge decides that SwiftUI's
// hosting and rendering would decide is named in `seams`:
//   HostingRootPlacement  the root's placement in the body is the caller's `origin` (the Runtime's own seam).
//   PixelSnapping         frames are taken in points times the scale, unrounded for the glass and rounded to whole pixels
//                         for the label (how SwiftUI snaps a placement to the pixel grid is unread, as for the template's
//                         content).
//   FillCorner            the interaction fill's continuous corner is drawn as a circular arc of the shape's radius (the
//                         continuous curve of SwiftUI's path is not read; ButtonTracker's hit test takes the same arc).
//   LabelRaster           the label is shaped and rasterized as the template's text is (the body description at the label's
//                         point size), its baseline the line cell's ascent below the label's top.
// And, where a button carries a flex (GlassFlexGeometry.h, which has the others):
//   FlexContentRaster     the entry's content (the label, the symbol) is under the same geometry effect as the glass
//                         (GlassFlexInteractionStateModifier wraps the entry's item views); here it is its picture at rest under
//                         the matrix. How RenderBox rasterizes the scaled text is not read.
//   FlexEllipticalCorners a stretch makes the path's corners elliptical (FixedRoundedRect kind 1); the glass takes the smaller
//                         corner radius.
//   FlexEllipse           the circle's path is an ellipse; under a stretch the glass is the capsule of the transformed bounds.
// And, where a button has a glow to draw (Material/Glow, Material/Glow/GlowTreeLayers.h, whose seams GlowShadowCoverage and
// GlowClipCoverage are not read: the painter gives them the stand-ins named below):
//   GlowFlexPlacement     the glow's position is in the view's rest space (the pointer in the glass part's frame at rest) and is
//                         drawn in the flexed glass's own space, its origin the flexed shape's top-left; whether the overlay is
//                         under the flex's matrix is the open item of FlexGlow26B131 ("whether the glow reaches a glass entry's
//                         flex"), so a lifted glass moves it by the half of its growth.
namespace Glassier::Components {

// One button of the scene: where it is (body points), its shape, for the host's pointer. `glassFrame` is the glass part's frame
// (the flex's view: the border shape's frame, the circle's square) at rest and `flex` the settings the glass's interactive bit
// gives it (none when disabled); the host drives a GlassFlexState from them.
struct GlassButtonHit {
    std::size_t index = 0;              // the button's place in the draw list's buttons
    Rect frame;
    BorderShape shape = BorderShape::Capsule;
    ControlSize controlSize = ControlSize::Regular;
    Rect glassFrame;
    std::optional<GlassFlexSettings> flex;
    std::optional<double> cornerRadius = {};   // a rounded rectangle's of the glass's own
};

// A button's border shape under its flex: the frame the matrix of GlassFlexPathMatrix gives its path, and the corner radius a
// single-radius element takes (SetRoundedCorners), `elliptical` when the corners are no longer circular (kind 1, or the circle
// not a circle): the seams FlexEllipticalCorners and FlexEllipse.
struct GlassButtonFlexedShape {
    Rect frame;
    double cornerRadius = 0.0;
    bool elliptical = false;
};

// The shape of `frame` (the button's glass part frame, any space) under `flex`; the frame itself and its radius at the identity.
GlassButtonFlexedShape GlassButtonFlexedShapeOf(BorderShape shape, ControlSize controlSize, const Rect& frame, const GlassFlexTransform& flex,
                                                std::optional<double> radius = {});

// The shapes the host composes together: a container's (a container step with its spacing), or a lone button's (a lone glass).
struct GlassButtonGroup {
    std::vector<GlassShape> shapes;
    std::vector<std::size_t> buttons;   // the buttons the shapes belong to, in order
    bool container = false;
    std::optional<double> spacing;
    std::optional<double> progress = {};   // a glass that materializes: its weight against its identity glass
    std::vector<std::pair<std::size_t, std::size_t>> joined = {};   // the other buttons of a union: each with the shape it is in
};

// A part drawn over the glass, in body points.
struct GlassButtonOverlay {
    GlassButtonPart::Kind kind = GlassButtonPart::Kind::Label;
    Rect frame;
    BorderShape shape = BorderShape::Capsule;
    double cornerRadius = 0.0;
    Color color;
    std::string text;              // a label's title
    std::optional<std::string> symbol;
    Symbol::GlyphScalars symbolScalars = Symbol::MediumRegularScalars;
    std::vector<SymbolChange> changes = {};   // the replaces that lead to the symbol
    double pointSize = 13.0;
    Appearance appearance = Appearance::Light;
    std::optional<ContainerBounds> container = {};   // what cuts it, as the button's glass
    bool mirrored = false;                           // from right to left: a label ends at its frame's right edge
    std::size_t button = 0;
    std::optional<GlassContentEffect> effect = {};   // the content of a glass that comes or goes, about `centre`
    Point centre = {};
    Point shift = {};                                // what carries it after that
    GlassFlexMatrix flex = {};     // a label's and a symbol's way with its glass's flex, and its platter's, in body points
};

// The glow of a button over its composed glass: where its shape is (the group and the place in it), the glass's size in points and
// its corner radius under the flex (the clip is that rounded rectangle), the glow's values (updateGlow's output, the position in the
// glass part's rest space) and the colour scheme.
struct GlassButtonGlow {
    std::size_t button = 0;
    std::size_t group = 0;
    std::size_t shape = 0;
    Material::Glow::GlowValues values;
    bool dark = false;
    Size size;
    double cornerRadius = 0.0;
};

struct GlassButtonScene {
    std::vector<GlassButtonGroup> groups;
    std::vector<GlassButtonOverlay> overlays;
    std::vector<GlassButtonHit> hits;
    std::vector<GlassButtonGlow> glows;  // the buttons whose glow draws something, in button order
    std::vector<std::string> seams;
};

// The scene of `list`'s glass buttons, the root placed at `origin` (body points) in a body of `scale` device pixels per point.
// `flex` holds, by button index, the transform of the button's flex (GlassFlexState::Transform); a button without one, or at the
// identity, is drawn as it was, bit for bit. Otherwise its glass shape is the frame under the flex's matrix
// (GlassButtonFlexedShapeOf) and its content goes with it, as what is on a platter goes with the platter's (seam FlexContentRaster). `glow` holds, by
// button index, the values of the button's GlowState; a button without one, or with both opacities not positive (FlexEffectModifier's
// overlay needs one), has no glow in the scene. `adapted` holds, by button index, the scheme the button's glass adapted to
// (GlassButtonLayers::Adapted): what is drawn on the glass resolves under it (Resolved.foregroundEnvironment), the glass's own
// configuration keeps the environment's.
GlassButtonScene GlassButtonSceneOf(Runtime::DrawSpan list, Point origin, double scale,
                                    std::span<const GlassFlexTransform> flex = {},
                                    std::span<const Material::Glow::GlowValues> glow = {},
                                    std::span<const std::optional<Appearance>> adapted = {});

// A group's shapes take what the recipe reads of all of them together: their metrics and their tints.
void ResolveGroup(GlassButtonGroup& group, bool metrics = true);

// Whether a shape's glass is drawn (ResolveGlass leaves the glass's inputs non-empty), and the seams its recipe reached.
struct GlassGate {
    bool drawn = false;
    std::vector<std::string> seams;
};

// The painters' question of the recipe, Glassier's own: ResolveGlass's answer for a configuration, asked once and kept. The key
// is every field of the configuration ResolveGlass reads (variant, appearance, size, tint, tint table with its tags and
// headroom, corner radius and curve, diffusion, metrics), compared bit for bit; past kCapacity the least recently used is
// dropped. One thread only.
class GlassGateCache {
public:
    static constexpr std::size_t kCapacity = 16;

    const GlassGate& Of(const Material::Recipe::GlassConfiguration& configuration);
    std::size_t Resolutions() const;   // ResolveGlass calls made so far
    std::size_t Size() const;          // configurations kept

private:
    struct Entry {
        Material::Recipe::GlassConfiguration configuration;
        GlassGate gate;
    };
    std::list<Entry> entries_;
    std::size_t resolutions_ = 0;
};

} // namespace Glassier::Components
