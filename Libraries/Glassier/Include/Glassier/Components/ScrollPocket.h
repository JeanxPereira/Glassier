#pragma once

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Render/Layer.h>
#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Types.h>

#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>

// The scroll edge effect under a window's toolbar, NSScrollPocket's (Notes\AppKit\ScrollPocket26B131.md, ScrollPocketStyles26B131.md): what it
// draws follows from the style asked for, the scroll view's background and what lies over the pocket (ScrollPocketRecipeOf):
//   ThinFilm             the content's background over it, the two blurred together less toward the inner edge and toned by a wider blur, a hairline;
//   Soft                 what lies behind the content drawn again over it, more toward the outer edge, and under window buttons a blur;
//   Hard                 the content blurred and the background almost whole over it, a hairline;
//   Opaque, ReducedTransparency   the background alone, a hairline;
//   Palette              under a band of glass as wide as the pocket: the content blurred and the background over it, more toward the outer edge;
//   Glass                nothing lies over it: the content held to its darker or lighter part from an eighth of its size, and blurred;
//   Conditional          the thin film, while the pointer is over the pocket or the window is not key.
// Over no opaque background each draws what lies behind the content in its place. It switches on when the content has left its
// top, 0.25 s in and 0.4 s out.
//
// Open seams: ScrollPocketScale (the variable blurs' backdrops are captured whole, not at a half or a quarter of their size), ScrollPocketDither,
// ScrollPocketSdrNormalize (the filter between the matrix and the blur), ScrollPocketInputFade (the variable blur's inputFade), ScrollPocketHover (the region
// whose pointer makes a pocket hovered: the caller's).
namespace Glassier::Components {

// How far the content leaves its top before the pocket shows, over the scroll view's own minimum (0).
inline constexpr double ScrollPocketThreshold = 0.01;

// NSScrollPocket's style: automatic, soft, hard, and the opaque one.
enum class ScrollPocketStyle { Automatic, Soft, Hard, Opaque };

// What lies over the pocket.
struct ScrollPocketElements {
    bool controls = false;   // a toolbar's items outside a glass platter
    bool title = false;      // the title stack
    bool widgets = false;    // the window's buttons
    bool sticky = false;     // an element that asks for the pocket itself (a toolbar or title bar view)
    bool operator==(const ScrollPocketElements&) const = default;
};

enum class ScrollPocketRecipe { None, ThinFilm, Soft, Hard, Opaque, ReducedTransparency, Glass, Conditional, Palette };

// The recipe of a pocket; `opaque`: the scroll view has an opaque background; `gap`: there is height with nothing in it; `palette`:
// a band of glass lies over it (ScrollPocketPaletteOf).
ScrollPocketRecipe ScrollPocketRecipeOf(ScrollPocketStyle style, const ScrollPocketElements& elements, bool opaque, bool reduceTransparency, bool gap = true, bool palette = false);

// Where a palette lies in a pocket: its two edges, from the pocket's outer one.
struct ScrollPocketPalette {
    double from = 0.0, to = 0.0;
    bool operator==(const ScrollPocketPalette&) const = default;
};
// The palette the glass over a pocket makes, from the glass's rectangles in the pocket's own: the ones that reach furthest from the edge, when
// together they cover its width but 12 points at each end, no gap over 16 between two; `title` is the union of the title and controls outside glass.
std::optional<ScrollPocketPalette> ScrollPocketPaletteOf(std::span<const Rect> glass, const std::optional<Rect>& title, Size pocket);

struct ScrollPocketOptions {
    ScrollPocketStyle style = ScrollPocketStyle::Automatic;
    ScrollPocketElements elements;
    std::optional<Color> background = std::nullopt;   // the scroll view's, opaque; none for a sidebar
    bool keyWindow = true;
    bool reduceTransparency = false;
    std::optional<ScrollPocketPalette> palette = std::nullopt;
    bool hovered = false;                             // the pointer is over the pocket
};

class ScrollPocket {
public:
    explicit ScrollPocket(Render::Context& context) : mask_(context), replayMask_(context) {}

    // Whether the content is away from its top; `animated` for a scroll of the user's.
    void SetShown(bool shown, bool animated);
    void Advance(double now);
    bool Moving() const { return !shown_.Settled() || !uncovered_.Settled(); }
    bool Visible() const { return shown_.Value() > 0.0; }
    // The strip the toolbar covers over a scroll view.
    void Update(const Rect& frame, const ScrollPocketOptions& options, Appearance appearance, double scale);
    Render::Layer& Root() { return root_; }
    // What captures what lies behind the content: the host's layer order has it under the scroll view (_refreshPocketHosting:atEdge:). Empty
    // for a pocket with an opaque background.
    Render::Layer& Capture() { return captureRoot_; }

private:
    void SetFilters(double height, Appearance appearance, bool toned);
    void ThinFilm(const Rect& whole, const ScrollPocketOptions& options, Appearance appearance, double scale);
    void Soft(const Rect& whole, const ScrollPocketOptions& options, double scale);
    void Hard(const Rect& whole, const ScrollPocketOptions& options);
    void Palette(const Rect& whole, const ScrollPocketOptions& options, double scale);
    void Glass(const Rect& whole, Appearance appearance, double scale);
    void VariableBlur(double radius);
    double Part() const { return shown_.Value() * uncovered_.Value(); }
    void Flat(const Rect& whole, const Color& color, double alpha);
    void Replay(const Rect& whole, double alpha, double blur = 0.0);
    void Separator(const Rect& whole, Appearance appearance, double scale);
    void Arrange(std::initializer_list<Render::Layer*> order);
    std::optional<double> now_;
    Runtime::AnimatedValue shown_{0.0};
    Runtime::AnimatedValue uncovered_{1.0};   // the conditional film: 1 while it shows, and for every other recipe
    std::optional<std::tuple<double, Appearance, bool>> filtered_;
    std::optional<ScrollPocketRecipe> recipe_;
    std::string group_;
    double replayBlur_ = 0.0;
    bool key_ = true;
    ContentsLayer mask_, replayMask_;   // outlive the layers that read them
    Render::Layer replay_, behind_, capture_, backdrop_, film_, extreme_, toned_, separator_, root_, captureRoot_;
};

// The mask of the pocket's blur, from its outer edge down: red the blur's part, green the fill's. 128 texels a point's pixel.
Image ScrollPocketMask(double height, bool toolbar, double scale);
// The mask of the soft pocket's blur, from its outer edge down: whole until `end` from the inner edge, none from `start` on (parts of the height).
enum class ScrollPocketTiming { Linear, EaseOut, EaseInEaseOut };
Image SoftPocketBlurMask(double start, double end, double scale, ScrollPocketTiming timing = ScrollPocketTiming::Linear);
// The soft pocket's replay, from its outer edge down: `alpha` until `end` from the inner edge, none at `start`.
Image SoftPocketReplayMask(double start, double end, double alpha, ScrollPocketTiming timing, double scale);

} // namespace Glassier::Components
