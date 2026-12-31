#pragma once

#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/SymbolReplace.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// SwiftUI's own drawn views as leaves of the Runtime: Image(systemName:), the shapes, a line of text that gives way, Divider, a picture, a
// glass behind what it is the background of, and a place that only takes the pointer. A view says how it looks (a ControlOverlay without its
// frame) and how it is sized; its frame is the layout's. Notes: SwiftUICore\ViewPrimitives26B131.md.
namespace Glassier::Components {

inline constexpr const char* PartKind = "Part";
inline constexpr const char* TextBlockKind = "TextBlock";
inline constexpr const char* GlassBackgroundKind = "GlassBackground";
inline constexpr const char* AreaKind = "Area";
inline constexpr const char* DrawnKind = "Drawn";

// The leaf behind these views: the look, whose frame, and for a capsule whose radius, the layout gives. Its colour is animated.
struct PartDrawing {
    ControlOverlay look;
    bool capsule = false;   // the corners are half the frame's lesser side
    bool truncates = false; // a text past its frame's width ends in an ellipsis
    double replace = 0.0;   // contentTransition(.symbolReplace): how long the replace of its symbol by another runs, 0 for one that changes at once
};

// Image(systemName:) at the look's point size and weight, as large as the symbol's layout metrics; as wide and high as it is proposed without a
// measure.
Runtime::Element SymbolImage(ControlOverlay look);
// What a symbol is called to a screen reader: the words of its name.
std::string SymbolWords(std::string name);
Runtime::Element SymbolImage(std::string name, double pointSize, const Symbol::GlyphScalars& weight, const Color& color);

// A symbol at a point size, or in the environment's font and weight, at the environment's image scale, in a hierarchical style of the environment's scheme or in a colour.
Runtime::Element SymbolImage(std::string name, std::optional<double> pointSize = {}, HierarchicalLevel level = HierarchicalLevel::Primary);
Runtime::Element SymbolImage(std::string name, std::optional<double> pointSize, const Color& color);

// A line of text in the look's font, its width at most what it is proposed (lineLimit(1) with the tail truncated).
Runtime::Element TextLine(ControlOverlay look);
Runtime::Element TextLine(std::string text, double pointSize, const Color& color, bool semibold = false);

// A text of several lines (a Text with a line limit, 0 for none), broken for the width it is proposed in the look's weight, regular, semibold or
// bold (LimitedLines, seam ParagraphBreaking); its lines the font's height apart, or a given one with each in its middle.
struct TextBlockStyle {
    std::size_t limit = 0;
    double lineHeight = 0.0;
    double widest = std::numeric_limits<double>::infinity();
    bool centered = false;
    double spacing = 0.0;   // between two lines, past their height
};
Runtime::Element TextBlock(ControlOverlay look, const TextBlockStyle& style = {});
// The text of an editor (NSTextView's): as wide as it is proposed, a line at the least, with its insertion point before the byte `caret` in
// `color` at an opacity (NSTextInsertionIndicator: 2 wide, corners of 1.1).
struct TextCaret {
    std::size_t at = 0;
    Color color;
    double opacity = 1.0;
};
Runtime::Element EditedText(ControlOverlay look, TextCaret caret);

// The two in a hierarchical style of the environment's scheme.
Runtime::Element LevelText(ControlOverlay look, HierarchicalLevel level);
Runtime::Element LevelBlock(ControlOverlay look, HierarchicalLevel level, const TextBlockStyle& style = {});
Runtime::Element LevelSymbol(std::string name, double pointSize, const Symbol::GlyphScalars& weight, HierarchicalLevel level, double replace = 0.0);

// The shapes: as large as they are proposed, 10 where nothing is; a circle the square of the lesser side. The look's colour, ring, opacity,
// matrix and blend are the fill's.
enum class ShapeKind : std::uint8_t { Rectangle, RoundedRectangle, Capsule, Circle };
Runtime::Element Shape(ShapeKind kind, ControlOverlay look);
Runtime::Element Shape(ShapeKind kind, const Color& color, double cornerRadius = 0.0);

// A picture or a texture, as large as it is proposed (resizable()).
Runtime::Element Picture(ControlOverlay look);
// The same of an image, its corners cut by a radius. The image is not to change once it is given; another picture is another image.
Runtime::Element Picture(std::shared_ptr<const Image> image, double cornerRadius = 0.0);

// Divider: 1 point in the separator's colour, the quaternary label's unless one is given; upright in an HStack, across anywhere else.
Runtime::Element Divider(std::optional<Color> color = std::nullopt);

// A capsule of glass as large as it is proposed, or a rectangle with a corner radius, for the background of what stands on it (glassEffect(_:in:)). It does not answer
// the pointer: a glass button is ActionButton with .ButtonStyle(ButtonStyle::GlassStyle()), several on one glass a Toolbar of ToolbarGroups (Toolbar.h).
Runtime::Element GlassBackground(Material::Recipe::GlassVariant variant = Material::Recipe::GlassVariant::Regular, std::uint64_t options = 0, std::optional<double> cornerRadius = std::nullopt);

// A leaf that draws itself in a control's parts: what it adds for its item, whose frame is from `origin`, at `time` (none at rest) and `scale`
// pixels to a point. True while it moves, and it is then drawn again on the next frame.
struct DrawnLeaf {
    std::function<bool(const Runtime::DrawItem& item, Point origin, std::optional<double> time, double scale, std::vector<ControlOverlay>& parts)> draw;
};
// Such a leaf of a size of its own.
Runtime::Element Drawn(DrawnLeaf leaf, std::function<Size(const Runtime::ProposedSize&)> sizing, bool mirrors = true);

// A place as large as it is proposed that draws nothing and takes the pointer (contentShape with a gesture): over what does not take it.
Runtime::Element Area(std::shared_ptr<Runtime::InputHandler> input);
// The same whose press runs the action at once, as a table's row is chosen.
Runtime::Element PressArea(std::function<void()> action);
// The same whose action runs when the press is let go of on it, as a button's does; `pressed` is told the press and its end, `hovered` each move
// of the pointer over it and its leaving.
Runtime::Element TapArea(std::function<void()> action, std::function<void(bool)> pressed = {}, std::function<void(bool)> hovered = {});

// The replaces that run in a draw list's symbols and glass buttons (Element::ContentTransition), kept by its owner from one list to the next.
class SymbolReplaces {
public:
    void Take(Runtime::DrawSpan list);
    void Advance(double seconds);
    bool Running() const;
    std::vector<SymbolChange> Of(std::uint64_t node) const;

private:
    struct Kept {
        std::string symbol;
        double lasts = 0.0;
        std::vector<SymbolChange> runs;
        bool there = false;
    };
    std::map<std::uint64_t, Kept> kept_;
};

// A leaf's look at its place: its frame, its corners, the opacity and the clip around it.
ControlOverlay PartOf(const Runtime::DrawItem& item, Point origin);
// The parts and the texts of a draw list, in the tree's order.
void AppendPrimitives(Runtime::DrawSpan list, Point origin, std::vector<ControlOverlay>& parts, const SymbolReplaces* replaces = nullptr);
// What the leaves that draw themselves add; true while one of them moves.
bool AppendDrawn(Runtime::DrawSpan list, Point origin, std::optional<double> time, double scale, std::vector<ControlOverlay>& parts);
// The glasses that are backgrounds.
void AppendGlassBackgrounds(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlGlass>& glasses);

} // namespace Glassier::Components
