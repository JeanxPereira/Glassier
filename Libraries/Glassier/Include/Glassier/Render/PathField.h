#pragma once

// The image of an SDF element in the contents mode: what SwiftUI's SDFLayer.update(shape:) has RenderBox draw for a path that is no
// rounded rectangle (Glassier-Evidence Notes/QuartzCore/SdfPathElement26B131.md 3, Notes/RenderBox/DistanceFilterField26B131.md). The
// rectangle, the scale, the two distances and the texel encoding are the ones read; the distance itself is exact, where RenderBox's
// passes (outside the corpus) blur the drawn path.
#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Render/Contents.h>
#include <Glassier/Types.h>

#include <array>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Render {

// The element's rectangle: the path's bounding rectangle grown by `hi` on every side, then made integral (CGRectInset, CGRectIntegral).
::Glassier::Rect PathFieldFrame(std::span<const Material::PathSegment> path, double hi);

// The path as line segments (x0, y0, x1, y1), each subpath closed, its cubics cut so that no chord is further than a hundredth of a
// pixel from its curve at `scale`. Not `closed`, a subpath ends where its last segment does.
std::vector<std::array<float, 4>> FlattenPath(std::span<const Material::PathSegment> path, double scale, bool closed = true);

// What of the lines, one after another, lies between two fractions of their whole length.
std::vector<std::array<float, 4>> TrimLines(std::span<const std::array<float, 4>> lines, double start, double end);

// What a dash leaves of the lines, each run of joined lines begun at the pattern's start: its lengths are drawn and left out in turn, `phase` is how far into
// it a run begins, and an odd number of them goes round twice. A drawn length of none is a dot's (its lines are a thousandth long). The lines as they are
// for a pattern of no length, or one too fine to be seen.
std::vector<std::array<float, 4>> DashLines(std::span<const std::array<float, 4>> lines, std::span<const double> dash, double phase);

// The lines of whole outlines with each that closes begun inside its first line, so that no end is where it closes.
std::vector<std::array<float, 4>> JoinedLines(std::vector<std::array<float, 4>> lines);

// The edge of what the segments fill by the non-zero rule: cut where they cross, and only the pieces with the filled side on one side and
// the empty one on the other. Shapes laid over one another (a glyph's contours: an 8 of two rings) have edges inside the fill, which
// are no edge of the shape.
std::vector<std::array<float, 4>> OutlineOf(std::span<const std::array<float, 4>> segments);

// The winding number of the segments about a point (the non-zero rule fills where it is not 0).
int PathWinding(std::span<const std::array<float, 4>> segments, ::Glassier::Point point);

// What a contents element takes: the texture and its texels, the element's rectangle in the path's points, contentsScale and the two
// distances (contentsZeroValueDistance = hi, contentsOneValueDistance = lo).
struct PathFieldImage {
    Texture* texture = nullptr;
    int width = 0, height = 0;
    ::Glassier::Rect frame;
    double scale = 1.0;
    float zero = 0.0f, one = 0.0f;
};

// A stroke along a path: its width in points, its ends round or cut square, the part of the path's length it takes, and the dash that part is cut by.
struct PathStroke {
    double width = 0.0;
    bool round = true;
    double start = 0.0, end = 1.0;
    std::vector<double> dash = {};
    double dashPhase = 0.0;
    bool operator==(const PathStroke&) const = default;
};

// The colours an image is given in place of white, at places from 0 to 1 that do not go back: along the line from `from` to `to`, or, radial, about `from`
// between two radii. Beyond the ends they are the first's and the last's; between two they are mixed premultiplied.
struct PathPaint {
    struct Stop {
        ::Glassier::Color color;
        double at = 0.0;
        bool operator==(const Stop&) const = default;
    };
    bool radial = false;
    ::Glassier::Point from, to;
    double startRadius = 0.0, endRadius = 0.0;
    std::vector<Stop> stops;
    bool operator==(const PathPaint&) const = default;
};

class PathField {
public:
    explicit PathField(Context& context);
    ~PathField();
    // The image of `path` (points) for the range lo..hi at `scale` pixels per point, RGBA16Float; made again only when one of them
    // changes. None and *error on a failure, or for a path of no area.
    std::optional<PathFieldImage> Set(std::span<const Material::PathSegment> path, float lo, float hi, double scale, std::string* error);
    // The path's coverage (premultiplied white, the edge over one texel) in an image of the path's bounding rectangle grown by a
    // point and made integral: a layer's mask. With a paint, in its colours.
    std::optional<PathFieldImage> SetCoverage(std::span<const Material::PathSegment> path, double scale, std::string* error, const PathPaint& paint = {});
    // The window server's rim about the path (premultiplied white: the layer's multiply colour gives it its colour), and a stroke
    // inside its edge.
    std::optional<PathFieldImage> SetRim(std::span<const Material::PathSegment> path, double width, bool soft, double scale, std::string* error);
    std::optional<PathFieldImage> SetInnerStroke(std::span<const Material::PathSegment> path, double width, double scale, std::string* error);
    // A stroke about the path, premultiplied white or in the paint's colours; none, with an *error, where nothing of the path is left.
    std::optional<PathFieldImage> SetStroke(std::span<const Material::PathSegment> path, const PathStroke& stroke, double scale, std::string* error,
                                            const PathPaint& paint = {});

private:
    std::optional<PathFieldImage> Make(std::span<const Material::PathSegment> path, float lo, float hi, double scale, unsigned coverage, double grow,
                                       std::string* error, const PathStroke& stroke = {}, const PathPaint& paint = {});
    std::unique_ptr<Contents> contents_;
    unsigned coverage_ = 0;
    std::vector<Material::PathSegment> path_;
    float lo_ = 0.0f, hi_ = 0.0f;
    double scale_ = 0.0;
    PathStroke stroke_;
    PathPaint paint_;
    std::optional<PathFieldImage> image_;
};

} // namespace Glassier::Render
