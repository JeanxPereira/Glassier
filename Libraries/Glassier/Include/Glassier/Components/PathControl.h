#pragma once

#include <Glassier/Runtime/Transfer.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// NSPathControl of macOS 27.2.1 (26B131) in its standard style: the places that lead to one, from the first to the last, as at the foot of a
// file window (Notes\AppKit\PathControl26B131.md).
//
// A press goes along the places with the pointer: the one it is let go of on is chosen.
//
// Open seams: PathPopUpTitle (a title
// too long for the pop-up button is not shortened in its middle).
namespace Glassier::Components {

struct PathItem {
    std::string title;
    std::string symbol = {};                    // its icon, a system symbol
    std::shared_ptr<const Image> image = {};    // or a picture
    bool enabled = true;
};

// The places side by side. Where they do not all fit, those in the middle give way first, down to their icons, and the last one never; the one the
// pointer is over opens. `chosen` is told the number of the place that is clicked.
Runtime::Element PathControl(std::vector<PathItem> items, std::function<void(std::size_t)> chosen = {});

// PopUp (NSPathStylePopUp) is a pop-up button of the last place, whose menu has them all from the last to the first.
enum class PathStyle : std::uint8_t { Standard, PopUp };
struct PathControlOptions {
    std::function<void(std::size_t)> chosen = {};
    PathStyle style = PathStyle::Standard;
    // What may be dropped on a place, whose title then stands on a capsule, and the drop: false when it was of no use.
    std::function<bool(std::size_t, const Runtime::Transfer&)> accepts = {}, dropped = {};
};
Runtime::Element PathControl(std::vector<PathItem> items, PathControlOptions options);

// How wide each place is in `available`, with its whole and its least width, and the open one's number if there is one.
std::vector<double> PathWidths(std::vector<double> whole, const std::vector<double>& least, double available, std::optional<std::size_t> open = std::nullopt);

} // namespace Glassier::Components
