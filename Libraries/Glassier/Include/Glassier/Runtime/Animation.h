#pragma once

#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Runtime/Spring.h>

#include <optional>
#include <utility>

// The animation a state change is made with, the transaction that carries it, and withAnimation / withTransaction.
//
// SwiftUI's withAnimation(_:_:) (SwiftUICore 0x191228e20) sets the transaction's animation and runs the body inside
// withTransaction: every change the body makes is animated with it. Glassier carries the fluid spring and easeInOut
// (Notes\SwiftUICore\SpringAnimation.md): Animation.default is a fluid spring of response 0.5 and damping fraction 1.0
// (DefaultAnimation's base, the bytes at 0x1913872B0) for an app whose deployment target is macOS 27; the bezier curve it falls
// back to for older targets is not carried. Animation.spring(response:dampingFraction:) builds the same fluid spring; its default
// arguments live in the client, not in the binary, so Glassier asks for both. Animation.spring(_:blendDuration:) builds it from a
// Spring value (SpringValue, Spring.h); its blendDuration is not carried (0 on every path read, Spring.h).
//
// The transaction carries what the glass container reads of it (Notes\SwiftUICore\GlassMatching26B131.md,
// GlassTransitionTiming26B131.md): its animation, whether that animation is Animation.default, disablesAnimations, the two glass
// container flags and the container's settings override. Glassier's Runtime has no implicit animation modifier, so
// disablesAnimations is carried for the container's entry shape animation (Stage 4) and changes nothing in the Runtime.
namespace Glassier::Runtime {

class Animation {
public:
    // No animation: a change shows at once.
    static Animation None() { return Animation{}; }
    static Animation Default();
    static Animation Spring(double response, double dampingFraction);
    static Animation Spring(const SpringValue& spring);
    static Animation EaseInOut(double duration = 0.35);
    static Animation EaseIn(double duration = 0.35);
    static Animation EaseOut(double duration = 0.35);
    static Animation Linear(double duration = 0.35);
    // timingCurve(_:_:_:_:duration:): the curve by its two control points.
    static Animation TimingCurve(double c1x, double c1y, double c2x, double c2y, double duration = 0.35);

    bool Animates() const { return spring_.has_value() || duration_ > 0.0; }
    // A spring's; the default's for an easeInOut, which a glass container does not take (seam ContainerEaseInOut).
    const SpringParameters& Parameters() const;
    // What one value moves by.
    ValueAnimation Value() const { return {spring_, duration_, curve_}; }
    // How long until it is logically complete, which a spring is before it rests: at its response, a curve at its end.
    double LogicalDuration() const { return spring_ ? spring_->response : duration_; }
    // Whether this is Animation.default (the container replaces it by its own spring, and its scale pulse, kick and start delay
    // depend on it).
    bool IsDefault() const;

private:
    std::optional<SpringParameters> spring_;
    double duration_ = 0.0;   // the curve's, without a spring
    TimingCubic curve_;
    bool default_ = false;
};

// GlassContainer.TransitionSettings: the container's transition spring and the start delay's scale, base and limit (stored at
// +32, +40, +48).
struct GlassContainerTransitionSettings {
    SpringValue spring;
    double delayScale;
    double delayBase;
    double delayLimit;

    static GlassContainerTransitionSettings Default();
};

// GlassContainer.SettingsOverride: every part nil by default (SettingsOverride.init 0x19071d31c and the key's defaultValue
// 0x19071dcfc), which is the stock state. The transition part (+0..+56) is carried; the appearance (+64), scale pulse (+104),
// translation kick (+296) and bridge layer (+392) parts are read in GlassMatching26B131.md and belong to the container (Stage 4):
// seam SettingsOverrideParts.
struct GlassContainerSettingsOverride {
    std::optional<GlassContainerTransitionSettings> transition;
};

struct Transaction {
    Animation animation;                       // Animation::None() is a nil animation
    bool disablesAnimations = false;
    bool allowGlassContainerMatchingGroups = false;
    bool useDefaultGlassContainerAnimation = false;
    std::optional<GlassContainerSettingsOverride> glassContainerSettingsOverride;

    bool AnimationIsDefault() const;
};

namespace Detail {
// The transaction a state write happens in (nullptr: none).
const Transaction* CurrentTransaction();
void PushTransaction(const Transaction* transaction);
void PopTransaction(const Transaction* previous);
} // namespace Detail

// Runs `body`; every state it writes is made in `transaction`.
//@own: Glassier's withTransaction: a scope around the body, as SwiftUI keeps its current transaction for the body's writes
template <class F>
decltype(auto) WithTransaction(const Transaction& transaction, F&& body) {
    const Transaction* previous = Detail::CurrentTransaction();
    Detail::PushTransaction(&transaction);
    struct Restore {
        const Transaction* previous;
        ~Restore() { Detail::PopTransaction(previous); }
    } restore{previous};
    return std::forward<F>(body)();
}

// Runs `body`; every state it writes is animated with `animation`.
//@own: Glassier's withAnimation: withTransaction with a transaction that carries the animation and nothing else set
template <class F>
decltype(auto) WithAnimation(const Animation& animation, F&& body) {
    Transaction transaction;
    transaction.animation = animation;
    return WithTransaction(transaction, std::forward<F>(body));
}

} // namespace Glassier::Runtime
