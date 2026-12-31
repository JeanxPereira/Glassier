#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <set>

// The numbers of a lazy stack (Notes\SwiftUI\LazyStack26B131.md): what its rows measured, and which row to begin with for a place in the scroll.
namespace Glassier::Runtime::Detail {

// EstimationCache: how often each length and spacing was measured; the mean stands for the rows not measured.
class LazyEstimates {
public:
    void Add(std::size_t index, double length, std::optional<double> spacing);
    bool Empty() const { return lengths_.empty(); }
    double Length() const;
    double Spacing() const;
    // A row and the spacing before it; 32 while nothing was measured.
    double RowSize() const;

private:
    std::map<double, std::size_t> lengths_, spacings_;
    std::set<std::size_t> measured_;
};

// A place between two rows: the row that comes next, and where the one before it ends.
struct LazyCursor {
    std::size_t index = 0;
    double position = 0.0;
};

// The rows placed last: from the first to the place after the last.
struct LazyRange {
    LazyCursor first, end;
};

// Where to begin placing for what is visible from `visible` on, `viewport` long, of `count` rows in a stack `length` long. None: the rows
// before the first one placed are to be measured backwards, as many as LazyBackwards. A grid has `columns` views to a row, and an index is a view's.
std::optional<LazyCursor> LazyStart(const LazyEstimates& estimates, const std::optional<LazyRange>& placed, double visible, double viewport, std::size_t count,
                                    double length, std::size_t columns = 1);
LazyCursor LazyStartFromLength(const LazyEstimates& estimates, double visible, std::size_t count, double length, std::size_t columns = 1);
std::size_t LazyBackwards(const LazyEstimates& estimates, const LazyRange& placed, double viewport, std::size_t columns = 1);

} // namespace Glassier::Runtime::Detail
