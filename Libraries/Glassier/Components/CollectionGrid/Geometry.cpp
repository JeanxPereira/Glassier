#include "Geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Glassier::Components {

// As many to a line as fit with the least spacing. What a line has left is between its items, and around one that is alone; the last line's stand
// under the others'. In a section the header, the margins around the lines, and the footer.
//@re D AppKit -[_NSFlowLayoutSection _computeLayoutForSectionIndex:rightToLeft:minimumWidth:]
CollectionGeometry::CollectionGeometry(std::span<const CollectionExtent> sections, double width, const CollectionGridOptions& options, bool rightToLeft)
    : width_(width), size_(options.itemSize), spacing_(options.spacing), spacingOfLines_(options.lineSpacing), mirrored_(rightToLeft) {
    const Runtime::EdgeInsets& margins = options.margins;
    const double room = width - margins.leading - margins.trailing;
    const std::size_t fit = static_cast<std::size_t>(std::max(std::floor((spacing_ + room) / (spacing_ + size_.width)), 1.0));
    const double between = fit > 1 ? (room - static_cast<double>(fit) * size_.width) / static_cast<double>(fit - 1) : 0.0;
    const double begin = fit > 1 ? margins.leading : margins.leading + std::max(room - size_.width, 0.0) * 0.5;
    for (std::size_t i = 0; i < fit; ++i) columns_.push_back(begin + static_cast<double>(i) * (size_.width + between));
    for (const CollectionExtent& extent : sections) {
        Section section{count_, extent.count, length_, 0.0, 0.0, extent.header, extent.footer};
        section.lines = section.top + section.header + margins.top;
        const std::size_t lines = Lines(section);
        section.end = section.lines + margins.bottom + section.footer + (lines > 0 ? static_cast<double>(lines) * (size_.height + spacingOfLines_) - spacingOfLines_ : 0.0);
        count_ += extent.count, length_ = section.end;
        sections_.push_back(section);
    }
}

//@own: the section an item is in
std::size_t CollectionGeometry::SectionOf(std::size_t item) const {
    const auto after = std::upper_bound(sections_.begin(), sections_.end(), item, [](std::size_t at, const Section& section) { return at < section.first + section.count; });
    return static_cast<std::size_t>(after - sections_.begin());
}

//@own: an item's place
Rect CollectionGeometry::Frame(std::size_t item) const {
    const std::size_t section = SectionOf(item), at = item - sections_[section].first;
    const double x = columns_[at % columns_.size()];
    return {mirrored_ ? width_ - x - size_.width : x, Line(section, at / columns_.size()).start, size_.width, size_.height};
}

//@own: the item under a point
std::optional<std::size_t> CollectionGeometry::At(Point point) const {
    const std::vector<std::size_t> found = In({point.x, point.y, 0.0, 0.0});
    return found.empty() ? std::nullopt : std::optional(found.front());
}

//@own: the items a rectangle meets, only its lines looked at
std::vector<std::size_t> CollectionGeometry::In(const Rect& rect) const {
    std::vector<std::size_t> out;
    const double line = size_.height + spacingOfLines_;
    if (line <= 0.0) return out;
    for (const Section& section : sections_) {
        if (section.end < rect.y) continue;
        if (section.top > rect.y + rect.height) break;
        const auto first = static_cast<std::size_t>(std::max(std::floor((rect.y - section.lines) / line), 0.0)) * columns_.size();
        for (std::size_t i = first; i < section.count; ++i) {
            const Rect f = Frame(section.first + i);
            if (f.y > rect.y + rect.height) break;
            if (rect.x < f.x + f.width && rect.x + rect.width >= f.x && rect.y < f.y + f.height && rect.y + rect.height >= f.y) out.push_back(section.first + i);
        }
    }
    return out;
}

// Forward along the lines where the last one has nothing under the item: the section's last item, unless it is in the last line already
// (0x18a7ffd98).
//@re D AppKit -[NSCollectionViewLayout layoutAttributesForNextItemInDirection:fromIndexPath:constrainedToRect:]
std::optional<std::size_t> CollectionGeometry::Next(std::size_t from, CollectionDirection direction) const {
    const auto centre = [this](std::size_t i) {
        const Rect f = Frame(i);
        return Point{f.x + f.width * 0.5, f.y + f.height * 0.5};
    };
    const Point at = centre(from);
    const bool down = direction == CollectionDirection::Up || direction == CollectionDirection::Down;
    std::optional<std::size_t> best;
    double least = std::numeric_limits<double>::max();
    const auto look = [&](std::size_t begin, std::size_t end, bool same) {
        for (std::size_t i = begin; i < end; ++i) {
            const Point c = centre(i);
            const double dx = c.x - at.x, dy = c.y - at.y;
            const double along = direction == CollectionDirection::Left ? -dx : direction == CollectionDirection::Right ? dx : direction == CollectionDirection::Up ? -dy : dy;
            if (along <= 0.0 || (same && std::abs(down ? dx : dy) > along)) continue;
            if (const double distance = std::hypot(dx, dy); distance < least) least = distance, best = i;
        }
    };
    const std::size_t per = columns_.size(), own = SectionOf(from);
    const Section& section = sections_[own];
    const std::size_t line = (from - section.first) / per;
    look(section.first + (line > 0 ? (line - 1) * per : 0), section.first + std::min((line + 2) * per, section.count), true);
    if (best) return best;
    if (direction == CollectionDirection::Down && line + 1 < Lines(section)) return section.first + section.count - 1;
    // The line of another section that is the nearer to this one, a section further each time.
    for (std::size_t away = 1; !best && (away <= own || own + away < sections_.size()); ++away) {
        if (away <= own)
            if (const Section& before = sections_[own - away]; before.count > 0) look(before.first + (Lines(before) - 1) * per, before.first + before.count, false);
        if (own + away < sections_.size())
            if (const Section& after = sections_[own + away]; after.count > 0) look(after.first, after.first + std::min(per, after.count), false);
    }
    return best;
}

// 2 points through the middle of the room between two, as long as they are; at a line's ends that room is the least between two.
//@re D AppKit -[NSCollectionViewDropTargetGapIndicator drawRect:]
CollectionGap CollectionGeometry::GapAt(Point point) const {
    constexpr double kLine = 2.0;
    std::size_t at = 0;
    while (at + 1 < sections_.size() && point.y >= sections_[at].end) ++at;
    if (sections_.empty()) return {};
    const Section& section = sections_[at];
    const auto lineAt = [&](double x, double y) { return Rect{(mirrored_ ? width_ - x : x) - kLine * 0.5, y, kLine, size_.height}; };
    if (section.count == 0) return {at, 0, lineAt(columns_[0], section.lines)};
    const auto line = std::min(static_cast<std::size_t>(std::max(std::floor((point.y - section.lines + spacingOfLines_ * 0.5) / (size_.height + spacingOfLines_)), 0.0)), Lines(section) - 1);
    const std::size_t first = line * columns_.size(), end = std::min(first + columns_.size(), section.count);
    const double x = mirrored_ ? width_ - point.x : point.x;
    std::size_t to = first;
    while (to < end && x >= columns_[to - first] + size_.width * 0.5) ++to;
    const double middle = to == first ? columns_[0] - spacing_ * 0.5 : to == end ? columns_[end - 1 - first] + size_.width + spacing_ * 0.5 : (columns_[to - 1 - first] + size_.width + columns_[to - first]) * 0.5;
    return {at, to, lineAt(middle, Line(at, line).start)};
}

//@re D AppKit -[NSCollectionView _keyboardSelectItemAtIndexPath:extendingSelection:startingIndexPath:]
std::set<std::size_t> CollectionRun(const std::set<std::size_t>& selected, std::size_t from, std::size_t to) {
    std::set<std::size_t> next = selected;
    bool all = true;
    for (std::size_t i = std::min(from, to); i <= std::max(from, to); ++i) all = !next.insert(i).second && all;
    if (all)
        for (std::size_t i = std::min(from, to); i <= std::max(from, to); ++i)
            if (i != to) next.erase(i);
    return next;
}

} // namespace Glassier::Components
