#include <Glassier/Components/ProgressIndicator.h>

#include <Glassier/Components/HierarchicalColors.h>

#include <Glassier/Asset/Catalog.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <span>
#include <utility>

namespace Glassier::Components {

namespace {

//@re D AppKit -[NSProgressIndicator accessibilityRoleAttribute]
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    const auto& d = *static_cast<const ProgressBarDrawing*>(item.payload.get());
    node.role = Runtime::AccessibilityRole::Progress;
    if (!d.indeterminate) node.range = {d.progress, 0.0, 1.0, 0.0};
}

} // namespace

//@own: the bar as a leaf: no intrinsic width (the proposal's), the intrinsic height of its size
Runtime::Element ProgressBarView::body() {
    auto drawing = std::make_shared<ProgressBarDrawing>();
    drawing->progress = std::clamp(progress.value_or(0.0), 0.0, 1.0);
    drawing->indeterminate = !progress.has_value();
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->appearsActive = Runtime::Env<AppearsActiveKey>();
    drawing->motion = *motion;
    const double height = ProgressBarIntrinsicHeight(drawing->controlSize);
    Runtime::LeafOptions leaf;
    leaf.kind = ProgressBarKind;
    leaf.sizing = [height](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(0.0), height}; };
    leaf.payload = std::move(drawing);
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

//@own: ProgressView(value:)
Runtime::Element ProgressBar(double progress) { return ProgressBarView{progress}; }
//@own: ProgressView() in the linear style
Runtime::Element ProgressBar() { return ProgressBarView{std::nullopt}; }

namespace {

// The gradient (locations [0.4, 1], startPoint (1, 0), endPoint (0, 0)) as a fill of the accent at the second colour's alpha a under an
// opaque ramp of the accent (source over: r + a - r a, the gradient's alpha), the ramp's alpha r: alpha 0 at the left end to 1 at 60 % of the width, 1 beyond (mirrored, the other way). Pictures of white, so the
// overlay's multiply tints them.
//@own: the gradient's ramp, made once
std::shared_ptr<const Image> Ramp(bool mirrored) {
    static const std::shared_ptr<const Image> ramps[2] = {[] {
        constexpr int n = 100;
        Image ramp = Image::Make(n, 1);
        for (int x = 0; x < n; ++x) {
            const float a = std::min(1.0f, (static_cast<float>(x) + 0.5f) / (0.6f * n));
            std::fill_n(&ramp.rgba[static_cast<std::size_t>(x) * 4], 4, a);
        }
        return std::make_shared<const Image>(std::move(ramp));
    }(), [] {
        constexpr int n = 100;
        Image ramp = Image::Make(n, 1);
        for (int x = 0; x < n; ++x) {
            const float a = std::min(1.0f, (static_cast<float>(n - 1 - x) + 0.5f) / (0.6f * n));
            std::fill_n(&ramp.rgba[static_cast<std::size_t>(x) * 4], 4, a);
        }
        return std::make_shared<const Image>(std::move(ramp));
    }()};
    return ramps[mirrored ? 1 : 0];
}

// Linear keyframes (the CAKeyframeAnimation default) at `u` of the key times.
//@re D QuartzCore CA::Render::KeyframeAnimation::apply
double Keyframes(double u, std::span<const double> times, std::span<const double> values) {
    if (u <= times.front()) return values.front();
    for (std::size_t i = 1; i < times.size(); ++i)
        if (u <= times[i]) return values[i - 1] + (values[i] - values[i - 1]) * (u - times[i - 1]) / (times[i] - times[i - 1]);
    return values.back();
}

} // namespace

// The sweep at `elapsed` seconds: the mirror's discrete keyframes split the 1.9 s; the 0.95 s sweep group repeats twice and holds its
// animations' last values (fill forwards) after 0.83 s. Between the widening (ending at 0.174) and the narrowing (from 0.747, from the
// max width) the gradient is taken as held at 200 (the basic animations' fill modes are not read: seam IndeterminateWidenFill).
//@re D AppKit sub_18B3E5CF8
IndeterminateFrame IndeterminateAt(double elapsed, double w, double h) {
    IndeterminateFrame f;
    const double cycle = std::fmod(std::max(0.0, elapsed), IndeterminateCycle);
    f.mirrored = cycle >= IndeterminateCycle * 0.5;
    const double s = std::min(std::fmod(cycle, IndeterminateSweep), IndeterminateMove);
    const double u = s / IndeterminateMove;
    const double from = h * 0.5 - 48.0, to = w - h * 0.5;
    f.pillX = from + (to - from) * TimingFunctionAt(EaseInEaseOutPoints, s, IndeterminateMove);
    static constexpr double transformTimes[] = {0.0, 0.05, 0.58, 0.8181818181818181, 1.0};
    static constexpr double sx[] = {0.6, 1.0, 1.0, 1.0, 0.6}, sy[] = {1.0, 0.7, 1.0, 1.0, 1.0};
    f.scaleX = Keyframes(u, transformTimes, sx), f.scaleY = Keyframes(u, transformTimes, sy);
    const double widenBegin = IndeterminateMove * 0.01, widenEnd = widenBegin + IndeterminateMove * 0.2;
    const double narrowBegin = IndeterminateMove - IndeterminateMove * 0.1, narrowEnd = narrowBegin + 0.083;
    const double span = IndeterminateMaxWidth - IndeterminateBaseWidth;
    if (s < widenBegin) f.gradientWidth = IndeterminateBaseWidth;
    else if (s < widenEnd) f.gradientWidth = IndeterminateBaseWidth + span * (s - widenBegin) / (widenEnd - widenBegin);
    else if (s < narrowBegin) f.gradientWidth = IndeterminateMaxWidth;
    else f.gradientWidth = IndeterminateMaxWidth - span * std::min(1.0, (s - narrowBegin) / (narrowEnd - narrowBegin));
    static constexpr double colourTimes[] = {0.0, 0.1, 0.35, 0.55, 0.85, 1.0};
    static constexpr double fade[] = {1.0, 1.0, 0.0, 0.0, 1.0, 1.0};
    f.fade = Keyframes(u, colourTimes, fade);
    return f;
}

// The bar layer (height 8, 6 small and mini) centred in the view: the track (fill and 0.5 border), then the pill base clipped to the
// capsule and the determinate pill in it: left edge at -0.1 H, H / 2 corners, x-scaled about its left edge, filled with the accent
// (lightGrayColor, white 2/3, in an inactive window). A changed progress animates from the previous model value over 0.5 s, a running
// group keeping its begin time.
//@re D AppKit sub_18B3E4BE0
bool AppendProgressBars(Runtime::DrawSpan list, Point origin, std::optional<double> time, std::vector<ControlOverlay>& parts) {
    bool moving = false;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ProgressBarKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const ProgressBarDrawing*>(item.payload.get());
        const double h = ProgressBarHeight(d.controlSize);
        const Rect bar{origin.x + item.frame.x, origin.y + item.frame.y + (item.frame.height - h) * 0.5, item.frame.width, h};
        ControlOverlay track;
        track.frame = bar, track.cornerRadius = h * 0.5, track.color = ProgressTrackFill(d.appearance);
        parts.push_back(track);
        ControlOverlay border = track;
        border.color = ProgressTrackBorder(d.appearance), border.ring = ProgressTrackBorderWidth;
        parts.push_back(border);
        const Color accent = d.appearsActive ? AccentColor(d.appearance) : Color{2.0f / 3.0f, 2.0f / 3.0f, 2.0f / 3.0f, 1.0f};
        if (d.indeterminate) {
            if (time && d.motion && !d.motion->start) d.motion->start = *time;
            const IndeterminateFrame f = IndeterminateAt(time && d.motion ? *time - *d.motion->start : 0.0, bar.width, h);
            moving = moving || time.has_value();
            // The gradient: from the pill's left edge, the pill's transform on it; the base mirrors x to W - x.
            const double gw = f.gradientWidth;
            double x = bar.x + f.pillX;
            if (f.mirrored) x = bar.x + bar.width - f.pillX - gw;
            ControlOverlay solid;
            solid.frame = {x, bar.y, gw, h};
            solid.cornerRadius = h * 0.5, solid.scaleY = f.scaleY, solid.color = accent, solid.opacity = f.fade;
            solid.clip = bar, solid.clipRadius = h * 0.5;
            // The pill's x scale about its left edge, the right edge on the mirrored side.
            solid.scaleX = f.scaleX, solid.scaleFromRight = f.mirrored;
            ControlOverlay ramp = solid;
            ramp.picture = Ramp(f.mirrored), ramp.pictureKey = f.mirrored ? "indeterminateRampMirrored" : "indeterminateRamp";
            ramp.multiply = accent, ramp.opacity = 1.0;
            if (solid.opacity > 0.0) parts.push_back(std::move(solid));
            parts.push_back(std::move(ramp));
            continue;
        }
        ProgressPillEnd end = ProgressPillEndFor(d.progress, bar.width, h);
        if (d.motion && time) {
            ProgressBarMotion& m = *d.motion;
            if (m.running && *time - m.running->begin >= ProgressDeterminateDuration) m.running.reset();
            if (m.shown && *m.shown != d.progress) m.running = ProgressRetarget(m.running ? &*m.running : nullptr, *m.shown, d.progress, bar.width, h, *time);
            m.shown = d.progress;
            if (m.running) {
                end = ProgressPillAt(*m.running, *time);
                moving = true;
            }
        }
        ControlOverlay pill;
        pill.frame = {bar.x + ProgressPillX(h), bar.y, end.width, h};
        pill.cornerRadius = h * 0.5, pill.scaleX = end.scaleX;
        pill.color = accent;
        pill.clip = bar, pill.clipRadius = h * 0.5;
        parts.push_back(std::move(pill));
    }
    return moving;
}

} // namespace Glassier::Components
