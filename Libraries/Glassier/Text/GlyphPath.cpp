#include "GlyphPath.h"

#include "FontFaceImpl.h"
#include "HvglGlyph.h"

#include <algorithm>
#include <array>
#include <cmath>

#include FT_BBOX_H
#include FT_OUTLINE_H
#include FT_TRUETYPE_TABLES_H

namespace Glassier::Text {

namespace {

using Kind = GlyphSegment::Kind;

// The endpoints for dark and light text, by the pixel, and the most a glyph grows by.
constexpr double DarkDilation = 0.0058, LightDilation = 0.0158, MostDilation = 0.3;
constexpr double AutohintDilation = 0.015125;
constexpr double ParameterEpsilon = 1.0e-10;

//@own: the points a segment holds
int CountOf(Kind kind) { return kind == Kind::Close ? 0 : kind == Kind::Quad ? 2 : kind == Kind::Cubic ? 3 : 1; }

//@own: the sRGB curve, a component made linear
double LinearOf(double c) { return c <= 0.04045 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); }

// What FreeType's callbacks write into.
struct Pen {
    GlyphPath* path;
    double scale;
    Point fraction;

    //@own: a point of the outline, in 64ths of a font unit, in pixels
    Point Place(const FT_Vector* v) const { return {static_cast<double>(v->x) * scale + fraction.x, static_cast<double>(v->y) * scale + fraction.y}; }
};

//@own: FreeType's move, closing the contour before it
int MoveTo(const FT_Vector* to, void* user) {
    const Pen& pen = *static_cast<Pen*>(user);
    if (!pen.path->empty()) pen.path->push_back({Kind::Close, {}});
    pen.path->push_back({Kind::Move, {pen.Place(to), {}, {}}});
    return 0;
}

//@own: FreeType's line
int LineTo(const FT_Vector* to, void* user) {
    const Pen& pen = *static_cast<Pen*>(user);
    pen.path->push_back({Kind::Line, {pen.Place(to), {}, {}}});
    return 0;
}

//@own: FreeType's quadratic
int ConicTo(const FT_Vector* control, const FT_Vector* to, void* user) {
    const Pen& pen = *static_cast<Pen*>(user);
    pen.path->push_back({Kind::Quad, {pen.Place(control), pen.Place(to), {}}});
    return 0;
}

//@own: FreeType's cubic
int CubicTo(const FT_Vector* c1, const FT_Vector* c2, const FT_Vector* to, void* user) {
    const Pen& pen = *static_cast<Pen*>(user);
    pen.path->push_back({Kind::Cubic, {pen.Place(c1), pen.Place(c2), pen.Place(to)}});
    return 0;
}

//@own: the glyph loaded at one pixel to the font unit, so its outline comes in 64ths of a unit; false for one without an outline
bool LoadOutline(FontFace::Impl& impl, std::uint32_t glyph) {
    if (impl.ftFace == nullptr) return false;
    FT_Set_Pixel_Sizes(impl.ftFace, 0, static_cast<FT_UInt>(impl.unitsPerEm));
    return FT_Load_Glyph(impl.ftFace, glyph, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) == 0 && impl.ftFace->glyph->format == FT_GLYPH_FORMAT_OUTLINE;
}

//@own: the top of a character's box in font units, none for one the face lacks or that is empty
std::optional<double> TopOf(FontFace::Impl& impl, char32_t character) {
    if (impl.ftFace == nullptr) return std::nullopt;
    const FT_UInt glyph = FT_Get_Char_Index(impl.ftFace, character);
    if (glyph == 0 || !LoadOutline(impl, glyph)) return std::nullopt;
    FT_BBox box{};
    if (FT_Outline_Get_BBox(&impl.ftFace->glyph->outline, &box) != 0 || box.xMin == box.xMax || box.yMin == box.yMax) return std::nullopt;
    return static_cast<double>(box.yMax) / 64.0;
}

// The horizontal stem in thousandths of the em, from the `appl` data of the font's `meta` table; 0 for a font without it.
//@re D libFontParser TFPFont::GetStems
double HorizontalStem(const FontFace& face) {
    const std::vector<std::uint8_t> meta = face.CopyTable(Tag('m', 'e', 't', 'a'));
    const auto word = [&](std::size_t at) { return at + 4 <= meta.size() ? static_cast<std::uint32_t>(meta[at]) << 24 | static_cast<std::uint32_t>(meta[at + 1]) << 16 | static_cast<std::uint32_t>(meta[at + 2]) << 8 | meta[at + 3] : 0u; };
    for (std::size_t map = 0; map < word(12); ++map) {
        const std::size_t record = 16 + map * 12;
        if (record + 12 > meta.size()) break;
        if (word(record) != Tag('a', 'p', 'p', 'l')) continue;
        const std::size_t at = static_cast<std::size_t>(word(record + 4)) + 12;
        if (word(record + 8) < 20 || at + 4 > meta.size()) return 0.0;
        return std::round(static_cast<double>(static_cast<std::int16_t>(word(at) >> 16)) * 1000.0 / face.UnitsPerEm());
    }
    return 0.0;
}

// The map for "o" on row `lower` and "X" on row `upper`; `scale` is pixels to the font unit.
//@re D CoreGraphics evaluate_autohint_transform
AutohintTransform EvaluateAutohint(int lower, int upper, double stem, double dilation, double t1, double t2, double scale, double fontTop) {
    if (stem == 0.0) stem = t2;
    stem = std::min({stem, t1 * 0.333, (t2 - t1) * 0.5});
    const double band = scale * stem;
    const auto slope = [](double rise, double run) { return run != 0.0 ? rise / run : 0.0; };
    AutohintTransform t;
    t.stemEnd = dilation + band;
    t.lowerTop = dilation + t1 * scale;
    t.lowerRow = static_cast<float>(lower) - dilation;
    t.stemStart = t2 * scale - band - dilation;
    t.upperTop = dilation + t2 * scale;
    t.upperRow = static_cast<float>(upper) - dilation;
    t.stemRow = t.upperRow - band - 2.0 * dilation;
    t.lowerSlope = slope(t.lowerRow - t.stemEnd, t.lowerTop - t.stemEnd);
    t.middleSlope = slope(t.stemRow - t.lowerRow, t.stemStart - t.lowerTop);
    const double top = dilation + fontTop * scale;
    t.aboveSlope = slope(top - t.upperRow, top - t.upperTop);
    if (t.middleSlope < 0.75 || t.middleSlope - t.lowerSlope > 0.3) {
        // The two rows are too near or too far: the top of "X" stays where the outline has it.
        t.stemRow = t.upperTop - band - 2.0 * dilation;
        t.upperRow = t.upperTop;
        t.middleSlope = slope(t.stemRow - t.lowerRow, t.stemStart - t.lowerTop);
        t.aboveSlope = 1.0;
    }
    return t;
}

// The dilator: every edge moved by the corner of the box [-w, w] x [0, 2h] that lies outside it, the edges joined by lines. Single
// precision where CoreGraphics keeps its state in it.
struct Dilator {
    float width, height;
    float x = 0.0f, y = 0.0f, startX = 0.0f, startY = 0.0f;
    bool first = true;
    GlyphPath out;

    //@own: the corner's offset for an edge's direction
    std::array<float, 2> OffsetFor(float dx, float dy) const {
        return {dy > 0.0f ? width : dy < 0.0f ? -width : 0.0f, dx > 0.0f ? -height : dx < 0.0f ? height : 0.0f};
    }

    //@own: the moved start of an edge, the first of a contour a move and the others a line to it
    void Begin(const std::array<float, 2>& offset) {
        out.push_back({first ? Kind::Move : Kind::Line, {{x + offset[0], y + offset[1] + height}, {}, {}}});
        first = false;
    }

    //@re D CoreGraphics addLine
    void Line(double toX, double toY) {
        const std::array<float, 2> offset = OffsetFor(static_cast<float>(toX - x), static_cast<float>(toY - y));
        Begin(offset);
        out.push_back({Kind::Line, {{toX + offset[0], toY + offset[1] + height}, {}, {}}});
        x = static_cast<float>(toX), y = static_cast<float>(toY);
    }

    //@re D CoreGraphics addCubeMonotonic
    void Monotonic(const std::array<Point, 3>& c) {
        const std::array<float, 2> offset = OffsetFor(static_cast<float>(c[2].x - x), static_cast<float>(c[2].y - y));
        Begin(offset);
        GlyphSegment moved{Kind::Cubic, {}};
        for (int i = 0; i < 3; ++i) moved.points[i] = {c[i].x + offset[0], c[i].y + offset[1] + height};
        out.push_back(moved);
        x = static_cast<float>(c[2].x), y = static_cast<float>(c[2].y);
    }

    // The curve cut where it turns along one axis, each piece given to `next`.
    //@re D CoreGraphics addCube
    template <class Next>
    void Split(std::array<Point, 3> c, double Point::* axis, Next next) {
        const double p0 = axis == &Point::x ? x : y, p1 = c[0].*axis, p2 = c[1].*axis, p3 = c[2].*axis;
        const double discriminant = p1 * (p1 - p2) + p2 * (p2 - p0) + p3 * (p0 - p1);
        const double a = p3 - p0 + (p1 - p2) * 3.0, b = p2 + p0 - p1 * 2.0;
        if (discriminant < 0.0 || (a == 0.0 && b == 0.0)) return next(c);
        double low = 0.0, high = 0.0;
        if (a == 0.0) {
            low = (p0 - p1) * 0.5 / b, high = 2.0;
        } else if (b != 0.0 || discriminant != 0.0) {
            const double q = -(b + (b < 0.0 ? -1.0 : 1.0) * std::sqrt(discriminant));
            low = std::min(q / a, (p1 - p0) / q), high = std::max(q / a, (p1 - p0) / q);
        }
        double turn = high, second = 2.0;
        if (low >= ParameterEpsilon) turn = low, second = high;
        if (!(turn >= ParameterEpsilon && turn <= 1.0 - ParameterEpsilon)) return next(c);
        const auto cut = [&](double t) {
            const auto mix = [t](Point from, Point to) { return Point{from.x + (to.x - from.x) * t, from.y + (to.y - from.y) * t}; };
            const Point from{x, y};
            const Point ab = mix(from, c[0]), bc = mix(c[0], c[1]), cd = mix(c[1], c[2]);
            const Point abc = mix(ab, bc), bcd = mix(bc, cd), at = mix(abc, bcd);
            next(std::array<Point, 3>{ab, abc, at});
            c = {bcd, cd, c[2]};
        };
        cut(turn);
        if (1.0 - second >= ParameterEpsilon) cut((second - turn) / (1.0 - turn));
        next(c);
    }

    //@own: a cubic cut at its turns in x, then each piece at its turns in y
    void Cubic(const std::array<Point, 3>& c) {
        Split(c, &Point::x, [this](const std::array<Point, 3>& piece) { Split(piece, &Point::y, [this](const std::array<Point, 3>& part) { Monotonic(part); }); });
    }

    //@re D CoreGraphics addClosepath
    void Close() {
        if (first) return;
        Line(startX, startY);
        out.push_back({Kind::Close, {}});
        first = true;
    }
};

} // namespace

//@re D CoreGraphics CGFontAutohintTransformApply
double AutohintTransform::Apply(double y) const {
    if (y < stemEnd) return y;
    if (y <= lowerTop) return stemEnd + (y - stemEnd) * lowerSlope;
    if (y <= stemStart) return lowerRow + (y - lowerTop) * middleSlope;
    if (y <= upperTop) return y + (stemRow - stemStart);
    return upperRow + (y - upperTop) * aboveSlope;
}

// Light text grows more than dark: the luminance, in quarters, between the two endpoints.
//@re D CoreGraphics CGFontRenderingGetCustomAntialiasingStyle
double FontDilation(const Color& color, double pixelSize) {
    const double luminance = std::round((0.2126 * LinearOf(color.r) + 0.7152 * LinearOf(color.g) + 0.0722 * LinearOf(color.b)) * 4.0) / 4.0;
    return std::min((DarkDilation + luminance * (LightDilation - DarkDilation)) * pixelSize, MostDilation);
}

//@re D CoreGraphics CGFontAutohintTransformCreate
std::optional<AutohintTransform> MakeAutohintTransform(FontFace& face, double pixelSize, double dilation) {
    if (pixelSize != std::floor(pixelSize) || pixelSize < 7.0 || pixelSize > 18.0) return std::nullopt;
    FontFace::Impl& impl = face.Handle();
    const std::optional<double> o = TopOf(impl, U'o'), x = TopOf(impl, U'X');
    if (!o || !x || *o == *x) return std::nullopt;
    const TT_Header* head = static_cast<const TT_Header*>(FT_Get_Sfnt_Table(impl.ftFace, FT_SFNT_HEAD));
    if (head == nullptr) return std::nullopt;
    const double scale = pixelSize / impl.unitsPerEm, stem = HorizontalStem(face), top = head->yMax;
    const double most = std::min(pixelSize * AutohintDilation, MostDilation);
    const auto row = [&](double t, double grown) { return static_cast<int>(2.0 * grown + t * scale + 0.5); };
    const auto evaluate = [&](double grown, double d) { return EvaluateAutohint(row(*o, grown), row(*x, grown), stem, d, *o, *x, scale, top); };
    double rows = most;
    if (row(*o, most) != row(*o, 0.0)) {
        // Rows with the growth counted against rows without it: those that stretch the letters less, over the most and the least growth.
        const auto strain = [&](double grown) {
            double sum = 0.0;
            for (const double d : {most, 0.0}) {
                const AutohintTransform t = evaluate(grown, d);
                sum += std::fabs(t.lowerSlope - 1.0) + std::fabs(t.middleSlope - 1.0);
            }
            return sum;
        };
        if (strain(most) > strain(0.0)) rows = 0.0;
    }
    const AutohintTransform made = evaluate(rows, dilation);
    if (*o / *x > 0.85 && made.middleSlope < 0.33) return std::nullopt;
    return made;
}

//@own: a glyph's outline through FreeType, CGFontCreateGlyphPath's place in the chain
GlyphPath LoadGlyphPath(FontFace& face, std::uint32_t glyph, double pixelSize, Point fraction) {
    FontFace::Impl& impl = face.Handle();
    if (!impl.parts.empty()) {
        unsigned count = 0;
        const int* const places = hb_font_get_var_coords_normalized(impl.hbFont, &count);
        std::vector<float> coordinates;
        for (unsigned i = 0; i < count; ++i) coordinates.push_back(static_cast<float>(places[i]) / 16384.0f);
        return HvglGlyphPath(impl.parts, glyph, coordinates, pixelSize / impl.unitsPerEm, fraction);
    }
    GlyphPath path;
    if (!LoadOutline(impl, glyph)) return path;
    FT_Outline_Funcs callbacks{};
    callbacks.move_to = MoveTo, callbacks.line_to = LineTo, callbacks.conic_to = ConicTo, callbacks.cubic_to = CubicTo;
    Pen pen{&path, pixelSize / impl.unitsPerEm / 64.0, fraction};
    FT_Outline_Decompose(&impl.ftFace->glyph->outline, &callbacks, &pen);
    if (!path.empty()) path.push_back({Kind::Close, {}});
    return path;
}

// Counter-clockwise with y up, one decision for the whole glyph, from the area of its control polygons.
//@re D CoreGraphics path_orientation_end
GlyphPath OrientGlyphPath(GlyphPath path) {
    double sum = 0.0;
    Point at{}, start{};
    const auto edge = [&](Point to) { sum += (to.x - at.x) * (at.y + to.y) * 0.5, at = to; };
    for (const GlyphSegment& s : path) {
        if (s.kind == Kind::Move) at = start = s.points[0];
        else if (s.kind == Kind::Close) edge(start);
        else for (int i = 0; i < CountOf(s.kind); ++i) edge(s.points[i]);
    }
    if (sum <= 0.0) return path;
    GlyphPath out;
    for (std::size_t begin = 0; begin < path.size();) {
        std::size_t end = begin + 1;
        while (end < path.size() && path[end].kind != Kind::Close) ++end;
        const auto last = [](const GlyphSegment& s) { return s.points[CountOf(s.kind) - 1]; };
        // A line back to the start is the close's own.
        std::size_t stop = end;
        const Point first = path[begin].points[0];
        if (stop > begin + 1 && path[stop - 1].kind == Kind::Line && last(path[stop - 1]).x == first.x && last(path[stop - 1]).y == first.y) --stop;
        out.push_back({Kind::Move, {last(path[stop - 1]), {}, {}}});
        for (std::size_t i = stop - 1; i > begin; --i) {
            const GlyphSegment& s = path[i];
            GlyphSegment back{s.kind, {}};
            const int count = CountOf(s.kind);
            for (int k = 0; k + 1 < count; ++k) back.points[k] = s.points[count - 2 - k];
            back.points[count - 1] = last(path[i - 1]);
            out.push_back(back);
        }
        out.push_back({Kind::Close, {}});
        begin = end + 1;
    }
    return out;
}

// The outline summed with the box [-width, width] x [0, 2 height]: wider on both sides, taller upward, its bottom where it was.
//@re D CoreGraphics path_dilator_iterate
GlyphPath DilateGlyphPath(const GlyphPath& path, double width, double height) {
    Dilator dilator{.width = static_cast<float>(width), .height = static_cast<float>(height), .out = {}};
    for (const GlyphSegment& s : path) {
        const Point* p = s.points;
        switch (s.kind) {
        case Kind::Move:
            dilator.Close();
            dilator.x = dilator.startX = static_cast<float>(p[0].x), dilator.y = dilator.startY = static_cast<float>(p[0].y);
            break;
        case Kind::Line: dilator.Line(p[0].x, p[0].y); break;
        case Kind::Quad: {
            const float cx = static_cast<float>((p[0].x + p[0].x) / 3.0), cy = static_cast<float>((p[0].y + p[0].y) / 3.0);
            dilator.Cubic({Point{dilator.x / 3.0f + cx, dilator.y / 3.0f + cy}, Point{p[1].x / 3.0 + cx, p[1].y / 3.0 + cy}, p[1]});
            break;
        }
        case Kind::Cubic: dilator.Cubic({p[0], p[1], p[2]}); break;
        case Kind::Close: dilator.Close(); break;
        }
    }
    dilator.Close();
    return std::move(dilator.out);
}

//@own: every point's y through the transform, x as it is
void AutohintGlyphPath(GlyphPath& path, const AutohintTransform& transform) {
    for (GlyphSegment& s : path)
        for (int i = 0; i < CountOf(s.kind); ++i) s.points[i].y = transform.Apply(s.points[i].y);
}

} // namespace Glassier::Text
