#include "Runtime/DoubleTap.h"

#include <utility>

namespace Glassier::Runtime {

namespace {

// AppleTapUpRangeCenterPercent 50 and AppleTapUpRangePercent 80, their defaults: the part of the way the first release falls in.
//@re D HIToolbox TSMAdjustDoubleTapAction
constexpr double kUpFrom = 0.1, kUpTo = 0.9;

} // namespace

//@re D HIToolbox TSMAdjustDoubleTapAction
bool DoubleTap::Down(int key, double time) {
    if (down_ && key == key_) return false;   // the same press, repeated
    // The other of the two while one is held is no tap of either.
    if (std::exchange(down_, true)) return key_ = key, Other(), false;
    const bool same = std::exchange(key_, key) == key;
    // Past the interval its timer has forgotten the first; within it a press that is not the second forgets it too, and is no first itself.
    if (!Pending(time)) return began_ = time, ended_.reset(), false;
    const double way = time - *began_;
    const bool second = same && ended_ && *ended_ - *began_ > way * kUpFrom && *ended_ - *began_ < way * kUpTo;
    Other();
    return second;
}

//@re D HIToolbox TSMAdjustDoubleTapAction
void DoubleTap::Up(int key, double time) {
    if (key != key_) return;
    down_ = false;
    if (began_ && !ended_) ended_ = time;
}

} // namespace Glassier::Runtime
