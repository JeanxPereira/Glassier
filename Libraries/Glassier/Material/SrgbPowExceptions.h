#pragma once

#include <cstdint>
#include <span>

namespace Glassier::Material {

// The floats x whose UCRT powf(x, 2.4f) (the CPU's DecodeSrgb, ImageOps.cpp) is not the series the present's GPU
// conversion computes (Material/Kernels/LinearHalves.glsl, PowSeries): x's bits in bits 0..30, bit 31 set when the UCRT's result
// is the float above the series', clear when it is the float below; sorted by x.
std::span<const std::uint32_t> SrgbPowExceptions();

} // namespace Glassier::Material
