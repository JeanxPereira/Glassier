#include <Glassier/Symbol/Glyph.h>

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <string>

using namespace Glassier;
using namespace Glassier::Symbol;

namespace {

PathCommand Command(char letter, std::vector<double> values) { return {letter, std::move(values)}; }

OutlinePath PathOf(std::vector<PathCommand> commands) {
    OutlinePath path;
    path.commands = std::move(commands);
    return path;
}

// A rectangle as the four lines of a path; `reversed` flips its winding.
GlyphPath Box(double x0, double y0, double x1, double y1, bool reversed = false) {
    GlyphPath path;
    path.kinds = {ElementKind::Move, ElementKind::Line, ElementKind::Line, ElementKind::Line, ElementKind::Close};
    if (!reversed) {
        path.points = {{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}};
    } else {
        path.points = {{x0, y0}, {x0, y1}, {x1, y1}, {x1, y0}};
    }
    return path;
}

GlyphPath Join(GlyphPath a, const GlyphPath& b) {
    a.kinds.insert(a.kinds.end(), b.kinds.begin(), b.kinds.end());
    a.points.insert(a.points.end(), b.points.begin(), b.points.end());
    return a;
}

// A glyph whose content box is `size` points square with the canvas at its top-left, for drawing tests.
GlyphLayout BoxLayout(double size) {
    GlyphLayout layout;
    layout.content = {size, size};
    return layout;
}

} // namespace

// Notes/CoreUI/SymbolGlyph.md: the mixing runs on CGPath points, so S is a cubic whose first control mirrors the previous cubic's
// second control about the current point, T likewise for quads, H and V are lines, and a close returns to the start of the subpath.
TEST_CASE("glyph: S, T, H, V and Z become the move, line, quad, cubic and close elements") {
    GlyphPath path;
    std::string error;
    REQUIRE_MESSAGE(Normalize(PathOf({Command('M', {1, 1}), Command('C', {2, 2, 3, 2, 4, 1}), Command('S', {6, 0, 7, 1}), Command('H', {9}),
                                      Command('V', {5}), Command('Q', {10, 6, 11, 5}), Command('T', {13, 5}), Command('Z', {}),
                                      Command('S', {3, 3, 4, 4})}),
                              &path, &error),
                    error);
    const std::vector<ElementKind> expected = {ElementKind::Move, ElementKind::Cubic, ElementKind::Cubic, ElementKind::Line, ElementKind::Line,
                                               ElementKind::Quad, ElementKind::Quad, ElementKind::Close, ElementKind::Cubic};
    CHECK(path.kinds == expected);
    REQUIRE(path.points.size() == 1 + 3 + 3 + 1 + 1 + 2 + 2 + 3);
    // The S after the C: control 1 = 2 * (4, 1) - (3, 2) = (5, 0).
    CHECK(path.points[4].x == 5.0);
    CHECK(path.points[4].y == 0.0);
    // H keeps y, V keeps x.
    CHECK(path.points[7].x == 9.0);
    CHECK(path.points[7].y == 1.0);
    CHECK(path.points[8].x == 9.0);
    CHECK(path.points[8].y == 5.0);
    // The T after the Q: control = 2 * (11, 5) - (10, 6) = (12, 4).
    CHECK(path.points[11].x == 12.0);
    CHECK(path.points[11].y == 4.0);
    // After the close the current point is the start (1, 1) and no cubic precedes, so the S's first control is that point.
    CHECK(path.points[13].x == 1.0);
    CHECK(path.points[13].y == 1.0);
}

TEST_CASE("glyph: a command with the wrong number of values or an unknown letter fails") {
    GlyphPath path;
    std::string error;
    CHECK_FALSE(Normalize(PathOf({Command('M', {1})}), &path, &error));
    CHECK_FALSE(error.empty());
    CHECK_FALSE(Normalize(PathOf({Command('X', {1, 2})}), &path, &error));
}

// P' = scale * (P_reg + sU * (P_ul - P_reg) + sB * (P_bk - P_reg)), by hand: x = 2 * (10 - 3 + 1.5) = 17, y = 2 * (20 - 6 + 3) = 34.
TEST_CASE("glyph: the mix is the scaled weighted sum of the three masters' points") {
    GlyphPath regular, ultralight, black, mixed;
    regular.kinds = ultralight.kinds = black.kinds = {ElementKind::Move};
    regular.points = {{10.0, 20.0}};
    ultralight.points = {{4.0, 8.0}};
    black.points = {{16.0, 32.0}};
    std::string error;
    REQUIRE_MESSAGE(Mix(regular, ultralight, black, {2.0, 0.5, 0.25}, &mixed, &error), error);
    REQUIRE(mixed.points.size() == 1);
    CHECK(mixed.points[0].x == 17.0);
    CHECK(mixed.points[0].y == 34.0);
    // With both scalars 0 the regular point is only scaled.
    REQUIRE(Mix(regular, ultralight, black, {1.5, 0.0, 0.0}, &mixed, &error));
    CHECK(mixed.points[0].x == 15.0);
    CHECK(mixed.points[0].y == 30.0);
}

TEST_CASE("glyph: masters that disagree in elements are refused") {
    GlyphPath regular, other, mixed;
    regular.kinds = {ElementKind::Move, ElementKind::Line};
    regular.points = {{0, 0}, {1, 1}};
    other.kinds = {ElementKind::Move, ElementKind::Quad};
    other.points = {{0, 0}, {1, 1}, {2, 2}};
    std::string error;
    CHECK_FALSE(Mix(regular, regular, other, LargeRegularScalars, &mixed, &error));
    CHECK_FALSE(error.empty());
}

namespace {

// One master with the numbers of Notes/CoreUI/SymbolGlyph.md: viewBox, TLV 1018 baseline and capline, the inset words.
OutlineMaster Master(int weight, double width, double height, float baseline, std::uint32_t rightBits) {
    OutlineMaster master;
    master.glyphWeight = weight;
    master.viewBox[2] = width;
    master.viewBox[3] = height;
    master.metrics.standardPointSize = 13;
    master.metrics.baseline = baseline;
    master.metrics.capline = 9.1596698760986328f;
    master.metrics.insetLeft = std::bit_cast<float>(0x3f637ff8u);
    master.metrics.insetBottom = std::bit_cast<float>(0x3f638000u);
    master.metrics.insetRight = std::bit_cast<float>(rightBits);
    master.metrics.insetTop = std::bit_cast<float>(0x3f638000u);
    OutlineGroup group;
    OutlinePath path;
    path.commands = {Command('M', {0, 0}), Command('L', {width, 0}), Command('L', {width, height}), Command('Z', {})};
    group.paths.push_back(path);
    master.groups.push_back(group);
    return master;
}

SymbolOutline GlobeMasters() {
    SymbolOutline outline;
    outline.name = "globe";
    outline.masters.push_back(Master(1, 9.680171, 9.673823, 0.25390613079071045f, 0x3f6379d5u));
    outline.masters.push_back(Master(4, 10.25146, 10.245112, 0.53955048322677612f, 0x3f63865du));
    outline.masters.push_back(Master(9, 10.917963, 10.917963, 0.8759760856628418f, 0x3f63a058u));
    return outline;
}

} // namespace

// The numbers of the note's "Glyph numbers: globe, large": canvas, insets, baseline and cap height of the mix at 1.647 and weight 0.
TEST_CASE("glyph: the mixed metrics of the globe at large, regular are the note's") {
    MixedGlyph glyph;
    std::string error;
    REQUIRE_MESSAGE(MixGlyph(GlobeMasters(), LargeRegularScalars, &glyph, &error), error);
    CHECK(glyph.canvasWidth == doctest::Approx(16.5362131807).epsilon(1e-9));
    CHECK(glyph.canvasHeight == doctest::Approx(16.5257580247).epsilon(1e-9));
    CHECK(glyph.insetTop == doctest::Approx(1.46364257812).epsilon(1e-8));
    CHECK(glyph.insetLeft == doctest::Approx(1.46364179277).epsilon(1e-8));
    CHECK(glyph.insetBottom == doctest::Approx(1.46364257812).epsilon(1e-8));
    CHECK(glyph.insetRight == doctest::Approx(1.46368603841).epsilon(1e-8));
    CHECK(glyph.baseline == doctest::Approx(3.6778216040077).epsilon(1e-9));
    CHECK(glyph.capline == doctest::Approx(9.1596698760986).epsilon(1e-9));
    CHECK(glyph.referencePointSize == 13.0);
    REQUIRE(glyph.layers.size() == 1);
    CHECK_FALSE(glyph.layers[0].clearBehind);
}

// Image.LayoutMetrics (baselineOffset, capHeight, content, alignment origin): (4, 9, 19 x 19, (1, 1)) at scale 1 and (3.5, 9, 20 x 20, (1.5, 1.5)) at scale 2.
TEST_CASE("glyph: the layout metrics at 1x and 2x are the note's") {
    MixedGlyph glyph;
    std::string error;
    REQUIRE_MESSAGE(MixGlyph(GlobeMasters(), LargeRegularScalars, &glyph, &error), error);
    const GlyphLayout one = LayoutGlyph(glyph, 1.0, 1.0);
    CHECK(one.baselineOffset == 4.0);
    CHECK(one.capHeight == 9.0);
    CHECK(one.content.width == 19.0);
    CHECK(one.content.height == 19.0);
    CHECK(one.alignmentOrigin.x == 1.0);
    CHECK(one.alignmentOrigin.y == 1.0);
    CHECK(one.alignmentSize.width == 17.0);
    CHECK(one.alignmentSize.height == 17.0);
    const GlyphLayout two = LayoutGlyph(glyph, 2.0, 1.0);
    CHECK(two.baselineOffset == 3.5);
    CHECK(two.capHeight == 9.0);
    CHECK(two.content.width == 20.0);
    CHECK(two.content.height == 20.0);
    CHECK(two.alignmentOrigin.x == 1.5);
    CHECK(two.alignmentOrigin.y == 1.5);
    CHECK(two.alignmentSize.width == 17.0);
}

// Fill is non-zero winding: a square drawn inside a second one of the same winding stays filled, one of opposite winding is a hole.
TEST_CASE("glyph raster: non-zero winding, opposite windings cancel and equal ones fill") {
    MixedGlyph filled, ring;
    GlyphLayer layer;
    layer.path = Join(Box(0, 0, 8, 8), Box(2, 2, 6, 6));
    filled.layers.push_back(layer);
    layer.path = Join(Box(0, 0, 8, 8), Box(2, 2, 6, 6, true));
    ring.layers.push_back(layer);
    const Color white{1, 1, 1, 1};
    const Image solid = RasterizeGlyph(filled, BoxLayout(8.0), 1.0, white);
    const Image hole = RasterizeGlyph(ring, BoxLayout(8.0), 1.0, white);
    REQUIRE(solid.width == 8);
    REQUIRE(hole.height == 8);
    CHECK(solid.Pixel(4, 4)[3] == 1.0f);
    CHECK(hole.Pixel(4, 4)[3] == 0.0f);
    CHECK(hole.Pixel(1, 1)[3] == 1.0f);
    CHECK(hole.Pixel(7, 7)[3] == 1.0f);
}

// The y axis points down: a band along the top of the canvas lands in the top rows, with whole-pixel edges at exact coverage and a
// half pixel at half coverage.
TEST_CASE("glyph raster: y is down and a half-covered pixel has half coverage") {
    MixedGlyph glyph;
    GlyphLayer layer;
    layer.path = Box(0, 0, 8, 1.5);
    glyph.layers.push_back(layer);
    const Image image = RasterizeGlyph(glyph, BoxLayout(8.0), 1.0, {1, 1, 1, 1});
    CHECK(image.Pixel(3, 0)[3] == 1.0f);
    CHECK(image.Pixel(3, 1)[3] == doctest::Approx(0.5f).epsilon(0.01));
    CHECK(image.Pixel(3, 2)[3] == 0.0f);
    CHECK(image.Pixel(3, 7)[3] == 0.0f);
    // Premultiplied colour: white at coverage c has every channel c.
    CHECK(image.Pixel(3, 1)[0] == image.Pixel(3, 1)[3]);
}

// A clear-behind layer erases what lies under its coverage (the Copy of the clear colour) before it is drawn, so at a tint alpha of
// 0.5 the pixels it covers end at 0.5 where a plain layer over them would give 0.75.
TEST_CASE("glyph raster: a clear-behind layer erases under itself, a plain layer composites over") {
    MixedGlyph clearing, plain;
    GlyphLayer base;
    base.path = Box(0, 0, 8, 8);
    GlyphLayer top;
    top.path = Box(2, 2, 6, 6);
    clearing.layers = {base, top};
    clearing.layers[1].clearBehind = true;
    plain.layers = {base, top};
    const Color half{0, 0, 1, 0.5f};
    const Image erased = RasterizeGlyph(clearing, BoxLayout(8.0), 1.0, half);
    const Image over = RasterizeGlyph(plain, BoxLayout(8.0), 1.0, half);
    CHECK(erased.Pixel(4, 4)[3] == doctest::Approx(0.5f));
    CHECK(over.Pixel(4, 4)[3] == doctest::Approx(0.75f));
    CHECK(erased.Pixel(0, 0)[3] == doctest::Approx(0.5f));
    CHECK(erased.Pixel(4, 4)[2] == doctest::Approx(0.5f));  // premultiplied blue
}

// The canvas is placed at the layout's canvas origin in device pixels.
TEST_CASE("glyph raster: the canvas origin offsets the fill") {
    MixedGlyph glyph;
    GlyphLayer layer;
    layer.path = Box(0, 0, 2, 2);
    glyph.layers.push_back(layer);
    GlyphLayout layout = BoxLayout(8.0);
    layout.canvasOrigin = {3.0, 1.0};
    const Image image = RasterizeGlyph(glyph, layout, 1.0, {1, 1, 1, 1});
    CHECK(image.Pixel(3, 1)[3] == 1.0f);
    CHECK(image.Pixel(4, 2)[3] == 1.0f);
    CHECK(image.Pixel(2, 1)[3] == 0.0f);
    CHECK(image.Pixel(3, 0)[3] == 0.0f);
    CHECK(image.Pixel(5, 3)[3] == 0.0f);
}

TEST_CASE("RasterizeGlyph: at another point size the layers shrink with the layout") {
    // A square that fills the canvas: its raster fills the content whatever the ratio.
    Glassier::Symbol::MixedGlyph glyph;
    using Glassier::Symbol::ElementKind;
    Glassier::Symbol::GlyphLayer layer;
    layer.path.kinds = {ElementKind::Move, ElementKind::Line, ElementKind::Line, ElementKind::Line, ElementKind::Close};
    layer.path.points = {{0.0, 0.0}, {20.0, 0.0}, {20.0, 20.0}, {0.0, 20.0}};
    glyph.layers.push_back(layer);
    glyph.canvasWidth = glyph.canvasHeight = 20.0;
    glyph.referencePointSize = 13.0;
    for (const double ratio : {1.0, 0.5, 2.0}) {
        CAPTURE(ratio);
        const Glassier::Image image =
            Glassier::Symbol::RasterizeGlyph(glyph, Glassier::Symbol::LayoutGlyph(glyph, 1.0, ratio), 1.0, {1.0f, 1.0f, 1.0f, 1.0f});
        REQUIRE(image.width == static_cast<int>(20.0 * ratio));
        float covered = 0.0f;
        for (std::size_t i = 3; i < image.rgba.size(); i += 4) covered += image.rgba[i];
        CHECK(covered == static_cast<float>(image.width * image.height));
    }
    // The same square in half the canvas covers a quarter of the content.
    for (Glassier::Point& p : glyph.layers[0].path.points) p = {p.x * 0.5, p.y * 0.5};
    const Glassier::Image quarter = Glassier::Symbol::RasterizeGlyph(glyph, Glassier::Symbol::LayoutGlyph(glyph, 1.0, 0.5), 1.0, {1.0f, 1.0f, 1.0f, 1.0f});
    float covered = 0.0f;
    for (std::size_t i = 3; i < quarter.rgba.size(); i += 4) covered += quarter.rgba[i];
    CHECK(covered == 25.0f);
}
