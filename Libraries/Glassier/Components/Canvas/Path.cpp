#include <Glassier/Components/Path.h>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace Glassier::Components {

using Material::PathSegment;

namespace {

constexpr double kDegree = std::numbers::pi / 180.0;

} // namespace

//@own: a segment, after which the path is no plain shape
void Path::Push(PathSegment::Kind kind, Point a, Point b, Point c) {
    segments_.push_back({kind, {a, b, c}});
    at_ = kind == PathSegment::Kind::Cubic ? c : a;
    plain_.reset();
}

//@own: four sides, clockwise
Path Path::Rectangle(const Rect& r) {
    Path path;
    path.MoveTo({r.x, r.y}).LineTo({r.x + r.width, r.y}).LineTo({r.x + r.width, r.y + r.height}).LineTo({r.x, r.y + r.height}).Close();
    path.plain_ = PlainShape{r};
    return path;
}

//@own: the corners at most half the lesser side
Path Path::RoundedRectangle(const Rect& r, double cornerRadius, bool continuous) {
    const double radius = std::clamp(cornerRadius, 0.0, std::max(std::min(r.width, r.height) * 0.5, 0.0));
    if (radius <= 0.0) return Rectangle(r);
    Path path;
    if (continuous) {
        path.segments_ = Material::ContinuousRoundedRect(r, radius);
        path.start_ = path.at_ = path.segments_.front().p[0];
    } else {
        const double right = r.x + r.width - radius, bottom = r.y + r.height - radius;
        path.Arc({right, r.y + radius}, radius, -90.0, 0.0).Arc({right, bottom}, radius, 0.0, 90.0);
        path.Arc({r.x + radius, bottom}, radius, 90.0, 180.0).Arc({r.x + radius, r.y + radius}, radius, 180.0, 270.0).Close();
    }
    path.plain_ = PlainShape{r, radius, continuous};
    return path;
}

//@own: continuous corners; a plain shape where the four are one
Path Path::RoundedRectangle(const Rect& r, const Material::CornerRadii& radii) {
    if (radii.topLeft == radii.topRight && radii.topLeft == radii.bottomLeft && radii.topLeft == radii.bottomRight) return RoundedRectangle(r, radii.topLeft);
    Path path;
    path.segments_ = Material::ContinuousRoundedRect(r, radii);
    path.start_ = path.at_ = path.segments_.front().p[0];
    return path;
}

//@own: the corners half the lesser side, circular
Path Path::Capsule(const Rect& r) { return RoundedRectangle(r, std::min(r.width, r.height) * 0.5, false); }

//@own: a circle scaled to the rectangle
Path Path::Ellipse(const Rect& r) {
    if (r.width == r.height) return Capsule(r);
    Path circle;
    circle.Arc({}, 1.0, 0.0, 360.0).Close();
    return circle.Transformed({r.width * 0.5, 0.0, 0.0, r.height * 0.5, r.x + r.width * 0.5, r.y + r.height * 0.5});
}

//@own: another outline
Path& Path::MoveTo(Point to) {
    Push(PathSegment::Kind::Move, to);
    start_ = to;
    return *this;
}

//@own: a line, or the beginning of a path that has none
Path& Path::LineTo(Point to) {
    if (segments_.empty()) return MoveTo(to);
    Push(PathSegment::Kind::Line, to);
    return *this;
}

//@own: the cubic of the same curve
Path& Path::QuadTo(Point control, Point to) {
    if (segments_.empty()) MoveTo(control);
    const auto toward = [&](Point end) { return Point{end.x + (control.x - end.x) * 2.0 / 3.0, end.y + (control.y - end.y) * 2.0 / 3.0}; };
    return CurveTo(toward(at_), toward(to), to);
}

//@own: a cubic, from its first control point in a path that has no beginning
Path& Path::CurveTo(Point control1, Point control2, Point to) {
    if (segments_.empty()) MoveTo(control1);
    Push(PathSegment::Kind::Cubic, control1, control2, to);
    return *this;
}

//@own: a cubic for each quarter of a turn at the most
Path& Path::Arc(Point center, double radius, double from, double to) {
    from *= kDegree, to *= kDegree;
    const auto on = [&](double angle) { return Point{center.x + radius * std::cos(angle), center.y + radius * std::sin(angle)}; };
    const Point first = on(from);
    if (segments_.empty()) MoveTo(first);
    else if (at_ != first) LineTo(first);
    const int count = std::max(static_cast<int>(std::ceil(std::abs(to - from) / (std::numbers::pi * 0.5) - 1.0e-9)), 1);
    const double step = (to - from) / count, reach = radius * 4.0 / 3.0 * std::tan(step * 0.25);
    for (int i = 0; i < count; ++i) {
        const double a = from + step * i, b = from + step * (i + 1);
        const Point p = on(a), q = on(b);
        CurveTo({p.x - reach * std::sin(a), p.y + reach * std::cos(a)}, {q.x + reach * std::sin(b), q.y - reach * std::cos(b)}, q);
    }
    return *this;
}

//@own: the line that closes the outline, where it is still open
Path& Path::Close() {
    if (!segments_.empty()) LineTo(start_);
    return *this;
}

//@own: the other's outlines after these
Path& Path::Add(const Path& other) {
    if (other.Empty()) return *this;
    if (Empty()) return *this = other;
    segments_.insert(segments_.end(), other.segments_.begin(), other.segments_.end());
    start_ = other.start_, at_ = other.at_;
    plain_.reset();
    return *this;
}

//@own: a translation
Path Path::MovedBy(double x, double y) const { return Transformed({.tx = x, .ty = y}); }

//@own: a rotation, clockwise as y goes down
Path Path::Rotated(double degrees, Point about) const {
    const double c = std::cos(degrees * kDegree), s = std::sin(degrees * kDegree);
    return Transformed(Runtime::DrawTransform{c, s, -s, c}.About(about));
}

//@own: a scale of each axis
Path Path::Scaled(double x, double y, Point about) const { return Transformed(Runtime::DrawTransform{.a = x, .d = y}.About(about)); }

//@own: every point transformed; a plain shape that is only moved stays one
Path Path::Transformed(const Runtime::DrawTransform& transform) const {
    Path path = *this;
    for (PathSegment& segment : path.segments_)
        for (Point& point : segment.p) point = transform(point);
    path.start_ = transform(start_), path.at_ = transform(at_);
    if (transform.a == 1.0 && transform.b == 0.0 && transform.c == 0.0 && transform.d == 1.0) {
        if (path.plain_) path.plain_->frame.x += transform.tx, path.plain_->frame.y += transform.ty;
    } else {
        path.plain_.reset();
    }
    return path;
}

} // namespace Glassier::Components
