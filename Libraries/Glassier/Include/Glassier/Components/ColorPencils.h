#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The colour panel's Pencils picker as macOS 27.2.1 (26B131) draws it (Notes: AppKit\ColorPickerPencils26B131.md): NSColorPickerPencilView,
// the 48 colours of the list "Crayons" as pictures (NSColorPanelPencil<Name>), 12 to a row and 4 rows, each row lower and over the one
// above it; the pencil under the pointer rises a little, the chosen one rises the whole unit; the name of the one under the pointer (else of
// the chosen one) over them. Points in this header are the view's own, y down, as the view is flipped.
namespace Glassier::Components {

struct ColorPencil {
    std::string name;
    Color color;
    std::shared_ptr<const Image> art;   // NSColorPanelPencil<Name>, 80 x 576
};

// How far a pencil is raised: not, hovered (NSPencilPickerLowerHoveredPencil: 0.4 of the unit) or chosen (the unit).
enum class PencilRise : std::uint8_t { None, Hovered, Selected };

// A pencil's frame in a grid of `bounds` at row and column, raised as `rise` says (_calculateFrameForPencil:atRow:column:).
Rect ColorPencilFrame(Size bounds, int row, int column, double rise);
// The rise a pencil shows (0, 0.4 or 1 of the unit) for its state, NSPencilPickerSelectedPencilStaysUp and LowerHoveredPencil at their
// defaults (both true).
double ColorPencilRise(bool hovered, bool selected);
// The topmost pencil whose frame (cut to `visible`) and whose picture's opaque pixels hold `point`; none outside (_pencilAtViewPoint:).
std::optional<int> ColorPencilAt(Point point, Size bounds, const Rect& visible, const std::vector<ColorPencil>& pencils, std::span<const double> rises);

struct ColorPencilsMotion;
// A grid's motion, kept by its node.
std::shared_ptr<ColorPencilsMotion> MakeColorPencilsMotion();

// The grid on the Runtime with its name label above: a header 44 high, the label in the bold system font at 11 centred, its first baseline
// 25 below the top; the grid fills the rest. `selected` is the chosen pencil (none when the panel's colour is none of them); `changed` is
// told the pencil a press or a drag chooses, with `tracking` while the press holds.
struct ColorPencilsView {
    std::shared_ptr<const std::vector<ColorPencil>> pencils;
    std::optional<int> selected;
    std::function<void(int, bool tracking)> changed;
    Runtime::State<int> hoveredState = -1, selectedState = -1, lastGiven = -1;
    Runtime::State<std::shared_ptr<ColorPencilsMotion>> motion = MakeColorPencilsMotion();
    Runtime::Element body();
};

inline constexpr const char* ColorPencilsKind = "ColorPencils";

// The grids of a list as parts, each pencil clipped to `container` (the picker's rectangle, square at the top and rounded 6 at the bottom,
// NSPencilContainerView's mask), at `time` (none: at rest). True while a pencil still moves.
bool AppendColorPencils(Runtime::DrawSpan list, Point origin, std::optional<double> time, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
