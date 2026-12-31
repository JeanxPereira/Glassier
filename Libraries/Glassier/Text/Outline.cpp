#include <Glassier/Text/Outline.h>

#include "FontFaceImpl.h"

#include FT_OUTLINE_H

namespace Glassier::Text {

namespace {

// What the outline's callbacks write into: the path, and the glyph's place and scale.
struct Pen {
    std::vector<Material::PathSegment>* path;
    double x, y, scale;
    Point at;

    //@own: a point of the outline (26.6 font units, y up) in the line's points
    Point Place(const FT_Vector* v) const { return {x + static_cast<double>(v->x) * scale, y - static_cast<double>(v->y) * scale}; }
};

//@own: FreeType's move, a new subpath
int MoveTo(const FT_Vector* to, void* user) {
    Pen& pen = *static_cast<Pen*>(user);
    pen.at = pen.Place(to);
    pen.path->push_back({Material::PathSegment::Kind::Move, {pen.at, {}, {}}});
    return 0;
}

//@own: FreeType's line
int LineTo(const FT_Vector* to, void* user) {
    Pen& pen = *static_cast<Pen*>(user);
    pen.at = pen.Place(to);
    pen.path->push_back({Material::PathSegment::Kind::Line, {pen.at, {}, {}}});
    return 0;
}

//@own: FreeType's quadratic, raised to the cubic of the same curve
int ConicTo(const FT_Vector* control, const FT_Vector* to, void* user) {
    Pen& pen = *static_cast<Pen*>(user);
    const Point c = pen.Place(control), end = pen.Place(to), from = pen.at;
    const Point c1{from.x + (c.x - from.x) * 2.0 / 3.0, from.y + (c.y - from.y) * 2.0 / 3.0};
    const Point c2{end.x + (c.x - end.x) * 2.0 / 3.0, end.y + (c.y - end.y) * 2.0 / 3.0};
    pen.path->push_back({Material::PathSegment::Kind::Cubic, {c1, c2, end}});
    pen.at = end;
    return 0;
}

//@own: FreeType's cubic
int CubicTo(const FT_Vector* c1, const FT_Vector* c2, const FT_Vector* to, void* user) {
    Pen& pen = *static_cast<Pen*>(user);
    pen.at = pen.Place(to);
    pen.path->push_back({Material::PathSegment::Kind::Cubic, {pen.Place(c1), pen.Place(c2), pen.at}});
    return 0;
}

} // namespace

//@own: a line's glyph outlines from FreeType, unhinted, no Apple counterpart
std::vector<Material::PathSegment> LinePath(FontFace& face, const ShapedLine& line, double pointSize, Point origin) {
    std::vector<Material::PathSegment> path;
    const double perUnit = pointSize / face.UnitsPerEm();
    FT_Outline_Funcs callbacks{};
    callbacks.move_to = MoveTo, callbacks.line_to = LineTo, callbacks.conic_to = ConicTo, callbacks.cubic_to = CubicTo;
    double pen = 0.0;
    for (const ShapedGlyph& glyph : line.glyphs) {
        const FontFace::Impl& impl = (glyph.face ? *glyph.face : face).Handle();
        Pen at{&path, origin.x + (pen + glyph.xOffset) * perUnit, origin.y - glyph.yOffset * perUnit, pointSize / impl.unitsPerEm / 64.0, {}};
        pen += glyph.advance;
        if (glyph.emoji) continue;
        // A font of parts has no outline of FreeType's (seam HierarchicalStroke).
        if (impl.ftFace == nullptr) continue;
        // One pixel to the font unit: the outline comes in 64ths of a unit.
        FT_Set_Pixel_Sizes(impl.ftFace, 0, static_cast<FT_UInt>(impl.unitsPerEm));
        if (FT_Load_Glyph(impl.ftFace, glyph.glyphId, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP) != 0) continue;
        if (impl.ftFace->glyph->format != FT_GLYPH_FORMAT_OUTLINE) continue;
        FT_Outline_Decompose(&impl.ftFace->glyph->outline, &callbacks, &at);
    }
    return path;
}

} // namespace Glassier::Text
