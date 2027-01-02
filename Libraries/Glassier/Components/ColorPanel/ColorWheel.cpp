#include <Glassier/Components/Button.h>
#include <Glassier/Components/ColorWheel.h>
#include <Glassier/Components/HierarchicalColors.h>

#include <algorithm>
#include <cmath>
#include <map>
#include <mutex>
#include <numbers>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: v mod 37 as the kernel takes it, v - floor(v / 37) * 37
float Mod37(float v) { return v - std::floor(v / 37.0f) * 37.0f; }

//@own: the wheel's picture of a pixel radius, made once and kept
std::shared_ptr<const Image> SharedWheel(double radius) {
    static std::mutex mutex;
    static std::map<double, std::shared_ptr<const Image>> made;
    std::lock_guard<std::mutex> lock(mutex);
    std::shared_ptr<const Image>& image = made[radius];
    if (!image) image = std::make_shared<const Image>(ColorWheelImage(radius));
    return image;
}

// A press follows the drag (NSPressGestureRecognizer, minimum duration 0): it starts only inside the circle, the place taken 1 left and 2
// up of the pointer and held on the rim; Shift keeps the angle of the press's first place. The arrows step width / 60 points (1 with Option).
class ColorWheelInput final : public Runtime::InputHandler {
public:
    //@own: UIKit has it as a UIControl that is dragged
    bool KeepsTouch() const override { return true; }
    ColorWheelInput(ColorHSB hsb, std::function<void(ColorHSB, bool)> changed) : hsb_(hsb), changed_(std::move(changed)) {}

    //@re D AppKit -[NSColorPickerWheelView _gestureRecognizer:shouldAttemptToRecognizeWithEvent:]
    bool Contains(Point point, Size size) const override {
        Point p{point.x - 1.0, size.height - point.y + 2.0};
        return ColorWheelInside(p, size.width);
    }

    //@re D AppKit -[NSColorPickerWheelView _updateColorForLocation:usingShift:]
    void OnPointer(Runtime::PointerPhase phase, Point point, Size size, int, Runtime::KeyModifiers modifiers) override {
        if (!changed_ || phase == Runtime::PointerPhase::Move || phase == Runtime::PointerPhase::Leave) return;
        const double side = size.width;
        const Point raw{point.x, side - point.y};
        Point p{raw.x - 1.0, raw.y + 2.0};
        ColorWheelInside(p, side);
        if (!modifiers.shift) {
            anchor_.reset();
        } else {
            if (!anchor_) anchor_ = raw;
            const Point c{side * 0.5, side * 0.5};
            const double ax = anchor_->x - c.x, ay = anchor_->y - c.y, length = ax * ax + ay * ay;
            if (length == 0.0) {
                p = c;
            } else {
                const double t = ((c.y - anchor_->y) * (c.y - p.y) + (c.x - anchor_->x) * (c.x - p.x)) / length;
                p = {c.x + t * ax, c.y + t * ay};
            }
        }
        const bool tracking = phase == Runtime::PointerPhase::Down || phase == Runtime::PointerPhase::Drag;
        const ColorHSB next = ColorWheelHSB(p, side, hsb_.brightness);
        hsb_.hue = next.hue, hsb_.saturation = next.saturation;
        changed_(hsb_, tracking);
    }

    //@re D AppKit -[NSColorPickerWheelView moveCurrentPointInDirection:]
    bool OnKey(Runtime::Key key, Runtime::KeyPhase phase, Runtime::KeyModifiers modifiers) override {
        if (!changed_ || phase == Runtime::KeyPhase::Up) return false;
        double dx = 0.0, dy = 0.0;
        switch (key) {
        case Runtime::Key::Left: dx = -1.0; break;
        case Runtime::Key::Right: dx = 1.0; break;
        case Runtime::Key::Up: dy = 1.0; break;
        case Runtime::Key::Down: dy = -1.0; break;
        default: return false;
        }
        const double side = side_;
        const double step = modifiers.option ? 1.0 : static_cast<double>(static_cast<long>(side / 60.0));
        const Point at = ColorWheelPoint(side, hsb_.hue, hsb_.saturation);
        Point p{at.x + step * dx, at.y + step * dy};
        ColorWheelInside(p, side);
        const ColorHSB next = ColorWheelHSB(p, side, hsb_.brightness);
        hsb_.hue = next.hue, hsb_.saturation = next.saturation;
        changed_(hsb_, false);
        return true;
    }
    bool Focusable() const override { return true; }
    void SetSide(double side) { side_ = side; }

private:
    ColorHSB hsb_;
    std::function<void(ColorHSB, bool)> changed_;
    std::optional<Point> anchor_;
    double side_ = ColorWheelMinimumSide;
};

} // namespace

// p is the pixel's centre (CoreImage's sampler position, (outside)) in the generator's y-up pixels: row i from the top is y = n - 1 - i.
//@re D CoreImage CI::sw_hsvwheeldithered
Image ColorWheelImage(double radius) {
    const int n = static_cast<int>(std::ceil(2.0 * radius));
    Image image = Image::Make(n, n);
    const float r = static_cast<float>(radius), dither = 1.0f / 256.0f;
    for (int i = 0; i < n; ++i) {
        for (int j = 0; j < n; ++j) {
            const float px = static_cast<float>(j) + 0.5f, py = static_cast<float>(n - 1 - i) + 0.5f;
            const float dx = px - r, dy = py - r;
            const float h = dx == 0.0f ? (dy > 0.0f ? 1.5f : -1.5f) : static_cast<float>(std::atan2(dy, dx) * 3.0 / 3.1415926);
            const float dist = std::sqrt(dx * dx + dy * dy);
            const float s = std::clamp(dist * (1.0f / r), 0.0f, 1.0f);
            float rgb[3];
            const float hues[3] = {h, h - 2.0f, h + 2.0f};
            for (int c = 0; c < 3; ++c) {
                const float t = std::clamp(std::fabs(3.0f - std::fabs(hues[c])) - 1.0f, 0.0f, 1.0f);
                const float smooth = t * t * (3.0f - 2.0f * t);
                rgb[c] = (1.0f - s) + s * smooth;
            }
            const float fx = static_cast<float>(j), fy = static_cast<float>(n - 1 - i);
            const float a = (fx * 13.0f + 1111.0f) / 17.0f, b = (fy * 11.0f + 7777.0f) / 19.0f;
            float m = a + b * Mod37(b + b * a);
            m = Mod37(m) * a;
            m = Mod37(m) * a;
            const float noise = (Mod37(m) / 37.0f - 0.5f) * dither;
            const float cover = std::clamp(r - dist, 0.0f, 1.0f);
            float* const out = &image.rgba[(static_cast<std::size_t>(i) * static_cast<std::size_t>(n) + static_cast<std::size_t>(j)) * 4];
            for (int c = 0; c < 3; ++c) out[c] = (rgb[c] + noise) * cover;
            out[3] = cover;
        }
    }
    return image;
}

//@re D AppKit -[NSColorPickerWheelView _pointFromColor:]
Point ColorWheelPoint(double side, double hue, double saturation) {
    const double c = side * 0.5;
    if (hue == 0.0 && saturation == 0.0) return {std::floor(c), std::floor(c)};
    const double angle = hue * 6.283185307179586;
    return {std::floor(c + std::cos(angle) * (c - 2.0) * saturation), std::floor(c + std::sin(angle) * (c - 2.0) * saturation)};
}

//@re D AppKit -[NSColorPickerWheelView _brightColorFromPoint:fullBrightness:]
ColorHSB ColorWheelHSB(Point point, double side, double brightness) {
    const double r = std::floor(side * 0.5);
    const double dx = point.x - r, dy = point.y - r;
    constexpr double pi = 3.141592653589793;
    double a = 0.0;
    if (dy == 0.0) a = dx < 0.0 ? pi : 0.0;
    else if (dx == 0.0) a = dy >= 0.0 ? 1.5707963267948966 : 4.7123889803846897;
    else {
        a = std::atan(dy / dx);
        if (dx <= 0.0) a += pi;
        else if (dy <= 0.0) a += 2.0 * pi;
    }
    ColorHSB hsb;
    hsb.hue = std::min(a / (2.0 * pi), 1.0);
    const double s = dx == 0.0 ? std::fabs(dy) * (1.0 / r) : dx / ((r - 2.0) * std::cos(hsb.hue * 2.0 * pi));
    hsb.saturation = std::min(s, 1.0);
    hsb.brightness = brightness;
    return hsb;
}

//@re D AppKit -[NSColorPickerWheelView _pointInPicker:]
bool ColorWheelInside(Point& point, double side) {
    const double r = std::floor(side * 0.5) - 1.0;
    const double dx = point.x - r, dy = point.y - r;
    if (dx * dx + dy * dy <= r * r) return true;
    const double slope = dx == 0.0 ? dy : dy / dx;
    const double t = std::sqrt(r * r / (slope * slope + 1.0));
    double u = std::floor(std::sqrt(r * r - t * t)), t2 = std::floor(t);
    if (dx < 0.0) t2 = -t2;
    if (dy < 0.0) u = -u;
    point = {r + 1.0 + t2, r + 1.0 + u};
    return false;
}

//@own: the usual HSB to RGB (hexcone) in place of _NXHSBToRGB, which is not read
Color ColorFromHSB(const ColorHSB& hsb, float alpha) {
    const double h = (hsb.hue >= 1.0 ? 0.0 : hsb.hue) * 6.0, s = hsb.saturation, v = hsb.brightness;
    const int sector = static_cast<int>(std::floor(h));
    const double f = h - sector, p = v * (1.0 - s), q = v * (1.0 - s * f), t = v * (1.0 - s * (1.0 - f));
    double r = v, g = t, b = p;
    switch (sector) {
    case 0: r = v, g = t, b = p; break;
    case 1: r = q, g = v, b = p; break;
    case 2: r = p, g = v, b = t; break;
    case 3: r = p, g = q, b = v; break;
    case 4: r = t, g = p, b = v; break;
    default: r = v, g = p, b = q; break;
    }
    return {static_cast<float>(r), static_cast<float>(g), static_cast<float>(b), alpha};
}

//@own: the usual RGB to HSB (hexcone) in place of NSColor's hueComponent and the others, which are not read
ColorHSB HSBOfColor(const Color& color) {
    const double r = color.r, g = color.g, b = color.b;
    const double high = std::max({r, g, b}), low = std::min({r, g, b}), range = high - low;
    ColorHSB hsb;
    hsb.brightness = high;
    hsb.saturation = high > 0.0 ? range / high : 0.0;
    if (range > 0.0) {
        double h = high == r ? (g - b) / range : high == g ? 2.0 + (b - r) / range : 4.0 + (r - g) / range;
        h /= 6.0;
        if (h < 0.0) h += 1.0;
        hsb.hue = h;
    }
    return hsb;
}

// The view is the square of the smaller offered side, never below 180 (NSColorPickerWheel.nib's holder); its circle is side - 2 at a 1 pt
// margin.
//@re D AppKit -[NSColorPickerWheelView setFrameSize:]
Runtime::Element ColorWheelView::body() {
    auto drawing = std::make_shared<ColorWheelDrawing>();
    drawing->hsb = hsb, drawing->pointer = pointer;
    drawing->appearance = Runtime::Env<AppearanceKey>();
    const double scale = Runtime::Env<DisplayScaleKey>();
    auto input = std::make_shared<ColorWheelInput>(hsb, changed);
    Runtime::LeafOptions leaf;
    leaf.kind = ColorWheelKind, leaf.mirrors = false;
    leaf.sizing = [drawing, input, scale](const Runtime::ProposedSize& proposed) {
        const double w = proposed.width.value_or(ColorWheelMinimumSide), h = proposed.height.value_or(w);
        const double side = std::max(ColorWheelMinimumSide, std::floor(std::min(w, h)));
        drawing->marker = ColorWheelPoint(side, drawing->hsb.hue, drawing->hsb.saturation);
        drawing->wheel = SharedWheel((side - 2.0) * 0.5 * scale);
        input->SetSide(side);
        return Size{side, side};
    };
    leaf.input = std::move(input);
    leaf.payload = std::move(drawing);
    return Runtime::Leaf(std::move(leaf));
}

// The wheel's picture over the circle (side - 2, 1 pt in), its brightness the layer's multiply colour (the generator's value scales the
// colour and, here, its dither too: seam WheelDither); the 2 pt systemFillColor stroke clipped to the circle (1 pt inside); the pointer
// drawn from the marker's place - 7, its own 15 points, plusDarker at a brightness of 0.5 or more, plusLighter below.
//@re D AppKit -[NSColorPickerWheelView drawRect:]
void AppendColorWheels(Runtime::DrawSpan list, Point origin, double scale, std::vector<ControlOverlay>& parts) {
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != ColorWheelKind || item.payload == nullptr) continue;
        const ContainerCut cut(item, origin, parts);
        const auto& d = *static_cast<const ColorWheelDrawing*>(item.payload.get());
        const double side = item.frame.width;
        const Rect circle{origin.x + item.frame.x + 1.0, origin.y + item.frame.y + 1.0, side - 2.0, side - 2.0};
        if (d.wheel) {
            ControlOverlay wheel;
            wheel.frame = circle, wheel.cornerRadius = circle.width * 0.5, wheel.picture = d.wheel;
            wheel.pictureKey = "wheel" + std::to_string(d.wheel->width);
            const auto v = static_cast<float>(d.hsb.brightness);
            wheel.multiply = {v, v, v, 1.0f};
            parts.push_back(std::move(wheel));
        }
        ControlOverlay rim;
        rim.frame = circle, rim.cornerRadius = circle.width * 0.5, rim.ring = 1.0;
        rim.color = SystemFillColor(HierarchicalLevel::Primary, d.appearance);
        parts.push_back(std::move(rim));
        if (d.pointer) {
            // Snapped to the backing pixels, as convertPointToBacking:, floor, convertPointFromBacking: do.
            const double px = std::floor(d.marker.x * scale) / scale, py = std::floor(d.marker.y * scale) / scale;
            ControlOverlay mark;
            mark.frame = {origin.x + item.frame.x + px - 7.0, origin.y + item.frame.y + (side - py) - 8.0, 15.0, 15.0};
            mark.picture = d.pointer, mark.pictureKey = "pointer";
            mark.plusDarker = d.hsb.brightness >= 0.5, mark.plusLighter = d.hsb.brightness < 0.5;
            parts.push_back(std::move(mark));
        }
    }
}

} // namespace Glassier::Components
