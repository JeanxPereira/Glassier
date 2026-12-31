#pragma once

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Button.h>
#include <Glassier/Components/GlassEffectContainer.h>
#include <Glassier/Runtime/View.h>

#include <utility>
#include <vector>

// SwiftUI's toolbar as macOS 27.2.1 builds it (26B131). Notes: SwiftUICore\ToolbarPlatter26B131.md.
//
// ToolbarView.body (0x19a69cf4c) is
//
//   GlassEffectContainer(spacing: nil) { HStack(alignment: .center, spacing: 8) { the platters } }   // 0x19a69f84c
//       .styleContext(.toolbar)
//       .environment(\.controlContext, [.bar, .glass])
//       .controlSize(.extraLarge)
//       .buttonBorderShape(.capsule)
//       .searchFieldStyle(ToolbarControlGroupSearchFieldStyle())
//
// and each section of the group is a ToolbarPlatterView (body 0x19a69d93c):
//
//   HStack(alignment: .center, spacing: 0) { each subview with glassGroupContext = (isFirst, isLast) }
//       .glassEffect(Glass.regular.interactive(true).tint(ToolbarItemTint), in: Capsule(style: .continuous))
//
// One glass capsule behind the group's items. Nothing in a glass button's path reads glassGroupContext (DesignLibrary's only
// reader is MacSegmentedControlItem), so the items keep their own glass, which the container unites with the platter's.
//
// What Glassier cannot do: the Runtime has no background modifier, so the platter is not a view behind the items. A group is
// its HStack between two zero-size markers, and ToolbarPlatters turns the draw list into the same list with one glass leaf per
// group appended (seam PlatterFrame: the platter's frame is the union of the items' frames).
namespace Glassier::Components {

// The draw item kinds of a group's two markers.
inline constexpr const char* ToolbarGroupBeginKind = "ToolbarGroupBegin";
inline constexpr const char* ToolbarGroupEndKind = "ToolbarGroupEnd";

// What a group's marker carries: the group and what its platter's glass resolves from the environment.
struct ToolbarGroupDrawing {
    std::shared_ptr<const int> tag;
    std::optional<GlassContainerScope> container;
    ControlSize controlSize = ControlSize::ExtraLarge;
    Appearance appearance = Appearance::Light;
    GlassDiffusion diffusion = GlassDiffusionKey::DefaultValue();
    std::shared_ptr<GlassButtonMotion> motion;   // the platter's
};

// ToolbarView.body over the groups' elements.
Runtime::Element Toolbar(std::vector<Runtime::Element> groups);

// A ToolbarPlatterView over the group's items.
Runtime::Element ToolbarGroup(std::vector<Runtime::Element> items);

//@own: groups as variadic arguments
template <class... C>
Runtime::Element Toolbar(C&&... groups) {
    return Toolbar(std::vector<Runtime::Element>{Runtime::Element(std::forward<C>(groups))...});
}

//@own: items as variadic arguments
template <class... C>
Runtime::Element ToolbarGroup(C&&... items) {
    return ToolbarGroup(std::vector<Runtime::Element>{Runtime::Element(std::forward<C>(items))...});
}

// The draw list with the platters of its groups appended after every other item, one capsule glass (a GlassButtonKind item of a
// GlassButtonDrawing with `platter` set) over the union of each group's items. The items keep their indices, and so do the hits
// of GlassButtonSceneOf; the platters' follow. A list without a group is returned as it is.
Runtime::DrawList ToolbarPlatters(const Runtime::DrawList& list);

} // namespace Glassier::Components
