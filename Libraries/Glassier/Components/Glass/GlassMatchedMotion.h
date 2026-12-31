#pragma once

// The two movements a matched glass and its source make: a pulse of the size and a kick towards the way the new glass goes. They are outside the
// Appearance's scale, reach the glass and its content alike, and run from the change itself, whatever the start delay holds.
//
// Open seams: MergedDelay (what is left of a movement when the next one of the same entry begins before its delays are over: the later one's
// orders take the place of the earlier one's), MotionCancel (what the modifiers' cancel() writes), ChainedMatch (an entry that is source and
// target in one update pulses about its middle), KickMirror (a layout from right to left mirrors the kick).
#include <Glassier/Components/GlassContainer.h>
#include <Glassier/Runtime/Spring.h>

#include <vector>

namespace Glassier::Components::GlassContainer {

// A number moved by orders that wait: each turns the spring when its time comes, position and velocity kept.
class DelayedSpring {
public:
    explicit DelayedSpring(double value) : spring_({0.5, 1.0}, value) {}
    // The orders not yet carried out are dropped.
    void Clear() { orders_.clear(); }
    void Order(const Runtime::SpringValue& spring, double delay, double target);
    void Advance(double seconds);
    double Value() const { return spring_.Value(); }
    bool Settled() const { return orders_.empty() && spring_.Settled(); }

private:
    struct Waiting {
        double left = 0.0;
        Runtime::SpringParameters spring{};
        double target = 0.0;
    };
    Runtime::Spring spring_;
    std::vector<Waiting> orders_;   // the soonest first
};

// ScalePulseModifier.
class ScalePulse {
public:
    // About `anchor` of the entry's size; `blurs` for two entries of like areas.
    void Start(const ScalePulseSettings& settings, Point anchor, bool blurs);
    void Advance(double seconds);
    bool Settled() const;
    Size Scale(Size size) const;
    Point Anchor() const { return anchor_; }
    double BlurRadius() const { return blur_.Value() * settings_.constants[6]; }

private:
    ScalePulseSettings settings_ = DefaultScalePulseSettings();
    Point anchor_{0.5, 0.5};
    // The pair that rises and the one that falls change places at each pulse.
    bool second_ = false;
    struct Pair {
        DelayedSpring x, y;
    };
    Pair pairs_[2]{{DelayedSpring(0.0), DelayedSpring(0.0)}, {DelayedSpring(1.0), DelayedSpring(1.0)}};
    DelayedSpring blur_{0.0};
};

// TranslationKickModifier.
class TranslationKick {
public:
    void Start(const TranslationKickSettings& settings, Size distance);
    void Advance(double seconds);
    bool Settled() const { return x_.Settled() && y_.Settled(); }
    Size Offset() const { return {x_.Value(), y_.Value()}; }

private:
    DelayedSpring x_{0.0}, y_{0.0};
};

// GeometryResult.transitionAnchor(containerSize:): the side of the container the source is on.
Point TransitionAnchor(const GeometryResult& result, const Rect& room);
// Whether the two areas are within three times each other.
bool LikeAreas(const GeometryResult& result);

} // namespace Glassier::Components::GlassContainer
