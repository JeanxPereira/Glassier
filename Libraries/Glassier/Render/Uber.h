#pragma once

// The layer graph's uber function (UberFixed.glsl): which values of its function constants are read (Glassier-Evidence
// Notes/QuartzCore/UberFragment26B131.md).

#include <cstdint>

namespace Glassier::Render {

// tex_image_count of a texture function the layer graph draws (0, 1, 3, 5, 6, 7, 10, 11, 15, 18..22, 53) with each unit's image
// function (0 the sample, 1 the sample with alpha 1, 9..13 the coverage functions, 25 the sample's alpha, 42 the destination); throws naming R1 for a
// value not read.
std::uint8_t UberFixedImageCount(std::uint8_t textureFunction, std::uint8_t image0, std::uint8_t image1);
// Whether an image function samples its unit's texture: 0, 1 and 25.
bool UberFixedSamples(std::uint8_t imageFunction);

// Whether the fragment's blend is one UberFixed.glsl computes (0..36, 42, 43, 53..57, 61, 63); throws naming R1 otherwise.
void UberFixedCheckBlend(std::uint8_t fragmentBlend);

// Whether the draw reads the destination: texture functions 15 and 53, image function 42, or a blend the pipeline did not lift.
bool UberFixedReadsDestination(std::uint8_t textureFunction, std::uint8_t fragmentBlend, std::uint8_t image0 = 0, std::uint8_t image1 = 0);

} // namespace Glassier::Render
