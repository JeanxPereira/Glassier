#pragma once

// An icon's drawing as its SVG file says it, read to a tree of shapes with everything they refer to, in the drawing's own units.

#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Types.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Glassier::Icon {

// x' = a x + c y + e, y' = b x + d y + f.
struct Affine {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    Point operator()(Point p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
    double Determinant() const { return a * d - b * c; }
};
// `inner` first, then `outer`.
Affine operator*(const Affine& outer, const Affine& inner);
std::optional<Affine> Inverse(const Affine& of);

struct ArtSubpath {
    std::vector<Material::PathSegment> segments;   // the first is a Move
    bool closed{};
};
using ArtPath = std::vector<ArtSubpath>;

struct ArtGradient {
    struct Stop {
        double at{};
        Color color;
    };
    bool radial{};
    Affine toUser;                       // the gradient's place in the shape's units
    Point from, to;                      // of a linear one
    Point middle, focus;                 // of a radial one
    double radius{};
    int spread = 0;                      // beyond its ends: 0 the end colours, 1 back and forth, 2 over again
    std::vector<Stop> stops;             // in order
};

// A picture laid again and again: a cell in the shape's units, and a place of it, from 0 to 1, to one of the picture.
struct ArtPattern {
    Affine toCell, toPicture;
    std::size_t picture{};
};

struct ArtPaint {
    enum class Kind { None, Solid, Gradient, Pattern } kind = Kind::None;
    Color color;
    std::shared_ptr<const ArtGradient> gradient;
    std::shared_ptr<const ArtPattern> pattern;
};

struct ArtStroke {
    enum class Cap { Butt, Round, Square } cap = Cap::Butt;
    enum class Join { Miter, Round, Bevel } join = Join::Miter;
    double width = 1.0, miterLimit = 4.0, dashPhase{};
    std::vector<double> dash;
};

struct ArtNode;

struct ArtMask {
    std::vector<ArtNode> nodes;
    bool luminance{};                    // its light, rather than where it is
    std::optional<std::array<Point, 2>> region;   // in the drawing's units
};

// The filters an export writes: a colour, one picture over another, a blur.
struct ArtFilter {
    struct Step {
        enum class Kind { Flood, Over, Blur } kind{};
        int in = -1, under = -1;         // 0 the drawing, 1 its alpha, 2 and on the steps' results; -1 nothing
        Color color;
        double deviation{};
    };
    std::vector<Step> steps;
    std::optional<std::array<Point, 2>> region;
};

struct ArtNode {
    Affine place;                        // from its units to the drawing's
    ArtPath path;                        // a shape's; none of a group's
    bool evenOdd{};
    ArtPaint fill, strokeFill;
    ArtStroke stroke;
    std::optional<std::size_t> picture;  // drawn whole: `place` takes its pixels to the drawing's units
    Size pictureSize;                    // in its pixels
    std::vector<ArtNode> children;
    double opacity = 1.0;
    std::shared_ptr<const ArtMask> clip, mask;
    std::shared_ptr<const ArtFilter> filter;
};

struct VectorArt {
    Rect box;
    std::vector<ArtNode> nodes;
    std::vector<Image> pictures;
    std::vector<std::string> notes;      // what is left out
};

// The box the node's shapes fill, taken by `to`; none of an empty one. `painted`: of those alone that show.
struct Extent {
    double left = 1e300, top = 1e300, right = -1e300, bottom = -1e300;
    bool Empty() const { return !(right >= left && bottom >= top); }
    void Add(Point p);
};
void AddExtent(Extent& extent, const ArtNode& node, const Affine& to, bool painted);

// Null and *error when the text is no SVG drawing of a size. `displayP3`: its plain colours are Display P3's.
std::unique_ptr<VectorArt> ReadSvg(std::string_view text, bool displayP3, std::string* error);

// A path's outline as lines in pixels, each subpath closed.
std::vector<std::array<float, 4>> FilledOutline(const ArtPath& path, const Affine& to);
// A stroke's, every piece turning the same way, to be filled by the non-zero rule.
std::vector<std::array<float, 4>> StrokedOutline(const ArtPath& path, const ArtStroke& stroke, const Affine& to);

} // namespace Glassier::Icon
