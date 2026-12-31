#include <Glassier/Components/SymbolReplace.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace Glassier;
using namespace Glassier::Components;
using namespace Glassier::Symbol;

namespace {

// A bar 10 long and 2 thick, drawn from its left end to its right one.
GlyphPath Bar() {
    return {{ElementKind::Move, ElementKind::Line, ElementKind::Line, ElementKind::Line, ElementKind::Close}, {{0, 0}, {10, 0}, {10, 2}, {0, 2}}};
}
// Its outline is 24 long: (0,0) at 0, (10,0) at 10, (10,2) at 12, (0,2) at 22.
std::vector<StrokeKeyframe> FromTheLeft() { return {{0, 0.0f, 0.0f, 22.0f / 24.0f}, {0, 1.0f, 10.0f / 24.0f, 0.5f}}; }
// The same from its middle to both ends.
std::vector<StrokeKeyframe> FromTheMiddle() {
    return {{StrokeKeyframe::Bisection, 0.0f, 5.0f / 24.0f, 17.0f / 24.0f}, {0, 1.0f, 10.0f / 24.0f, 0.5f}, {0, 1.0f, 0.0f, 22.0f / 24.0f}};
}

struct Box {
    double left = 1e9, right = -1e9, top = 1e9, bottom = -1e9;
};
Box BoxOf(const GlyphPath& path) {
    Box box;
    for (const Point& p : path.points)
        box.left = std::min(box.left, p.x), box.right = std::max(box.right, p.x), box.top = std::min(box.top, p.y), box.bottom = std::max(box.bottom, p.y);
    return box;
}

SymbolDrawing Drawing(std::vector<GlyphLayer> layers) {
    MixedGlyph glyph;
    glyph.layers = std::move(layers), glyph.referencePointSize = 100.0;
    return MakeSymbolDrawing(std::move(glyph));
}
GlyphLayer StrokeLayer() {
    GlyphLayer layer;
    layer.path = Bar(), layer.stroke = FromTheLeft();
    return layer;
}
GlyphLayer PlainLayer(int group) {
    GlyphLayer layer;
    layer.path = Bar(), layer.motionGroup = group;
    return layer;
}

} // namespace

TEST_CASE("StrokeClip: a stroke drawn on ends in a round cap where the progress is, one drawn off begins with it") {
    const GlyphPath half = ClipStroke(Bar(), FromTheLeft(), 0.0, 0.5);
    CHECK(BoxOf(half).left == doctest::Approx(0.0));
    CHECK(BoxOf(half).right == doctest::Approx(6.0));   // the cut at 5 and the cap's radius
    CHECK(BoxOf(half).bottom == doctest::Approx(2.0));
    const Box off = BoxOf(ClipStroke(Bar(), FromTheLeft(), 0.75, 1.0));
    CHECK(off.left == doctest::Approx(6.5));
    CHECK(off.right == doctest::Approx(10.0));
    CHECK(ClipStroke(Bar(), FromTheLeft(), 0.0, 1.0).points.size() == Bar().points.size());
    CHECK(ClipStroke(Bar(), FromTheLeft(), 0.0, 0.0).kinds.empty());
    CHECK(ClipStroke(Bar(), FromTheLeft(), 1.0, 1.0).kinds.empty());
}

TEST_CASE("StrokeClip: a bisected stroke grows both ways from its middle") {
    const Box box = BoxOf(ClipStroke(Bar(), FromTheMiddle(), 0.0, 0.4));
    CHECK(box.left == doctest::Approx(2.0));
    CHECK(box.right == doctest::Approx(8.0));
}

TEST_CASE("StrokeClip: the stroke's length, and what is not taken") {
    CHECK(StrokeLength(Bar(), FromTheLeft()) == doctest::Approx(10.0));
    CHECK(StrokeClippable(Bar(), FromTheMiddle()));
    CHECK_FALSE(StrokeClippable(Bar(), {}));
    std::vector<StrokeKeyframe> corner = FromTheLeft();
    corner[1].flags = StrokeKeyframe::Corner;
    CHECK_FALSE(StrokeClippable(Bar(), corner));
    corner = FromTheLeft(), corner[1].d1 = 1.5f;   // a second subpath
    CHECK_FALSE(StrokeClippable(Bar(), corner));
}

TEST_CASE("StrokeClip: keyframes are read as they are written and mixed as the points they lie on") {
    std::vector<StrokeKeyframe> read;
    REQUIRE(ReadStrokeKeyframes(std::vector<double>{0, 8, 0, 0.75, 0.25, 0, 1, 0.5, 0.625}, &read));
    REQUIRE(read.size() == 2);
    CHECK(read[0].flags == StrokeKeyframe::Bisection);
    CHECK(read[1].progress == 1.0f);
    CHECK(read[1].d1 == 0.625f);
    CHECK_FALSE(ReadStrokeKeyframes(std::vector<double>{0, 8, 0, 0.75}, &read));
    CHECK_FALSE(ReadStrokeKeyframes({}, &read));
    // Half way to a bar twice as long: the ends stay the ends.
    GlyphPath longer = Bar(), mixed = Bar();
    longer.points[1].x = longer.points[2].x = 20.0, mixed.points[1].x = mixed.points[2].x = 15.0;
    const std::vector<StrokeKeyframe> far{{0, 0.0f, 0.0f, 42.0f / 44.0f}, {0, 1.0f, 20.0f / 44.0f, 0.5f}};
    const std::vector<StrokeKeyframe> between = MixStrokeKeyframes(FromTheLeft(), far, FromTheLeft(), Bar(), longer, Bar(), mixed, 0.5, 0.0);
    REQUIRE(between.size() == 2);
    CHECK(between[0].d1 * 34.0 == doctest::Approx(32.0));
    CHECK(between[1].d0 * 34.0 == doctest::Approx(15.0));
    CHECK(between[1].d1 * 34.0 == doctest::Approx(17.0));
}

TEST_CASE("SymbolReplace: the old symbol's strokes go, then the new one's come, and a plain layer goes through half its size") {
    const SymbolDrawing strokes = Drawing({PlainLayer(0), StrokeLayer()}), plain = Drawing({PlainLayer(0), PlainLayer(1)});
    CHECK(strokes.durations[0] == 0.0);
    CHECK(strokes.durations[1] > 0.13333334);
    const double off = std::max(0.25, strokes.durations[1] + 1.0 / 30.0);
    CHECK(SymbolReplaceDuration(strokes, plain) == doctest::Approx(off + 0.25));
    const SymbolDrawing* const both[] = {&strokes, &plain};
    const auto at = [&](double t) {
        const SymbolChange change[] = {{"strokes", t}};
        return SymbolReplaceStates(both, change).states;
    };
    CHECK(at(0.0)[0][0].scale == 1.0);
    CHECK(at(0.0)[1][0].opacity == 0.0);
    CHECK(at(0.1)[0][1].strokeBegin > 0.0);
    CHECK(at(0.1)[0][0].scale < 1.0);
    CHECK(at(off - 1e-6)[1][1].opacity == 0.0);
    const auto coming = at(off + 0.1);
    CHECK(coming[0][0].opacity == 0.0);
    CHECK(coming[0][1].opacity == 0.0);
    CHECK(coming[1][0].opacity == 1.0);
    CHECK(coming[1][0].scale > coming[1][1].scale);   // the last group ends last
    const auto over = at(off + 0.25);
    CHECK(over[0].empty());
    CHECK(over[1][0].scale == 1.0);
}

TEST_CASE("SymbolReplace: one that begins while another runs goes on beside it, from where that one is") {
    const SymbolDrawing a = Drawing({StrokeLayer()}), b = Drawing({StrokeLayer()});
    SymbolReplace replace;
    replace.Start("a", 1.0), replace.Start("b", 1.1);
    const SymbolDrawing* const all[] = {&a, &b, &a};
    const std::vector<SymbolChange> changes = replace.At(1.15);
    const auto states = SymbolReplaceStates(all, changes).states;
    CHECK(states[0][0].strokeBegin > 0.0);
    CHECK(states[1][0].strokeEnd == 0.0);    // not come yet
    CHECK(states[1][0].strokeBegin > 0.0);   // and going already
    CHECK(states[2][0].opacity == 0.0);
    replace.Advance(1.05 + SymbolReplaceLongest);
    REQUIRE(replace.At(4.0).size() == 1);
    CHECK(replace.At(4.0)[0].from == "b");
    replace.Advance(9.0);
    CHECK(replace.At(9.0).empty());
}

TEST_CASE("SymbolReplace: a pair that differs in a slash or a badge alone keeps the rest where it is") {
    using Kind = SymbolReplaceKind;
    const auto tagged = [](std::vector<std::string> tags, bool stroke = false) {
        GlyphLayer layer = stroke ? StrokeLayer() : PlainLayer(0);
        layer.tags = std::move(tags);
        return layer;
    };
    const SymbolDrawing bell = Drawing({tagged({"bell"})}), silent = Drawing({tagged({"bell"}), tagged({"_slash"}, true)});
    const SymbolDrawing more = Drawing({tagged({"bell"}), tagged({"_badge", "plus"})}), less = Drawing({tagged({"bell"}), tagged({"_badge", "minus"})});
    CHECK(SymbolReplaceKindOf(bell, silent) == Kind::AddSlash);
    CHECK(SymbolReplaceKindOf(silent, bell) == Kind::RemoveSlash);
    CHECK(SymbolReplaceKindOf(bell, more) == Kind::AddBadge);
    CHECK(SymbolReplaceKindOf(more, bell) == Kind::RemoveBadge);
    CHECK(SymbolReplaceKindOf(more, less) == Kind::ChangeBadge);
    CHECK(SymbolReplaceKindOf(more, more) == Kind::Plain);
    CHECK(SymbolReplaceKindOf(Drawing({tagged({"star"})}), silent) == Kind::Plain);
    CHECK(SymbolReplaceKindOf(Drawing({tagged({})}), Drawing({tagged({}), tagged({"_slash"})})) == Kind::Plain);
    CHECK(SymbolReplaceKindOf(bell, Drawing({tagged({"check"}, true)})) == Kind::Draw);

    const SymbolDrawing* const pair[] = {&bell, &silent};
    const auto at = [&](double t) {
        const SymbolChange change[] = {{"bell", t}};
        return SymbolReplaceStates(pair, change);
    };
    const SymbolReplaceFrame half = at(1.0 / 6.0);
    REQUIRE(half.joined.size() == 2);
    CHECK(half.joined[0].from == std::optional<std::size_t>(0));
    CHECK(half.joined[0].to == std::optional<std::size_t>(0));
    CHECK_FALSE(half.joined[1].from.has_value());
    CHECK(half.weight == doctest::Approx(0.5));
    CHECK(half.states[1][1].strokeEnd == doctest::Approx(0.54).epsilon(0.01));   // half the way to 1.08
    CHECK(half.states[1][1].opacity == 1.0);
    CHECK(at(0.7).joined.empty());
    CHECK(at(0.7).states[0].empty());
}
