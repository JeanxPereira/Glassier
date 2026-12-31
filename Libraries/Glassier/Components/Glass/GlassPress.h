#pragma once

// An interactive glass behind views that take the pointer themselves: its leaf, the mark that ends what is on it in the draw list, and the
// gesture that tells it their presses. What is between the leaf and the mark is the glass's content: it goes with the flex, as it does with the
// glass while that comes and goes (Notes: SwiftUICore\FlexGeometry26B131.md, the geometry effect on the entry's item views).
#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/GlassEffect.h>
#include <Glassier/Runtime/Gesture.h>

#include <functional>
#include <memory>
#include <optional>

namespace Glassier::Components {

// The glass's drawing in the environment of the view that is being described.
std::shared_ptr<const GlassButtonDrawing> GlassPressDrawing(const GlassPress& press, const Glass& glass, const ButtonBorderShape& shape,
                                                            std::function<void(std::optional<Appearance>)> adapted = {});
// The glass, as large as it is proposed.
Runtime::Element GlassPressLeaf(std::shared_ptr<const GlassButtonDrawing> drawing);
// The end of what is on it, which draws nothing.
Runtime::Element GlassPressEnd(const GlassPress& press);
// To go along with the gestures of a view on the glass, whose corner is at `offset` in the glass.
Runtime::Gesture GlassPressGesture(std::shared_ptr<GlassButtonMotion> motion, std::shared_ptr<const GlassButtonDrawing> drawing, Point offset = {});

} // namespace Glassier::Components
