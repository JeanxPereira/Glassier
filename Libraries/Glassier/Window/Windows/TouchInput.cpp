#include "TouchInput.h"

#include "Input.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Glassier::Platform {

namespace {

//@own: the performance counter in seconds
double Seconds() {
    LARGE_INTEGER frequency{}, counter{};
    QueryPerformanceFrequency(&frequency), QueryPerformanceCounter(&counter);
    return static_cast<double>(counter.QuadPart) / static_cast<double>(frequency.QuadPart);
}

//@own: the router's phase as a pointer event's
PointerEvent::Type TypeOf(Runtime::PointerPhase phase) {
    using Phase = Runtime::PointerPhase;
    using Type = PointerEvent::Type;
    return phase == Phase::Down ? Type::Down : phase == Phase::Up ? Type::Up : phase == Phase::Leave ? Type::Leave : phase == Phase::Cancel ? Type::Cancel : Type::Move;
}

} // namespace

//@own: the router's calls to what Attach is given
TouchInput::TouchInput()
    : router_({[this](Point at) { return sinks_.target(at); },
               [this](Runtime::PointerPhase phase, Point at, int clicks, Runtime::KeyModifiers held) { sinks_.pointer({TypeOf(phase), at, 0, clicks, held, true}); },
               [this](Point at, Runtime::KeyModifiers held) {
                   sinks_.pointer({PointerEvent::Type::Down, at, 1, 1, held, true});
                   sinks_.pointer({PointerEvent::Type::Up, at, 1, 1, held, true});
               },
               [this](const ScrollEvent& event) { sinks_.scroll(event); }, [this](const Runtime::TransformEvent& event) { sinks_.transform(event); }}) {}

//@own: the window, without the system's own marks under a finger
void TouchInput::Attach(HWND window, UINT_PTR timer, std::function<double()> scale, Sinks sinks) {
    window_ = window, timer_ = timer, scale_ = std::move(scale), sinks_ = std::move(sinks);
    for (const FEEDBACK_TYPE mark : {FEEDBACK_TOUCH_CONTACTVISUALIZATION, FEEDBACK_TOUCH_TAP, FEEDBACK_TOUCH_DOUBLETAP, FEEDBACK_TOUCH_PRESSANDHOLD, FEEDBACK_TOUCH_RIGHTTAP}) {
        BOOL off = FALSE;
        SetWindowFeedbackSetting(window, mark, 0, sizeof off, &off);
    }
}

//@own: see the header
bool TouchInput::OnMessage(UINT message, WPARAM wp) {
    const UINT32 id = GET_POINTERID_WPARAM(wp);
    POINTER_INPUT_TYPE type = PT_POINTER;
    if (window_ == nullptr || !GetPointerType(id, &type) || type != PT_TOUCH) return false;
    Runtime::TouchEvent event;
    event.id = id, event.time = Seconds(), event.modifiers = Modifiers();
    POINTER_INFO info{};
    if (message == WM_POINTERCAPTURECHANGED || !GetPointerInfo(id, &info) || (info.pointerFlags & POINTER_FLAG_CANCELED) != 0) {
        event.phase = Runtime::TouchPhase::Cancelled;
    } else {
        POINT at = info.ptPixelLocation;
        ScreenToClient(window_, &at);
        const double scale = scale_();
        event.position = {at.x / scale, at.y / scale};
        event.phase = message == WM_POINTERDOWN ? Runtime::TouchPhase::Began : message == WM_POINTERUP ? Runtime::TouchPhase::Ended : Runtime::TouchPhase::Moved;
    }
    // A finger that only comes near the screen is none yet.
    if (event.phase == Runtime::TouchPhase::Moved && (info.pointerFlags & POINTER_FLAG_INCONTACT) == 0) return true;
    if (event.phase != Runtime::TouchPhase::Cancelled || router_.Touching()) router_.Touch(event);
    Wait();
    return true;
}

//@own: see the header
void TouchInput::OnTimer() { router_.Step(Seconds()), Wait(); }

//@own: the timer to when the router next wants to be told
void TouchInput::Wait() {
    if (const std::optional<double> due = router_.Due()) SetTimer(window_, timer_, static_cast<UINT>(std::max(std::ceil((*due - Seconds()) * 1000.0), 1.0)), nullptr);
    else KillTimer(window_, timer_);
}

} // namespace Glassier::Platform
