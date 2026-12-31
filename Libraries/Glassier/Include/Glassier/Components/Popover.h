#pragma once

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/PopoverPath.h>
#include <Glassier/Render/PathField.h>
#include <Glassier/Types.h>

#include <memory>
#include <optional>
#include <string>

// NSPopover's chrome on macOS 27: where the popover goes about what it points at, its glass in the popover's shape, and the spring
// its window comes and goes on. Notes: AppKit\Popover26B131.md, AppKit\PopoverContentInset26B131.md, CoreUI\PopoverPathGeometry26B131.md.
namespace Glassier::Components {

// A popover as it is placed. Points, y down, in the space of the rectangles given.
struct PopoverPlacement {
    Rect frame;                       // the window: the content and the arrow's margin about it
    Material::PopoverEdge edge;       // the side the arrow is on, None when no side has room (the popover centred)
    double position = 0.0;            // the arrow's centre along its side, as Material::PopoverPath takes it
    Point pivot;                      // what the window scales about, in the frame: the anchor point, the centre without an arrow
    Rect Content() const;
};

// _NSPopoverGetPositionOnScreen: the frame touches the positioning rectangle on the preferred edge when it fits, then on the opposite
// one, in the confined region and then the whole visible frame, then on the two perpendicular ones the same way; along the edge it is
// centred on the rectangle and slid into the region. `preferred` is the side of the popover the arrow is on (Left: the popover is to
// the right of the rectangle).
PopoverPlacement PlacePopover(Rect positioning, Size content, Material::PopoverEdge preferred, Rect confined, Rect visible);

// _NSWindowTransformAnimation types 18 and 19: the window's scale and alpha `seconds` after it was ordered in or out.
struct PopoverMotion {
    double scale = 1.0, alpha = 1.0;
    bool done = true;
};
PopoverMotion PopoverShowMotion(double seconds, bool reduceMotion = false);
PopoverMotion PopoverCloseMotion(double seconds, bool reduceMotion = false);

// NSPopoverFrame's glass: variant 21 (cartouchePopover) with an arrow, the regular glass without, adaptive, in the popover's path.
GlassShape PopoverGlass(const PopoverPlacement& placement, Appearance appearance, double scale, const Render::PathFieldImage& field);

// The popover window's shadow (type 2, the popover's: -[_NSPopoverWindow shadowOptions]) for its shape: the shape under the record's
// Gaussian, moved down by its offset, in an image of the frame and the margins about it, in pixels. The record's rim and inner rim are
// PopoverLayers' own layers, inside the frame.
struct PopoverShadow {
    Image image;
    Margins marginPx;
};
PopoverShadow PopoverShadowOf(const PopoverPlacement& placement, Appearance appearance, ActiveState state, double scale);

// The popover's layers over a picture of what is behind it: the picture, the glass and the content, cut to the popover's shape.
class PopoverLayers {
public:
    static std::unique_ptr<PopoverLayers> Create(Render::Context& context);
    // An empty backdrop leaves the glass over what the tree has under it, and nothing is masked: the popover in its window's own tree.
    // `content` is the caller's layer for the content rectangle (placement.Content() moved to the frame's origin), or none.
    bool Update(Render::LayerContext& layers, const PopoverPlacement& placement, const Image& backdrop, const std::string& key, Appearance appearance,
                double scale, Render::Layer* content, std::optional<double> now, std::string* error, ActiveState state = ActiveState::Active);
    Render::Layer& Root() { return root_; }
    // The scheme the glass adapted to, for the content.
    std::optional<Appearance> Adapted() const { return glass_.Adapted(); }
    bool Adapting() const { return glass_.Adapting(); }
    std::optional<double> AdaptationDue() const { return glass_.AdaptationDue(); }

private:
    explicit PopoverLayers(Render::Context& context);
    Render::Layer root_, body_, mask_, rim_, border_;
    ContentsLayer behind_;
    GlassGroupLayer glass_;
    Render::PathField field_, coverage_, rimField_, borderField_;
};

} // namespace Glassier::Components
