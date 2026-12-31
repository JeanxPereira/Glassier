#pragma once

#include <Glassier/Types.h>

// The transform animation a window gets when it is ordered in or out: scale about the window's centre, an alpha
// and a content blur radius, each a function of the progress of an NSAnimation through a Core Animation spring.
// Notes: AppKit\WindowBehavior.md "Open and close animation" and AppKit\WindowAnimations.md, re-read from the
// binary where the note's own figures did not agree with it (see SpringSettlingDuration).
// Only the Solarium template path is carried (type 5 order-in, type 6 order-out): the other types and the
// non-Solarium blocks are not what this window gets.
namespace Glassier::Window {

enum class TransformKind { OrderIn, OrderOut };

// A CASpringAnimation as the window builds it: initWithPerceptualDuration:bounce: and setInitialVelocity:.
struct PerceptualSpring {
    double perceptualDuration;
    double bounce;
    double velocity;
};

// The spring's settling duration, which is the duration of the CASpringAnimation: initWithPerceptualDuration:bounce:
// stores -settlingDuration at a time when the velocity is still 0, and setInitialVelocity: does not store it again,
// so the duration is the one of a spring released from rest.
double SpringSettlingDuration(const PerceptualSpring& spring);

// -[CASpringAnimation _solveForInput:]: the spring's position at `input` times its duration, with the stored velocity.
// The input and the result are single precision, as the selector is.
float SpringSolveForInput(const PerceptualSpring& spring, float input);
// The same for a spring given by its stiffness and damping (unit mass, no velocity) whose animation has the duration set on it.
float SpringSolveForInput(double stiffness, double damping, double duration, float input);
// How long one of these takes to stay within `epsilon` of its end (-[CASpringAnimation durationForEpsilon:]).
double SpringDurationForEpsilon(double stiffness, double damping, double epsilon);

// What `-[_NSWindowTransformAnimation initWithWindow:animatingWindow:type:interruptingAnimation:]` stores for a type.
struct TransformParameters {
    double duration; // the NSAnimation duration, seconds
    PerceptualSpring spring;
    double scaleAmount; // the scale the window has at one end of the animation
};

// Type 5 (ScaleUpAndIn). `window` is the window's frame size and `screen` the frame size of its screen, in one unit.
// `slowMotion`: the NSSlowMotionKey modifier is held.
TransformParameters OrderInParameters(Size window, Size screen, bool slowMotion);

// Type 6 (ScaleDownAndOut).
TransformParameters OrderOutParameters(bool slowMotion);

// What one frame of the animation writes to the window server.
struct TransformSample {
    double progress;   // the NSAnimation's linear progress, 0 to 1
    double spring;     // the spring's position at that progress
    double scale;      // the scale before the half-pixel snap
    double alpha;      // the factor of the window's own alpha
    double blurRadius; // the content blur radius
};

TransformSample TransformAt(TransformKind kind, const TransformParameters& parameters, double progress);

// The scale of one axis after the snap `_NSWindowTransformConstructMagnificationTransform`'s caller applies:
// the scaled extent is made a whole number of half device pixels' worth, and the scale never falls below 0.001.
// `extent` is the window's size on that axis in points and `backingScale` its device pixels per point.
double SnapScale(double scale, double extent, double backingScale);

// Type 3 (PopIn), an alert's: the scale at a linear progress, over 0.4 s; the alpha is the progress.
inline constexpr double PopInDuration = 0.4;
double PopInScale(double progress);

// The animation's clock. Time is explicit: the caller passes the clock's seconds.
class TransformAnimation {
public:
    // startAnimation: progress 0 at `now`, replacing whatever ran before.
    void Start(TransformKind kind, const TransformParameters& parameters, double now);
    // Moves the start so that progress 0 is at `now` without changing the kind or the parameters.
    void Restart(double now);
    void Stop() { running_ = false; }

    bool Running() const { return running_; }
    TransformKind Kind() const { return kind_; }
    const TransformParameters& Parameters() const { return parameters_; }

    // The linear progress at `now`, 0 to 1.
    double ProgressAt(double now) const;
    // Whether the animation's duration has passed at `now`.
    bool FinishedAt(double now) const;
    TransformSample SampleAt(double now) const;

private:
    TransformKind kind_ = TransformKind::OrderIn;
    TransformParameters parameters_{};
    double start_ = 0.0;
    bool running_ = false;
};

} // namespace Glassier::Window
