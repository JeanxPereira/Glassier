#pragma once

// SwiftUI's Canvas: a view drawn by a function, of paths, lines of text, symbols and pictures, each over the ones before. It is what a control of a program's
// own is drawn with.
#include <Glassier/Components/Path.h>
#include <Glassier/Runtime/Layout.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::Components {

class LabelMeasure;
struct CanvasScene;

// A line along a path: its width in points, its ends cut square or round, and the part of the path's length it takes, from 0 to 1. Its corners are round,
// but for a rectangle's. A dash is the lengths that are drawn and left out in turn, in points, from where each outline begins; `dashPhase` is how far into
// it the line begins, and a length of 0 with round ends is a dot.
struct StrokeStyle {
    double width = 1.0;
    bool roundCap = false;
    double from = 0.0, to = 1.0;
    std::vector<double> dash = {};
    double dashPhase = 0.0;
};

// Colours that go from one to the next, to fill a path or draw its line with: from one point to another, or out from a centre between two radii. They are
// evenly apart, or at the places given, from 0 to 1; the first and the last go on beyond the ends.
class Gradient {
public:
    static Gradient Linear(std::vector<Color> colors, Point from, Point to, std::vector<double> places = {});
    static Gradient Radial(std::vector<Color> colors, Point center, double startRadius, double endRadius, std::vector<double> places = {});

private:
    friend class GraphicsContext;
    Gradient(bool radial, std::vector<Color> colors, std::vector<double> places, Point from, Point to, double startRadius, double endRadius)
        : radial_(radial), colors_(std::move(colors)), places_(std::move(places)), from_(from), to_(to), startRadius_(startRadius), endRadius_(endRadius) {}
    bool radial_;
    std::vector<Color> colors_;
    std::vector<double> places_;
    Point from_, to_;
    double startRadius_, endRadius_;
};

// How a line of text or a symbol is drawn: the primary label's colour where none is given; the anchor is the point of it that is put where it is drawn at.
struct CanvasText {
    double pointSize = 13.0;
    std::optional<Color> color = {};
    bool medium = false, semibold = false, bold = false, monospaced = false;
    Runtime::UnitPoint anchor = {};
};
struct CanvasSymbol {
    double pointSize = 13.0;
    std::optional<Color> color = {};
    Runtime::UnitPoint anchor = {};
};

// What a Canvas's function draws on, in points from the view's top-left. A copy draws on the same canvas with an opacity, a clip and an origin of its own,
// which the first does not see.
class GraphicsContext {
public:
    explicit GraphicsContext(CanvasScene& scene) : scene_(&scene) {}

    double opacity = 1.0;   // of what is drawn from here on
    // From here on nothing is drawn outside the rectangle, nor outside the clip there was.
    void Clip(const Rect& rect, double cornerRadius = 0.0);
    // From here on every point is counted from (x, y).
    void TranslateBy(double x, double y);

    void Fill(const Path& path, const Color& color);
    void Fill(const Path& path, const Gradient& gradient);
    void Stroke(const Path& path, const Color& color, const StrokeStyle& style = {});
    void Stroke(const Path& path, const Gradient& gradient, const StrokeStyle& style = {});
    void Draw(const std::string& text, Point at, const CanvasText& style = {});
    void DrawSymbol(const std::string& name, Point at, const CanvasSymbol& style = {});
    // An image stretched over a rectangle. It is not to change once it is given; another picture is another image.
    void Draw(std::shared_ptr<const Image> image, const Rect& rect, double cornerRadius = 0.0);

    // How large a line of text or a symbol is drawn.
    Size Measure(const std::string& text, const CanvasText& style = {}) const;
    Size MeasureSymbol(const std::string& name, const CanvasSymbol& style = {}) const;

    Appearance ColorScheme() const;
    double Scale() const;   // pixels to a point
    double Time() const;    // the seconds since the canvas was first drawn; 0 for one that does not animate, and for a picture at rest

private:
    void Painted(const Path& path, const Gradient& gradient, const StrokeStyle* style);
    CanvasScene* scene_;
    Point origin_;
    std::optional<Rect> clip_;
    double clipRadius_ = 0.0;
};

struct CanvasOptions {
    bool animates = false;                               // drawn again on every frame, as in a TimelineView(.animation)
    double interval = 0.0;                               // the least seconds between two of those frames; 0: as often as the display is drawn
    std::shared_ptr<Runtime::InputHandler> input = {};   // what takes the pointer and the keys; gestures and the pointer alone are the modifiers'
};

// As large as it is proposed, 10 where nothing is. The function is called when the view is described again (a State it is written from has changed), when its
// size, its scale or the appearance does, and on every frame (or once in each interval) while it animates; at any other time what it drew stays.
Runtime::Element Canvas(std::function<void(GraphicsContext& context, Size size)> draw, CanvasOptions options = {});

} // namespace Glassier::Components
