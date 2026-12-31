#pragma once

#include <cstddef>
#include <cstdint>

// The conversion of a glass Spec in a ParametersContext into the Parameters image, as DesignLibrary
// sub_195EE9488 does it on macOS 27.2.1 (26B131). Notes: DesignLibrary\GlassSpecToParameters.md.
//
// The three values are byte images in Apple's layouts; the offsets below are the ones the function
// reads and writes (the note's tables give each field's role).
namespace Glassier::Material::Recipe {

// The Spec: 1,792 bytes (the caller copies 0x700).
inline constexpr std::size_t SpecSize = 1792;

struct Spec {
    alignas(8) std::uint8_t Bytes[SpecSize];
};

// The ParametersContext, through the last byte Glassier's functions read: the regular recipe's
// steps read the frost (336) and the content effect (337) past what SpecToParameters reads, so the
// image is 344 bytes (the type's own size is not read). Its first field is the
// Environment (pixelLength f64 at 0, dimensions at 136, idiom at 162, features pointer at 256);
// then flags (u64 at 264), options (u8 at 272), the base (41 bytes at 280), the subvariant (u16
// and u8 at 322) and layers (u64 at 328). The features pointer, when not null, points at an object
// whose byte +16 is read.
struct ParametersContext {
    alignas(8) std::uint8_t Bytes[344];
};

// The Parameters: 2,189 bytes (stride 2,192).
inline constexpr std::size_t ParametersSize = 2189;

struct Parameters {
    alignas(8) std::uint8_t Bytes[2192];
};

// Writes the Parameters the Spec stands for in the context. Bytes the function leaves to the stack
// image's padding are written as zero. Returns false when the Spec's adaptivity applies (the u64
// at Spec+1704 does not hold 0xFF in its sixth byte, and options bit 3 is set): Apple then edits the
// result with sub_195EEBA24, which is not ported, and `result` holds the Parameters before that edit.
bool GlassSpecToParameters(const Spec& spec, const ParametersContext& context, Parameters& result);

} // namespace Glassier::Material::Recipe
