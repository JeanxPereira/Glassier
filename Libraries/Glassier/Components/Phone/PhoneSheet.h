#pragma once

// An iPhone's sheet: where it stands at each height, and how a finger moves it (Notes: UIKit\Sheet24B156.md).
//
// Seams: SheetFraction (UIKit has no detent of a fraction: it is of the tallest, as SwiftUI documents it), SheetGlass (the glass is the kit's regular one, where
// UIKit has a variant for sheets; of corners that differ it takes the smaller, and is cut to the others), SheetStackDimming (a sheet over another dims it
// as the page), SheetSecondSwipe (UIKit does not take the sheet with a swipe less than 0.4 seconds after one that scrolled), SheetKeyboard (its heights do
// not make room for a keyboard), SheetThrow (its spring begins at rest).
#include <Glassier/Components/Presentation.h>
#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/Layout.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace Glassier::Components {

// The screen a sheet is over, and the radius of its own corners.
struct SheetScreen {
    Size size;
    Runtime::EdgeInsets safeArea;
    double cornerRadius = 0.0;
};
// The heights of a sheet's top over the screen's foot where it rests, the tallest first, each once; without one the tallest there is.
struct SheetStop {
    PresentationDetent detent;
    double height = 0.0;
};
std::vector<SheetStop> SheetStops(const std::vector<PresentationDetent>& detents, const SheetScreen& screen);

// How a sheet whose top is at a height stands.
struct SheetPlace {
    Rect frame;                      // where it is laid out
    double scale = 1.0, down = 0.0;  // and what is done to it about its middle: its room at the sides and the foot is a scale
    Material::CornerRadii corners;
    double dimming = 0.0;            // of what is behind it, 0 to 1
    double tallness = 0.0;           // how far it is from the stop under the tallest, or from away, to the tallest: what sends a sheet under it back
    bool solid = false;              // on the system's ground, else of glass
};
// `undimmed` is the number of the tallest stop that leaves what is behind it as it is, their count without one; `depth` how many tall sheets are over it.
SheetPlace PlaceSheetAt(double height, const std::vector<SheetStop>& stops, std::size_t undimmed, std::optional<double> cornerRadius, double depth, const SheetScreen& screen);

// Which height a sheet that is let go goes to: one of its stops, or their number for away. `speed` is the top's, points a second downwards.
struct SheetRelease {
    std::size_t stop = 0;
    bool fast = false;   // on the spring of a throw
};
SheetRelease ReleaseSheet(double height, double speed, const std::vector<SheetStop>& stops, bool dismisses);
// The height a finger that asks for one gives: held back past the tallest, and under the shortest where it cannot go away.
double SheetPulled(double asked, const std::vector<SheetStop>& stops, bool dismisses, const SheetScreen& screen);

Runtime::Animation SheetSpring(bool fast);

// A finger on a sheet.
class SheetDrag {
public:
    void Begin(double height, double now);
    // By how far the finger has gone down since the last time; the height it asks for.
    double Move(double down, double now);
    double Speed() const;   // points a second, downwards
    bool Held() const { return held_; }
    void End() { held_ = false; }

private:
    bool held_ = false;
    double asked_ = 0.0, gone_ = 0.0;
    Runtime::VelocitySampler velocity_;
};

} // namespace Glassier::Components
