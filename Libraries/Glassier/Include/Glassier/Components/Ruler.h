#pragma once

#include <Glassier/Runtime/View.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

// AppKit's NSRulerView: a rule with its ticks and numbers in a unit, over or beside what it measures (Notes\AppKit\ImageWellRuler26B131.md). How far apart
// the ticks are, and which have a number, follows the unit and the zoom.
//
// Open seams: RulerBanner (the material behind it, a banner of the scroll pocket's, is the program's Background), RulerMarkerTracking (how a dragged marker
// draws and the line it leaves on the document), RulerRightToLeft (its numbers from the right in a language written so).
namespace Glassier::Components {

enum class RulerUnit : std::uint8_t { Inches, Centimeters, Points, Picas };
// The points of one of a unit.
double RulerUnitPoints(RulerUnit unit);

inline constexpr double RulerThickness = 17.0;          // of the rule
inline constexpr double RulerMarkerThickness = 15.0;    // and of the markers' room over a horizontal one

// NSRulerMarker: a symbol that stands on the rule at a place of the document. With `moved` it is dragged along, told where; with `removed` too, or alone, it is
// let go of away from the ruler to take it out.
struct RulerMarker {
    double at = 0.0;   // in points of the document
    std::string symbol;
    std::string label = {};   // for a screen reader
    std::function<void(double)> moved = {};
    std::function<void()> removed = {};
};

struct RulerOptions {
    RulerUnit unit = RulerUnit::Inches;
    bool vertical = false;
    double origin = 0.0;   // where the document's zero is along the ruler: less what the document is scrolled by
    double zoom = 1.0;     // points of the screen to one of the document
    std::vector<RulerMarker> markers = {};
};

// As long as it is proposed; 32 high, or 17 wide when it is vertical.
Runtime::Element Ruler(RulerOptions options = {});

// The ticks of a unit that takes `conversion` points: how far apart they are, how many go from one number to the next, and how long each is, as a part of the
// longest, in a cycle that begins at a whole unit.
struct RulerHashes {
    double conversion = 1.0;
    double spacing = 1.0;
    int interval = 1;
    std::vector<double> lengths;
};
RulerHashes RulerHashesOf(RulerUnit unit, double zoom);

} // namespace Glassier::Components
