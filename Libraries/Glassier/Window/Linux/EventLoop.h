#pragma once

#include <poll.h>

#include <functional>
#include <span>
#include <string>
#include <vector>

// What a thread's loop turns: its windows, each with a connection to the compositor of its own.
namespace Glassier::Platform {

class LoopSource {
public:
    // Among the thread's from here on.
    LoopSource();
    virtual ~LoopSource();
    LoopSource(const LoopSource&) = delete;
    LoopSource& operator=(const LoopSource&) = delete;

    // What is due, done. Nothing is asked of one that ended.
    virtual void Work() = 0;
    virtual bool Ended() const = 0;
    // The files it waits on, added to `files`, and how long at most in milliseconds (negative: until one of them speaks).
    virtual int Prepare(std::vector<pollfd>& files) = 0;
    // Its own of them, answered.
    virtual void Answer(std::span<const pollfd> files) = 0;
};

// The thread's sources turned until `ended`, asked between two turns, answers true. `wake` is one more file to wait on, emptied when it speaks.
void TurnUntil(const std::function<bool()>& ended, int wake = -1);

} // namespace Glassier::Platform
