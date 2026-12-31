#include <Glassier/Runtime/Parallel.h>

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace Glassier {

namespace {

// One call's bands: the next band not taken, and the bands done.
struct Job {
    const std::function<void(int)>* band = nullptr;
    int count = 0;
    std::atomic<int> next{0};
    std::atomic<int> done{0};
    std::mutex mutex;
    std::condition_variable finished;
};

// The threads kept for the process, made on first use; never destroyed (the process ends them), so no call can find them gone.
class Pool {
public:
    //@own: the pool's threads, one less than the hardware's (the caller is the other), at most 7
    Pool() {
        const unsigned hardware = std::max(1u, std::thread::hardware_concurrency());
        const unsigned workers = std::min(7u, hardware > 1 ? hardware - 1 : 0u);
        for (unsigned i = 0; i < workers; ++i) std::thread([this] { Work(); }).detach();
        width_ = static_cast<int>(workers) + 1;
    }

    //@own: the bands run on the caller and the pool, returned once all are done
    void Run(int count, const std::function<void(int)>& band) {
        auto job = std::make_shared<Job>();
        job->band = &band;
        job->count = count;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            jobs_.push_back(job);
        }
        wake_.notify_all();
        RunBands(*job);
        {
            std::unique_lock<std::mutex> lock(job->mutex);
            job->finished.wait(lock, [&] { return job->done.load() == count; });
        }
        Drop(job);
    }

    //@own: the threads that run bands at once
    int Width() const { return width_; }

private:
    //@own: the bands of a job taken one after the other until none is left; the last one done wakes the caller
    static void RunBands(Job& job) {
        for (;;) {
            const int index = job.next.fetch_add(1);
            if (index >= job.count) return;
            (*job.band)(index);
            if (job.done.fetch_add(1) + 1 == job.count) {
                std::lock_guard<std::mutex> lock(job.mutex);
                job.finished.notify_all();
            }
        }
    }

    //@own: a job whose bands are all taken leaves the queue
    void Drop(const std::shared_ptr<Job>& job) {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto it = std::find(jobs_.begin(), jobs_.end(), job);
        if (it != jobs_.end()) jobs_.erase(it);
    }

    //@own: a pool thread: the oldest job with bands left, its bands run, until the process ends
    void Work() {
        for (;;) {
            std::shared_ptr<Job> job;
            {
                std::unique_lock<std::mutex> lock(mutex_);
                wake_.wait(lock, [this] { return !jobs_.empty(); });
                job = jobs_.front();
            }
            RunBands(*job);
            Drop(job);
        }
    }

    std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<std::shared_ptr<Job>> jobs_;
    int width_ = 1;
};

//@own: the pool, made on first use and kept to the end of the process
Pool& ThePool() {
    static Pool* pool = new Pool();
    return *pool;
}

} // namespace

//@own: bands on the caller and the pool (no Apple counterpart: the frame's CPU work split over the cores)
void ParallelBands(int count, const std::function<void(int band)>& band) {
    if (count <= 0) return;
    if (count == 1) {
        band(0);
        return;
    }
    ThePool().Run(count, band);
}

//@own: the pool's threads and the caller
int ParallelWidth() {
    return ThePool().Width();
}

} // namespace Glassier
