#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

// Stage timing for the frame path. Off unless the environment variable GLASSIER_TIMING is 1 or
// SetEnabled(true) is called; when off, a Scope costs one relaxed atomic load.
namespace Glassier::Timing {

struct StageStats {
    std::string name;
    std::int64_t count{};
    double meanMs{}, worstMs{}, totalMs{};
};

namespace Detail {
// -1 not yet read from the environment, 0 off, 1 on.
extern std::atomic<int> g_state;
bool ReadEnvironment();
} // namespace Detail

bool Enabled();
void SetEnabled(bool enabled);
// Adds one sample of `stage`; safe from any thread.
void Record(const char* stage, double milliseconds);
// Forgets every sample.
void Reset();
// Every stage in first-seen order.
std::vector<StageStats> Snapshot();
// One line per stage: count, mean, worst and total in milliseconds.
void PrintTable(std::FILE* out);

// Time this thread has spent blocked (waiting for the display, not working) since the last TakeBlocked.
void AddBlocked(double milliseconds);
double TakeBlocked();

// Records the lifetime of the object under `stage`; `stage` must outlive the scope (a literal).
class Scope {
public:
    explicit Scope(const char* stage) : stage_(Enabled() ? stage : nullptr) {
        if (stage_ != nullptr) start_ = std::chrono::steady_clock::now();
    }
    Scope(const Scope&) = delete;
    Scope& operator=(const Scope&) = delete;
    ~Scope() {
        if (stage_ != nullptr) {
            Record(stage_, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count());
        }
    }

private:
    const char* stage_;
    std::chrono::steady_clock::time_point start_;
};

// Like Scope, and the time also counts as blocked time of the thread.
class BlockedScope {
public:
    explicit BlockedScope(const char* stage) : stage_(Enabled() ? stage : nullptr) {
        if (stage_ != nullptr) start_ = std::chrono::steady_clock::now();
    }
    BlockedScope(const BlockedScope&) = delete;
    BlockedScope& operator=(const BlockedScope&) = delete;
    ~BlockedScope() {
        if (stage_ != nullptr) {
            const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
            Record(stage_, milliseconds);
            AddBlocked(milliseconds);
        }
    }

private:
    const char* stage_;
    std::chrono::steady_clock::time_point start_;
};

} // namespace Glassier::Timing
