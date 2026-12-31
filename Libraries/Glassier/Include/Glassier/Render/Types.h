#pragma once

// The render context's types (Glassier-Evidence Docs/Plans/2026-12-09-glassier-render-port-map.md section 3; the
// reading behind them is Notes/QuartzCore/RenderContext26B131.md). The comment on each declaration names its port-map
// row. No Vulkan type appears here.

#include <Glassier/Material/GlassDrawContext.h>
#include <Glassier/Render/DrawRecords.h>

#include <cstddef>
#include <cstdint>

namespace Glassier::Render {

enum class PixelFormat : std::uint16_t { None = 0, Bgra8Unorm = 80, Rgba16Unorm = 110, Rgba16Float = 115 };   // C6

// C4: the request flags of create_surface_with_properties.
enum SurfaceFlag : std::uint32_t {
    kAlpha = 0x8,
    kFloat16 = 0x10,
    kMipmapped = 0x40,
    kMipLevels = 0x200,
    kPersistent = 0x400,
    kBorrowed = 0x800,
    kShaderWrite = 0x4000,
    kExactSize = 0x8000,
    kBgra8IfPlain = 0x20000,
    kBgra8 = 0x100000,
};

// C2: the surface's state word (+152); the level sits in bits 1..5.
enum SurfaceState : std::uint32_t { kBindable = 0x1, kClearPending = 1u << 29, kClean = 1u << 30, kHasContents = 1u << 31 };

// C2: the surface's marks (+156).
enum SurfaceMark : std::uint32_t { kNeverRecycled = 0x1, kOpaque = 0x10, kLongLived = 0x20, kRecycled = 0x40 };

// C2: a render target or source. Owned by the Context; the address holds until it is finalized. The base holds the
// texture's size and the drawn extent the filters read.
struct Surface : Material::Filter::Surface {
    Bounds bounds;                                           // +56: on the target's grid
    std::int32_t clearedWidth = 0, clearedHeight = 0;        // +256
    PixelFormat format = PixelFormat::None;                  // +200
    std::uint32_t levels = 1, features = 0;                  // +296; +100: SurfaceFlag
    std::uint32_t state = 0, marks = 0;                      // +152: SurfaceState, the level in bits 1..5; +156: SurfaceMark
    std::uint32_t seed = 0;                                  // +4: the update's seed at the last draw
    std::uint8_t highestLevelFilled = 0;                     // +104
    float scale = 1.0f;                                      // +96
    std::uint32_t unbindStamp = 0;                           // +272: Context+3896 when it was last unbound
    std::int32_t usedWidth = 0, usedHeight = 0;              // +248: min(bounds size + 1, texture size)
    float sampleScale = 1.0f;                                // own until stage 3: prepare_blur_mipmap's source scale
    bool baseSkipped = false;                                // own until stage 3: a pyramid's +0x9C bit 0x80
};

struct SurfaceProperties {
    std::uint32_t levels = 0;
    PixelFormat format = PixelFormat::None;
};

struct CacheId {
    std::uint32_t number = 0, seed = 0;
};

class CacheItem;   // C15: owned by the Context
class Texture;     // T1, T3: an image record, owned by the Context

struct TextureDescription {
    int width = 0, height = 0;
    PixelFormat format = PixelFormat::Bgra8Unorm;
    std::uint32_t levels = 1;
    bool encodes = false;   // a Bgra8Unorm one a pass also writes linear light into, encoded as sRGB (MeshContents)
};

// D15, P5: host memory per frame, device memory per frame, host memory read after the frame, device memory for good.
enum class Arena : std::uint8_t { Staging, Scratch, Read, Constant };

struct BufferRange {
    Arena arena = Arena::Staging;
    std::uint32_t buffer = 0;   // which of the arena's buffers: a staging carve's pool buffer, a grown arena's new one
    std::uint64_t offset = 0, size = 0;
};

// D19
struct Statistics {
    std::uint64_t submits = 0, passes = 0, draws = 0, memoryAllocations = 0, cacheBytes = 0;
    std::uint64_t uploadedBytes = 0;   // host bytes staged for a contents texture's upload (whole or in part)
    std::size_t tracked = 0, recycled = 0, pipelines = 0;
    std::size_t stagingWaiting = 0;   // pool buffers waiting for the command buffer that reads them
};

} // namespace Glassier::Render
