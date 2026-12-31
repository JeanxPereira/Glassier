#pragma once

#include <Glassier/Components/GlassContainer.h>
#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

// A glass container's frame (GlassContainer::ContainerFrame) drawn by GlassLayers (M4 Stage 6): the frame's elements grouped into
// the container's Effects, each Effect composed over the body in turn.
//
// The grouping is read. A GlassEffectContainer's body is a ZStack of one _GlassEffectView per GlassContainer.Effect
// (Glassier-Evidence Notes\DesignLibrary\GlassTint.md): ResolvedStorage.Data.append(entry:storage:cache:) (SwiftUICore
// 0x190bb1764) walks the Effects made so far and appends the entry to the first whose DisplayMaterial.ID is == the entry's, else
// starts an Effect; each Effect has one Material, the display material of its first entry (MakeMaterial.updateValue
// 0x1911ef514), drawn over one SDF layer of its entries. DisplayMaterial.id (0x190bb47ac) is GlassID.init of the display
// material's glass, unless its storage holds key 0 (the end glass, then the ID's glass), and it adds the storage's key 1 (the start
// glass) and key 2 (a UInt32): a materializing entry (GlassMaterialize26B131.md: key 1 the start, key 0 the end, key 2
// Resolver+0xC8) is never in the Effect of a still one. So a frame mixing a materializing element with still neighbours is two
// Effects: the still ones through a container step (a lone one for one element), the materializing one through a materialize step at
// its progress, with its content effect and its scaled frame. Each Effect's backdrop is the body as the Effects before it left it
// (a ZStack's later layer captures what is beneath it).
//
// What the plan decides that SwiftUI would decide, and is not read, is a seam, named in GlassContainerPlan::seams on every
// frame it is taken:
//   EffectOrder            the ZStack's ForEach sorts the Effects by DisplayMaterial.ComparableID (0x190550058), unread: the
//                          Effects are drawn in the order Data.append made them (the resolver's entry order).
//   EffectGeneration       key 2's UInt32 (Resolver+0xC8) is unread: two materializing elements share an Effect when their
//                          glasses agree.
//   EffectGlassID          GlassID == (0x190bbae4c) is compared as the container's Entry.matches compares glasses (seam GlassID of
//                          GlassContainer.h): the variant ids and the smoothness option.
//   MaterializeEffectField an Effect of two materializing elements or more (one mixed glass over one field) is not one step:
//                          each element is drawn by a materialize step of its own, at the progress of the Effect's first entry,
//                          unfused.
//   EffectContent          the content of an element of a still Effect (its Appearance's opacity, blur and scale on the item's
//                          views) is the caller's: a container step draws glass only.
namespace Glassier::Components {

// The materialize of a glass entry at one frame (Glassier-Evidence Notes/DesignLibrary/GlassMaterialAnimation26B131.md,
// Notes/SwiftUICore/GlassAppearanceBlur26B131.md): the glass is the composite {G2: 1 - progress, G: progress} of the
// identity glass and the glass (Material::Recipe::ResolveGlassMixed), not faded or blurred; the entry's Appearance acts on
// the item's content only: its opacity, its blur (QuartzCore's gaussianBlur, the
// radius in points at the body's scale) and its scale about the content's centre. The glass shape's own scaled frame is
// the caller's (the shape given is drawn as it is).
struct GlassContentEffect {
    double opacity = 1.0;
    double blurRadius = 0.0;
    double scaleX = 1.0, scaleY = 1.0;
};
// The item's content: premultiplied RGBA floats at the body's scale, its top-left at (x, y) in body pixels.
struct GlassItemContent {
    const Image* image = nullptr;
    double x = 0.0, y = 0.0;
};

// One Effect of a frame: the frame's elements it holds, in order, and whether its Material (its first entry's display material)
// carries two glasses (DisplayMaterial.isForAnimation).
struct GlassContainerEffect {
    std::vector<std::size_t> elements;
    bool forAnimation = false;
};

// Whether two elements' display materials have == DisplayMaterial.IDs (key 0's glass, else the glass; key 1's glass; key 2).
bool GlassDisplayMaterialIDEquals(const GlassContainer::FrameElement& a, const GlassContainer::FrameElement& b);
// ResolvedStorage.Data.append over the frame's elements in order.
std::vector<GlassContainerEffect> GlassContainerEffectsOf(const GlassContainer::ContainerFrame& frame);

// How an Effect is drawn.
struct GlassContainerStep {
    enum class Kind : std::uint8_t { Lone, Container, Materialize };
    Kind kind = Kind::Lone;
    std::vector<std::size_t> elements;   // the frame's elements drawn, one per shape
    std::vector<GlassShape> shapes;      // each element's glass at its frame (GlassContainer::GlassShapesOf)
    std::optional<double> spacing;       // a container step's
    double progress = 1.0;               // a materialize step's: the weight of the glass against its identity glass
    GlassContentEffect effect;           // a materialize step's: the element's Appearance on its content
};

struct GlassContainerPlan {
    std::vector<GlassContainerStep> steps;
    std::vector<std::string> seams;
};

// The steps of `frame`, the container's top-left at `origin` (body points) in a body of `scale` device pixels per point, its
// spacing `spacing` (GlassEffectContainer(spacing:)). A still Effect of one element is a lone step, of more a container step; an
// Effect for animation is a materialize step of each element at the weight of the glass: the materialize's {start: 1 - p, end: p}
// is {G2: 1 - p, G: p} inserting and {G: 1 - p, G2: p} leaving.
GlassContainerPlan GlassContainerPlanOf(const GlassContainer::ContainerFrame& frame, Point origin, double scale,
                                        std::optional<double> spacing);

// What an element's item draws over its glass; a null image draws nothing.
using GlassContainerContent = std::function<GlassItemContent(const GlassContainer::FrameElement&)>;

} // namespace Glassier::Components
