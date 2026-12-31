#pragma once

#include <optional>

namespace Glassier::Runtime {

// The most from the first tap's press to the second's, in seconds: HIToolbox's GetModifierDoubleTapDuration, 500 ms unless the preference
// AppleDoubleTapDurationMax says another.
inline constexpr double DoubleTapDuration = 0.5;

// A modifier key tapped twice with nothing else between, as HIToolbox counts it (TSMAdjustDoubleTapAction): the second press comes within the
// interval of the first, the first's release strictly between a tenth and nine tenths of the way from one to the other, and it asks as the
// second is pressed. What asks for Siri by either Command twice is another counter, not found: this one is Dictation's.
class DoubleTap {
public:
    explicit DoubleTap(double interval = DoubleTapDuration) : interval_(interval) {}

    // The modifier went down, or again while held; true when that is the second tap. `key` tells its left one from its right one.
    bool Down(int key, double time);
    void Up(int key, double time);
    // Another key, a button or the wheel.
    void Other() { began_.reset(), ended_.reset(); }
    // Whether something else would still matter.
    bool Pending(double time) const { return began_ && time - *began_ <= interval_; }

private:
    double interval_;
    std::optional<double> began_, ended_;   // the first tap's press and release
    int key_ = 0;
    bool down_ = false;
};

} // namespace Glassier::Runtime
