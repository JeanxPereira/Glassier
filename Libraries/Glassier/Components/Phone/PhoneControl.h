#pragma once

// The controls as an iPhone has them (Notes: UIKit\Controls24B156.md): what a control of the kit becomes where the environment's idiom is
// Phone (Glassier/Components/Idiom.h). Each keeps a model for its node, which takes the finger and says what it shows; the draw list has
// them under one kind, each drawn by the function in its drawing.
//
// Seams: PhoneLensGlass: the lens of a lifted knob is the Mac knob's glass, _UILiquidLensView's own material and flex are not read, and its two
// looks change over with its growth. PhoneCatalogColors: what iOS names in its own catalog (tertiaryLabelColor, labelColor,
// systemGreenColor) is the Mac catalog's. PhoneLensImpulse: the push a lens is given as it is lifted and put down (0.032, 0.016) is not made.
#include <Glassier/Components/Button.h>
#include <Glassier/Components/ControlParts.h>
#include <Glassier/Components/SegmentedControl.h>
#include <Glassier/Components/Stepper.h>
#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Components {

inline constexpr const char* PhoneControlKind = "PhoneControl";

// Where a control is drawn, in body points, and what it is drawn into.
struct PhoneCanvas {
    Rect frame;
    double scale = 1.0;
    std::optional<double> time;   // none: at rest
    std::vector<ControlOverlay>& parts;
    std::vector<ControlGlass>& glasses;
};

struct PhoneDrawing {
    std::function<bool(const PhoneCanvas&)> append;   // true while it moves
    double opacity = 1.0;                             // a disabled one's
    bool enabled = true;
    // What a screen reader is told of it.
    std::string label = {};
    std::optional<int> checked = {};
    std::vector<double> range = {};   // value, least, most, step
    std::vector<std::string> titles = {};
    int selected = -1;
};

// The phone controls of a list; whether one of them moves.
bool AppendPhoneControls(Runtime::DrawSpan list, Point origin, double scale, std::optional<double> time, std::vector<ControlOverlay>& parts, std::vector<ControlGlass>& glasses);

enum class PhoneColor : std::uint8_t { SecondarySystemFill, TertiarySystemFill, ControlForeground, SystemBackground, ElevatedBackground };
Color PhoneSystemColor(PhoneColor color, Appearance appearance);

// UIKit's rubber band: a place past the ends is brought back to `range` from them at the most.
double RubberBand(double value, double least, double most, double range);

// The time since a control was last drawn.
class PhoneClock {
public:
    double Step(std::optional<double> time);

private:
    std::optional<double> last_;
};

// A knob that a finger lifts: a filled capsule at rest, a lens of glass while it is held.
class PhoneLens {
public:
    struct Look {
        Color fill;
        std::vector<DropShadow> shadows = {};
        Size lifted = {};   // its size once lifted
        Appearance appearance = Appearance::Light;
    };
    // The knob drawn in `rest`, `step` seconds after the last time.
    void Append(const PhoneCanvas& canvas, const Rect& rest, const Look& look, bool lifted, double step);
    bool Moving() const { return !lift_.Settled(); }

private:
    Runtime::AnimatedValue lift_{0.0};
    bool started_ = false;
};

inline constexpr Size PhoneSwitchSize{63.0, 28.0};
inline constexpr Size PhoneKnobSize{37.0, 24.0};

// UISwitch under a finger: a tap turns it over wherever the finger leaves, a drag of more than 25 points turns it as it goes.
class PhoneSwitchModel {
public:
    void Down(double x, bool on);
    void Move(double x);
    // The state asked for.
    bool Up();
    void Cancel() { held_ = false; }
    bool Held() const { return held_; }
    bool Shown(bool on) const { return held_ ? shown_ : on; }
    // The knob's middle under the finger.
    double KnobCenter(bool still) const;
    bool Append(const PhoneCanvas& canvas, bool on, bool still, Appearance appearance, const Color& green);

private:
    bool held_ = false, shown_ = false, dragged_ = false;
    double startX_ = 0.0, zero_ = 0.0, startCenter_ = 0.0, x_ = 0.0;
    Runtime::AnimatedValue center_{0.0}, track_{0.0};
    std::optional<bool> was_;
    PhoneClock clock_;
    PhoneLens lens_;
};

inline constexpr double PhoneSliderHeight = 34.0;

// UISlider under a finger: only the thumb is dragged, by how far the finger goes; it pulls past the ends, and goes on a little when let go.
class PhoneSliderModel {
public:
    // Whether a place is on the thumb.
    static bool Hits(Point at, Size size, double value);
    void Down(double x, double value, double time);
    // The value to tell, of 0 to 1.
    double Move(double x, double width, double time);
    double Up(double width);
    bool Held() const { return held_; }
    bool Append(const PhoneCanvas& canvas, double value, bool still, Appearance appearance);

private:
    bool held_ = false;
    double x_ = 0.0, target_ = 0.0;
    Runtime::VelocitySampler velocity_;
    Runtime::AnimatedValue shown_{0.0};
    bool started_ = false;
    PhoneClock clock_;
    PhoneLens lens_;
};
// The track past its ends: its frame in a slider of `size`, for a value that may be outside of 0 to 1.
Rect PhoneSliderTrack(Size size, double value);
// Where the track's fill ends, from the track's left.
double PhoneSliderFill(double width, double value);

inline constexpr Size PhoneStepperSize{94.0, 32.0};

// UIStepper under a finger: one step when it is let go, or one after another, faster and faster, while it is held.
class PhoneStepperModel {
public:
    // The half: 1 minus, 2 plus, 0 neither.
    static int HalfAt(Point at);
    void Down(int half);
    void Move(int half) { half_ = half; }
    // The step to take as the finger leaves: -1, 1 or 0.
    int Up();
    void Cancel() { held_ = false, half_ = 0; }
    // The step that fell due by `now`.
    int Due(double now);
    std::optional<double> Next() const;
    int Half() const { return half_; }

private:
    bool held_ = false;
    int half_ = 0, count_ = 0;
    std::optional<double> next_;
};

inline constexpr double PhoneSegmentInset = 2.0;

// UISegmentedControl under a finger: the selection is dragged when the finger began on it, else the segment it is let go on is selected.
class PhoneSegmentedModel {
public:
    void Down(double x, int count, double width, int selected);
    void Move(double x, bool near);
    // The segment to select, -1 for none.
    int Up();
    void Cancel() { held_ = false; }
    bool Lifted() const { return held_ && dragged_; }
    int Shown(int selected) const { return Lifted() && at_ >= 0 ? at_ : selected; }
    bool Append(const PhoneCanvas& canvas, int count, int selected, Appearance appearance);

private:
    int SegmentAt(double x) const;
    bool held_ = false, dragged_ = false;
    int count_ = 0, from_ = -1, at_ = -1;
    double width_ = 0.0, startX_ = 0.0, x_ = 0.0;
    Runtime::AnimatedValue center_{0.0};
    bool started_ = false;
    PhoneClock clock_;
    PhoneLens lens_;
};

// A button's measures at a size (UIButton.Configuration).
struct PhoneButtonMetrics {
    double pointSize = 17.0, horizontal = 12.0, vertical = 7.0, symbolSize = 20.0;
};
PhoneButtonMetrics PhoneButtonMetricsOf(ControlSize size, bool titled, DynamicTypeSize type);
struct PhoneButtonColors {
    Color fill, label;
};
// .bordered's colours (UIButton.Configuration.gray()), or .borderedProminent's (filled()).
PhoneButtonColors PhoneButtonColorsOf(bool prominent, InteractionState state, Appearance appearance);

Runtime::Element PhoneSwitch(bool on, std::function<void(bool)> action);
Runtime::Element PhoneSlider(double value, std::function<void(double)> action);
Runtime::Element PhoneStepper(StepperModel model, std::function<void(double)> action);
Runtime::Element PhoneSegmented(std::vector<std::string> titles, int selected, std::function<void(int)> action);
struct PhoneButtonOptions {
    bool prominent = false;
    std::optional<std::string> symbol = {};
    std::optional<bool> on = {};
    bool fills = false;
};
Runtime::Element PhoneButton(std::string title, std::function<void()> action, PhoneButtonOptions options);

} // namespace Glassier::Components
