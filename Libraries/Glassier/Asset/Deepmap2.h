#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>

// deepmap2, compression type 11 of a CSI bitmap: the codec of vImage's vImageDeepmap2Decode, which CoreUI's
// CUIUncompressDeepmap2ImageData calls for a bitmap block or each of its chunks. Notes\CoreUI\ImageRenditions26B131.md.
namespace Glassier::Asset::Deepmap2 {

// The 12-byte header that opens a blob ("dmp2", kind, shift, scale, format, tile size) and the palette of a kind-4 header.
struct Header {
    std::uint32_t format = 0;       // 1..4 and 17..20: G8, GA88, RGB888, RGBA8888, then the same in half floats
    std::uint32_t kind = 0;         // 1 none, 2 default (predicted, YCgCo, LZ), 3 lossless (LZ), 4 palette
    std::uint32_t shift = 0;        // chroma left shift of the default kind
    std::uint32_t scale = 0;        // the half-float formats' exponent bias: values are scaled by 2^(1 - scale)
    std::uint32_t tileWidth = 0;
    std::uint32_t tileHeight = 0;
    std::uint32_t paletteCount = 0;
    std::uint32_t paletteDepth = 0;  // 3: 24-bit colours and an alpha plane; 4: 32-bit colours
    std::uint32_t palette[256] = {};
};

// DeepmapImageHeaderRead: the bytes the header and palette take, 0 when `blob` does not start with one.
std::size_t ReadHeader(std::span<const std::uint8_t> blob, Header& header);

// A destination: `height` rows of `width` pixels, `rowBytes` apart.
struct Target {
    std::uint8_t* data = nullptr;
    std::size_t height = 0;
    std::size_t width = 0;
    std::size_t rowBytes = 0;
};

// vImageDeepmap2Decode: the bytes of pixels written, or why Apple's function returns 0. `blob` starts at its "dmp2".
std::expected<std::size_t, std::string> Decode(const Target& target, std::uint32_t formatWord, std::span<const std::uint8_t> blob);

// The 16 bytes before a blob in a CSI block (CUIUncompressDeepmap2ImageData): version, format word, compressed bytes.
struct BlockHeader {
    std::uint32_t version = 0;
    std::uint32_t formatWord = 0;
    std::uint64_t compressedBytes = 0;
};
std::expected<BlockHeader, std::string> ReadBlockHeader(std::span<const std::uint8_t> block);

} // namespace Glassier::Asset::Deepmap2
