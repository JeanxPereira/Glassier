#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Glassier {

// A decoded 4:2:0 picture of 8 bits: a byte of luma a pixel, Cb and Cr in pairs at half its width and height.
struct HevcPlanes {
    std::vector<std::uint8_t> luma, chroma;
};

// One HEVC still (start codes, its parameter sets first) decoded by the platform, no colour conversion. False and *error on a failure.
bool DecodeHevcStill(std::span<const std::uint8_t> stream, int width, int height, HevcPlanes* planes, std::string* error);

} // namespace Glassier
