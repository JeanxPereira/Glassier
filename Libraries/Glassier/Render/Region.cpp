#include <Glassier/Render/Region.h>

#include <algorithm>
#include <cstdint>

namespace Glassier::Render {

namespace {

//@own: a rectangle with no pixel (CA::Bounds' empty test: either side not positive)
bool IsEmpty(const Bounds& r) { return r.w <= 0 || r.h <= 0; }

//@own: the overlap of two rectangles, empty when they do not meet
Bounds Overlap(const Bounds& a, const Bounds& b) {
    const std::int32_t x0 = std::max(a.x, b.x), y0 = std::max(a.y, b.y);
    const std::int32_t x1 = std::min(a.x + a.w, b.x + b.w), y1 = std::min(a.y + a.h, b.y + b.h);
    if (x1 <= x0 || y1 <= y0) return {};
    return {x0, y0, x1 - x0, y1 - y0};
}

//@own: `a` less `b` as up to four rectangles (the bands above and below, then the sides between them)
void Cut(const Bounds& a, const Bounds& b, std::vector<Bounds>& out) {
    const Bounds o = Overlap(a, b);
    if (IsEmpty(o)) {
        out.push_back(a);
        return;
    }
    if (o.y > a.y) out.push_back({a.x, a.y, a.w, o.y - a.y});
    if (o.y + o.h < a.y + a.h) out.push_back({a.x, o.y + o.h, a.w, a.y + a.h - (o.y + o.h)});
    if (o.x > a.x) out.push_back({a.x, o.y, o.x - a.x, o.h});
    if (o.x + o.w < a.x + a.w) out.push_back({o.x + o.w, o.y, a.x + a.w - (o.x + o.w), o.h});
}

} // namespace

//@own: a region of one rectangle (CA::Shape's from-rect form), empty for a rectangle with no pixel
Region::Region(const Bounds& rect) {
    if (!IsEmpty(rect)) rects_.push_back(rect);
}

//@own: the bounding rectangle of the region (CA::Shape::get_bounds), zero for the empty region
Bounds Region::GetBounds() const {
    if (rects_.empty()) return {};
    std::int32_t x0 = rects_[0].x, y0 = rects_[0].y, x1 = x0 + rects_[0].w, y1 = y0 + rects_[0].h;
    for (const Bounds& r : rects_) {
        x0 = std::min(x0, r.x);
        y0 = std::min(y0, r.y);
        x1 = std::max(x1, r.x + r.w);
        y1 = std::max(y1, r.y + r.h);
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

//@own: whether any pixel of the rectangle is in the region (CA::Shape::intersects)
bool Region::Intersects(const Bounds& rect) const {
    if (IsEmpty(rect)) return false;
    return std::any_of(rects_.begin(), rects_.end(), [&](const Bounds& r) { return !IsEmpty(Overlap(r, rect)); });
}

//@own: whether every pixel of the rectangle is in the region (CA::Shape::contains)
bool Region::Contains(const Bounds& rect) const {
    if (IsEmpty(rect)) return true;
    Region left(rect);
    left.Subtract(*this);
    return left.Empty();
}

// The rectangles the new one holds whole are dropped first, so that a region inside it leaves that one rectangle.
//@own: the union (CA::shape_union): the pieces of the rectangle no rectangle of the region holds are appended
void Region::Unite(const Bounds& rect) {
    if (IsEmpty(rect)) return;
    std::erase_if(rects_, [&](const Bounds& r) {
        return r.x >= rect.x && r.y >= rect.y && r.x + r.w <= rect.x + rect.w && r.y + r.h <= rect.y + rect.h;
    });
    std::vector<Bounds> pieces {rect}, next;
    for (const Bounds& r : rects_) {
        next.clear();
        for (const Bounds& p : pieces) Cut(p, r, next);
        pieces.swap(next);
        if (pieces.empty()) return;
    }
    rects_.insert(rects_.end(), pieces.begin(), pieces.end());
}

//@own: the union with every rectangle of another region
void Region::Unite(const Region& other) {
    for (const Bounds& r : other.rects_) Unite(r);
}

//@own: the intersection with a rectangle (CA::shape_intersect)
void Region::Intersect(const Bounds& rect) {
    std::vector<Bounds> kept;
    for (const Bounds& r : rects_) {
        const Bounds o = Overlap(r, rect);
        if (!IsEmpty(o)) kept.push_back(o);
    }
    rects_.swap(kept);
}

//@own: the intersection with another region: each rectangle's overlap with each of the other's, disjoint as both are
void Region::Intersect(const Region& other) {
    std::vector<Bounds> kept;
    for (const Bounds& r : rects_)
        for (const Bounds& s : other.rects_) {
            const Bounds o = Overlap(r, s);
            if (!IsEmpty(o)) kept.push_back(o);
        }
    rects_.swap(kept);
}

//@own: the difference with a rectangle (CA::shape_subtract)
void Region::Subtract(const Bounds& rect) {
    if (IsEmpty(rect)) return;
    std::vector<Bounds> kept;
    for (const Bounds& r : rects_) Cut(r, rect, kept);
    rects_.swap(kept);
}

//@own: the difference with every rectangle of another region
void Region::Subtract(const Region& other) {
    for (const Bounds& r : other.rects_) Subtract(r);
}

//@own: fewer rectangles that hold the region: Core Animation draws every layer in each of a shape's
void Region::Join(std::int64_t waste) {
    const auto area = [](const Bounds& b) { return static_cast<std::int64_t>(b.w) * b.h; };
    std::vector<Bounds> joined;
    for (Bounds r : rects_) {
        for (std::size_t i = 0; i < joined.size();) {
            const Bounds& o = joined[i];
            const std::int32_t x = std::min(r.x, o.x), y = std::min(r.y, o.y);
            const Bounds box {x, y, std::max(r.x + r.w, o.x + o.w) - x, std::max(r.y + r.h, o.y + o.h) - y};
            if (IsEmpty(Overlap(r, o)) && area(box) - area(r) - area(o) > waste) {
                ++i;
                continue;
            }
            // The box may reach one that was passed over: they are looked at again.
            r = box;
            joined.erase(joined.begin() + static_cast<std::ptrdiff_t>(i));
            i = 0;
        }
        joined.push_back(r);
    }
    rects_.swap(joined);
}

} // namespace Glassier::Render
