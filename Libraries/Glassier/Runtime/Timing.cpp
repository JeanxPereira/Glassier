#include <Glassier/Runtime/Timing.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace Glassier::Timing {

namespace Detail {
std::atomic<int> g_state{-1};
} // namespace Detail

namespace {

std::mutex g_mutex;
std::vector<StageStats> g_stages;

} // namespace

//@own: GLASSIER_TIMING=1 turns the stage timing on
bool Detail::ReadEnvironment() {
    const char* value = std::getenv("GLASSIER_TIMING");
    const bool on = value != nullptr && std::strcmp(value, "1") == 0;
    Detail::g_state.store(on ? 1 : 0, std::memory_order_relaxed);
    return on;
}

//@own: whether stage timing is on
bool Enabled() {
    const int state = Detail::g_state.load(std::memory_order_relaxed);
    return state < 0 ? Detail::ReadEnvironment() : state != 0;
}

//@own: stage timing switch for a verification run
void SetEnabled(bool enabled) {
    Detail::g_state.store(enabled ? 1 : 0, std::memory_order_relaxed);
}

//@own: one sample of a stage
void Record(const char* stage, double milliseconds) {
    std::lock_guard<std::mutex> lock(g_mutex);
    auto it = std::find_if(g_stages.begin(), g_stages.end(), [&](const StageStats& s) { return s.name == stage; });
    if (it == g_stages.end()) {
        g_stages.push_back({stage, 0, 0.0, 0.0, 0.0});
        it = g_stages.end() - 1;
    }
    ++it->count;
    it->totalMs += milliseconds;
    it->worstMs = std::max(it->worstMs, milliseconds);
    it->meanMs = it->totalMs / static_cast<double>(it->count);
}

namespace {
thread_local double t_blockedMs = 0.0;
} // namespace

//@own: blocked time of this thread
void AddBlocked(double milliseconds) {
    t_blockedMs += milliseconds;
}

//@own: blocked time of this thread since the last call
double TakeBlocked() {
    const double value = t_blockedMs;
    t_blockedMs = 0.0;
    return value;
}

//@own: forget every sample
void Reset() {
    std::lock_guard<std::mutex> lock(g_mutex);
    g_stages.clear();
}

//@own: copy of the stages
std::vector<StageStats> Snapshot() {
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_stages;
}

//@own: the table printed by a verification run
void PrintTable(std::FILE* out) {
    std::fprintf(out, "%-26s %7s %10s %10s %11s\n", "stage", "count", "mean ms", "worst ms", "total ms");
    for (const StageStats& s : Snapshot()) {
        std::fprintf(out, "%-26s %7lld %10.3f %10.3f %11.3f\n", s.name.c_str(), static_cast<long long>(s.count), s.meanMs, s.worstMs,
                     s.totalMs);
    }
    std::fflush(out);
}

} // namespace Glassier::Timing
