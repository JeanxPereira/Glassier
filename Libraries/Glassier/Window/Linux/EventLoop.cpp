#include "EventLoop.h"

#include <Glassier/Window/EventLoop.h>

#include <sys/eventfd.h>
#include <unistd.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <utility>

namespace Glassier::Platform {

namespace {

//@own: the sources of this thread
std::vector<LoopSource*>& Sources() {
    static thread_local std::vector<LoopSource*> sources;
    return sources;
}

} // namespace

//@own: see the header
LoopSource::LoopSource() { Sources().push_back(this); }
//@own: see the header
LoopSource::~LoopSource() { std::erase(Sources(), this); }

//@own: each source's due work, one wait for all of them, each one's files answered
void TurnUntil(const std::function<bool()>& ended, int wake) {
    struct Waiting {
        LoopSource* source;
        std::size_t first, count;
    };
    while (!ended()) {
        // One may come while another works; none goes but between two turns.
        for (std::size_t i = 0; i < Sources().size(); ++i)
            if (!Sources()[i]->Ended()) Sources()[i]->Work();
        if (ended()) return;
        std::vector<pollfd> files;
        std::vector<Waiting> waiting;
        int wait = -1;
        for (std::size_t i = 0; i < Sources().size(); ++i) {
            LoopSource* const source = Sources()[i];
            if (source->Ended()) continue;
            const std::size_t first = files.size();
            const int most = source->Prepare(files);
            if (most >= 0) wait = wait < 0 ? most : std::min(wait, most);
            waiting.push_back({source, first, files.size() - first});
        }
        files.push_back({wake, POLLIN, 0});
        if (poll(files.data(), files.size(), wait) <= 0)
            for (pollfd& file : files) file.revents = 0;
        if (files.back().revents != 0) {
            eventfd_t told = 0;
            eventfd_read(wake, &told);
        }
        for (const Waiting& each : waiting) each.source->Answer(std::span<const pollfd>(files).subspan(each.first, each.count));
    }
}

struct EventLoop::Impl {
    int file = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
    std::mutex mutex;
    std::vector<std::function<void()>> work;
    std::atomic<bool> ended = false;

    //@own: the file goes with the loop
    ~Impl() {
        if (file >= 0) close(file);
    }
    //@own: the loop out of its wait
    void Wake() const { eventfd_write(file, 1); }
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

//@own: see the header
EventLoop::EventLoop() : impl_(std::make_unique<Impl>()) {}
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
    TurnUntil([this] {
        impl_->Work();
        return impl_->ended.load();
    }, impl_->file);
}

//@own: see the header
void EventLoop::End() {
    impl_->ended = true;
    impl_->Wake();
}

} // namespace Glassier::Platform
