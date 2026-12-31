#pragma once

#include <Glassier/Runtime/SwiftUISpring.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <type_traits>
#include <utility>
#include <vector>

// Movements of several steps (SwiftUI 26B131, Notes\SwiftUI\PhaseKeyframe26B131.md): PhaseAnimator goes from one state of a view to the next,
// each with an animation of its own; KeyframeAnimator takes the numbers of a value through keyframes on a clock.
//
// Without a trigger they go round for as long as the view is there; with one they run once each time it is another.
namespace Glassier::Runtime {

namespace Detail {

// Which phase shows, and when the next one comes.
// Open seam: PhaseStill (an animation under which nothing of the content changes; here it takes its time all the same).
class PhaseClock {
public:
    // The view was described: with how many phases, with a trigger or not, and whether that is another than the last time.
    void Describe(std::size_t count, bool triggered, bool another);
    // A turn of the clock. `duration` gives how long a phase's animation takes, 0 without one. Whether the phase is another.
    bool Turn(double now, const std::function<double(std::size_t)>& duration);
    std::size_t Phase() const { return phase_; }
    bool Waits() const { return !begun_ || changed_ || next_.has_value(); }

private:
    void To(std::size_t phase, double now, const std::function<double(std::size_t)>& duration);
    void Next(std::size_t from, double now, const std::function<double(std::size_t)>& duration);

    std::size_t count_ = 0, phase_ = 0;
    bool triggered_ = false, begun_ = false, own_ = false, paused_ = false;
    enum class Change : unsigned char { Trigger, Loops, Triggered, Resumes };
    std::optional<Change> changed_;
    std::optional<double> next_;        // when the phase's animation is logically complete
    bool moved_ = false;                // whether the phase has one
    std::optional<std::size_t> still_;  // the phase a loop came to without one
};

template <class P, class T>
struct PhaseAnimatorView {
    std::vector<P> phases;
    std::optional<T> trigger;
    std::function<Element(const P&)> content;
    std::function<Runtime::Animation(const P&)> animation;
    struct Run {
        PhaseClock clock;
        std::optional<T> trigger;
    };
    State<std::shared_ptr<Run>> run = std::make_shared<Run>();
    State<std::size_t> shown = 0;

    //@own: the content of the phase that shows, under the phase's animation and the clock
    Element body() {
        const std::shared_ptr<Run> held = *run;
        held->clock.Describe(phases.size(), trigger.has_value(), trigger && held->trigger && !(*held->trigger == *trigger));
        held->trigger = trigger;
        const std::size_t at = std::min(*shown, phases.empty() ? 0 : phases.size() - 1);
        if (phases.empty()) return Spacer(0.0);
        Listener listener;
        if (held->clock.Waits())
            listener.frame = [held, shown = shown, phases = phases, animation = animation](double now) {
                if (held->clock.Turn(now, [&](std::size_t phase) { return animation(phases[phase]).LogicalDuration(); })) shown.Set(held->clock.Phase());
                return held->clock.Waits();
            };
        return content(phases[at]).Animation(animation(phases[at]), at).WithListener(std::move(listener));
    }
};

// Up to four numbers of one property.
using KeyframeNumbers = std::array<double, 4>;

template <class T>
struct Keyframed;
template <class T>
    requires std::floating_point<T>
struct Keyframed<T> {
    static KeyframeNumbers To(T v) { return {static_cast<double>(v)}; }
    static T From(const KeyframeNumbers& n) { return static_cast<T>(n[0]); }
};
template <>
struct Keyframed<Point> {
    static KeyframeNumbers To(Point v) { return {v.x, v.y}; }
    static Point From(const KeyframeNumbers& n) { return {n[0], n[1]}; }
};
template <>
struct Keyframed<Size> {
    static KeyframeNumbers To(Size v) { return {v.width, v.height}; }
    static Size From(const KeyframeNumbers& n) { return {n[0], n[1]}; }
};
template <class T>
concept KeyframeProperty = requires(T v) { Keyframed<T>::To(v); };

enum class KeyframeKind : unsigned char { Linear, Spring, Cubic, Move };

struct KeyframeStep {
    KeyframeKind kind = KeyframeKind::Linear;
    KeyframeNumbers to{};
    std::optional<double> duration;                 // a spring's own when it has none
    SwiftUISpring spring{};
    std::optional<KeyframeNumbers> start, end;      // the velocities asked for
};

// The keyframes of one property on the clock.
class KeyframePath {
public:
    KeyframePath(const KeyframeNumbers& from, const std::optional<KeyframeNumbers>& velocity, const std::vector<KeyframeStep>& steps);
    double Duration() const { return duration_; }
    KeyframeNumbers ValueAt(double time) const;
    KeyframeNumbers VelocityAt(double time) const;

private:
    struct Part {
        KeyframeKind kind;
        double duration;
        KeyframeNumbers from, to;
        KeyframeNumbers in{}, out{};   // a cubic's slopes over its whole length; `in` of a spring, its first velocity
        SwiftUISpring spring{};
        KeyframeNumbers ValueAt(double time) const;
        KeyframeNumbers VelocityAt(double time) const;
    };
    const Part* At(double& time) const;
    KeyframeNumbers from_;
    std::vector<Part> parts_;
    double duration_ = 0.0;
};

} // namespace Detail

// PhaseAnimator(_:trigger:content:animation:): the content of each phase in turn, moved there by the phase's animation (Animation::Default()
// without one of its own). The next phase comes when the animation is logically complete, a spring's while it still settles.
//@own: round and round, from the first phase on
template <class P, class C, class A = std::function<Animation(const P&)>>
    requires std::invocable<C, const P&>
Element PhaseAnimator(std::vector<P> phases, C content, A animation = [](const P&) { return Animation::Default(); }) {
    return Detail::PhaseAnimatorView<P, bool>{std::move(phases), std::nullopt, std::move(content), std::move(animation)};
}
// With a trigger the first phase shows, and each time the trigger is another the phases run once, back to the first; a run under way starts over.
//@own: once for each trigger
template <class P, std::equality_comparable T, class C, class A = std::function<Animation(const P&)>>
    requires(!std::invocable<T, const P&> && std::invocable<C, const P&>)
Element PhaseAnimator(std::vector<P> phases, T trigger, C content, A animation = [](const P&) { return Animation::Default(); }) {
    return Detail::PhaseAnimatorView<P, T>{std::move(phases), std::move(trigger), std::move(content), std::move(animation)};
}

// One keyframe of a property: where it goes, and how.
template <class T>
struct Keyframe {
    Detail::KeyframeKind kind = Detail::KeyframeKind::Linear;
    T to{};
    std::optional<double> duration = {};
    SwiftUISpring spring = {};
    std::optional<T> startVelocity = {}, endVelocity = {};

    // A keyframe of whole numbers is one of a property with a fraction.
    template <class U>
        requires(!std::same_as<T, U> && std::convertible_to<T, U>)
    operator Keyframe<U>() const {
        const auto as = [](const std::optional<T>& v) { return v ? std::optional<U>(static_cast<U>(*v)) : std::nullopt; };
        return {kind, static_cast<U>(to), duration, spring, as(startVelocity), as(endVelocity)};
    }
};

// LinearKeyframe(_:duration:): at an even pace.
// Open seam: KeyframeTimingCurve (LinearKeyframe's timingCurve).
//@own: see Keyframe
template <class T>
Keyframe<T> LinearKeyframe(T to, double duration) {
    return {Detail::KeyframeKind::Linear, std::move(to), duration};
}
template <class T>
struct CubicKeyframeOptions {
    std::optional<T> startVelocity = {}, endVelocity = {};   // in a second; none: what goes on smoothly from the keyframes beside it
};
// CubicKeyframe(_:duration:startVelocity:endVelocity:): along a curve through it and the keyframes beside it.
//@own: see Keyframe
template <class T>
Keyframe<T> CubicKeyframe(T to, double duration, CubicKeyframeOptions<std::type_identity_t<T>> options = {}) {
    return {Detail::KeyframeKind::Cubic, std::move(to), duration, {}, std::move(options.startVelocity), std::move(options.endVelocity)};
}
template <class T>
struct SpringKeyframeOptions {
    std::optional<double> duration = {};   // none: until it rests
    SwiftUISpring spring = SwiftUISpring::DurationBounce(0.5, 0.0);
    std::optional<T> startVelocity = {};   // none: the one it comes with
};
// SpringKeyframe(_:duration:spring:startVelocity:): with a spring. One cut short leaves the next keyframe where it was, with its velocity.
//@own: see Keyframe
template <class T>
Keyframe<T> SpringKeyframe(T to, SpringKeyframeOptions<std::type_identity_t<T>> options = {}) {
    return {Detail::KeyframeKind::Spring, std::move(to), options.duration, options.spring, std::move(options.startVelocity)};
}
// MoveKeyframe(_:): at once.
//@own: see Keyframe
template <class T>
Keyframe<T> MoveKeyframe(T to) {
    return {Detail::KeyframeKind::Move, std::move(to), 0.0};
}

// KeyframeTrack(_:content:): the keyframes of one property of a value, one after the other; the tracks of a value run side by side.
// A property is a number, a Point or a Size.
template <class V>
class KeyframeTrack {
public:
    //@own: a member's
    template <class O, Detail::KeyframeProperty M>
        requires std::same_as<O, V>
    KeyframeTrack(M O::* member, std::vector<Keyframe<std::type_identity_t<M>>> keyframes)
        : steps_(Steps<M>(keyframes)), get_([member](const V& v) { return Detail::Keyframed<M>::To(v.*member); }),
          set_([member](V& v, const Detail::KeyframeNumbers& n) { v.*member = Detail::Keyframed<M>::From(n); }) {}
    //@own: a value's that is itself a property
    KeyframeTrack(std::vector<Keyframe<V>> keyframes)
        requires Detail::KeyframeProperty<V>
        : steps_(Steps<V>(keyframes)), get_([](const V& v) { return Detail::Keyframed<V>::To(v); }),
          set_([](V& v, const Detail::KeyframeNumbers& n) { v = Detail::Keyframed<V>::From(n); }) {}

    const std::vector<Detail::KeyframeStep>& Steps() const { return steps_; }
    Detail::KeyframeNumbers Get(const V& value) const { return get_(value); }
    void Set(V& value, const Detail::KeyframeNumbers& numbers) const { set_(value, numbers); }

private:
    template <class M>
    static std::vector<Detail::KeyframeStep> Steps(const std::vector<Keyframe<M>>& keyframes) {
        const auto as = [](const std::optional<M>& v) { return v ? std::optional(Detail::Keyframed<M>::To(*v)) : std::nullopt; };
        std::vector<Detail::KeyframeStep> steps;
        for (const Keyframe<M>& k : keyframes) steps.push_back({k.kind, Detail::Keyframed<M>::To(k.to), k.duration, k.spring, as(k.startVelocity), as(k.endVelocity)});
        return steps;
    }
    std::vector<Detail::KeyframeStep> steps_;
    std::function<Detail::KeyframeNumbers(const V&)> get_;
    std::function<void(V&, const Detail::KeyframeNumbers&)> set_;
};

template <class O, class M>
KeyframeTrack(M O::*, std::vector<Keyframe<std::type_identity_t<M>>>) -> KeyframeTrack<O>;

// KeyframeTimeline(initialValue:content:): the tracks of a value on a clock, to be read at any time.
template <class V>
class KeyframeTimeline {
public:
    KeyframeTimeline(V initial, std::vector<KeyframeTrack<V>> tracks) : KeyframeTimeline(std::move(initial), std::move(tracks), nullptr, 0.0) {}
    // The movement goes on from another one's at a time of it, with its velocity.
    KeyframeTimeline(V initial, std::vector<KeyframeTrack<V>> tracks, const KeyframeTimeline* before, double at)
        : initial_(std::move(initial)), tracks_(std::move(tracks)) {
        V velocity = initial_;
        for (const KeyframeTrack<V>& track : tracks_) track.Set(velocity, {});
        if (before != nullptr)
            for (std::size_t i = 0; i < before->tracks_.size(); ++i) before->tracks_[i].Set(velocity, before->paths_[i].VelocityAt(at));
        for (const KeyframeTrack<V>& track : tracks_) {
            paths_.emplace_back(track.Get(initial_), before != nullptr ? std::optional(track.Get(velocity)) : std::nullopt, track.Steps());
            duration_ = std::max(duration_, paths_.back().Duration());
        }
    }
    // Of the longest track.
    double Duration() const { return duration_; }
    // value(time:): a track that is over stays at its end.
    V Value(double time) const {
        V value = initial_;
        for (std::size_t i = 0; i < tracks_.size(); ++i) tracks_[i].Set(value, paths_[i].ValueAt(time));
        return value;
    }

private:
    V initial_;
    std::vector<KeyframeTrack<V>> tracks_;
    std::vector<Detail::KeyframePath> paths_;
    double duration_ = 0.0;
};

namespace Detail {

template <class V, class T>
struct KeyframeAnimatorView {
    V initial;
    std::optional<T> trigger;
    std::function<Element(const V&)> content;
    std::function<std::vector<KeyframeTrack<V>>(const V&)> keyframes;
    bool repeating = true;
    struct Run {
        std::optional<V> value;
        std::optional<T> trigger;
        bool another = false, repeats = false;
        std::optional<KeyframeTimeline<V>> timeline;
        std::optional<double> start;
        double before = 0.0;   // how long a movement that repeats had run when it was paused

        //@re D SwiftUICore sub_190864E74
        bool Turn(double now, const std::function<std::vector<KeyframeTrack<V>>(const V&)>& keyframes) {
            if (repeats) {
                if (!timeline) timeline.emplace(*value, keyframes(*value));
                if (!start) start = now;
                const double length = timeline->Duration(), time = before + (now - *start);
                value = timeline->Value(length > 0.0 ? std::fmod(time, length) : 0.0);
                return length > 0.0;
            }
            if (std::exchange(another, false)) {
                if (timeline && start) {
                    const double at = std::min(now - *start, timeline->Duration());
                    value = timeline->Value(at);
                    KeyframeTimeline<V> next(*value, keyframes(*value), &*timeline, at);
                    timeline.emplace(std::move(next));
                } else {
                    timeline.emplace(*value, keyframes(*value));
                }
                start = now;
            }
            if (!timeline || !start) return false;
            const double time = now - *start;
            value = timeline->Value(std::min(time, timeline->Duration()));
            if (time <= timeline->Duration()) return true;
            timeline.reset(), start.reset();
            return false;
        }
        // Paused, it keeps how long it had run.
        //@re D SwiftUICore sub_190866134
        void Pause(double now) {
            if (start) before += now - *start;
            start.reset();
        }
    };
    State<std::shared_ptr<Run>> run = std::make_shared<Run>();
    State<std::size_t> turn = 0;

    //@own: the content of the value as it is now, under the clock
    Element body() {
        const std::shared_ptr<Run> held = *run;
        if (!held->value) held->value = initial;
        static_cast<void>(*turn);
        if (trigger && held->trigger && !(*held->trigger == *trigger)) held->another = true;
        held->trigger = trigger;
        const bool repeats = !trigger && repeating, pauses = !trigger && !repeating && held->start;
        held->repeats = repeats;
        Listener listener;
        if (pauses) listener.frame = [held](double now) { return held->Pause(now), false; };
        else if (repeats || held->another || held->start)
            listener.frame = [held, turn = turn, keyframes = keyframes](double now) {
                const bool goes = held->Turn(now, keyframes);
                turn.Set(turn.Get() + 1);
                return goes;
            };
        return content(*held->value).WithListener(std::move(listener));
    }
};

} // namespace Detail

// KeyframeAnimator(initialValue:repeating:content:keyframes:): the content of a value whose properties go through their tracks, again and again
// while it repeats. The content is described at every frame.
//@own: round and round
template <class V, class C>
    requires std::invocable<C, const V&>
Element KeyframeAnimator(V initial, C content, std::vector<KeyframeTrack<std::type_identity_t<V>>> tracks, bool repeating = true) {
    return Detail::KeyframeAnimatorView<V, bool>{std::move(initial), std::nullopt, std::move(content), [tracks = std::move(tracks)](const V&) { return tracks; }, repeating};
}
// With a trigger the tracks run once each time it is another, from where the value is and with the velocity it has.
//@own: once for each trigger
template <class V, std::equality_comparable T, class C>
    requires(!std::invocable<T, const V&> && std::invocable<C, const V&>)
Element KeyframeAnimator(V initial, T trigger, C content, std::vector<KeyframeTrack<std::type_identity_t<V>>> tracks) {
    return Detail::KeyframeAnimatorView<V, T>{std::move(initial), std::move(trigger), std::move(content), [tracks = std::move(tracks)](const V&) { return tracks; }};
}

// The modifiers: the content is given the view first.
//@own: see the declaration
template <class P, class... More>
Element Element::PhaseAnimator(std::vector<P> phases, More... more) && {
    const auto with = [view = std::move(*this)]<class F>(F value) {
        if constexpr (std::invocable<F, Element, const P&>)
            return [view, content = std::move(value)](const P& phase) -> Element { return content(view, phase); };
        else return value;
    };
    return Runtime::PhaseAnimator(std::move(phases), with(std::move(more))...);
}
//@own: see the declaration
template <class V, class C>
Element Element::KeyframeAnimator(V initial, C content, std::vector<KeyframeTrack<std::type_identity_t<V>>> tracks, bool repeating) && {
    return Runtime::KeyframeAnimator(
        std::move(initial), [view = std::move(*this), content = std::move(content)](const V& v) -> Element { return content(view, v); }, std::move(tracks), repeating);
}
//@own: see the declaration
template <class V, class T, class C>
Element Element::KeyframeAnimator(V initial, T trigger, C content, std::vector<KeyframeTrack<std::type_identity_t<V>>> tracks) && {
    return Runtime::KeyframeAnimator(
        std::move(initial), std::move(trigger), [view = std::move(*this), content = std::move(content)](const V& v) -> Element { return content(view, v); }, std::move(tracks));
}

} // namespace Glassier::Runtime
