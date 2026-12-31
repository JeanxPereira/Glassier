#pragma once

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>

// glassEffect(_:in:) on the Runtime (Element::GlassEffect): a glass as large as the view it is on, behind it, drawn and grouped as a glass button's is
// (GlassButtonScene.h). The view is the glass's content: it takes the scheme the glass adapted to, and goes and comes with the glass.
//
// Open seams: GlassEffectContentShape (the glass takes a press where the view or its glass's frame is, not its shape), GlassEffectNested (a glass
// inside another's content is drawn over it, not joined to it).
namespace Glassier::Components {

// What a glass effect's leaf keeps for the host of its scene, besides its GlassButtonDrawing.
struct GlassEffectDrawing {
    std::shared_ptr<GlassButtonMotion> motion;                    // the flex and the glow of an interactive one
    std::function<void(std::optional<Appearance>)> adapted;       // told the scheme the glass is drawn in; none for one that does not adapt
    std::shared_ptr<const int> mark;                              // its content ends in the list at the leaf of this mark
};

// What a glass that is not a button keeps between descriptions.
struct GlassPress {
    std::shared_ptr<GlassButtonMotion> motion = std::make_shared<GlassButtonMotion>();
    std::shared_ptr<const int> mark = std::make_shared<const int>(0);
    bool operator==(const GlassPress&) const = default;
};

// The leaf that ends a glass effect's content in the draw list: it draws nothing, and its payload is the mark.
inline constexpr const char* GlassEffectEndKind = "GlassEffectEnd";

} // namespace Glassier::Components
