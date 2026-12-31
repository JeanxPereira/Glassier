#include <Glassier/Window/WindowState.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace Glassier::Window;

namespace {

const char* Name(Notification n) {
    switch (n) {
    case Notification::WillClose: return "WillClose";
    case Notification::DidClose: return "DidClose";
    case Notification::WillOrderOffScreen: return "WillOrderOffScreen";
    case Notification::DidOrderOffScreen: return "DidOrderOffScreen";
    case Notification::DidOrderOffScreenAndFinishAnimating: return "DidOrderOffScreenAndFinishAnimating";
    case Notification::DidOrderOnScreenAndFinishAnimating: return "DidOrderOnScreenAndFinishAnimating";
    case Notification::WillMiniaturize: return "WillMiniaturize";
    case Notification::DidMiniaturize: return "DidMiniaturize";
    case Notification::WillOrderOnScreen: return "WillOrderOnScreen";
    case Notification::DidDeminiaturize: return "DidDeminiaturize";
    case Notification::DidOrderOnScreen: return "DidOrderOnScreen";
    case Notification::WillEnterFullScreen: return "WillEnterFullScreen";
    case Notification::DidEnterFullScreen: return "DidEnterFullScreen";
    case Notification::WillExitFullScreen: return "WillExitFullScreen";
    case Notification::DidExitFullScreen: return "DidExitFullScreen";
    }
    return "?";
}

const char* Name(EffectKind e) {
    switch (e) {
    case EffectKind::OrderIn: return "OrderIn";
    case EffectKind::OrderInAnimated: return "OrderInAnimated";
    case EffectKind::OrderOut: return "OrderOut";
    case EffectKind::OrderOutAnimated: return "OrderOutAnimated";
    case EffectKind::StopTransform: return "StopTransform";
    case EffectKind::Minimize: return "Minimize";
    case EffectKind::Restore: return "Restore";
    case EffectKind::Destroy: return "Destroy";
    }
    return "?";
}

// Records every notification and effect with the flags the machine has when it is delivered: "N:Name[VMC]" with
// a letter for each of visible, miniaturized and closed that is set.
struct Recorder {
    std::vector<std::string> log;
    bool allowClose = true;
    WindowStateMachine* machine = nullptr;

    std::string Flags() const {
        std::string f = "[";
        if (machine->Visible()) f += 'V';
        if (machine->Miniaturized()) f += 'M';
        if (machine->Closed()) f += 'C';
        return f + "]";
    }
};

struct Rig {
    Recorder recorder;
    WindowStateMachine machine;
    Rig()
        : machine(StateCallbacks{[this](Notification n) { recorder.log.push_back(std::string("N:") + Name(n) + recorder.Flags()); },
                                 [this] { return recorder.allowClose; },
                                 [this](const Effect& e) {
                                     recorder.log.push_back(std::string("E:") + Name(e.kind) + (e.kind == EffectKind::Minimize && !e.animate ? "(still)" : "") +
                                                            recorder.Flags());
                                 }}) {
        recorder.machine = &machine;
    }
    std::vector<std::string> Take() {
        std::vector<std::string> out;
        out.swap(recorder.log);
        return out;
    }
};

using Log = std::vector<std::string>;

} // namespace

TEST_CASE("Ordering in sets visible at the start and the animation's end is announced when it ends") {
    Rig rig;
    rig.machine.OrderFront(true);
    CHECK(rig.Take() == Log{"E:OrderInAnimated[V]"});
    CHECK(rig.machine.Transforming());
    rig.machine.TransformFinished();
    CHECK(rig.Take() == Log{"N:DidOrderOnScreenAndFinishAnimating[V]"});
    CHECK_FALSE(rig.machine.Transforming());
}

TEST_CASE("Ordering in without animation shows the window and announces nothing") {
    Rig rig;
    rig.machine.OrderFront(false);
    CHECK(rig.Take() == Log{"E:OrderIn[V]"});
    rig.machine.OrderFront(true);
    CHECK(rig.Take().empty()); // already visible
}

TEST_CASE("Closing a visible window: DidClose comes before the animation ends and the window goes with it") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.Take();
    CHECK(rig.machine.PerformClose(true));
    CHECK(rig.Take() == Log{"N:WillClose[V]", "E:OrderOutAnimated[VC]", "N:WillOrderOffScreen[VC]", "N:DidOrderOffScreen[C]", "N:DidClose[C]"});
    CHECK(rig.machine.Closed());
    CHECK_FALSE(rig.machine.Visible());
    rig.machine.TransformFinished();
    CHECK(rig.Take() == Log{"E:OrderOut[C]", "N:DidOrderOffScreenAndFinishAnimating[C]", "E:Destroy[C]"});
}

TEST_CASE("Closing without animation orders out at once and destroys after DidClose") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.Take();
    rig.machine.Close(false);
    CHECK(rig.Take() == Log{"N:WillClose[V]", "N:WillOrderOffScreen[VC]", "E:OrderOut[C]", "N:DidOrderOffScreen[C]", "N:DidClose[C]", "E:Destroy[C]"});
}

TEST_CASE("performClose asks windowShouldClose and close does not") {
    Rig rig;
    rig.recorder.allowClose = false;
    rig.machine.OrderFront(false);
    rig.Take();
    CHECK_FALSE(rig.machine.PerformClose(true));
    CHECK(rig.Take().empty());
    CHECK_FALSE(rig.machine.Closed());
    rig.machine.Close(true);
    CHECK(rig.machine.Closed());
    CHECK_FALSE(rig.Take().empty());
}

TEST_CASE("A second close is ignored") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.machine.Close(false);
    rig.Take();
    rig.machine.Close(false);
    CHECK(rig.machine.PerformClose(false) == false);
    CHECK(rig.Take().empty());
}

TEST_CASE("Closing a window that is not visible posts no order-off notifications") {
    Rig rig;
    rig.machine.Close(true);
    CHECK(rig.Take() == Log{"N:WillClose[]", "N:DidClose[C]", "E:Destroy[C]"});
}

TEST_CASE("Close during open replaces the order-in: the old animation ends and the new one starts") {
    Rig rig;
    rig.machine.OrderFront(true);
    rig.Take();
    rig.machine.PerformClose(true);
    CHECK(rig.Take() == Log{"N:WillClose[V]", "N:DidOrderOnScreenAndFinishAnimating[VC]", "E:OrderOutAnimated[VC]", "N:WillOrderOffScreen[VC]",
                            "N:DidOrderOffScreen[C]", "N:DidClose[C]"});
    CHECK(rig.machine.TransformIsOrderOut());
}

TEST_CASE("Close without animation during open stops the order-in") {
    Rig rig;
    rig.machine.OrderFront(true);
    rig.Take();
    rig.machine.Close(false);
    CHECK(rig.Take() == Log{"N:WillClose[V]", "N:DidOrderOnScreenAndFinishAnimating[VC]", "E:StopTransform[VC]", "N:WillOrderOffScreen[VC]",
                            "E:OrderOut[C]", "N:DidOrderOffScreen[C]", "N:DidClose[C]", "E:Destroy[C]"});
}

TEST_CASE("Open during an order-out replaces it: visible was already clear") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.machine.OrderOut(true);
    CHECK(rig.Take() == Log{"E:OrderIn[V]", "E:OrderOutAnimated[V]", "N:WillOrderOffScreen[V]", "N:DidOrderOffScreen[]"});
    rig.machine.OrderFront(true);
    CHECK(rig.Take() == Log{"N:DidOrderOffScreenAndFinishAnimating[V]", "E:OrderInAnimated[V]"});
    CHECK(rig.machine.Visible());
}

TEST_CASE("An order-out of a window that is ordered out does nothing; a plain order-out stops a transform") {
    Rig rig;
    rig.machine.OrderOut(true);
    CHECK(rig.Take().empty());
    rig.machine.OrderFront(true);
    rig.Take();
    rig.machine.OrderOut(false);
    CHECK(rig.Take() == Log{"N:DidOrderOnScreenAndFinishAnimating[V]", "E:StopTransform[V]", "N:WillOrderOffScreen[V]", "E:OrderOut[]", "N:DidOrderOffScreen[]"});
}

TEST_CASE("A finished order-out that is not a close hides the window") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.machine.OrderOut(true);
    rig.Take();
    rig.machine.TransformFinished();
    CHECK(rig.Take() == Log{"E:OrderOut[]", "N:DidOrderOffScreenAndFinishAnimating[]"});
}

TEST_CASE("Miniaturize flips miniaturized and visible first and announces the end when the system is done") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.Take();
    CHECK(rig.machine.Miniaturize());
    CHECK(rig.Take() == Log{"N:WillMiniaturize[V]", "N:WillOrderOffScreen[V]", "E:Minimize[M]"});
    CHECK(rig.machine.Miniaturized());
    CHECK_FALSE(rig.machine.Visible());
    CHECK(rig.machine.MinimizePending());
    rig.machine.MinimizeFinished();
    CHECK(rig.Take() == Log{"N:DidMiniaturize[M]", "N:DidOrderOffScreen[M]"});
}

TEST_CASE("A window that was not visible is minimized without the effect and without DidOrderOffScreen") {
    Rig rig;
    CHECK(rig.machine.Miniaturize());
    CHECK(rig.Take() == Log{"N:WillMiniaturize[]", "N:WillOrderOffScreen[]", "E:Minimize(still)[M]"});
    rig.machine.MinimizeFinished();
    CHECK(rig.Take() == Log{"N:DidMiniaturize[M]"});
}

TEST_CASE("A miniaturized window cannot be miniaturized again or ordered in; it can be restored") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.machine.Miniaturize();
    rig.machine.MinimizeFinished();
    rig.Take();
    CHECK_FALSE(rig.machine.Miniaturize());
    rig.machine.OrderFront(true);
    CHECK(rig.Take().empty());
    CHECK(rig.machine.Deminiaturize(true));
    CHECK(rig.Take() == Log{"N:WillOrderOnScreen[M]", "E:Restore[V]"});
}

TEST_CASE("Deminiaturize makes the window visible at the start when it wants key, and ends with DidDeminiaturize then DidOrderOnScreen") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.machine.Miniaturize();
    rig.machine.MinimizeFinished();
    rig.Take();
    CHECK(rig.machine.Deminiaturize(true));
    CHECK(rig.Take() == Log{"N:WillOrderOnScreen[M]", "E:Restore[V]"});
    CHECK_FALSE(rig.machine.Miniaturized());
    rig.machine.RestoreFinished();
    CHECK(rig.Take() == Log{"N:DidDeminiaturize[V]", "N:DidOrderOnScreen[V]"});
}

TEST_CASE("Deminiaturize without key becomes visible only at the end") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.machine.Miniaturize();
    rig.machine.MinimizeFinished();
    rig.Take();
    CHECK(rig.machine.Deminiaturize(false));
    CHECK_FALSE(rig.machine.Visible());
    rig.machine.RestoreFinished();
    CHECK(rig.machine.Visible());
}

TEST_CASE("A window that is not miniaturized cannot be deminiaturized") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.Take();
    CHECK_FALSE(rig.machine.Deminiaturize(true));
    CHECK(rig.Take().empty());
}

TEST_CASE("A failed minimize brings the window back") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.machine.Miniaturize();
    rig.Take();
    rig.machine.MinimizeFailed();
    CHECK(rig.machine.Visible());
    CHECK_FALSE(rig.machine.Miniaturized());
    rig.machine.MinimizeFinished();
    CHECK(rig.Take().empty());
}

TEST_CASE("Minimizing during a transform ends the transform first") {
    Rig rig;
    rig.machine.OrderFront(true);
    rig.Take();
    rig.machine.Miniaturize();
    CHECK(rig.Take() == Log{"N:WillMiniaturize[V]", "N:WillOrderOffScreen[V]", "N:DidOrderOnScreenAndFinishAnimating[VM]", "E:StopTransform[VM]",
                            "E:Minimize[M]"});
}

TEST_CASE("Closing a miniaturized window clears the miniaturized flag and destroys it") {
    Rig rig;
    rig.machine.OrderFront(false);
    rig.machine.Miniaturize();
    rig.machine.MinimizeFinished();
    rig.Take();
    rig.machine.Close(true);
    CHECK(rig.Take() == Log{"N:WillClose[M]", "N:DidClose[C]", "E:Destroy[C]"});
    CHECK_FALSE(rig.machine.Miniaturized());
}
