#pragma once

// A HEIF picture's coded tiles (ISO/IEC 23008-12), as Apple's HEIC textures are made: one HEVC still a tile, the primary item a grid of them.

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Asset {

struct HeifPicture {
    int width = 0, height = 0;                    // the picture's
    int columns = 1, rows = 1;                    // its tiles, row by row
    int tileWidth = 0, tileHeight = 0;
    std::vector<std::vector<std::uint8_t>> tiles;   // each an HEVC stream of start codes: the parameter sets, then its picture
    int matrix = 2;                               // the nclx colour's matrix_coefficients (2 unspecified) and range
    bool fullRange = false;
};

// False and *error for a file that is no such picture, or turned or mirrored.
bool ReadHeif(std::span<const std::uint8_t> file, HeifPicture* picture, std::string* error);

} // namespace Glassier::Asset
