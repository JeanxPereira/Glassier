#pragma once

// The rules create_surface_with_properties and release_surface apply to a surface request, without a GPU
// (Glassier-Evidence Notes/QuartzCore/RenderContext26B131.md, sections Surfaces, Formats and Surface pool).

#include <Glassier/Render/Types.h>

#include <cstdint>

namespace Glassier::Render {

// What a request asks of a surface, as the recycle list compares it.
struct SurfaceRequest {
    std::int32_t width = 0, height = 0;
    std::uint32_t features = 0;
    PixelFormat format = PixelFormat::None;
    std::uint32_t levels = 1;
};

// The surface's features (+100) from the request's flags. `memorylessTargets` is the context's Context+4224 bit 3;
// `chosen` the format SurfacePixelFormat chose (115 sets 0x10).
std::uint32_t SurfaceFeatures(std::uint32_t flags, bool memorylessTargets = false, PixelFormat chosen = PixelFormat::None);
// The surface's pixel format; throws for a flag stage 1 does not port (0x80, 0x10000, 0x200000).
PixelFormat SurfacePixelFormat(PixelFormat destination, std::uint32_t flags, const SurfaceProperties& properties);
std::uint32_t BytesPerPixel(PixelFormat format);
// Whether a listed surface serves the request (the match table). `encodersStarted` is Context+3896.
bool RecycleMatches(const Surface& listed, const SurfaceRequest& wanted, std::uint32_t encodersStarted);
std::int64_t RecycleWaste(const Surface& listed, const SurfaceRequest& wanted);
// What a listed surface becomes when it is taken for the request over `bounds`.
void Recycle(Surface& surface, const Bounds& bounds, const SurfaceRequest& wanted);
// The collects a released surface stays listed: 40 under kLongLived, else 4.
std::uint32_t ReleaseLife(std::uint32_t marks);

} // namespace Glassier::Render
