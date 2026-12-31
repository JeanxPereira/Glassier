#include "LazyStack.h"

#include <algorithm>
#include <cmath>

namespace Glassier::Runtime::Detail {

namespace {

// How many different lengths are kept; the rarest goes when another comes.
constexpr std::size_t kKept = 26;

//@re D SwiftUICore EstimationCache.add(length:spacing:count:)
void Count(std::map<double, std::size_t>& histogram, double value) {
    ++histogram[value];
    if (histogram.size() < kKept) return;
    histogram.erase(std::min_element(histogram.begin(), histogram.end(), [](const auto& a, const auto& b) { return a.second < b.second; }));
}

//@re D SwiftUICore EstimationCache.average.getter
double Mean(const std::map<double, std::size_t>& histogram) {
    double sum = 0.0, count = 0.0;
    for (const auto& [value, times] : histogram) sum += value * static_cast<double>(times), count += static_cast<double>(times);
    return count > 0.0 ? sum / count : 0.0;
}

//@own: a real number of rows as an index into `count` rows
std::size_t Row(double row, std::size_t count) { return static_cast<std::size_t>(std::clamp(std::floor(row), 0.0, static_cast<double>(count - 1))); }

} // namespace

//@own: each row is counted once
void LazyEstimates::Add(std::size_t index, double length, std::optional<double> spacing) {
    if (!measured_.insert(index).second) return;
    Count(lengths_, length);
    if (spacing) Count(spacings_, *spacing);
}

//@own: see Mean
double LazyEstimates::Length() const { return Mean(lengths_); }
//@own: see Mean
double LazyEstimates::Spacing() const { return Mean(spacings_); }

//@re D SwiftUICore EstimationCache.estimatedSize.getter
double LazyEstimates::RowSize() const { return Empty() ? 32.0 : Length() + Spacing(); }

//@re D SwiftUICore LazyStack.resolveIndexAndPosition
LazyCursor LazyStartFromLength(const LazyEstimates& estimates, double visible, std::size_t count, double length, std::size_t columns) {
    const std::size_t rows = (count + columns - 1) / columns;
    const std::size_t row = Row((length > 0.0 ? std::clamp(visible / length, 0.0, 1.0) : 0.0) * static_cast<double>(rows), rows);
    if (row == 0) return {};
    if (estimates.Empty()) return {row * columns, visible};
    return {row * columns, std::min(static_cast<double>(row) * estimates.RowSize() - estimates.Spacing(), visible)};
}

//@re D SwiftUICore LazyStack.resolveIndexAndPosition
std::optional<LazyCursor> LazyStart(const LazyEstimates& estimates, const std::optional<LazyRange>& placed, double visible, double viewport, std::size_t count,
                                    double length, std::size_t columns) {
    constexpr double kNear = 0.01;
    const auto fromLength = [&] { return LazyStartFromLength(estimates, visible, count, length, columns); };
    if (!placed) return fromLength();
    const LazyCursor &a = placed->first, &b = placed->end;
    if (visible >= a.position - kNear && visible <= b.position + kNear) return a;
    if (visible > b.position && visible - b.position < viewport * 2.0 && b.index < count) return b;
    if (visible > a.position) {
        if (estimates.Empty() || estimates.RowSize() <= 0.0) return fromLength();
        const std::size_t rows = (count + columns - 1) / columns;
        const std::size_t index = std::min(a.index + Row((visible - a.position) / estimates.RowSize(), rows) * columns, (rows - 1) * columns);
        return LazyCursor{index, a.position + estimates.RowSize() * std::floor(static_cast<double>(index - std::min(index, a.index)) / static_cast<double>(columns))};
    }
    if (a.position - visible < viewport * 3.0) return std::nullopt;
    return fromLength();
}

//@re D SwiftUICore LazyStack.resolveIndexAndPosition
std::size_t LazyBackwards(const LazyEstimates& estimates, const LazyRange& placed, double viewport, std::size_t columns) {
    // Up to three turns, twice as many rows each.
    const double shown = estimates.RowSize() > 0.0 ? std::ceil(viewport / estimates.RowSize()) : 1.0;
    return std::max({(placed.end.index - placed.first.index) / columns, static_cast<std::size_t>(shown), std::size_t{1}}) * 8;
}

} // namespace Glassier::Runtime::Detail
