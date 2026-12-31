#pragma once

#include <Glassier/Types.h>

#include <cstdint>
#include <span>
#include <vector>

// A part of a symbol's stroke, as RenderBox draws a symbol on and off (RB::Path::ClipStroke): the layer is a filled outline, and its keyframes say
// where along the outline each side of the stroke has which progress. What of the outline lies within a range of the progress is kept, every
// cut closed by a round cap as wide as the stroke there.
namespace Glassier::Symbol {

struct GlyphPath;

// A CGPathClipStrokeKeyframe: two places on the outline, a subpath's index and the part of its length, with the progress of both.
struct StrokeKeyframe {
    static constexpr std::uint32_t Corner = 1, LineCap = 2, InvertJoined = 4, Bisection = 8;
    std::uint32_t flags{};
    float progress{}, d0{}, d1{};
};

// The `data-clipstroke-keyframes` of a path: the version 0, then four numbers a keyframe. False when it is not that.
bool ReadStrokeKeyframes(std::span<const double> values, std::vector<StrokeKeyframe>* keyframes);

// What CoreUI measures of a path to mix its keyframes (CUIVectorGlyphPathLengthData): each element's start on its subpath and its length.
struct PathLengths {
    struct Element {
        std::size_t subpath{};
        double begin{}, length{};
    };
    std::vector<Element> elements;
    std::vector<double> subpaths;
};
PathLengths MeasurePath(const GlyphPath& path);

// The keyframes of a mixed path from its masters': the progress mixed as the points are, each place through the element it lies on. Empty when
// the masters disagree.
std::vector<StrokeKeyframe> MixStrokeKeyframes(std::span<const StrokeKeyframe> regular, std::span<const StrokeKeyframe> ultralight,
                                               std::span<const StrokeKeyframe> black, const GlyphPath& regularPath, const GlyphPath& ultralightPath,
                                               const GlyphPath& blackPath, const GlyphPath& mixedPath, double ultralightWeight, double blackWeight);

// Whether ClipStroke takes these keyframes: some, with none at a corner, with a recorded cap or across two subpaths, which are not drawn
// (seam StrokeClipKinds).
bool StrokeClippable(const GlyphPath& path, std::span<const StrokeKeyframe> keyframes);

// The longest stroke's length in the path's units, the outline's length for the whole progress.
double StrokeLength(const GlyphPath& path, std::span<const StrokeKeyframe> keyframes);

// The path between two progresses, to fill non-zero. 0 to 1 is the path itself; subpaths without keyframes are kept whole.
GlyphPath ClipStroke(const GlyphPath& path, std::span<const StrokeKeyframe> keyframes, double begin, double end);

} // namespace Glassier::Symbol
