#pragma once

#include <Glassier/Components/CollectionGrid.h>
#include <Glassier/Types.h>

#include <optional>
#include <set>
#include <span>
#include <vector>

// Where the items of a grid are in what scrolls, and which one a point, a rectangle or an arrow comes to. The items are numbered through all of the
// sections.
namespace Glassier::Components {

enum class CollectionDirection { Left, Right, Up, Down };

// A section by its measures.
struct CollectionExtent {
    std::size_t count = 0;
    double header = 0.0, footer = 0.0;
};

// Between two items: the section, the number in it of the one after, and the line drawn there.
struct CollectionGap {
    std::size_t section = 0, to = 0;
    Rect line;
    bool operator==(const CollectionGap&) const = default;
};

class CollectionGeometry {
public:
    // `width` is all of what shows across, the margins too.
    CollectionGeometry(std::span<const CollectionExtent> sections, double width, const CollectionGridOptions& options, bool rightToLeft);
    std::size_t Count() const { return count_; }
    double Length() const { return length_; }
    Rect Frame(std::size_t item) const;
    std::optional<std::size_t> At(Point point) const;
    std::vector<std::size_t> In(const Rect& rect) const;
    // The nearest item that way: no further aside than along in the same section, else in the section nearest to it.
    std::optional<std::size_t> Next(std::size_t from, CollectionDirection direction) const;
    CollectionGap GapAt(Point point) const;

    // From the left in either direction: where the items of a line begin.
    const std::vector<double>& Columns() const { return columns_; }
    Runtime::LazySpan Header(std::size_t section) const { return {sections_[section].top, sections_[section].header}; }
    Runtime::LazySpan Footer(std::size_t section) const { return {sections_[section].end - sections_[section].footer, sections_[section].footer}; }
    Runtime::LazySpan Line(std::size_t section, std::size_t line) const { return {sections_[section].lines + static_cast<double>(line) * (size_.height + spacingOfLines_), size_.height}; }

private:
    struct Section {
        std::size_t first = 0, count = 0;
        double top = 0.0, lines = 0.0, end = 0.0;   // the header's top, the first line's, and the footer's bottom
        double header = 0.0, footer = 0.0;
    };
    std::size_t Lines(const Section& section) const { return (section.count + columns_.size() - 1) / columns_.size(); }
    std::size_t SectionOf(std::size_t item) const;
    std::size_t count_ = 0;
    double width_, length_ = 0.0;
    Size size_;
    double spacing_, spacingOfLines_;
    bool mirrored_;
    std::vector<double> columns_;
    std::vector<Section> sections_;
};

// The run from one item to another added to a selection; where all of it is selected, taken away but for its end.
std::set<std::size_t> CollectionRun(const std::set<std::size_t>& selected, std::size_t from, std::size_t to);

} // namespace Glassier::Components
