#include "Asset/Deepmap2.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <vector>

extern "C" {
#include <lzfse.h>
#include <lzvn_decode_base.h>
}

// The codec of vImage's vImageDeepmap2Decode (the Accelerate framework's vImage, 26B131), stage by stage as
// Notes\CoreUI\ImageRenditions26B131.md section 4.2 and re's judged decoder read it: Apple's NEON and scalar loops
// do one thing, written here row by row.
namespace Glassier::Asset::Deepmap2 {

uint16_t FloatToHalf(float f);

namespace {

//@own: decimal text of a count for the messages
std::string Num(uint64_t v) { return std::to_string(v); }

//@own: a little-endian u32 of the blob
uint32_t Le32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }
//@own: a little-endian u16 of the blob
uint16_t Le16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }

using Fail = std::unexpected<std::string>;

// dword_193789D10 and qword_193789D60 (read with `re bytes vImage`): the bytes of one pixel of codes 1..4
// and 17..20, and 0 for the codes between. Both tables hold the same numbers.
constexpr uint32_t kPixelSize[20] = {1, 2, 3, 4, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 2, 4, 6, 8};

//@re D vImage vImageDeepmap2PixelSize
uint64_t PixelBytes(uint32_t format) { return format - 1 <= 0x13 ? kPixelSize[format - 1] : 0; }

// compression_decode_buffer(dst, want, src, srcSize, scratch, algorithm) == want, the one test Apple makes of
// it: COMPRESSION_LZFSE when the decoded size is 0x1000 or more, else COMPRESSION_LZVN (0x900), a bare LZVN
// stream. The reference decoders of the lzfse repository stand in for libcompression's; the judge compares
// them against it on the corpus's blocks.
//@re D vImage Deepmap2DecodeDefault
std::expected<std::vector<uint8_t>, std::string> DecodeLz(std::span<const uint8_t> src, size_t want, bool lzfse) {
    std::vector<uint8_t> out(want + 1);
    size_t n = 0;
    if (lzfse) {
        n = lzfse_decode_buffer(out.data(), want, src.data(), src.size(), nullptr);
    } else {
        lzvn_decoder_state st;
        std::memset(&st, 0, sizeof st);
        st.src = src.data();
        st.src_end = src.data() + src.size();
        st.dst = st.dst_begin = st.dst_current = out.data();
        st.dst_end = out.data() + want;
        lzvn_decode(&st);
        n = size_t(st.dst - out.data());
    }
    if (n != want)
        return Fail(std::string(lzfse ? "LZFSE" : "LZVN") + " decoded " + Num(n) + " bytes, " + Num(want) + " wanted");
    out.resize(want);
    return out;
}

// ---- the row stages ----------------------------------------------------------------------------

// RowDecodeYCC (and vDeepmapRowLoadYCC_vec, which does the same on the flat run of samples): the two byte
// planes of a row's 3 * width samples (`high` and `low`, one byte each) become signed 16-bit samples:
// x = low | high << 8, the sample is x >> 1 and bit 0 of `low` is its sign.
//@re D vImage RowDecodeYCC
int16_t SignMagnitude(uint8_t low, uint8_t high) {
    uint32_t x = uint32_t(low) | uint32_t(high) << 8;
    return int16_t((low & 1) ? -int32_t(x >> 1) : int32_t(x >> 1));
}

//@re D vImage RowDecodeYCC
void RowDecodeYCC(int16_t* out, size_t width, const uint8_t* low, const uint8_t* high) {
    for (size_t i = 0; i < 3 * width; ++i) out[i] = SignMagnitude(low[i], high[i]);
}

// RowDecodeY00: one plane per byte, the sample goes in the first of the pixel's three and the other two are 0.
//@re D vImage RowDecodeY00
void RowDecodeY00(int16_t* out, size_t width, const uint8_t* low, const uint8_t* high) {
    for (size_t i = 0; i < width; ++i) {
        out[3 * i] = SignMagnitude(low[i], high[i]);
        out[3 * i + 1] = 0;
        out[3 * i + 2] = 0;
    }
}

// DeepmapUnpredictLeft (and vDeepmapUnpredictLeft_vec): each sample adds the sample of the pixel to its left;
// the first pixel is as coded.
//@re D vImage DeepmapUnpredictLeft
void UnpredictLeft(const int16_t* res, size_t n, int16_t* out) {
    for (size_t i = 0; i < n && i < 3; ++i) out[i] = res[i];
    for (size_t i = 3; i < n; ++i) out[i] = int16_t(res[i] + out[i - 3]);
}

// DeepmapUnpredictUp (and its vector twin): each sample adds the sample above it.
//@re D vImage DeepmapUnpredictUp
void UnpredictUp(const int16_t* res, const int16_t* up, size_t n, int16_t* out) {
    for (size_t i = 0; i < n; ++i) out[i] = int16_t(res[i] + up[i]);
}

// DeepmapUnpredictMean: the first pixel adds the pixel above; every other sample adds the mean of the sample
// to its left (as reconstructed) and the sample above, (left + up + 1) / 2 truncated toward zero. For rows of
// more than 7 pixels Apple runs vDeepmapUnpredictMean_vec: its NEON loop forms left + up + 1 in 16 bits (MVN, SUB,
// USRA, SSRA on 8 lanes, three samples at a time, the lanes past the first three redone by the next step) and ends,
// from the first sample at or after 3 * width - 6, in a scalar loop that forms it in 32 bits. So in `vec` rows the
// sum wraps for every sample but those of the last two pixels.
//@re D vImage DeepmapUnpredictMean
void UnpredictMean(const int16_t* res, const int16_t* up, size_t n, int16_t* out, bool vec) {
    for (size_t i = 0; i < n && i < 3; ++i) out[i] = int16_t(res[i] + up[i]);
    for (size_t i = 3; i < n; ++i) {
        bool wraps = vec && i + 6 < n;
        int sum = wraps ? int(int16_t(out[i - 3] + up[i] + 1)) : int(out[i - 3]) + int(up[i]) + 1;
        out[i] = int16_t(res[i] + sum / 2);
    }
}

// DeepmapUnpredictPaeth: the first pixel adds the pixel above. For each other pixel the first sample picks the
// neighbour: the pixel to the left when |up - upLeft| <= |left - upLeft|, else the pixel above; all three
// samples add that neighbour's.
//@re D vImage DeepmapUnpredictPaeth
void UnpredictPaeth(const int16_t* res, const int16_t* up, size_t n, int16_t* out) {
    for (size_t i = 0; i < n && i < 3; ++i) out[i] = int16_t(res[i] + up[i]);
    for (size_t k = 3; k < n; k += 3) {
        int upLeft = up[k - 3];
        bool left = std::abs(int(up[k]) - upLeft) <= std::abs(int(out[k - 3]) - upLeft);
        for (size_t c = 0; c < 3; ++c) out[k + c] = int16_t(res[k + c] + (left ? out[k - 3 + c] : up[k + c]));
    }
}

// ---- the converters ----------------------------------------------------------------------------

// The shifted chroma's half, as every DeepmapConvertRow computes it: (v + (bit 15 of v)) as 16 bits, >> 1.
//@re D vImage DeepmapConvertRowA8_YCC16StoRGBA8888
int HalfOf(uint32_t v) { return int(int16_t(v + ((v & 0x8000) != 0))) >> 1; }

// DeepmapConvertRowY0016StoG8 / A8_Y0016StoGA88 / YCC16StoRGB888 / A8_YCC16StoRGBA8888 on one row of `w`
// pixels. `ycc` holds three int16 per pixel; `alpha` a byte per pixel (formats with alpha).
using Convert = void (*)(const uint8_t* alpha, const int16_t* ycc, uint8_t* dst, size_t w, uint32_t shift, uint32_t scale);

//@re D vImage DeepmapConvertRowY0016StoG8
void ConvertG8(const uint8_t*, const int16_t* ycc, uint8_t* dst, size_t w, uint32_t, uint32_t) {
    for (size_t i = 0; i < w; ++i) dst[i] = uint8_t(ycc[3 * i]);
}

//@re D vImage DeepmapConvertRowA8_Y0016StoGA88
void ConvertGA88(const uint8_t* alpha, const int16_t* ycc, uint8_t* dst, size_t w, uint32_t, uint32_t) {
    for (size_t i = 0; i < w; ++i) {
        dst[2 * i] = uint8_t(ycc[3 * i]);
        dst[2 * i + 1] = alpha[i];
    }
}

// The three colour samples of the 8-bit RGB formats: Apple reads them as unsigned 16-bit, shifts the second
// and third left by `shift`, and keeps the low byte of each result.
//@re D vImage DeepmapConvertRowYCC16StoRGB888
void YccToRgb8(const int16_t* p, uint32_t shift, uint8_t out[3]) {
    int y = uint16_t(p[0]);
    int c1 = int(uint32_t(uint16_t(p[1])) << shift), c2 = int(uint32_t(uint16_t(p[2])) << shift);
    int t = y - HalfOf(uint32_t(c2));
    int b = t - HalfOf(uint32_t(c1));
    out[0] = uint8_t(b + c1);
    out[1] = uint8_t(c2 + t);
    out[2] = uint8_t(b);
}

//@re D vImage DeepmapConvertRowYCC16StoRGB888
void ConvertRGB888(const uint8_t*, const int16_t* ycc, uint8_t* dst, size_t w, uint32_t shift, uint32_t) {
    for (size_t i = 0; i < w; ++i) YccToRgb8(ycc + 3 * i, shift, dst + 3 * i);
}

//@re D vImage DeepmapConvertRowA8_YCC16StoRGBA8888
void ConvertRGBA8888(const uint8_t* alpha, const int16_t* ycc, uint8_t* dst, size_t w, uint32_t shift, uint32_t) {
    for (size_t i = 0; i < w; ++i) {
        YccToRgb8(ycc + 3 * i, shift, dst + 4 * i);
        dst[4 * i + 3] = alpha[i];
    }
}

// DeepmapConvertRowA8_YCC16StoRGBA16F: the same lifting on 16-bit integers, each result a float scaled by
// 2^(1 - scale) and rounded to a half; alpha is byte / 255 as a float (0x3B808081 = 1/255 rounded), at most 1.
//@re D vImage DeepmapConvertRowA8_YCC16StoRGBA16F
void ConvertRGBA16F(const uint8_t* alpha, const int16_t* ycc, uint8_t* dst, size_t w, uint32_t shift, uint32_t scale) {
    float k = std::scalbn(1.0f, 1 - int(scale));
    const float inv255 = std::bit_cast<float>(uint32_t(0x3B808081));
    for (size_t i = 0; i < w; ++i) {
        const int16_t* p = ycc + 3 * i;
        int c1 = int(uint32_t(uint16_t(p[1])) << shift), c2 = int(uint32_t(uint16_t(p[2])) << shift);
        int16_t t = int16_t(p[0] - HalfOf(uint32_t(c2)));
        int16_t g = int16_t(t + c2);
        int16_t b = int16_t(t - HalfOf(uint32_t(c1)));
        int16_t r = int16_t(b + c1);
        float a = float(alpha[i]) * inv255;
        if (a >= 1.0f) a = 1.0f;
        uint16_t h[4] = {FloatToHalf(k * float(r)), FloatToHalf(k * float(g)), FloatToHalf(k * float(b)), FloatToHalf(a)};
        std::memcpy(dst + 8 * i, h, 8);
    }
}

// off_1E3461DB8: the converter of each format code that Deepmap2DecodeDefault takes, or null.
//@re D vImage Deepmap2DecodeDefault
Convert ConverterOf(uint32_t format) {
    switch (format) {
        case 1: return ConvertG8;
        case 2: return ConvertGA88;
        case 3: return ConvertRGB888;
        case 4: return ConvertRGBA8888;
        case 20: return ConvertRGBA16F;
        default: return nullptr;  // 17, 18 and 19 are in vImage's table; no catalog of the corpus holds them
    }
}

// ---- the tile decoders ----------------------------------------------------------------------------

// The part of the destination one tile covers.
struct Tile {
    uint8_t* data;
    size_t rows, cols, rowBytes;
};

using Result = std::expected<size_t, std::string>;

// Deepmap2DecodeNone: the pixels as they are, `rows * cols * pixelSize` bytes.
//@re D vImage Deepmap2DecodeNone
Result DecodeNone(const Tile& t, uint32_t format, std::span<const uint8_t> src) {
    uint64_t bpp = PixelBytes(format), rowLen = bpp * t.cols;
    if (src.size() != uint64_t(t.rows) * rowLen) return Fail("none: " + Num(src.size()) + " bytes for " + Num(t.rows) + " rows of " + Num(rowLen));
    for (size_t r = 0; r < t.rows; ++r) std::memcpy(t.data + r * t.rowBytes, src.data() + r * rowLen, rowLen);
    return src.size();
}

// Deepmap2DecodeLossless: the whole pixel array in one LZ stream.
//@re D vImage Deepmap2DecodeLossless
Result DecodeLossless(const Tile& t, uint32_t format, std::span<const uint8_t> src) {
    uint64_t bpp = PixelBytes(format), rowLen = bpp * t.cols, total = t.rows * rowLen;
    auto raw = DecodeLz(src, total, total >= 0x1000);
    if (!raw) return Fail("lossless: " + raw.error());
    for (size_t r = 0; r < t.rows; ++r) std::memcpy(t.data + r * t.rowBytes, raw->data() + r * rowLen, rowLen);
    return size_t(total);
}

// Deepmap2DecodePalette: indices into the header's palette. Depth 3 keeps an alpha plane before the index
// plane and takes the colour's low 24 bits; depth 4 takes the colour whole, its index a byte, or two bytes when
// the palette is longer than 256.
//@re D vImage Deepmap2DecodePalette
Result DecodePalette(const Tile& t, const Header& h, std::span<const uint8_t> src) {
    uint64_t pixels = uint64_t(t.rows) * t.cols;
    size_t count = h.paletteCount;
    auto put = [&](size_t r, size_t c, uint32_t v) { std::memcpy(t.data + r * t.rowBytes + 4 * c, &v, 4); };
    if (h.paletteDepth == 3) {
        auto raw = DecodeLz(src, 2 * pixels, 2 * pixels >= 0x1000);
        if (!raw) return Fail("palette: " + raw.error());
        const uint8_t* alpha = raw->data();
        const uint8_t* index = raw->data() + pixels;
        for (size_t r = 0; r < t.rows; ++r)
            for (size_t c = 0; c < t.cols; ++c, ++alpha, ++index) {
                if (count <= *index) return Fail("palette: index " + Num(*index) + " is outside the " + Num(count) + " entries");
                put(r, c, (h.palette[*index] & 0xFFFFFF) | uint32_t(*alpha) << 24);
            }
        return size_t(pixels * PixelBytes(h.format));
    }
    if (h.paletteDepth != 4) return Fail("palette: depth " + Num(h.paletteDepth));
    if (count > 0x100) {
        auto raw = DecodeLz(src, 2 * pixels, 2 * pixels >= 0x1000);
        if (!raw) return Fail("palette: " + raw.error());
        const uint8_t* p = raw->data();
        for (size_t r = 0; r < t.rows; ++r)
            for (size_t c = 0; c < t.cols; ++c, p += 2) {
                uint32_t i = Le16(p);
                if (count <= i) return Fail("palette: index " + Num(i) + " is outside the " + Num(count) + " entries");
                put(r, c, h.palette[i]);
            }
        return size_t(pixels * PixelBytes(h.format));
    }
    auto raw = DecodeLz(src, pixels, pixels >= 0x1000);
    if (!raw) return Fail("palette: " + raw.error());
    const uint8_t* p = raw->data();
    for (size_t r = 0; r < t.rows; ++r)
        for (size_t c = 0; c < t.cols; ++c, ++p) {
            if (count <= *p) return Fail("palette: index " + Num(*p) + " is outside the " + Num(count) + " entries");
            put(r, c, h.palette[*p]);
        }
    return size_t(pixels * PixelBytes(h.format));
}

// Deepmap2DecodeDefault: an LZ stream of [alpha plane][one filter byte per row][high bytes][low bytes] padded
// to 16 bytes; each row's samples are decoded from the two byte planes, un-filtered against the row before
// (None, Paeth, Left, Up, Mean), and converted to the pixel format.
//@re D vImage Deepmap2DecodeDefault
Result DecodeDefault(const Tile& t, const Header& h, std::span<const uint8_t> src) {
    uint32_t format = h.format;
    if (format - 1 > 0x13 || ((0xF000Fu >> (format - 1)) & 1) == 0) return Fail("default: format code " + Num(format) + " is not one this decoder takes");
    bool alpha = format == 2 || format == 4 || format == 18 || format == 20;
    bool gray = format == 1 || format == 2 || format == 17 || format == 18;
    size_t channels = gray ? 1 : 3;
    size_t w = t.cols, rows = t.rows;
    Convert convert = ConverterOf(format);
    if (!convert) return Fail("default: format code " + Num(format) + " is not decoded here (no catalog of the corpus holds it)");
    bool vec = w > 7;

    uint64_t pixels = uint64_t(w) * rows;
    uint64_t alphaBytes = alpha ? pixels : 0;
    uint64_t raw16 = rows + alphaBytes + pixels * (gray ? 2 : 6) + 15;
    uint64_t rawSize = raw16 & ~uint64_t(15);
    auto raw = DecodeLz(src, rawSize, raw16 >= 0x1000);
    if (!raw) return Fail("default: " + raw.error());

    const uint8_t* alphaPlane = raw->data();
    const uint8_t* filter = alphaPlane + alphaBytes;
    const uint8_t* high = filter + rows;
    const uint8_t* low = high + channels * pixels;
    size_t n = 3 * w;
    std::vector<int16_t> prev(n + 8), cur(n + 8), res(n + 8);
    void (*rowDecode)(int16_t*, size_t, const uint8_t*, const uint8_t*) = gray ? RowDecodeY00 : RowDecodeYCC;

    for (size_t r = 0; r < rows; ++r) {
        rowDecode(res.data(), w, low + r * channels * w, high + r * channels * w);
        uint8_t f = filter[r];
        if (r == 0) {
            if (f == 0) cur = res;
            else if (f == 2) UnpredictLeft(res.data(), n, cur.data());
            else return Fail("default: the first row's filter is " + Num(f));
        } else {
            prev = cur;
            switch (f) {
                case 0: cur = res; break;
                case 1: UnpredictPaeth(res.data(), prev.data(), n, cur.data()); break;
                case 2: UnpredictLeft(res.data(), n, cur.data()); break;
                case 3: UnpredictUp(res.data(), prev.data(), n, cur.data()); break;
                case 4: UnpredictMean(res.data(), prev.data(), n, cur.data(), vec); break;
                default: return Fail("default: row " + Num(r) + "'s filter is " + Num(f));
            }
        }
        convert(alpha ? alphaPlane + r * w : nullptr, cur.data(), t.data + r * t.rowBytes, w, h.shift != 0 ? 1 : 0, h.scale);
    }
    return size_t(pixels * PixelBytes(format));
}

// DecodeTiledImage: the destination is cut in tiles of the header's size, left to right and top to bottom,
// each stored as a 32-bit length and its bytes; Apple hands the tile decoder everything that is left of the
// blob, not just the tile's own bytes, and the LZ streams end themselves.
//@re D vImage DecodeTiledImage_0
Result DecodeTiled(const Target& dst, const Header& h, std::span<const uint8_t> src) {
    uint64_t bpp = PixelBytes(h.format);
    if (h.kind - 2 > 2) return Fail("kind " + Num(h.kind));
    auto decodeTile = [&](const Tile& t, std::span<const uint8_t> bytes) -> Result {
        switch (h.kind) {
            case 2: return DecodeDefault(t, h, bytes);
            case 3: return DecodeLossless(t, h.format, bytes);
            default: return DecodePalette(t, h, bytes);
        }
    };
    if (dst.width > h.tileWidth || dst.height > h.tileHeight) {
        if (dst.height == 0 || dst.width == 0) return Fail("tiled: an empty destination");
        size_t at = 0;
        uint64_t total = 0;
        for (uint64_t y = 0; y < dst.height; y += h.tileHeight) {
            uint64_t x = 0;
            for (;;) {
                if (src.size() - at < 4) return Fail("tiled: the blob ends before the tile at (" + Num(x) + ", " + Num(y) + ")");
                uint32_t len = Le32(src.data() + at);
                size_t after = src.size() - at - 4;
                if (after < len) return Fail("tiled: the tile at (" + Num(x) + ", " + Num(y) + ") has " + Num(len) + " bytes with " + Num(after) + " left");
                Tile t{dst.data + bpp * x + dst.rowBytes * y, size_t(std::min<uint64_t>(dst.height - y, h.tileHeight)),
                       size_t(std::min<uint64_t>(dst.width - x, h.tileWidth)), dst.rowBytes};
                auto r = decodeTile(t, src.subspan(at + 4, after));
                if (!r) return Fail("tile (" + Num(x) + ", " + Num(y) + "): " + r.error());
                if (*r != t.cols * bpp * t.rows) return Fail("tiled: the tile at (" + Num(x) + ", " + Num(y) + ") produced " + Num(*r) + " bytes");
                total += *r;
                at += 4 + len;
                x += h.tileWidth;
                if (x >= dst.width) break;
            }
        }
        return size_t(total);
    }
    if (src.size() < 4 || src.size() - 4 < Le32(src.data())) return Fail("tiled: the length " + Num(src.size() < 4 ? 0 : Le32(src.data())) + " runs past the blob");
    Tile t{dst.data, dst.height, dst.width, dst.rowBytes};
    auto r = decodeTile(t, src.subspan(4));
    if (!r) return Fail(r.error());
    if (*r != dst.height * dst.width * bpp) return Fail("tiled: the tile produced " + Num(*r) + " bytes");
    return *r;
}

}  // namespace

//@re D vImage DeepmapImageHeaderRead
size_t ReadHeader(std::span<const uint8_t> in, Header& h) {
    if (in.size() < 12 || Le32(in.data()) != 0x32706D64) return 0;  // "dmp2"
    h = Header{};
    h.kind = in[4];
    h.shift = in[5];
    h.scale = in[6];
    h.format = in[7];
    h.tileWidth = Le16(in.data() + 8);
    h.tileHeight = Le16(in.data() + 10);
    if (in.size() == 12 || in[4] != 4) return 12;
    if (in.size() - 12 < 4 || in[7] != 4) return 0;
    h.paletteCount = Le16(in.data() + 12);
    h.paletteDepth = Le16(in.data() + 14);
    if (h.paletteCount > 0x100 || h.paletteDepth - 3 > 1) return 0;
    size_t bytes = 4 * size_t(h.paletteCount);
    if (in.size() - 16 < bytes) return 0;
    std::memcpy(h.palette, in.data() + 16, bytes);
    return bytes + 16;
}

//@re D vImage vImageDeepmap2Decode
Result Decode(const Target& dst, uint32_t formatWord, std::span<const uint8_t> blob) {
    if (!dst.data) return Fail("the destination has no data");
    Header h;
    size_t used = ReadHeader(blob, h);
    if (used == 0) return Fail("the blob does not start with a dmp2 header");
    auto src = blob.subspan(used);
    if (formatWord != h.format || h.kind - 1 > 3 || ((formatWord - 1) & 0xFFFFFFECu) != 0)
        return Fail("the format word " + Num(formatWord) + " and the header's format code " + Num(h.format) + " kind " + Num(h.kind) + " do not form a decodable block");
    if (h.kind == 1) {
        Tile t{dst.data, dst.height, dst.width, dst.rowBytes};
        return DecodeNone(t, formatWord, src);
    }
    return DecodeTiled(dst, h, src);
}

//@re D CoreUI CUIUncompressDeepmap2ImageData
std::expected<BlockHeader, std::string> ReadBlockHeader(std::span<const uint8_t> block) {
    if (block.size() <= 0xF) return Fail("the deepmap2 block is " + Num(block.size()) + " bytes, smaller than its 16-byte header");
    BlockHeader b;
    b.version = Le32(block.data());
    b.formatWord = Le32(block.data() + 4);
    b.compressedBytes = uint64_t(Le32(block.data() + 8)) | uint64_t(Le32(block.data() + 12)) << 32;
    if (b.version >= 2) return Fail("the blob's version " + Num(b.version) + " is greater than the decoder's 1");
    if (b.compressedBytes > block.size() - 16) return Fail("compressedBytes " + Num(b.compressedBytes) + " exceeds the block's " + Num(block.size()) + " bytes");
    return b;
}

// IEEE binary16 of a binary32, round to nearest even (FCVT H, S with the default FPCR).
//@re D vImage DeepmapConvertRowA8_YCC16StoRGBA16F
uint16_t FloatToHalf(float f) {
    uint32_t x = std::bit_cast<uint32_t>(f);
    uint32_t sign = (x >> 16) & 0x8000, abs = x & 0x7FFFFFFF;
    if (abs >= 0x7F800000) return uint16_t(sign | (abs == 0x7F800000 ? 0x7C00 : 0x7E00));  // infinity; a NaN is quieted
    if (abs >= 0x47800000) return uint16_t(sign | 0x7C00);                                 // too large
    if (abs < 0x33000000) return uint16_t(sign);                                           // too small, even for the smallest subnormal
    int e = int(abs >> 23) - 127;
    uint32_t m = (abs & 0x7FFFFF) | 0x800000;
    int shift = e >= -14 ? 13 : 13 + (-14 - e);
    uint32_t q = m >> shift, rem = m & ((1u << shift) - 1), half = 1u << (shift - 1);
    if (rem > half || (rem == half && (q & 1))) ++q;
    uint32_t out = e >= -14 ? ((uint32_t(e + 15) << 10) + (q - 0x400)) : q;
    return uint16_t(sign | out);
}

}  // namespace Glassier::Asset::Deepmap2
