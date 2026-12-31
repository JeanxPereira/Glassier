#pragma once

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Render/Types.h>
#include <Glassier/Types.h>

namespace Glassier::Platform {

// The present's conversion on the GPU: a rectangle of an image's premultiplied, sRGB-encoded RGBA floats made the linear
// premultiplied half floats every piece holds, the bits ToHalfFloatLinearPremultiplied (Material/ImageOps.h) makes on the CPU,
// written into a GpuSurface (Material/Kernels/LinearHalves.comp; LinearHalves.glsl says how each operation is made the CPU's).
// It draws on a Render::Context of its own: each conversion is a frame with the surface as its present surface, the floats a
// staging carve, the kernel's half texels a scratch range copied into the surface's image: no conversion of the hardware's
// touches a value. All calls from one thread.
class GpuLinearHalves {
public:
    // Null and *error when a Vulkan call fails.
    static std::unique_ptr<GpuLinearHalves> Create(std::shared_ptr<GpuDevice> gpu, std::string* error);
    ~GpuLinearHalves();
    GpuLinearHalves(const GpuLinearHalves&) = delete;
    GpuLinearHalves& operator=(const GpuLinearHalves&) = delete;

    // The rectangle (x, y, width, height) of `image` converted into `surface` at (toX, toY) by one GpuSurface::Render; the
    // surface's other texels are kept. The rectangle must lie in the image and its place in the surface.
    bool Convert(const Image& image, int x, int y, int width, int height, GpuSurface& surface, int toX, int toY, std::string* error);
    // The context's buffer pool and scratch made to hold `pixels` pixels and the staging written once (its pages faulted in),
    // so that no Convert of up to that many allocates or faults.
    bool Prepare(std::size_t pixels, std::string* error);
    // The context's counters (memoryAllocations: the proof that a warmed conversion allocates nothing).
    const Render::Statistics& Stats() const;

    // The half texels of `rgba` waited for and read back: two words per pixel, R and G then B and A, the low half first.
    bool ConvertWords(std::span<const float> rgba, std::vector<std::uint32_t>& texels, std::string* error);

    struct Impl;

private:
    GpuLinearHalves();
    std::unique_ptr<Impl> impl_;
};

} // namespace Glassier::Platform
