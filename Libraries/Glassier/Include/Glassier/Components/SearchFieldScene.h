#pragma once

#include <Glassier/Components/GlassButtonScene.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/LabelMeasure.h>
#include <Glassier/Components/SearchField.h>
#include <Glassier/Components/SliderScene.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// The bridge from a Runtime search field to pixels (M3 Stage 8), Glassier's own: a Graph's draw list of search fields turned into
// what the window draws (SearchFieldParts, read in SearchField.h): the background's glass composed by GlassLayers, the .quinary
// fill over it, then AppKit's parts over that: the search button's symbol, the placeholder (or the text) and the cancel button's
// symbol. What the bridge decides that AppKit's and SwiftUI's rendering would decide is named in `seams`:
//   HostingRootPlacement  the root's placement in the body is the caller's `origin` (the Runtime's own seam).
//   PixelSnapping         the glass is placed unrounded; the text and the symbols at whole pixels.
//   CapsuleCorner         the fill's continuous capsule is filled with circular corners.
//   SearchSymbolPlacement the symbol is centred in its button's frame (how NSButtonCell places its image is not read).
//   SymbolDraw            a symbol whose outline is not in the painter's directory is not drawn.
// A toolbar's symbols (medium weight, 0.23, at the medium size) are mixed at the mutator's (1.276, 0.23) row
// (Symbol::MediumMediumScalars); elsewhere at the regular row, as the glass button's label symbol.
//   LabelRaster           the placeholder is shaped and rasterized as the glass button's label is (GlassButtonScene.h).
//   SearchFieldPlaceholderWeight  the placeholder's font is asked for weight 0.23 (_fontWithPreferredWeight:, AppKit
//                         0x18a735aa4, a descriptor with the family and the weight trait); which wght coordinate CoreText
//                         matches for it is not read: it is drawn with the body's regular coordinates.
//   GlassDiffusionRecipe  the environment's GlassDiffusionKey reaches the field's drawing but not the recipe.
// A part whose colour is not read (SearchFieldPart::color nullopt) is not drawn; its seam is SearchField.h's.
namespace Glassier::Components {

// A part drawn over the glass, in body points.
struct SearchFieldOverlay {
    SearchFieldPart::Kind kind = SearchFieldPart::Kind::Fill;
    Rect frame;
    double cornerRadius = 0.0;
    Color color;
    double opacity = 1.0;
    std::string text;   // the placeholder or the text; the symbol's name
    double pointSize = 0.0;
    SymbolWeight weight = SymbolWeight::Regular; // the symbol's weight; the placeholder's font weight
    std::optional<ContainerBounds> container = {};   // what cuts it, as the field's glass
    bool mirrored = false;                           // from right to left: a text ends at its frame's right edge
};

struct SearchFieldScene {
    std::vector<GlassShape> glass;
    std::vector<SearchFieldOverlay> overlays;
    std::vector<Rect> frames;  // each field's frame in body points
    std::vector<std::string> seams;
};

// The scene of `list`'s search fields, the root placed at `origin` (body points) in a body of `scale` device pixels per point.
SearchFieldScene SearchFieldSceneOf(Runtime::DrawSpan list, Point origin, double scale);

} // namespace Glassier::Components
