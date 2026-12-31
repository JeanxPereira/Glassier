#pragma once

#include <Glassier/Runtime/Animation.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

// The writes of a Graph's States made on other threads than its own, as SwiftUI's State may be written on any: each waits here with the
// transaction it was made in until the Graph's next Update, and its host is asked for that frame.
namespace Glassier::Runtime::Detail {

struct StateBoxBase;

class StateMail {
public:
    // The thread that calls is the Graph's from here on: its last Update's.
    void Own() { owner_.store(std::this_thread::get_id(), std::memory_order_relaxed); }
    bool Owned() const { return owner_.load(std::memory_order_relaxed) == std::this_thread::get_id(); }
    bool Waiting() const { return waiting_.load(std::memory_order_acquire); }

    // A write for `box` waits. One of its whole value takes the place of what waited for the box.
    void Post(std::shared_ptr<StateBoxBase> box, std::function<void()> write, bool whole);
    // Whether a write waits for the box.
    bool WaitsFor(const StateBoxBase* box) const;
    // What waits for the box is not made: the Graph's own thread wrote it since.
    void Forget(const StateBoxBase* box);
    // What waits is made, in order.
    void Deliver();
    // What to call at each write that waits, on the thread that wrote; none with an empty function, after which the last one is not running.
    void SetWake(std::function<void()> wake);
    // The Graph goes: nothing waits any more.
    void Close();

private:
    struct Entry {
        std::shared_ptr<StateBoxBase> box;
        std::function<void()> write;
        std::optional<Transaction> transaction;
    };
    std::atomic<std::thread::id> owner_ = std::this_thread::get_id();
    std::atomic<bool> waiting_ = false;
    mutable std::mutex mutex_;   // of the entries
    std::vector<Entry> entries_;
    bool closed_ = false;
    std::mutex wakeMutex_;
    std::function<void()> wake_;
};

} // namespace Glassier::Runtime::Detail
