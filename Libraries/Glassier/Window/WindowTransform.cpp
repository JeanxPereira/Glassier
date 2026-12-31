#include <Glassier/Window/WindowTransform.h>

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <limits>
#include <numbers>

namespace Glassier::Window {

namespace {

//@re D QuartzCore -[CASpringAnimation initWithPerceptualDuration:bounce:]
constexpr double kTwoPi = 6.283185307179586;

//@re D QuartzCore -[CASpringAnimation initWithPerceptualDuration:bounce:]
constexpr double kFourPi = 12.566370614359172;

// qword_18E1169D0, the epsilon -[CASpringAnimation settlingDuration] hands to durationForEpsilon:.
//@re D QuartzCore -[CASpringAnimation durationForEpsilon:]
constexpr double kSettlingEpsilon = 0.001;

//@re D QuartzCore -[CASpringAnimation durationForEpsilon:]
constexpr double kEpsilonFloor = 0.000001;

//@re D QuartzCore -[CASpringAnimation durationForEpsilon:]
constexpr double kScanStep = 0.1;

//@re D QuartzCore -[CASpringAnimation durationForEpsilon:]
constexpr double kScanHold = 1.0;

//@re D QuartzCore -[CASpringAnimation durationForEpsilon:]
constexpr double kLargestDuration = 3.4028234663852886e38;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderInDuration = 0.5;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderInPerceptualDuration = 0.3;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderInBounceLargest = 0.35;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderInBounceRange = 0.09999999999999998; // subtracted over the window's share of the screen

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderInShareStart = 0.2847222222222222;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderInShareSpan = 0.7152777777777778;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderInVelocity = 11.5;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderOutDuration = 0.25;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderOutPerceptualDuration = 0.1812;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderOutBounce = 0.0;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kOrderOutVelocity = 13.0;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kScaleAmount = 0.98;

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
constexpr double kSlowMotionFactor = 4.0;

//@re D AppKit ___55-[_NSWindowTransformAnimation _configureAnimationBlock]_block_invoke_3
constexpr double kOrderOutBlurRadius = 5.0; // times the spring's position

// _NSWindowTransformConstructMagnificationTransform floors the scale; the window's own caller passes the snapped value through it.
//@re D AppKit _NSWindowTransformConstructMagnificationTransform
constexpr double kScaleFloor = 0.001;

// CA::Render::SpringAnimation::State, the coefficients of the closed form that State::update builds.
struct SpringState {
    double omega0;   // sqrt(stiffness / mass)
    double zeta;     // damping ratio
    double rate;     // damped frequency (under 1), unused otherwise
    double cosCoef;  // 1.0
    double sinCoef;  // the term State::update derives from the velocity
};

//@re D QuartzCore CA::Render::SpringAnimation::State::update
SpringState StateUpdate(double mass, double stiffness, double damping, double velocity) {
    SpringState state{};
    state.omega0 = std::sqrt(stiffness / mass);
    const double critical = std::sqrt(stiffness * mass);
    state.zeta = damping / (critical + critical);
    state.cosCoef = 1.0;
    if (state.zeta >= 1.0) {
        // allowsOverdamping is set by initWithPerceptualDuration:bounce:, and a zeta above 1 is not reachable with a bounce of 0 or more.
        state.rate = 0.0;
        state.sinCoef = state.omega0 - velocity;
    } else {
        state.rate = std::sqrt(-(state.zeta * state.zeta + -1.0)) * state.omega0;
        state.sinCoef = -(velocity - state.zeta * state.omega0) / state.rate;
    }
    return state;
}

//@re D QuartzCore CA::Render::SpringAnimation::State::eval
double StateEval(const SpringState& state, double time) {
    if (state.zeta < 1.0) {
        const double envelope = std::exp(-(time * state.zeta) * state.omega0);
        return 1.0 - (std::sin(state.rate * time) * state.sinCoef + std::cos(state.rate * time) * state.cosCoef) * envelope;
    }
    return 1.0 - (state.cosCoef + state.sinCoef * time) * std::exp(-(time * state.omega0));
}

//@re D QuartzCore -[CASpringAnimation initWithPerceptualDuration:bounce:]
double Stiffness(const PerceptualSpring& spring) {
    if (spring.perceptualDuration <= 0.0) return std::numeric_limits<double>::infinity();
    return kTwoPi / spring.perceptualDuration * (kTwoPi / spring.perceptualDuration);
}

//@re D QuartzCore -[CASpringAnimation initWithPerceptualDuration:bounce:]
double Damping(const PerceptualSpring& spring) {
    const double ratio = spring.bounce >= 0.0 ? 1.0 - spring.bounce : 1.0 / (spring.bounce + 1.0);
    return ratio * kFourPi / spring.perceptualDuration;
}

//@re D QuartzCore -[CASpringAnimation durationForEpsilon:]
double DurationForEpsilon(const SpringState& state, double epsilon) {
    double found;
    if (state.zeta == 0.0) {
        found = std::numeric_limits<double>::infinity();
    } else {
        const double floorEpsilon = std::max(epsilon, kEpsilonFloor);
        if (state.zeta >= 1.0) {
            found = -1.0;
            double nearest = std::numeric_limits<double>::infinity();
            for (double i = 0.0;; i = i + kScanStep) {
                const double distance = std::fabs(1.0 - StateEval(state, i));
                if (!std::isfinite(distance)) break;
                if (nearest >= floorEpsilon) {
                    if (distance < nearest) {
                        found = i;
                        nearest = distance;
                    }
                } else if (distance >= floorEpsilon) {
                    nearest = std::numeric_limits<double>::infinity();
                } else if (i - found > kScanHold) {
                    break;
                }
            }
        } else {
            found = std::max(-std::log(floorEpsilon / (std::fabs(state.cosCoef) + std::fabs(state.sinCoef))) / (state.omega0 * state.zeta), 0.0);
        }
    }
    // The animation's speed is 1.
    return std::min(std::fabs(found), kLargestDuration);
}

//@own: the scale of one axis at a spring position, the order-in block's s = a - (a - 1) x and the order-out block's s = 1 - (1 - a) x being the same line between two ends
double ScaleAt(TransformKind kind, double amount, double position) {
    return kind == TransformKind::OrderIn ? amount - (amount + -1.0) * position : 1.0 - (1.0 - amount) * position;
}

} // namespace

//@re D QuartzCore -[CASpringAnimation settlingDuration]
double SpringSettlingDuration(const PerceptualSpring& spring) {
    // The velocity is not set yet when initWithPerceptualDuration:bounce: stores the duration.
    return DurationForEpsilon(StateUpdate(1.0, Stiffness(spring), Damping(spring), 0.0), kSettlingEpsilon);
}

//@re D QuartzCore -[CASpringAnimation _solveForInput:]
float SpringSolveForInput(const PerceptualSpring& spring, float input) {
    const SpringState state = StateUpdate(1.0, Stiffness(spring), Damping(spring), spring.velocity);
    return static_cast<float>(StateEval(state, SpringSettlingDuration(spring) * static_cast<double>(input)));
}

//@re D QuartzCore -[CASpringAnimation _solveForInput:]
float SpringSolveForInput(double stiffness, double damping, double duration, float input) {
    return static_cast<float>(StateEval(StateUpdate(1.0, stiffness, damping, 0.0), duration * static_cast<double>(input)));
}

//@re D QuartzCore -[CASpringAnimation durationForEpsilon:]
double SpringDurationForEpsilon(double stiffness, double damping, double epsilon) { return DurationForEpsilon(StateUpdate(1.0, stiffness, damping, 0.0), epsilon); }

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
TransformParameters OrderInParameters(Size window, Size screen, bool slowMotion) {
    const double share = std::max(window.width, window.height) / std::min(screen.width, screen.height);
    const double position = std::max(std::min((share + -kOrderInShareStart) / kOrderInShareSpan, 1.0), 0.0);
    TransformParameters parameters{};
    parameters.duration = kOrderInDuration * (slowMotion ? kSlowMotionFactor : 1.0);
    parameters.spring = {kOrderInPerceptualDuration, position * -kOrderInBounceRange + kOrderInBounceLargest, kOrderInVelocity};
    parameters.scaleAmount = kScaleAmount;
    return parameters;
}

//@re D AppKit -[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]
TransformParameters OrderOutParameters(bool slowMotion) {
    TransformParameters parameters{};
    parameters.duration = kOrderOutDuration * (slowMotion ? kSlowMotionFactor : 1.0);
    parameters.spring = {kOrderOutPerceptualDuration, kOrderOutBounce, kOrderOutVelocity};
    parameters.scaleAmount = kScaleAmount;
    return parameters;
}

//@re D AppKit ___55-[_NSWindowTransformAnimation _configureAnimationBlock]_block_invoke_3
TransformSample TransformAt(TransformKind kind, const TransformParameters& parameters, double progress) {
    TransformSample sample{};
    sample.progress = progress;
    // The block takes the linear progress as a float.
    const float position = SpringSolveForInput(parameters.spring, static_cast<float>(progress));
    sample.spring = position;
    sample.scale = ScaleAt(kind, parameters.scaleAmount, position);
    if (kind == TransformKind::OrderOut) {
        sample.alpha = 1.0 - static_cast<double>(position);
        sample.blurRadius = static_cast<double>(position * static_cast<float>(kOrderOutBlurRadius));
    } else {
        sample.alpha = 1.0; // the order-in block writes no alpha
        sample.blurRadius = 0.0;
    }
    return sample;
}

//@re D AppKit ___55-[_NSWindowTransformAnimation _configureAnimationBlock]_block_invoke.87
double SnapScale(double scale, double extent, double backingScale) {
    const double scaled = extent * backingScale * scale * 0.5;
    const double snapped = scaled != 0.0 ? std::round(scaled) / scaled * scale : scale;
    return std::max(snapped, kScaleFloor);
}

//@own: the animation's own clock; AppKit's NSAnimation keeps it from the display link
void TransformAnimation::Start(TransformKind kind, const TransformParameters& parameters, double now) {
    kind_ = kind;
    parameters_ = parameters;
    start_ = now;
    running_ = true;
}

//@own: moves the start of the running animation
void TransformAnimation::Restart(double now) {
    start_ = now;
}

//@own: the NSAnimation's linear progress from the clock
double TransformAnimation::ProgressAt(double now) const {
    if (!(parameters_.duration > 0.0)) return 1.0;
    return std::clamp((now - start_) / parameters_.duration, 0.0, 1.0);
}

//@own: whether the duration has passed
bool TransformAnimation::FinishedAt(double now) const {
    return !running_ || now - start_ >= parameters_.duration;
}

//@own: the frame at a time
TransformSample TransformAnimation::SampleAt(double now) const {
    return TransformAt(kind_, parameters_, ProgressAt(now));
}

// The block of -[_NSWindowTransformAnimation initWithWindow:...] for type 3; its field at 0x30 is the overshoot.
//@re D AppKit sub_18AF87224
double PopInScale(double progress) {
    constexpr double kOvershoot = 0.20000000298023224, kGrown = 0.60000000596046432, kFrom = 0.20000000298023224, kBy = 0.80000001192092896;
    if (progress <= kGrown) return (kOvershoot + 1.0) * std::pow(progress / kGrown * kBy + kFrom, 3.0);
    const double q = (progress - kGrown) / 0.39999999403953568;
    return std::cos(2.0 * q * 0.10000000149011612 * std::numbers::pi) * kOvershoot * std::pow(1.0 - q, 1.5) + 1.0;
}

} // namespace Glassier::Window
