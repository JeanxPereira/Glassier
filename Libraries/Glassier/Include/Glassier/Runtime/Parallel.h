#pragma once

#include <functional>

namespace Glassier {

// Runs band(0) ... band(count - 1), each once, on the calling thread and on a pool of threads kept for the process (a thread made
// for each call costs about 100 microseconds on Windows, more than a band of a large image's work), and returns once all have run.
// Any thread may call it, also from inside a band; the caller runs the bands no other thread has taken, so a call never waits on a
// band that has not started. A band must not throw.
void ParallelBands(int count, const std::function<void(int band)>& band);

// The threads that run bands at once: the pool's and the caller's.
int ParallelWidth();

} // namespace Glassier
