#pragma once

// CA::Shape (port map U9, an A row): a set of pixels on the integer grid, made of rectangles. Glassier keeps it as a
// list of disjoint rectangles; the set operations answer what CA's give, the cut into rectangles may differ (it changes
// work, not pixels). `Shape` in this namespace is already the clip's tagged word (DrawRecords.h), hence the name.

#include <Glassier/Render/DrawRecords.h>

#include <cstddef>
#include <span>
#include <vector>

namespace Glassier::Render {

class Region {
public:
    Region() = default;
    explicit Region(const Bounds& rect);

    bool Empty() const { return rects_.empty(); }
    std::size_t Count() const { return rects_.size(); }
    std::span<const Bounds> Rects() const { return rects_; }
    Bounds GetBounds() const;

    bool Intersects(const Bounds& rect) const;
    bool Contains(const Bounds& rect) const;

    void Unite(const Bounds& rect);
    void Unite(const Region& other);
    void Intersect(const Bounds& rect);
    void Intersect(const Region& other);
    void Subtract(const Bounds& rect);
    void Subtract(const Region& other);

    // Rectangles that are each drawn into on their own, joined while the box of two takes in no more than `waste` pixels of neither.
    void Join(std::int64_t waste);

private:
    std::vector<Bounds> rects_;   // disjoint, none empty
};

} // namespace Glassier::Render
