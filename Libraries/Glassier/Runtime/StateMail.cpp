#include <Glassier/Runtime/StateMail.h>

#include <algorithm>
#include <utility>

namespace Glassier::Runtime::Detail {

// What leaves the entries is destroyed after the lock is let go: a value's destructor is its program's.
//@own: the write kept with this thread's transaction, then the host woken
void StateMail::Post(std::shared_ptr<StateBoxBase> box, std::function<void()> write, bool whole) {
    std::vector<Entry> gone;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (closed_) return;
        if (whole)
            for (Entry& entry : entries_)
                if (entry.box == box) gone.push_back(std::move(entry));
        if (!gone.empty()) std::erase_if(entries_, [](const Entry& entry) { return !entry.box; });
        const Transaction* const transaction = CurrentTransaction();
        entries_.push_back({std::move(box), std::move(write), transaction != nullptr ? std::optional(*transaction) : std::nullopt});
        waiting_.store(true, std::memory_order_release);
    }
    const std::lock_guard<std::mutex> lock(wakeMutex_);
    if (wake_) wake_();
}

//@own: see the header
bool StateMail::WaitsFor(const StateBoxBase* box) const {
    if (!Waiting()) return false;
    const std::lock_guard<std::mutex> lock(mutex_);
    return std::ranges::any_of(entries_, [box](const Entry& entry) { return entry.box.get() == box; });
}

//@own: see the header
void StateMail::Forget(const StateBoxBase* box) {
    if (!Waiting()) return;
    std::vector<Entry> gone;
    const std::lock_guard<std::mutex> lock(mutex_);
    for (Entry& entry : entries_)
        if (entry.box.get() == box) gone.push_back(std::move(entry));
    std::erase_if(entries_, [](const Entry& entry) { return !entry.box; });
    waiting_.store(!entries_.empty(), std::memory_order_release);
}

//@own: the entries taken, then each made in its own transaction
void StateMail::Deliver() {
    if (!Waiting()) return;
    std::vector<Entry> entries;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        entries.swap(entries_);
        waiting_.store(false, std::memory_order_release);
    }
    for (Entry& entry : entries) {
        if (entry.transaction) WithTransaction(*entry.transaction, entry.write);
        else entry.write();
    }
}

//@own: a write that came before there was anyone to wake wakes them now
void StateMail::SetWake(std::function<void()> wake) {
    const std::lock_guard<std::mutex> lock(wakeMutex_);
    wake_ = std::move(wake);
    if (wake_ && Waiting()) wake_();
}

//@own: see the header
void StateMail::Close() {
    SetWake({});
    std::vector<Entry> gone;
    const std::lock_guard<std::mutex> lock(mutex_);
    closed_ = true;
    gone.swap(entries_);
    waiting_.store(false, std::memory_order_release);
}

} // namespace Glassier::Runtime::Detail
