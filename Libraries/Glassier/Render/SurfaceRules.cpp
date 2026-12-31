#include "Render/SurfaceRules.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace Glassier::Render {

//@re D QuartzCore __ZN2CA3OGL12MetalContext30create_surface_with_propertiesEiRKNS_6BoundsEjRKNS0_7Context17SurfacePropertiesEPK10__CFString
std::uint32_t SurfaceFeatures(std::uint32_t flags, bool memorylessTargets, PixelFormat chosen) {
    // The mask without the Apple7 limit bit (Glassier's device has none).
    std::uint32_t features = (flags | 7) & 0x4BEDEDF;
    // 0x800 (a borrowed memoryless attachment) stays only on a context with memoryless targets and without 0x2CC240
    // and 0x20 (0x18df66a40..0x18df66a6c).
    if (!memorylessTargets || (flags & 0x2CC240) != 0 || (flags & 0x20) != 0) features &= ~0x800u;
    features &= ~0x1000u;      // the HDR scale is 1
    features &= ~0x1000000u;   // no lossy compression
    if (chosen == PixelFormat::Rgba16Float) features |= 0x10;
    return features;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext30create_surface_with_propertiesEiRKNS_6BoundsEjRKNS0_7Context17SurfacePropertiesEPK10__CFString
PixelFormat SurfacePixelFormat(PixelFormat destination, std::uint32_t flags, const SurfaceProperties& properties) {
    if ((flags & (0x80 | 0x10000 | 0x200000)) != 0)
        throw std::logic_error("SurfacePixelFormat: flags " + std::to_string(flags) + " name a format stage 1 does not port");
    std::uint16_t format = static_cast<std::uint16_t>(destination);
    if (properties.format != PixelFormat::None) format = static_cast<std::uint16_t>(properties.format);
    if ((flags & 0x10) != 0) format = 115;
    if ((flags & 0x100000) != 0) format = 80;
    if ((flags & 0x8) != 0) {
        switch (format) {
        case 10: format = 30; break;
        case 20:
        case 90:
        case 94: format = 110; break;
        case 43: format = 80; break;
        case 63: format = 113; break;
        default: break;
        }
    }
    if ((flags & 0x20000) != 0 && (flags & (0x10 | 0x20 | 0x100 | 0x800 | 0x1000)) == 0) format = 80;
    return static_cast<PixelFormat>(format);
}

//@own: the bytes of a texel: 4 for BGRA8Unorm, 8 for the 16-bit formats
std::uint32_t BytesPerPixel(PixelFormat format) {
    return format == PixelFormat::Bgra8Unorm ? 4 : 8;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext30create_surface_with_propertiesEiRKNS_6BoundsEjRKNS0_7Context17SurfacePropertiesEPK10__CFString
std::int64_t RecycleWaste(const Surface& listed, const SurfaceRequest& wanted) {
    return std::int64_t {listed.width} * listed.height - std::int64_t {wanted.width} * wanted.height;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext30create_surface_with_propertiesEiRKNS_6BoundsEjRKNS0_7Context17SurfacePropertiesEPK10__CFString
bool RecycleMatches(const Surface& listed, const SurfaceRequest& wanted, std::uint32_t encodersStarted) {
    if ((wanted.features & (0x8000 | 0x40000)) != 0) {
        if (listed.width != wanted.width || listed.height != wanted.height) return false;
    } else if (listed.width < wanted.width || listed.height < wanted.height) {
        return false;
    }
    if (((listed.features ^ wanted.features) & 0xFFFFEFFF) != 0) return false;
    if ((listed.state & 1) != 1) return false;   // the count asked is 1; protection is always none
    if ((wanted.features & 0x4000) != 0 && listed.unbindStamp == encodersStarted) return false;
    if (listed.format != wanted.format) return false;
    if ((wanted.features & 0x200) != 0 && listed.levels < wanted.levels) return false;
    if ((wanted.features & 0x400) != 0 && RecycleWaste(listed, wanted) > ((std::int64_t {wanted.width} * wanted.height) >> 2))
        return false;
    return true;
}

//@re D QuartzCore __ZN2CA3OGL12MetalContext30create_surface_with_propertiesEiRKNS_6BoundsEjRKNS0_7Context17SurfacePropertiesEPK10__CFString
void Recycle(Surface& surface, const Bounds& bounds, const SurfaceRequest& wanted) {
    surface.bounds = bounds;
    surface.highestLevelFilled = 0;
    // 822067455 (0x30FFC0FF) less the state's bit 30: bits 28..31 survive only on a clean surface (pseudocode ~683).
    const std::uint32_t state = surface.state & (0x30FFC0FFu - (surface.state & 0x40000000u));
    surface.state = state;
    surface.marks = surface.marks & 0xFE4D;
    surface.usedWidth = std::min(bounds.w + 1, surface.width);
    surface.usedHeight = std::min(bounds.h + 1, surface.height);
    surface.features = wanted.features;
    if ((state & 0x40000000u) == 0 || surface.usedWidth > surface.clearedWidth || surface.usedHeight > surface.clearedHeight)
        surface.state = state & 0xB0FFC0FFu;
    surface.marks |= kRecycled;
}

//@re D QuartzCore __ZN2CA3OGL7Context15release_surfaceEPNS0_7SurfaceE
std::uint32_t ReleaseLife(std::uint32_t marks) {
    return (marks & kLongLived) != 0 ? 40 : 4;
}

} // namespace Glassier::Render
