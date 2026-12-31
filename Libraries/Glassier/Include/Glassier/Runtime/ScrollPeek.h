#pragma once

#include <Glassier/Runtime/Spring.h>

#include <optional>

// The Liquid Glass preview card's opening peek (GlassStylePreviewView, AppearancePreferencesFramework 26B131). The view's
// .task (sub_2612E026C 0x2612e026c, "View.task @ GlassStylePreviewView.swift:79") runs when the view appears:
//   - only when its LazyState<Double> flag is still 0 (so once for the view's life, not at every appearance);
//   - when the environment bool (sub_2612E90A4, not named) is true the flag is set to 1 at once and nothing else happens;
//   - else DispatchQueue.main.asyncAfter +0.08 s sets the flag to 1.0 (sub_2612E5D40), and +1.3 s sets the State<CGFloat> to -52
//     (style 0) or -93 (style 1) (sub_2612E5DA0), and +1.3 + 2.2 s sets it back to 0 and the State<Bool> to true (sub_2612E5E68), each
//     of the last two only while that State<Bool> is false.
// The CGFloat is the content wrapper's .offset(0, y) (sub_2612E2238, 0x2612e2238) under .animation(.spring(response: 2.0,
// dampingFraction: 0.82), value: y). A scroll gesture cancels it: the card's onScrollPhaseChange (sub_2612E4DE4 0x2612e4de4) calls, for
// any phase but idle, sub_2612EAF50, which sets the State<Bool> true and puts the CGFloat to 0 inside a transaction that disables animations
// (so at once, and the two later steps do nothing). The LazyState<Double> flag is the height of a frame in the content (sub_2612E24B4's
// .frame(width:height:) 0x2612e24b4, 0 to 1 point) and the value of the card's .animation(.spring(response: 0.7, dampingFraction: 0.65)).
// What is not read, each named where it is taken:
//   PeekFlagFrame    which element the flag's 1 point frame is and what it does: not drawn.
//   PeekEnvironment  what sub_2612E90A4 reads: the demo passes false.
//   PeekOtherReaders sub_2612E4D70 (the onScrollGeometryChange action) also writes a State<CGFloat>; whether it is the same state is not
//                    read: a geometry change does not move the peek here.
namespace Glassier::Components {

inline constexpr double kPeekFlagDelay = 0.08;
inline constexpr double kPeekDelay = 1.3;
inline constexpr double kPeekHold = 2.2;

class ScrollPeek {
public:
    enum class Style { Zero, One };
    explicit ScrollPeek(Style style = Style::Zero, bool environmentSkips = false);

    // The view appears at `now` (seconds, the host's clock); nothing when it has run before.
    void Start(double now);
    // The clock reaches `now`: the steps due run, and the spring.
    void Advance(double now);
    // A scroll phase at `now`: the offset goes to 0 at once and the later steps do nothing.
    void Cancel(double now);
    // Starts at 0 if not started and runs the clock to `seconds` in 60 Hz frames (a dump, a trace).
    void RunTo(double seconds);
    // The content wrapper's offset in points (negative: up).
    double Offset() const { return spring_.Value(); }
    // Whether Start has run.
    bool Started() const { return started_; }
    // The LazyState flag, 0 or 1.
    double Flag() const { return flag_; }
    // Whether a step is due or the spring moves, so the frames go on.
    bool Animating() const;
    // Whether the spring moves the content now by what a pixel can show: its last seconds, a tenth of a point about the target and less, are not
    // drawn. The bound is the spring's energy, which only falls, so once inside it stays inside.
    bool Moving() const {
        return !spring_.Settled() && std::hypot(spring_.Value() - spring_.Target(), spring_.Velocity() / std::sqrt(Runtime::Stiffness(kSpring))) >= kUnseen;
    }
    // The time of the next step, on the clock given to Start; none when no step is left to run.
    std::optional<double> NextStep() const;

private:
    static constexpr Runtime::SpringParameters kSpring{2.0, 0.82};
    static constexpr double kUnseen = 0.1;   // points

    void StepTo(double time);

    Runtime::Spring spring_;
    double peak_;
    bool skips_;
    bool started_ = false;
    bool done_ = false; // the State<Bool>
    int stage_ = 0;     // steps run: 0 none, 1 flag, 2 peek, 3 return
    double flag_ = 0.0;
    double start_ = 0.0;
    double clock_ = 0.0;
};

} // namespace Glassier::Components
