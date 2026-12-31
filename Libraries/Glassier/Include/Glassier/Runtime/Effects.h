#pragma once

// The effects on what a view draws that are more than its opacity and its place: a shadow, filters of its colours, a blend mode, a mask, and a group.
// As SwiftUI has them each is on every leaf by itself, and a shadow of a stack is a shadow of each view in it; CompositingGroup makes one picture
// of the views first, and so does a mask. Notes: SwiftUICore\VisualModifiers26B131.md.
#include <Glassier/Runtime/DrawTransform.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace Glassier::Runtime {

struct DrawItem;

// How a view meets what is behind it.
enum class BlendMode : std::uint8_t {
    Normal, Multiply, Screen, Overlay, Darken, Lighten, ColorDodge, ColorBurn, SoftLight, HardLight, Difference, Exclusion, Hue, Saturation, Color, Luminosity,
    SourceAtop, DestinationOver, DestinationOut, PlusDarker, PlusLighter,
};

// Where the clips around a leaf leave it seen: their intersection, with the innermost one's corner radius.
struct DrawClip {
    Rect frame;
    double cornerRadius = 0.0;
    bool operator==(const DrawClip&) const = default;
};

// What is around a picture, from the inside: its blur and its transform, then the clip around those.
struct DrawSpace {
    std::optional<DrawTransform> transform = {};
    double blur = 0.0;
    std::optional<DrawClip> clip = {};
    bool Plain() const { return !transform && blur == 0.0 && !clip; }
    bool operator==(const DrawSpace&) const = default;
};

// A filter of the colours, by the amount its modifier has, or by a colour.
struct ColorFilter {
    enum class Kind : std::uint8_t { Saturation, Grayscale, Brightness, Contrast, HueRotation, Invert, Multiply };
    Kind kind = Kind::Saturation;
    double amount = 0.0;
    Color color{};
    bool operator==(const ColorFilter&) const = default;
};

struct ShadowEffect {
    Color color;
    double radius = 0.0;   // the deviation of the blur, in points
    double x = 0.0, y = 0.0;
    bool operator==(const ShadowEffect&) const = default;
};

// One effect around a leaf, and those around it. A leaf's points, its clip and its transform are those inside the innermost.
struct DrawEffect {
    // Nest only holds what is inside in another transform or clip. Group and Mask are of all the leaves in them as one picture; Extend is of all of them
    // too, cut at the frame, with its reflections beyond it.
    enum class Kind : std::uint8_t { Nest, Shadow, Filters, Blend, Group, Mask, Extend };
    Kind kind = Kind::Nest;
    std::uint64_t node = 0;
    ShadowEffect shadow = {};
    std::vector<ColorFilter> filters = {};   // the first is the innermost
    BlendMode blend = BlendMode::Normal;
    std::shared_ptr<const std::vector<DrawItem>> mask = {};   // what is drawn where this draws, by how much
    double opacity = 1.0;                    // of a picture of several leaves
    struct Reach {
        double top = 0.0, left = 0.0, bottom = 0.0, right = 0.0;
        bool operator==(const Reach&) const = default;
    } beyond = {};                           // how far an Extend goes past each side
    Rect frame{};                            // the view's it is of
    DrawSpace space = {};
    std::shared_ptr<const DrawEffect> around = {};
    bool Shared() const { return kind == Kind::Group || kind == Kind::Mask || kind == Kind::Extend; }
};

} // namespace Glassier::Runtime
