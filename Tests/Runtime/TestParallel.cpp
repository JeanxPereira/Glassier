// Runtime/Parallel.h: the bands of one call are each run once, on the calling thread and the pool's, and the call returns once all
// have run; calls made at the same time from several threads, and calls made from inside a band, each get all their bands.
#include <Glassier/Runtime/Parallel.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

using namespace Glassier;

TEST_CASE("ParallelBands: every band runs once and the call returns after the last") {
    for (int count : {0, 1, 2, 3, 8, 17, 64}) {
        std::vector<std::atomic<int>> runs(static_cast<std::size_t>(std::max(count, 1)));
        ParallelBands(count, [&](int band) { runs[static_cast<std::size_t>(band)].fetch_add(1); });
        for (int i = 0; i < count; ++i) CHECK_MESSAGE(runs[static_cast<std::size_t>(i)].load() == 1, "count ", count, " band ", i);
    }
}

TEST_CASE("ParallelBands: calls from several threads at once, and from inside a band, each run all their bands") {
    std::atomic<int> total{0};
    std::vector<std::thread> callers;
    for (int t = 0; t < 4; ++t) {
        callers.emplace_back([&total] {
            for (int k = 0; k < 50; ++k) {
                ParallelBands(6, [&total](int) {
                    ParallelBands(3, [&total](int) { total.fetch_add(1); });
                });
            }
        });
    }
    for (std::thread& caller : callers) caller.join();
    CHECK(total.load() == 4 * 50 * 6 * 3);
}
