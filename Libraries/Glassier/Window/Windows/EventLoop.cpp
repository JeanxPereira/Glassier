#include "EventLoop.h"

#include <Glassier/Window/EventLoop.h>

#include <windows.h>

#include <atomic>
#include <mutex>
#include <utility>
#include <vector>

namespace Glassier::Platform {

struct EventLoop::Impl {
    DWORD thread = GetCurrentThreadId();
    std::mutex mutex;
    std::vector<std::function<void()>> work;
    std::atomic<bool> ended = false;

    //@own: the pump out of its wait
    void Wake() const { PostThreadMessageW(thread, WM_NULL, 0, 0); }
    //@own: what waits, run; what it posts in turn waits for the next time
    void Work() {
        std::vector<std::function<void()>> now;
        {
            const std::lock_guard<std::mutex> lock(mutex);
            now.swap(work);
        }
        for (const std::function<void()>& each : now) each();
    }
};

// GetMessage hands out posted messages before input, and an animation posts its next frame message from every frame, so
// a press or release would wait until the animation ends. Input that is waiting is taken first; the frame message follows.
//@own: see the header
void PumpUntil(const std::function<bool()>& ended) {
    MSG msg;
    while (!ended()) {
        if (!PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE | PM_QS_INPUT) && GetMessageW(&msg, nullptr, 0, 0) <= 0) {
            // Someone ends the thread: whoever pumps around this one is told too.
            PostQuitMessage(static_cast<int>(msg.wParam));
            return;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
}

//@own: the thread's queue is there from here on, for the wakes
EventLoop::EventLoop() : impl_(std::make_unique<Impl>()) {
    MSG message;
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
}
//@own: defined where Impl is complete
EventLoop::~EventLoop() = default;

//@own: see the header
void EventLoop::Post(std::function<void()> work) {
    {
        const std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->work.push_back(std::move(work));
    }
    impl_->Wake();
}

//@own: see the header
void EventLoop::Run() {
    PumpUntil([this] {
        impl_->Work();
        return impl_->ended.load();
    });
}

//@own: see the header
void EventLoop::End() {
    impl_->ended = true;
    impl_->Wake();
}

} // namespace Glassier::Platform
