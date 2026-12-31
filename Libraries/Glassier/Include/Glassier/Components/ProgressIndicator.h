#pragma once

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/GlassButtonMetrics.h>
#include <Glassier/Runtime/View.h>

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// NSProgressIndicator's bar of macOS 27.2.1 (26B131) as NSProgressIndicatorSolariumVisualProvider draws it: AppKit's own layer tree
// (AppKit.ProgressIndicatorLayer), a capsule track and a pill of the accent colour in it. Notes: AppKit\StepperProgress26B131.md, 5 and 6.
namespace Glassier::Asset { class Catalog; }

namespace Glassier::Components {

// The view's intrinsic height (its width is the proposal's): 20, 12 for small and mini.
double ProgressBarIntrinsicHeight(ControlSize controlSize);
// The bar layer's height, centred in the view: 8, 6 for small and mini.
double ProgressBarHeight(ControlSize controlSize);

// The track's fill and its 0.5 border, by the appearance's best match of Aqua and DarkAqua.
//@re D AppKit sub_18B3E3D70
inline constexpr double ProgressTrackBorderWidth = 0.5;
Color ProgressTrackFill(Appearance appearance);
Color ProgressTrackBorder(Appearance appearance);

// CAMediaTimingFunction's easeInEaseOut (function_values[4], float32 as stored) and the epsilon CA::Render::Animation::map_time hands
// TimingFunction::evaluate: 0.001 over the animation's duration.
//@re D QuartzCore -[CAMediaTimingFunctionBuiltin _getPoints:]
inline constexpr std::array<double, 4> EaseInEaseOutPoints{static_cast<double>(0.42f), 0.0, static_cast<double>(0.58f), 1.0};
// CAMediaTimingFunction's easeOut (function_values[3], at 0x18e1193b0).
//@re D QuartzCore -[CAMediaTimingFunctionBuiltin _getPoints:]
inline constexpr std::array<double, 4> EaseOutPoints{0.0, 0.0, static_cast<double>(0.58f), 1.0};
double TimingFunctionAt(const std::array<double, 4>& points, double elapsed, double duration);

// The determinate pill's width animation: 0.5 s on easeInEaseOut.
//@re D AppKit sub_18B3E53B8
inline constexpr double ProgressDeterminateDuration = 0.5;

// One end of the determinate pill: its bounds width and the x scale of its transform (anchor (0, 0.5), so about its left edge). A pill
// of p * W wider than the bar's height H is that wide and unscaled; a narrower one is H wide under initialSquashTransform, scale(0.6, 1, 1).
struct ProgressPillEnd {
    double width = 0.0;
    double scaleX = 1.0;
};
ProgressPillEnd ProgressPillEndFor(double progress, double barWidth, double barHeight);

// The pill's position.x (the left edge, by its anchor): H * 0.5 + H * -0.6, whatever the progress. Its corner radius is H / 2 on the layer,
// so the squash scales the corners into ellipses; the base clips it to its own bounds with radius H / 2.
double ProgressPillX(double barHeight);

// The group under determinateAnimationKey: width on easeInEaseOut, transform linear (no timing function set), both 0.5 s from `begin`.
struct ProgressPillAnimation {
    double begin = 0.0;
    ProgressPillEnd from;
    ProgressPillEnd to;
};
// A new progress: from the previous model value (not the presentation's) to the new one; a group still running under the key gives its
// beginTime to the new one, which keeps the whole 0.5 s. When a finished group stops counting as running is CA's removedOnCompletion,
// not read here: the owner passes `running` only while it holds one.
ProgressPillAnimation ProgressRetarget(const ProgressPillAnimation* running, double previousProgress, double progress, double barWidth,
                                       double barHeight, double now);
ProgressPillEnd ProgressPillAt(const ProgressPillAnimation& animation, double now);

// What a determinate bar keeps between frames: the progress drawn last and the group under determinateAnimationKey while it runs.
// The first display sets the pill without an animation.
struct ProgressBarMotion {
    std::optional<double> shown;
    std::optional<double> start;   // the indeterminate sweep's first frame
    std::optional<ProgressPillAnimation> running;
};

// The indeterminate sweep (sub_18B3E5E8C): a 1.9 s group repeating, the base mirrored by a discrete keyframe for its second half; in each
// half a 0.95 s sweep holding the 0.83 s cycle: the pill's position.x on easeInEaseOut from H/2 - 48 to W - H/2, its transform keyframed
// (squash 0.6, y 0.7, identity, identity, squash at 0, 0.05, 0.58, 0.818, 1), its gradient widened 80 to 200 over 0.0083..0.174 and back
// over 0.747..0.83, the gradient's second colour's alpha keyframed 1, 1, 0, 0, 1, 1 at 0, 0.1, 0.35, 0.55, 0.85, 1.
//@re D AppKit sub_18B3E5E8C
inline constexpr double IndeterminateCycle = 1.9, IndeterminateSweep = 0.95, IndeterminateMove = 0.83;
//@re D AppKit sub_18B3E60CC
inline constexpr double IndeterminateBaseWidth = 80.0, IndeterminateMaxWidth = 200.0;
struct IndeterminateFrame {
    bool mirrored = false;     // the base's transform mirrored (x to W - x)
    double pillX = 0.0;        // the pill's left edge (position.x, anchor (0, 0.5)) in the bar
    double scaleX = 1.0, scaleY = 1.0;   // the pill's transform about its left edge and vertical centre
    double gradientWidth = 0.0;          // the gradient's bounds width, from the pill's left edge
    double fade = 1.0;                   // the gradient's second colour's alpha (the accent at the left end)
};
IndeterminateFrame IndeterminateAt(double elapsed, double barWidth, double barHeight);

struct ProgressBarDrawing {
    double progress = 0.0;
    bool indeterminate = false;
    ControlSize controlSize = ControlSize::Regular;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    std::shared_ptr<ProgressBarMotion> motion;
};

struct ProgressBarView {
    std::optional<double> progress;   // none: indeterminate
    Runtime::State<std::shared_ptr<ProgressBarMotion>> motion = std::make_shared<ProgressBarMotion>();
    Runtime::Element body();
};

// ProgressView(value:) in the linear style: NSProgressIndicator's determinate bar, `progress` clamped to 0..1.
Runtime::Element ProgressBar(double progress);
// ProgressView() in the linear style: the indeterminate bar, sweeping while it is shown.
Runtime::Element ProgressBar();

inline constexpr const char* ProgressBarKind = "ProgressBar";

// The bars of the list at the host's `time` (none: the final geometry); true while a pill still moves or a bar is indeterminate.
bool AppendProgressBars(Runtime::DrawSpan list, Point origin, std::optional<double> time, std::vector<ControlOverlay>& parts);

// The indeterminate spinner (CoreUI element 28, part 121): 24 frames of a sprite sheet per sheet size (0: 32 point frames, regular and
// large; 1: 16 point, small and mini) and presentation state (0 active, 1 inactive), read from Aqua.car and DarkAqua.car at @2x.
struct SpinnerArt {
    std::vector<std::shared_ptr<const Image>> light[2][2], dark[2][2];   // [sheet size][presentation state]
};
std::shared_ptr<const SpinnerArt> LoadSpinnerArt(const Asset::Catalog& aqua, const Asset::Catalog& darkAqua, std::string* error);
// The view's side without CoreUI metrics (_NSProgressIndicatorGetDesiredFrameSize): 32, 16 small, 10 mini.
double SpinnerSide(ControlSize controlSize);
// The frame shown `elapsed` seconds after the animation began: the layer path's discrete contentsRect keyframes, 30 a second.
int SpinnerFrameAt(double elapsed, int frames);

struct SpinnerDrawing {
    ControlSize controlSize = ControlSize::Regular;
    Appearance appearance = Appearance::Light;
    bool appearsActive = true;
    std::shared_ptr<const SpinnerArt> art;
    std::shared_ptr<std::optional<double>> start;   // the host time of the first frame
};

struct SpinnerView {
    std::shared_ptr<const SpinnerArt> art;
    Runtime::State<std::shared_ptr<std::optional<double>>> start = std::make_shared<std::optional<double>>();
    Runtime::Element body();
};
// ProgressView() in the circular style: NSProgressIndicator's indeterminate spinner. Its art is the environment's (ControlArtKey) unless given.
Runtime::Element Spinner(std::shared_ptr<const SpinnerArt> art = {});

inline constexpr const char* SpinnerKind = "Spinner";
// The spinners of the list; true while one turns (always, with a time).
bool AppendSpinners(Runtime::DrawSpan list, Point origin, std::optional<double> time, std::vector<ControlOverlay>& parts);

} // namespace Glassier::Components
