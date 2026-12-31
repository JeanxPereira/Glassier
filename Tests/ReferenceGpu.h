#pragma once

// The graphics card the limits and hashes of the tests were measured on. Another one rounds its halves, its filtering and its blending its own
// way: what is judged to the bit, or by a mean of rounding, is judged on this card alone, and every card is held to the worst error.
#include <Glassier/Render/GpuDevice.h>

#include <string>

namespace Glassier::Tests {

inline constexpr const char* kReferenceGpu = "AMD Radeon RX 6750 XT";

inline bool OnReferenceGpu() {
    static const bool reference = [] {
        std::string error;
        const auto gpu = Platform::GpuDevice::Create(nullptr, &error);
        return gpu != nullptr && gpu->Name() == kReferenceGpu;
    }();
    return reference;
}

} // namespace Glassier::Tests
