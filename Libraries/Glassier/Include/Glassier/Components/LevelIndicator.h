#pragma once

#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// NSLevelIndicator of macOS 27.2.1 (26B131): how full, how strong or how good something is (Notes\AppKit\LevelIndicator26B131.md). Its pictures are
// the appearance's catalog's: the track and its outline are plain fills there, drawn here as fills; the star is the catalog's own.
//
// Open seams: LevelRelevancy (the relevancy style's stripes), LevelContrast (the look with the contrast increased).
namespace Glassier::Asset { class Catalog; }

namespace Glassier::Components {

// levelIndicatorStyle: a bar filled up to the value, a segment for each unit, or a star for each.
enum class LevelIndicatorStyle : std::uint8_t { Continuous, Discrete, Rating };

struct LevelIndicatorOptions {
    LevelIndicatorStyle style = LevelIndicatorStyle::Continuous;
    double minimum = 0.0;
    std::optional<double> maximum = {};   // 100 for a bar, 5 for segments and stars
    // From the first on the bar is yellow, from the second on red; the critical one under the warning one for a value that is bad when it is
    // low. The same number for both: always green.
    double warning = 0.0, critical = 0.0;
    bool tiered = false;             // each part in the colour of its own level instead of the whole in the value's
    int ticks = 0, majorTicks = 0;   // the marks under a bar or segments, and how many of them are the longer ones
    std::optional<Color> color = {}; // in place of green, or of the stars' grey
};

// The level of a value: which of the three colours it has.
enum class Level : std::uint8_t { Normal, Warning, Critical };
Level LevelOf(double value, double warning, double critical);
// A part of a continuous bar in a colour: from and to in points from its start, its width `width`.
struct LevelZone {
    double from = 0.0, to = 0.0;
    Level level = Level::Normal;
};
std::vector<LevelZone> LevelZones(double value, const LevelIndicatorOptions& options, double width);
// The value a press at `x` of a bar or a row `width` wide sets.
double LevelAt(double x, double width, const LevelIndicatorOptions& options);
// Whether a mark is one of the longer ones.
bool LevelTickIsMajor(int tick, int ticks, int majorTicks);

struct LevelIndicatorArt {
    std::array<std::array<Color, 3>, 2> levels = {};       // systemGreenColor, systemYellowColor, systemRedColor, light and dark
    std::array<std::shared_ptr<const Image>, 2> star = {}; // NSLevelIndicatorStar at one and two pixels to a point, white
};
std::shared_ptr<const LevelIndicatorArt> LoadLevelIndicatorArt(const Asset::Catalog& aqua, const Asset::Catalog& darkAqua, const Asset::Catalog& appearance, std::string* error);

struct LevelIndicatorView {
    double value = 0.0;
    LevelIndicatorOptions options = {};
    std::function<void(double)> action = {};   // none: it only shows
    Runtime::Element body() const;
};
// A level that is only shown, and one a press, a drag or the arrow keys change.
Runtime::Element LevelIndicator(double value, LevelIndicatorOptions options = {});
Runtime::Element LevelIndicator(Runtime::Binding<double> value, LevelIndicatorOptions options = {});

} // namespace Glassier::Components
