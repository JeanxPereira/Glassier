#pragma once

#include <Glassier/Components/GlassFlexMotion.h>
#include <Glassier/Material/RoundedCorners.h>
#include <Glassier/Types.h>

#include <optional>

// How the interactive flex reaches a glass entry's shape (SwiftUICore 26B131, Notes\SwiftUICore\FlexGeometry26B131.md).
//
// The flex's four numbers (GlassFlexTransform: scale x and y, translation x and y) are written into the entry's
// PlatformGlassInteractionState (GlassFlexInteractionStateModifier.ResolvedCoreInteraction.value's closure, 0x190c1b6fc: seven
// words, the scale, the translation, the hasEffect byte and the anchor, the fields of FlexStateModifier) and the container reads
// it back where it resolves its paths: GlassEffectContextResolvedData.resolvedPaths() (0x1911f3470) applies, to each path of the
// PathSet after the frame is final (the appearance's scale, the bridge layers), the matrix
//
//     translate(-a), scale(sx, sy), translate(+a), translate(tx, ty)      (CGAffineTransformConcat, in that order)
//     a = (frame.x + frame.width * anchor.x, frame.y + frame.height * anchor.y)       anchor (0.5, 0.5)
//
// through Path.applying(_:) (0x190d0dbbc). For the rounded rectangle and the capsule of a button (Path storage 2, a
// FixedRoundedRect) that calls FixedRoundedRect.applying(_:) (0x1912be978): the rectangle by CGRectApplyAffineTransform, the
// corner size by CGSizeApplyAffineTransform; where the two sizes differ by 0.001 or more the corners become elliptical (kind 1).
// An identity matrix returns the path as it is. The matrix is a whole frame's: the material, the highlight and the interaction
// fill's shape follow it; what the same modifier does to the entry's content is the host's (GlassButtonScene.h).
//
// Not covered (seams, named where taken):
//   InteractionStateAnimation  the state's own AnimatableAttribute (MakeAnimatableInteractionState.updateValue, 0x190bb782c)
//                              animates it under a transaction's animation; a pointer's flex has none.
//   FlexEllipticalCorners      kind 1: setRoundedCorners(from:) hands the corner size to CALayer.setCornerRadii and QuartzCore's
//                              read of unequal radii is not ported (RoundedCorners.h); the glass takes the smaller corner
//                              radius as one.
//   FlexEllipse                the circle's path is an ellipse (Path storage not read): the bounds are transformed and the glass
//                              is drawn as the capsule of them (the CircleGlass seam).
//   FlexKind2                  FixedRoundedRect kind 2 (four radii) is not read.
namespace Glassier::Components {

// A CGAffineTransform: x' = a x + c y + tx, y' = b x + d y + ty.
struct GlassFlexMatrix {
    double a = 1.0, b = 0.0, c = 0.0, d = 1.0, tx = 0.0, ty = 0.0;
};

// CGAffineTransformIsIdentity: the six numbers are exactly those of the identity.
bool GlassFlexMatrixIsIdentity(const GlassFlexMatrix& matrix);

// resolvedPaths' matrix for the flex transform of an entry whose path's frame is `frame`.
GlassFlexMatrix GlassFlexPathMatrix(const GlassFlexTransform& flex, const Rect& frame, Point anchor = {0.5, 0.5});

// CGRectApplyAffineTransform for a matrix without rotation (b and c zero): the bounds of the transformed rectangle.
Rect GlassFlexApplyToRect(const Rect& rect, const GlassFlexMatrix& matrix);

// FixedRoundedRect.applying(_:) for kinds 0 and 1: the path under the matrix, or nullopt where SwiftUI returns nil (a matrix with
// rotation). std::logic_error for kind 2 and above.
std::optional<Material::SdfEffect::FixedRoundedRect> GlassFlexApplyToRoundedRect(const Material::SdfEffect::FixedRoundedRect& path,
                                                                                 const GlassFlexMatrix& matrix);

} // namespace Glassier::Components
