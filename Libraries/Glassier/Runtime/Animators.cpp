#include <Glassier/Runtime/Animators.h>

#include <algorithm>

namespace Glassier::Runtime::Detail {

namespace {

//@own: a sum of two properties, each a multiple
KeyframeNumbers Sum(const KeyframeNumbers& a, double s, const KeyframeNumbers& b, double t) {
    KeyframeNumbers out{};
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = a[i] * s + b[i] * t;
    return out;
}

// The slope of a cubic's end that goes through a point beside it: `before` its first point or the point before it, `at` the end itself,
// `after` what comes next; `beside` is how long the piece on the other side takes.
//@re D SwiftUICore sub_1907A2BF4
KeyframeNumbers Slope(const KeyframeNumbers& before, const KeyframeNumbers& at, const KeyframeNumbers& after, double duration, double beside) {
    const double scale = duration > 0.0 && beside > 0.0 ? 2.0 * duration / (beside + duration) : 1.0;
    KeyframeNumbers out{};
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = (0.5 * (at[i] - before[i]) + 0.5 * (after[i] - at[i])) * scale;
    return out;
}

} // namespace

// A trigger that is another starts a run at once, in the middle of one too; without one the phases go on from where they are.
//@re D SwiftUICore sub_1910D0964
void PhaseClock::Describe(std::size_t count, bool triggered, bool another) {
    count_ = count;
    if (phase_ >= count) phase_ = 0;
    if (begun_) {
        if (triggered != triggered_) changed_ = triggered ? Change::Triggered : Change::Loops;
        else if (another) changed_ = Change::Trigger;
        else if (paused_ && !own_) changed_ = Change::Resumes;
    }
    triggered_ = triggered, own_ = false;
}

// A run of a trigger stops at the first phase. A loop whose phases have no animation stops there too, until the view is described again.
//@re D SwiftUICore sub_1910D0964
bool PhaseClock::Turn(double now, const std::function<double(std::size_t)>& duration) {
    const std::size_t before = phase_;
    if (!begun_) {
        begun_ = true, changed_.reset();
        if (!triggered_) Next(phase_, now, duration);
    } else if (const std::optional<Change> change = std::exchange(changed_, std::nullopt)) {
        paused_ = false;
        if (*change == Change::Triggered) To(0, now, duration);
        else Next(*change == Change::Trigger ? 0 : phase_, now, duration);
    } else if (next_ && now >= *next_) {
        next_.reset();
        if (!triggered_ && !moved_ && still_ == phase_) {
            phase_ = 0, paused_ = true, still_.reset();
        } else {
            if (!triggered_ && !moved_ && !still_) still_ = phase_;
            if (!triggered_ || phase_ != 0) Next(phase_, now, duration);
        }
    }
    return own_ = phase_ != before;
}

//@re D SwiftUICore sub_1910D12FC
void PhaseClock::To(std::size_t phase, double now, const std::function<double(std::size_t)>& duration) {
    phase_ = phase;
    const double takes = duration(phase);
    moved_ = takes > 0.0, next_ = now + takes;
    if (moved_) still_.reset();
}

//@re D SwiftUICore sub_1910D1128
void PhaseClock::Next(std::size_t from, double now, const std::function<double(std::size_t)>& duration) {
    next_.reset();
    if (count_ >= 2) To(from + 1 >= count_ ? 0 : from + 1, now, duration);
}

// Each keyframe begins where the one before ends: a spring with its velocity, a cubic with a slope that suits what is on either side.
//@re D SwiftUICore sub_19079F9FC
KeyframePath::KeyframePath(const KeyframeNumbers& from, const std::optional<KeyframeNumbers>& velocity, const std::vector<KeyframeStep>& steps) : from_(from) {
    KeyframeNumbers at = from, speed = velocity.value_or(KeyframeNumbers{});
    for (std::size_t i = 0; i < steps.size(); ++i) {
        const KeyframeStep& step = steps[i];
        const KeyframeStep* const before = i > 0 ? &steps[i - 1] : nullptr;
        const KeyframeStep* const after = i + 1 < steps.size() ? &steps[i + 1] : nullptr;
        Part part{step.kind, step.duration.value_or(0.0), at, step.to};
        const double d = part.duration;
        switch (step.kind) {
        case KeyframeKind::Move: part.duration = 0.0; break;
        case KeyframeKind::Linear: break;
        case KeyframeKind::Spring:
            part.spring = step.spring, part.in = step.start.value_or(speed);
            if (!step.duration) part.duration = SettlingDuration(step.spring, Sum(step.to, 1.0, at, -1.0), part.in, 0.0001);
            break;
        case KeyframeKind::Cubic:
            if (step.start) part.in = Sum(*step.start, d, {}, 0.0);
            else if (before != nullptr && before->kind == KeyframeKind::Cubic && !before->end) part.in = Slope(parts_.back().from, at, step.to, d, parts_.back().duration);
            else if (before != nullptr && before->kind == KeyframeKind::Cubic) part.in = Sum(*before->end, d, {}, 0.0);
            else part.in = Sum(speed, d, {}, 0.0);
            if (step.end) part.out = Sum(*step.end, d, {}, 0.0);
            else if (after != nullptr && after->kind == KeyframeKind::Cubic && !after->start) part.out = Slope(at, step.to, after->to, d, after->duration.value_or(0.0));
            else if (after != nullptr && after->kind == KeyframeKind::Spring && !after->start) part.out = Slope(at, step.to, after->to, d, d);
            else if (after != nullptr && (after->kind == KeyframeKind::Cubic || after->kind == KeyframeKind::Spring)) part.out = Sum(*after->start, d, {}, 0.0);
            else if (after != nullptr && after->kind == KeyframeKind::Linear && after->duration.value_or(0.0) > 0.0)
                part.out = Sum(Sum(after->to, 1.0, step.to, -1.0), d / *after->duration, {}, 0.0);
            break;
        }
        at = part.ValueAt(part.duration), speed = part.VelocityAt(part.duration);
        duration_ += part.duration;
        parts_.push_back(part);
    }
}

//@re D SwiftUICore sub_1910BF55C
KeyframeNumbers KeyframePath::Part::ValueAt(double time) const {
    KeyframeNumbers out = to;
    if (kind == KeyframeKind::Move || (kind != KeyframeKind::Spring && !(duration > 0.0))) return out;
    const double u = kind == KeyframeKind::Spring ? 0.0 : time / duration, u2 = u * u, u3 = u2 * u;
    for (std::size_t i = 0; i < out.size(); ++i) {
        if (kind == KeyframeKind::Linear) out[i] = from[i] + (to[i] - from[i]) * u;
        else if (kind == KeyframeKind::Spring) out[i] = from[i] + SpringValueAt(spring, to[i] - from[i], in[i], time);
        else out[i] = (2.0 * u3 - 3.0 * u2 + 1.0) * from[i] + (u3 - 2.0 * u2 + u) * in[i] + (-2.0 * u3 + 3.0 * u2) * to[i] + (u3 - u2) * this->out[i];
    }
    return out;
}

// In a second.
//@re D SwiftUICore sub_1910BF85C
KeyframeNumbers KeyframePath::Part::VelocityAt(double time) const {
    KeyframeNumbers speed{};
    if (kind == KeyframeKind::Move || (kind != KeyframeKind::Spring && !(duration > 0.0))) return speed;
    const double u = kind == KeyframeKind::Spring ? 0.0 : time / duration, u2 = u * u;
    for (std::size_t i = 0; i < speed.size(); ++i) {
        if (kind == KeyframeKind::Linear) speed[i] = (to[i] - from[i]) / duration;
        else if (kind == KeyframeKind::Spring) speed[i] = SpringVelocityAt(spring, to[i] - from[i], in[i], time);
        else speed[i] = ((6.0 * u2 - 6.0 * u) * from[i] + (3.0 * u2 - 4.0 * u + 1.0) * in[i] + (6.0 * u - 6.0 * u2) * to[i] + (3.0 * u2 - 2.0 * u) * out[i]) / duration;
    }
    return speed;
}

//@re D SwiftUICore sub_1910F1C08
const KeyframePath::Part* KeyframePath::At(double& time) const {
    for (const Part& part : parts_) {
        if (time <= part.duration) return &part;
        time -= part.duration;
    }
    if (parts_.empty()) return nullptr;
    time = parts_.back().duration;
    return &parts_.back();
}

//@re D SwiftUICore sub_1910F2170
KeyframeNumbers KeyframePath::ValueAt(double time) const {
    const Part* const part = At(time);
    return part != nullptr ? part->ValueAt(time) : from_;
}

//@own: none once it is over
KeyframeNumbers KeyframePath::VelocityAt(double time) const {
    if (time > duration_) return {};
    const Part* const part = At(time);
    return part != nullptr ? part->VelocityAt(time) : KeyframeNumbers{};
}

} // namespace Glassier::Runtime::Detail
