#pragma once

#include <functional>
#include <memory>

// The events of a thread with several windows, each shown with WindowHost::Show: a program's one loop. A program of one window needs none:
// WindowHost::Run is its loop.
namespace Glassier::Platform {

class EventLoop {
public:
    // Of the thread that makes it, which is the one to run it.
    EventLoop();
    ~EventLoop();
    EventLoop(const EventLoop&) = delete;
    EventLoop& operator=(const EventLoop&) = delete;

    // `work` run by Run between two events, in the order it is given, when no event of a window is being answered: where a window may be made
    // or let go of. While the system sizes or moves a window, or files are dragged out of one, it waits for the end of that. Any thread.
    void Post(std::function<void()> work);
    // The events until End.
    void Run();
    // Run returns once it is between two events; one that comes before Run ends it at once. Any thread.
    void End();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
