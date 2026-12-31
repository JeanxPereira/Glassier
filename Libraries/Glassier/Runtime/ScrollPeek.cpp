#include <Glassier/Runtime/ScrollPeek.h>

#include <algorithm>

namespace Glassier::Components {

//@own: the peek's state at rest; the style picks the distance (sub_2612E5DA0: -93 for style 1, else -52)
ScrollPeek::ScrollPeek(Style style, bool environmentSkips)
    : spring_(kSpring, 0.0), peak_(style == Style::One ? -93.0 : -52.0), skips_(environmentSkips) {}

//@re D AppearancePreferencesFramework sub_2612E026C
void ScrollPeek::Start(double now) {
    if (started_ || flag_ != 0.0) return;
    started_ = true;
    start_ = now;
    clock_ = now;
    if (skips_) {
        flag_ = 1.0;
        stage_ = 3;
    }
}

//@own: the spring runs in 60 Hz frames up to `time` (the integrator's long-gap rule would cut one long step)
void ScrollPeek::StepTo(double time) {
    while (clock_ < time) {
        const double step = std::min(1.0 / 60.0, time - clock_);
        spring_.Advance(step);
        clock_ += step;
    }
}

//@re D AppearancePreferencesFramework sub_2612E5DA0
void ScrollPeek::Advance(double now) {
    if (!started_) return;
    for (;;) {
        const double due = stage_ == 0   ? start_ + kPeekFlagDelay
                           : stage_ == 1 ? start_ + kPeekDelay
                           : stage_ == 2 ? start_ + kPeekDelay + kPeekHold
                                         : 1.0e300;
        if (due > now) break;
        StepTo(due);
        if (stage_ == 0) {
            flag_ = 1.0; // sub_2612E5D40
        } else if (stage_ == 1) {
            if (!done_) spring_.SetTarget(peak_); // sub_2612E5DA0
        } else if (!done_) {
            spring_.SetTarget(0.0); // sub_2612E5E68: the offset back to 0 and the bool true
            done_ = true;
        }
        ++stage_;
    }
    StepTo(now);
}

//@re D AppearancePreferencesFramework sub_2612EAF50
void ScrollPeek::Cancel(double now) {
    if (!started_ || done_) return;
    Advance(now);
    done_ = true;
    spring_.Jump(0.0); // withTransaction with animations disabled
}

//@own: a dump or a trace: the clock from a start at 0 to `seconds`, a 60 Hz frame at a time
void ScrollPeek::RunTo(double seconds) {
    Start(0.0);
    for (double t = clock_ + 1.0 / 60.0; t < seconds; t += 1.0 / 60.0) Advance(t);
    Advance(seconds);
}

//@own: the steps' times as Advance runs them
std::optional<double> ScrollPeek::NextStep() const {
    if (!started_ || stage_ >= 3 || (stage_ > 0 && done_)) return std::nullopt;
    return start_ + (stage_ == 0 ? kPeekFlagDelay : stage_ == 1 ? kPeekDelay : kPeekDelay + kPeekHold);
}

//@own: a step is due, or the spring has not come to rest
bool ScrollPeek::Animating() const {
    if (!started_) return false;
    const bool pending = stage_ == 0 || (stage_ < 3 && !done_);
    return pending || !spring_.Settled();
}

} // namespace Glassier::Components
