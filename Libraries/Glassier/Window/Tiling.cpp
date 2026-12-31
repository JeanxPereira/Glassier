#include <Glassier/Window/Tiling.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <numeric>

namespace Glassier::Window {

//@re D WindowManager sub_10033EA34
TilingPlan TilingPlanOf(TilingPosition position) {
    using enum TilingSection;
    switch (position) {
    case TilingPosition::Top: return {Top, {}};
    case TilingPosition::Left: return {Left, {}};
    case TilingPosition::Bottom: return {Bottom, {}};
    case TilingPosition::Right: return {Right, {}};
    case TilingPosition::Fill: return {Fill, {}};
    case TilingPosition::TopLeft: return {TopLeft, {}};
    case TilingPosition::TopRight: return {TopRight, {}};
    case TilingPosition::BottomLeft: return {BottomLeft, {}};
    case TilingPosition::BottomRight: return {BottomRight, {}};
    case TilingPosition::LeftAndRight: return {Left, {Right}};
    case TilingPosition::RightAndLeft: return {Right, {Left}};
    case TilingPosition::TopAndBottom: return {Top, {Bottom}};
    case TilingPosition::BottomAndTop: return {Bottom, {Top}};
    case TilingPosition::LeftThreeUp: return {Left, {TopRight, BottomRight}};
    case TilingPosition::RightThreeUp: return {Right, {TopLeft, BottomLeft}};
    case TilingPosition::TopThreeUp: return {Top, {BottomLeft, BottomRight}};
    case TilingPosition::BottomThreeUp: return {Bottom, {TopLeft, TopRight}};
    case TilingPosition::Quarters: return {std::nullopt, {TopLeft, TopRight, BottomLeft, BottomRight}};
    case TilingPosition::Center:
    case TilingPosition::Untile: break;
    }
    return {};
}

// The first half is the whole part, the second what is left; the spacing is whole at the screen's edges and shared between neighbours.
//@re D WindowManager sub_100344304
Rect TiledFrame(TilingSection section, const Rect& area, double spacing, Size least) {
    using enum TilingSection;
    const bool left = section == Left || section == TopLeft || section == BottomLeft, right = section == Right || section == TopRight || section == BottomRight;
    const bool top = section == Top || section == TopLeft || section == TopRight, bottom = section == Bottom || section == BottomLeft || section == BottomRight;
    const double halfWidth = std::floor(area.width / 2.0), halfHeight = std::floor(area.height / 2.0);
    const double before = std::floor(spacing / 2.0), after = std::ceil(spacing / 2.0);
    double x0 = area.x + (right ? halfWidth + after : spacing), x1 = left ? area.x + halfWidth - before : area.x + area.width - spacing;
    double y0 = area.y + (bottom ? halfHeight + after : spacing), y1 = top ? area.y + halfHeight - before : area.y + area.height - spacing;
    if (x1 - x0 < least.width) (right ? x0 : x1) = right ? x1 - least.width : x0 + least.width;
    if (y1 - y0 < least.height) (bottom ? y0 : y1) = bottom ? y1 - least.height : y0 + least.height;
    return {x0, y0, x1 - x0, y1 - y0};
}

//@re D WindowManager sub_10035DEF4
Rect CenteredFrame(Size window, const Rect& area) {
    return {area.x + area.width / 2.0 - std::floor(window.width / 2.0), area.y + area.height / 2.0 - std::floor(window.height / 2.0), window.width, window.height};
}

//@re D WindowManager sub_100340C18
bool StillTiled(const Rect& window, const Rect& tiled, double tolerance) {
    const auto near = [tolerance](double a, double b) { return std::fabs(a - b) <= tolerance; };
    return near(window.x, tiled.x) && near(window.y, tiled.y) && near(window.x + window.width, tiled.x + tiled.width) &&
           near(window.y + window.height, tiled.y + tiled.height);
}

// Every order of the sections is scored by how far the windows' middles are from the sections' places on the screen's edge.
//@re D WindowManager sub_10034F018
std::vector<TilingSection> AssignSections(std::span<const Point> windows, std::span<const TilingSection> sections, const Rect& screen) {
    using enum TilingSection;
    const auto place = [&](TilingSection s) {
        const bool left = s == Left || s == TopLeft || s == BottomLeft, right = s == Right || s == TopRight || s == BottomRight;
        const bool top = s == Top || s == TopLeft || s == TopRight, bottom = s == Bottom || s == BottomLeft || s == BottomRight;
        return Point{screen.x + screen.width * (left ? 0.0 : right ? 1.0 : 0.5), screen.y + screen.height * (top ? 0.0 : bottom ? 1.0 : 0.5)};
    };
    const std::size_t count = std::min(windows.size(), sections.size());
    std::vector<std::size_t> order(sections.size()), best;
    std::iota(order.begin(), order.end(), std::size_t{0});
    double least = std::numeric_limits<double>::infinity();
    do {
        double score = 0.0;
        for (std::size_t i = 0; i < count; ++i) {
            const Point to = place(sections[order[i]]);
            score += std::hypot(windows[i].x - to.x, windows[i].y - to.y);
        }
        if (score < least) least = score, best = order;
    } while (std::next_permutation(order.begin(), order.end()));
    std::vector<TilingSection> taken;
    for (std::size_t i = 0; i < count; ++i) taken.push_back(sections[best[i]]);
    return taken;
}

// A CASpringAnimation critically damped with a response of 0.38 s, in closed form.
//@re D WindowManager sub_10013441C
double TilingFraction(double seconds) {
    if (seconds <= 0.0) return 0.0;
    const double at = 2.0 * std::numbers::pi / 0.38 * seconds;
    return 1.0 - (1.0 + at) * std::exp(-at);
}

} // namespace Glassier::Window
