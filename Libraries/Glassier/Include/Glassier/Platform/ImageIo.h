#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include <Glassier/Types.h>

namespace Glassier {

// 8-bit straight-alpha sRGB PNG to a premultiplied float Image. On failure returns an empty Image
// and sets *error (when error is not null).
Image LoadPng(const std::wstring& path, std::string* error);

// A 16-bit RGBA PNG's samples as the file holds them, four a pixel, no colour converted and nothing premultiplied: a picture whose channels
// are numbers. On failure an empty picture and *error, as for a PNG of another format.
struct WordImage {
    int width = 0, height = 0;
    std::vector<std::uint16_t> rgba;
};
WordImage LoadPngWords(const std::wstring& path, std::string* error);

// Any image file the platform decodes, premultiplied, turned by its orientation, its longest side brought down to `maxPixelSize`
// (0: as it is). On failure an empty Image and *error.
Image LoadImageFile(const std::wstring& path, int maxPixelSize, std::string* error);
// The same of a file already in memory. Either way the numbers are the file's own, whatever colour profile it names.
Image LoadImageBytes(std::span<const std::uint8_t> file, int maxPixelSize, std::string* error);
// The same as bytes, B, G, R and A premultiplied, for a picture that goes to a texture as it is: a large one costs a quarter.
struct ByteImage {
    int width = 0, height = 0;
    std::vector<std::uint8_t> bgra;
};
ByteImage LoadImageTexels(std::span<const std::uint8_t> file, std::string* error);

// A picture as its codec holds it, before any colour conversion: a byte of luma a pixel, and Cb and Cr in pairs at the chroma's own size.
// The chroma is empty for a grey one.
struct PlanarImage {
    int width = 0, height = 0, chromaWidth = 0, chromaHeight = 0;
    std::vector<std::uint8_t> luma, chroma;
    int matrix = 2;            // the file's matrix_coefficients: 1 is 709's, 5 and 6 are 601's, 2 is unspecified
    bool fullRange = false;
};
// A HEIC file's picture. Windows' own conversion does not follow the matrix and range the file names, and a texture's numbers need them. On
// failure an empty picture and *error.
PlanarImage LoadPlanarImage(const std::wstring& path, std::string* error);

// Encoded sRGB, straight alpha, 8 bits per channel, rounded to nearest. False on failure.
bool SavePng(const Image& image, const std::wstring& path);
// The same file in memory; empty on failure.
std::vector<std::uint8_t> PngBytes(const Image& image);

} // namespace Glassier
