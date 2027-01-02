#include <Glassier/Components/Button.h>
#include <Glassier/Components/ColorSlider.h>
#include <Glassier/Components/GlassFlex.h>
#include <Glassier/Components/LayerParts.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <utility>

namespace Glassier::Components {

namespace {

// A press anywhere on the slider follows the drag; the value is x over the width, held between 0 and 1 (NSColorSlider, sub_18B29416C).
class ColorSliderInput final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    ColorSliderInput(std::function<void(double, bool)> changed, double value, double step, bool enabled, std::shared_ptr<Runtime::State<bool>> pressed,
                     std::shared_ptr<ColorSliderMotion> motion)
        : changed_(std::move(changed)), value_(value), step_(step), enabled_(enabled), pressed_(std::move(pressed)), motion_(std::move(motion)) {}

    bool Focusable() const override { return enabled_; }

    // moveRight: and moveUp: add the step, moveLeft: and moveDown: take it (left and right swap in a right-to-left layout, which Glassier's
    // panel is not), the value held in [0, 1]; only while enabled.
    //@re D AppKit sub_18B293F20
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers) override {
        if (phase == Runtime::KeyPhase::Up || !enabled_ || !changed_) return false;
        double sign = 0.0;
        if (key == Runtime::Key::Right || key == Runtime::Key::Up) sign = 1.0;
        if (key == Runtime::Key::Left || key == Runtime::Key::Down) sign = -1.0;
        if (sign == 0.0) return false;
        value_ = std::clamp(value_ + sign * step_, 0.0, 1.0);
        changed_(value_, false);
        return true;
    }

    //@re D AppKit sub_18B29416C
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers) override {
        if (!changed_ || phase == Runtime::PointerPhase::Move || phase == Runtime::PointerPhase::Leave || size.width <= 0.0) return;
        const bool tracking = phase == Runtime::PointerPhase::Down || phase == Runtime::PointerPhase::Drag;
        if (pressed_ && pressed_->Get() != tracking) pressed_->Set(tracking);
        const double value = std::clamp(point.x / size.width, 0.0, 1.0);
        if (motion_) {
            const std::lock_guard<std::mutex> lock(motion_->mutex);
            using P = ColorSliderPointer::Phase;
            motion_->pointer.push_back({phase == Runtime::PointerPhase::Down ? P::Down : tracking ? P::Drag : P::Up, point});
            if (phase == Runtime::PointerPhase::Down) motion_->position.Press(value);
            else if (tracking) motion_->position.Drag();
        }
        changed_(value, tracking);
    }

private:
    std::function<void(double, bool)> changed_;
    double value_, step_;
    bool enabled_;
    std::shared_ptr<Runtime::State<bool>> pressed_;
    std::shared_ptr<ColorSliderMotion> motion_;
};

// ColorSliderBackgroundFill: white in light, white at 0.2 in dark.
//@re D DesignLibrary sub_195DB48D4
Color BackgroundFill(Appearance appearance) {
    return appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, 0.2f} : Color{1.0f, 1.0f, 1.0f, 1.0f};
}

// The tile of 2s by 2s (s the height / 3) with squares at (0, 0) and (s, s), light 0.9 white, dark white, over a clear rest; repeated from
// `phase` points left of the picture's own left edge, so a knob's clone continues the track's.
//@re D DesignLibrary sub_195DB3804
std::shared_ptr<const Image> Checkerboard(double width, double height, double phase, double scale, Appearance appearance) {
    static std::mutex mutex;
    static std::map<std::tuple<double, double, double, double, bool>, std::shared_ptr<const Image>> made;
    const bool dark = appearance == Appearance::Dark;
    std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const Image>& image = made[{width, height, phase, scale, dark}];
    if (image) return image;
    const int w = std::max(1, static_cast<int>(std::lround(width * scale))), h = std::max(1, static_cast<int>(std::lround(height * scale)));
    Image tile = Image::Make(w, h);
    const double s = ColorSliderHeight / 3.0 * scale, white = dark ? 1.0 : 0.9;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const double px = x + 0.5 + phase * scale, py = y + 0.5;
            const long cx = static_cast<long>(std::floor(px / s)), cy = static_cast<long>(std::floor(py / s));
            if (((cx + cy) & 1) != 0) continue;
            float* const out = &tile.rgba[(static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)) * 4];
            out[0] = out[1] = out[2] = static_cast<float>(white), out[3] = 1.0f;
        }
    image = std::make_shared<const Image>(std::move(tile));
    return image;
}

//@own: a gradient's colours as a row of texels over `span` points from `start` points before its first location, premultiplied
std::shared_ptr<const Image> GradientRow(const std::vector<ColorStop>& stops, double length, double start, double span, double scale) {
    const int n = std::max(2, static_cast<int>(std::ceil(span * scale)));
    Image row = Image::Make(n, 1);
    for (int i = 0; i < n; ++i) {
        const double x = (i + 0.5) / scale - start;
        const Color c = ColorSliderGradientAt(stops, length > 0.0 ? x / length : 0.0);
        float* const out = &row.rgba[static_cast<std::size_t>(i) * 4];
        out[0] = c.r * c.a, out[1] = c.g * c.a, out[2] = c.b * c.a, out[3] = c.a;
    }
    return std::make_shared<const Image>(std::move(row));
}

//@own: a gradient's stops as part of a contents key
std::string StopsKey(const std::vector<ColorStop>& stops) {
    std::string key;
    for (const ColorStop& stop : stops) key += KeyOf(stop.color) + "@" + std::to_string(stop.location) + ";";
    return key;
}

} // namespace

//@re D DesignLibrary sub_195DB30D4
double ColorSliderKnobCentre(double value, double width) { return ColorSliderKnob * 0.5 + value * (width - ColorSliderKnob); }

//@re D DesignLibrary sub_195E0C824
double ColorSliderRingOpacity(const Color& color) { return 0.3 * (0.2126 * color.r + 0.7152 * color.g + 0.0722 * color.b) + 0.1; }

// LinearGradient's interpolation is not read: straight sRGB between the stops, clamped to the ends (seam GradientInterpolation).
//@own: the gradient's colour at a location
Color ColorSliderGradientAt(const std::vector<ColorStop>& stops, double location) {
    if (stops.empty()) return {};
    if (location <= stops.front().location) return stops.front().color;
    for (std::size_t i = 1; i < stops.size(); ++i) {
        if (location > stops[i].location) continue;
        const ColorStop& a = stops[i - 1];
        const ColorStop& b = stops[i];
        const double span = b.location - a.location;
        const auto t = static_cast<float>(span > 0.0 ? (location - a.location) / span : 1.0);
        return {a.color.r + (b.color.r - a.color.r) * t, a.color.g + (b.color.g - a.color.g) * t, a.color.b + (b.color.b - a.color.b) * t,
                a.color.a + (b.color.a - a.color.a) * t};
    }
    return stops.back().color;
}

// The slider's intrinsic height is the track's (B); its width is the one offered.
//@re D DesignLibrary sub_195E103F8
Runtime::Element ColorSliderView::body() {
    auto drawing = std::make_shared<ColorSliderDrawing>();
    drawing->stops = stops;
    std::sort(drawing->stops.begin(), drawing->stops.end(), [](const ColorStop& a, const ColorStop& b) { return a.location < b.location; });
    drawing->current = current, drawing->value = std::clamp(value, 0.0, 1.0), drawing->checkerThroughKnob = checkerThroughKnob;
    drawing->appearance = Runtime::Env<AppearanceKey>();
    const bool enabled = Runtime::Env<IsEnabledKey>();
    drawing->pressed = enabled && pressedState.Get();
    drawing->motion = *motion;
    Runtime::LeafOptions leaf;
    leaf.kind = ColorSliderKind, leaf.mirrors = false;
    leaf.sizing = [](const Runtime::ProposedSize& proposed) { return Size{proposed.width.value_or(ColorSliderKnob), ColorSliderHeight}; };
    leaf.input = std::make_shared<ColorSliderInput>(changed, value, step, enabled, std::make_shared<Runtime::State<bool>>(pressedState), *motion);
    leaf.payload = std::move(drawing);
    return Runtime::Leaf(std::move(leaf));
}

// The track, bottom to top: the background fill, the checkerboard, the first colour over the left B / 2, the gradient from B / 2 to W - B / 2,
// the last colour over the right B / 2, all inside the continuous capsule; then 1 pt strokes centred on its edge, the gradient's over the whole
// width, then black 0.1 (ColorSchemeContrast increased swaps both for ControlBorderShapeStyle: seam IncreasedContrast). The knob, A round, at
// its centre: the background fill, the checkerboard's clone when asked and the colour is not opaque, the colour, a black ring of 3.5 inside the
// edge at 0.3 luma + 0.1, a white ring of 2.5 inset 0.5. Pressed (Notes\DesignLibrary\ColorSliderPress26B131.md): the rings part grown to
// 2A with its colours cleared, the interior (backing, clone, colour at A) shown, and the control glass (Configuration.control) in a circle
// of 2A about the knob's centre over it, all on the press spring (ColorSlider.h). The glass's flex (.large, sources .interaction) stretches
// the circle by the press and the drag; its glow is not drawn: seam ColorSliderGlow.
//@re D DesignLibrary sub_195E0CAB4
bool AppendColorSliders(Runtime::DrawSpan list, Point origin, double scale, std::optional<double> time, std::vector<ControlOverlay>& parts,
                        std::vector<ControlGlass>& glasses) {
    bool moving = false;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ColorSliderKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts, &glasses);
        const auto& d = *static_cast<const ColorSliderDrawing*>(item.payload.get());
        // The knob's place through the body's spring: a new value is the spring's target, the first one is where it starts.
        double place = d.value;
        double step = 0.0;
        double press = d.pressed ? 1.0 : 0.0; // the press spring's value: 0 at rest, 1 pressed
        if (d.motion && time) {
            ColorSliderMotion& m = *d.motion;
            step = m.last ? std::max(0.0, *time - *m.last) : 0.0;
            m.last = *time;
            {
                const std::lock_guard<std::mutex> lock(m.mutex);
                place = m.position.Step(d.value, *time);
            }
            m.press.Advance(step);
            m.press.SetTarget(press);
            press = m.press.Value();
            moving = moving || m.position.NeedsFrame() || !m.press.Settled();
        }
        if (d.stops.empty()) continue;
        const double w = item.frame.width, b = ColorSliderHeight;
        const Rect track{origin.x + item.frame.x, origin.y + item.frame.y + (item.frame.height - b) * 0.5, w, b};
        const double radius = b * 0.5;
        const Color background = BackgroundFill(d.appearance);
        const auto fill = [&](const Rect& frame, double corner, const Color& color, bool continuous) {
            ControlOverlay part;
            part.frame = frame, part.cornerRadius = corner, part.color = color, part.continuous = continuous;
            return part;
        };
        parts.push_back(fill(track, radius, background, true));
        ControlOverlay checker;
        checker.frame = track, checker.cornerRadius = radius, checker.continuous = true;
        checker.picture = Checkerboard(w, b, 0.0, scale, d.appearance);
        checker.pictureKey = "checker" + std::to_string(w) + (d.appearance == Appearance::Dark ? "d" : "l");
        parts.push_back(std::move(checker));
        ControlOverlay first = fill(track, radius, d.stops.front().color, true);
        first.clip = Rect{track.x, track.y, radius, b};
        parts.push_back(std::move(first));
        ControlOverlay last = fill(track, radius, d.stops.back().color, true);
        last.clip = Rect{track.x + w - radius, track.y, radius, b};
        parts.push_back(std::move(last));
        const std::string key = StopsKey(d.stops);
        if (w > b) {
            ControlOverlay gradient;
            gradient.frame = {track.x + radius, track.y, w - b, b};
            gradient.picture = GradientRow(d.stops, w - b, 0.0, w - b, scale);
            gradient.pictureKey = "grad" + std::to_string(w) + key;
            parts.push_back(std::move(gradient));
        }
        const Rect edge{track.x - 0.5, track.y - 0.5, w + 1.0, b + 1.0};
        ControlOverlay stroke;
        stroke.frame = edge, stroke.cornerRadius = radius + 0.5, stroke.continuous = true, stroke.ring = 1.0;
        stroke.picture = GradientRow(d.stops, w, 0.5, w + 1.0, scale);
        stroke.pictureKey = "edge" + std::to_string(w) + key;
        parts.push_back(std::move(stroke));
        ControlOverlay black = fill(edge, radius + 0.5, {0.0f, 0.0f, 0.0f, 0.1f}, true);
        black.ring = 1.0;
        parts.push_back(std::move(black));

        const double a = ColorSliderKnob;
        const double left = ColorSliderKnobCentre(place, w) - a * 0.5;
        const Rect knob{track.x + left, track.y + (b - a) * 0.5, a, a};
        const double shown = std::clamp(press, 0.0, 1.0);
        // The glass and the rings part framed A * (1 + press) about the knob's centre (2A pressed).
        const double grown = a * (1.0 + press);
        const Rect ringFrame{knob.x + (a - grown) * 0.5, knob.y + (a - grown) * 0.5, grown, grown};
        const bool clone = d.checkerThroughKnob && d.current.a < 1.0f;
        const auto knobChecker = [&](double opacity) {
            ControlOverlay part;
            part.frame = knob, part.cornerRadius = a * 0.5, part.opacity = opacity;
            part.picture = Checkerboard(a, a, left, scale, d.appearance);
            part.pictureKey = "knobchecker" + std::to_string(left) + (d.appearance == Appearance::Dark ? "d" : "l");
            return part;
        };
        // The rings part, its colours going to clear as the press comes: the backing, the checkerboard's clone, the colour inside the
        // black ring, the white ring inset 0.5.
        if (shown < 1.0) {
            const double rest = 1.0 - shown;
            ControlOverlay backing = fill(ringFrame, grown * 0.5, background, false);
            backing.opacity = rest;
            parts.push_back(std::move(backing));
            if (clone) parts.push_back(knobChecker(rest));
            ControlOverlay colour = fill(ringFrame, grown * 0.5, d.current, false);
            colour.opacity = rest;
            parts.push_back(std::move(colour));
            ControlOverlay dark = fill(ringFrame, grown * 0.5, {0.0f, 0.0f, 0.0f, 1.0f}, false);
            dark.ring = 3.5, dark.opacity = ColorSliderRingOpacity(d.current) * rest;
            parts.push_back(std::move(dark));
            ControlOverlay light = fill({ringFrame.x + 0.5, ringFrame.y + 0.5, grown - 1.0, grown - 1.0}, (grown - 1.0) * 0.5, {1.0f, 1.0f, 1.0f, 1.0f}, false);
            light.ring = 2.5, light.opacity = rest;
            parts.push_back(std::move(light));
        }
        // The glass layer's interior (the backing, the clone, the colour) at the press's opacity.
        if (shown > 0.0) {
            ControlOverlay backing = fill(knob, a * 0.5, background, false);
            backing.opacity = shown;
            parts.push_back(std::move(backing));
            if (clone) parts.push_back(knobChecker(shown));
            ControlOverlay colour = fill(knob, a * 0.5, d.current, false);
            colour.opacity = shown;
            parts.push_back(std::move(colour));
        }
        Rect lens = ringFrame;
        if (d.motion && time) {
            ColorSliderMotion& m = *d.motion;
            GlassFlexConfiguration configuration;
            configuration.activation = FlexActivation::Automatic;
            configuration.interactionSource = true, configuration.movementSource = false;
            const GlassFlexSettings settings = GlassFlexSettingsOf(GlassFlexVariant::Large, {lens.width, lens.height});
            if (!m.flex) m.flex.emplace(settings, Size{lens.width, lens.height}, configuration, FlexPointer::Mouse);
            m.flex->SetSettings(settings, {lens.width, lens.height});
            m.flex->SetConfiguration(configuration);
            m.flex->SetEnabled(true);
            m.flex->Advance(step);
            std::vector<ColorSliderPointer> events;
            {
                const std::lock_guard<std::mutex> lock(m.mutex);
                events.swap(m.pointer);
            }
            for (const ColorSliderPointer& e : events) {
                const Point at{origin.x + item.frame.x + e.point.x, origin.y + item.frame.y + e.point.y};
                if (e.phase == ColorSliderPointer::Phase::Down) m.flex->Begin(at, lens);
                else if (e.phase == ColorSliderPointer::Phase::Drag) m.flex->Drag(at);
                else m.flex->End();
            }
            m.flex->Update({lens.x, lens.y});
            moving = moving || m.flex->NeedsFrame();
            // FlexEffectModifier: the scale about the view's centre, then the translation.
            const GlassFlexTransform t = m.flex->Transform();
            const double fw = lens.width * t.scaleX, fh = lens.height * t.scaleY;
            lens = {lens.x + (lens.width - fw) * 0.5 + t.translateX, lens.y + (lens.height - fh) * 0.5 + t.translateY, fw, fh};
        }
        if (press > 0.0 && lens.width > 0.0 && lens.height > 0.0)
            glasses.push_back({CapsuleGlass(lens, ControlSize::Regular, d.appearance, scale, Material::Recipe::GlassVariant::Control), std::nullopt, {}});
    }
    return moving;
}

} // namespace Glassier::Components
