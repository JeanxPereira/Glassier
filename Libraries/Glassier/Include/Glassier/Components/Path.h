#pragma once

// The outline of a shape, as SwiftUI's Path is written: lines and curves from point to point, in points, y down. Fills are by the non-zero rule.
#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Runtime/DrawTransform.h>
#include <Glassier/Types.h>

#include <optional>
#include <span>
#include <vector>

namespace Glassier::Components {

class Path {
public:
    static Path Rectangle(const Rect& rect);
    static Path RoundedRectangle(const Rect& rect, double cornerRadius, bool continuous = true);
    // The same with a radius for each corner.
    static Path RoundedRectangle(const Rect& rect, const Material::CornerRadii& radii);
    static Path Capsule(const Rect& rect);
    static Path Ellipse(const Rect& rect);

    // Begins another outline at a point.
    Path& MoveTo(Point to);
    Path& LineTo(Point to);
    Path& QuadTo(Point control, Point to);
    Path& CurveTo(Point control1, Point control2, Point to);
    // A part of a circle between two angles in degrees, counted clockwise from the right; it goes the other way when `to` is the lesser. A line leads to it
    // from where the path is.
    Path& Arc(Point center, double radius, double from, double to);
    // Back to where the outline began.
    Path& Close();
    Path& Add(const Path& other);
    // The path at another place, turned clockwise by degrees about a point, or grown about one.
    Path MovedBy(double x, double y) const;
    Path Rotated(double degrees, Point about) const;
    Path Scaled(double x, double y, Point about) const;
    Path Transformed(const Runtime::DrawTransform& transform) const;

    bool Empty() const { return segments_.empty(); }
    std::span<const Material::PathSegment> Segments() const { return segments_; }
    // The one plain shape the path is, which is drawn without an image of it; none for any other.
    struct PlainShape {
        Rect frame;
        double cornerRadius = 0.0;
        bool continuous = false;
    };
    const std::optional<PlainShape>& Plain() const { return plain_; }

private:
    void Push(Material::PathSegment::Kind kind, Point a, Point b = {}, Point c = {});
    std::vector<Material::PathSegment> segments_;
    std::optional<PlainShape> plain_;
    Point start_, at_;
};

} // namespace Glassier::Components
