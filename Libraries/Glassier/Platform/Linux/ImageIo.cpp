#include <Glassier/Platform/ImageIo.h>

#include "Asset/Heif.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <csetjmp>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <vector>

#include <jpeglib.h>
#include <libheif/heif.h>
#include <png.h>

namespace Glassier {

namespace {

// A decoded picture: straight RGBA bytes, and the EXIF orientation still to turn it by.
struct Decoded {
    int width = 0, height = 0, orientation = 1;
    std::vector<std::uint8_t> rgba;
};

//@own: the place of a row of `width` elements of `size` bytes
std::size_t RowAt(int y, int width, std::size_t size) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * size; }

//@own: a file whole
std::vector<std::uint8_t> ReadAll(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

//@own: whether the bytes begin as a PNG does
bool IsPng(const std::vector<std::uint8_t>& bytes) { return bytes.size() > 8 && png_sig_cmp(bytes.data(), 0, 8) == 0; }

//@own: libpng's simplified reader in `format`, `channels` bytes a pixel
bool ReadPng(const std::vector<std::uint8_t>& bytes, png_uint_32 format, std::size_t channels, int* width, int* height, std::vector<std::uint8_t>* out, std::string* error) {
    png_image image{};
    image.version = PNG_IMAGE_VERSION;
    bool done = png_image_begin_read_from_memory(&image, bytes.data(), bytes.size()) != 0;
    if (done) {
        image.format = format;
        *width = static_cast<int>(image.width), *height = static_cast<int>(image.height);
        out->resize(std::size_t{image.width} * image.height * channels);
        done = png_image_finish_read(&image, nullptr, out->data(), 0, nullptr) != 0;
    }
    if (!done && error != nullptr) *error = std::string("libpng: ") + image.message;
    png_image_free(&image);
    return done;
}

//@own: the orientation tag (274) of an EXIF block, 1 when it has none
int ExifOrientation(const std::uint8_t* data, std::size_t size) {
    if (size < 14 || std::memcmp(data, "Exif\0\0", 6) != 0) return 1;
    data += 6, size -= 6;
    const bool little = data[0] == 'I';
    const auto read = [&](std::size_t at, int count) -> std::uint32_t {
        if (at + static_cast<std::size_t>(count) > size) return 0;
        std::uint32_t value = 0;
        for (int i = 0; i < count; ++i) value |= static_cast<std::uint32_t>(data[at + static_cast<std::size_t>(i)]) << (8 * (little ? i : count - 1 - i));
        return value;
    };
    const std::size_t directory = read(4, 4);
    const std::uint32_t entries = read(directory, 2);
    for (std::uint32_t i = 0; i < entries; ++i) {
        const std::size_t entry = directory + 2 + std::size_t{12} * i;
        if (read(entry, 2) != 274) continue;
        const std::uint32_t value = read(entry + 8, 2);
        return value >= 1 && value <= 8 ? static_cast<int>(value) : 1;
    }
    return 1;
}

struct JpegFailure {
    jpeg_error_mgr base;
    std::jmp_buf back;
    char text[JMSG_LENGTH_MAX];
};

//@own: libjpeg; its errors come back by longjmp, over nothing that has a destructor
bool ReadJpeg(const std::vector<std::uint8_t>& bytes, Decoded* out, std::string* error) {
    JpegFailure failure{};
    jpeg_decompress_struct jpeg{};
    jpeg.err = jpeg_std_error(&failure.base);
    failure.base.error_exit = [](j_common_ptr common) {
        auto* back = reinterpret_cast<JpegFailure*>(common->err);
        common->err->format_message(common, back->text);
        std::longjmp(back->back, 1);
    };
    failure.base.output_message = [](j_common_ptr) {};
    if (setjmp(failure.back) != 0) {
        if (error != nullptr) *error = std::string("libjpeg: ") + failure.text;
        jpeg_destroy_decompress(&jpeg);
        return false;
    }
    jpeg_create_decompress(&jpeg);
    jpeg_mem_src(&jpeg, bytes.data(), static_cast<unsigned long>(bytes.size()));
    jpeg_save_markers(&jpeg, JPEG_APP0 + 1, 0xFFFF);
    jpeg_read_header(&jpeg, TRUE);
    for (const jpeg_marker_struct* marker = jpeg.marker_list; marker != nullptr; marker = marker->next)
        if (marker->marker == JPEG_APP0 + 1 && out->orientation == 1) out->orientation = ExifOrientation(marker->data, marker->data_length);
    jpeg.out_color_space = JCS_RGB;
    jpeg_start_decompress(&jpeg);
    out->width = static_cast<int>(jpeg.output_width), out->height = static_cast<int>(jpeg.output_height);
    out->rgba.resize(RowAt(out->height, out->width, 4));
    while (jpeg.output_scanline < jpeg.output_height) {
        // The row's three bytes a pixel at the end of its four, spread from the start: a pixel's place is never past its source.
        std::uint8_t* const row = out->rgba.data() + RowAt(static_cast<int>(jpeg.output_scanline), out->width, 4);
        JSAMPROW packed = row + out->width;
        jpeg_read_scanlines(&jpeg, &packed, 1);
        for (int x = 0; x < out->width; ++x) {
            const std::uint8_t r = packed[3 * x], g = packed[3 * x + 1], b = packed[3 * x + 2];
            row[4 * x] = r, row[4 * x + 1] = g, row[4 * x + 2] = b, row[4 * x + 3] = 255;
        }
    }
    jpeg_finish_decompress(&jpeg);
    jpeg_destroy_decompress(&jpeg);
    return true;
}

struct HeifFree {
    void operator()(heif_context* context) const { heif_context_free(context); }
    void operator()(heif_image_handle* handle) const { heif_image_handle_release(handle); }
    void operator()(heif_image* image) const { heif_image_release(image); }
    void operator()(heif_decoding_options* options) const { heif_decoding_options_free(options); }
};

//@own: a HEIF file's primary picture through libheif in a colour space and chroma; empty and *error on failure
std::unique_ptr<heif_image, HeifFree> ReadHeif(const std::vector<std::uint8_t>& bytes, heif_colorspace space, heif_chroma chroma, bool turned, std::string* error) {
    const auto fail = [&](const heif_error& why) {
        if (error != nullptr) *error = std::string("libheif: ") + why.message;
        return nullptr;
    };
    const std::unique_ptr<heif_context, HeifFree> context(heif_context_alloc());
    if (const heif_error why = heif_context_read_from_memory_without_copy(context.get(), bytes.data(), bytes.size(), nullptr); why.code != heif_error_Ok) return fail(why);
    heif_image_handle* primary = nullptr;
    if (const heif_error why = heif_context_get_primary_image_handle(context.get(), &primary); why.code != heif_error_Ok) return fail(why);
    const std::unique_ptr<heif_image_handle, HeifFree> handle(primary);
    const std::unique_ptr<heif_decoding_options, HeifFree> options(heif_decoding_options_alloc());
    options->ignore_transformations = turned ? 0 : 1;
    options->convert_hdr_to_8bit = 1;
    heif_image* image = nullptr;
    if (const heif_error why = heif_decode_image(handle.get(), &image, space, chroma, options.get()); why.code != heif_error_Ok) return fail(why);
    return std::unique_ptr<heif_image, HeifFree>(image);
}

//@own: a plane's rows without their padding
std::vector<std::uint8_t> Packed(const heif_image* image, heif_channel channel, int width, int height, std::size_t size) {
    std::size_t stride = 0;
    const std::uint8_t* const from = heif_image_get_plane_readonly2(image, channel, &stride);
    std::vector<std::uint8_t> out(from == nullptr ? 0 : RowAt(height, width, size));
    for (int y = 0; from != nullptr && y < height; ++y)
        std::memcpy(out.data() + RowAt(y, width, size), from + static_cast<std::size_t>(y) * stride, static_cast<std::size_t>(width) * size);
    return out;
}

//@own: an image brought down to a smaller size, each pixel the mean of what it covers, rows then columns
Image Smaller(const Image& from, int width, int height) {
    const auto pass = [](const Image& source, int length, bool across) {
        const int before = across ? source.width : source.height, lines = across ? source.height : source.width;
        Image out = across ? Image::Make(length, lines) : Image::Make(lines, length);
        const double step = static_cast<double>(before) / length;
        for (int i = 0; i < length; ++i) {
            const double low = i * step, high = std::min((i + 1) * step, static_cast<double>(before));
            for (int j = static_cast<int>(low); j < before && j < high; ++j) {
                const auto weight = static_cast<float>((std::min(high, j + 1.0) - std::max(low, static_cast<double>(j))) / (high - low));
                for (int line = 0; line < lines; ++line) {
                    const float* s = across ? source.rgba.data() + 4 * (RowAt(line, source.width, 1) + static_cast<std::size_t>(j)) : source.rgba.data() + 4 * (RowAt(j, source.width, 1) + static_cast<std::size_t>(line));
                    float* d = across ? out.Pixel(i, line) : out.Pixel(line, i);
                    for (int c = 0; c < 4; ++c) d[c] += weight * s[c];
                }
            }
        }
        return out;
    };
    return pass(pass(from, width, true), height, false);
}

//@own: a picture turned as its EXIF orientation says
Image Turned(Image from, int orientation) {
    if (orientation == 1) return from;
    const bool swaps = orientation >= 5;
    const int w = from.width, h = from.height;
    Image out = Image::Make(swaps ? h : w, swaps ? w : h);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            int i = swaps ? y : x, j = swaps ? x : y;
            if (orientation == 2 || orientation == 3 || orientation == 7 || orientation == 8) i = w - 1 - i;
            if (orientation == 3 || orientation == 4 || orientation == 6 || orientation == 7) j = h - 1 - j;
            std::copy_n(from.Pixel(i, j), 4, out.Pixel(x, y));
        }
    return out;
}

} // namespace

//@own: an image file decoded by libpng, libjpeg or libheif by what it begins with, turned by its orientation and its longest side brought down to maxPixelSize
Image LoadImageBytes(std::span<const std::uint8_t> file, int maxPixelSize, std::string* error) {
    const std::vector<std::uint8_t> bytes(file.begin(), file.end());
    Decoded picture;
    if (bytes.empty()) {
        if (error != nullptr) *error = "an image with no bytes";
        return {};
    }
    if (IsPng(bytes)) {
        if (!ReadPng(bytes, PNG_FORMAT_RGBA, 4, &picture.width, &picture.height, &picture.rgba, error)) return {};
    } else if (bytes[0] == 0xFF && bytes.size() > 2 && bytes[1] == 0xD8) {
        if (!ReadJpeg(bytes, &picture, error)) return {};
    } else {
        const auto image = ReadHeif(bytes, heif_colorspace_RGB, heif_chroma_interleaved_RGBA, true, error);
        if (!image) return {};
        picture.width = heif_image_get_primary_width(image.get()), picture.height = heif_image_get_primary_height(image.get());
        picture.rgba = Packed(image.get(), heif_channel_interleaved, picture.width, picture.height, 4);
    }
    Image image = Image::Make(picture.width, picture.height);
    for (std::size_t i = 0; i < picture.rgba.size(); i += 4) {
        const float alpha = static_cast<float>(picture.rgba[i + 3]) / 255.0f;
        for (std::size_t c = 0; c < 3; ++c) image.rgba[i + c] = static_cast<float>(picture.rgba[i + c]) / 255.0f * alpha;
        image.rgba[i + 3] = alpha;
    }
    if (const int longest = std::max(image.width, image.height); maxPixelSize > 0 && longest > maxPixelSize) {
        const double ratio = static_cast<double>(maxPixelSize) / longest;
        image = Smaller(image, std::max(1, static_cast<int>(std::lround(image.width * ratio))), std::max(1, static_cast<int>(std::lround(image.height * ratio))));
    }
    return Turned(std::move(image), picture.orientation);
}

//@own: a file read whole and decoded
Image LoadImageFile(const std::wstring& path, int maxPixelSize, std::string* error) {
    const std::vector<std::uint8_t> bytes = ReadAll(std::filesystem::path(path));
    if (bytes.empty() && error != nullptr) *error = "cannot read " + std::filesystem::path(path).string();
    return bytes.empty() ? Image{} : LoadImageBytes(bytes, maxPixelSize, error);
}

//@own: the picture's floats rounded to bytes
ByteImage LoadImageTexels(std::span<const std::uint8_t> file, std::string* error) {
    const Image read = LoadImageBytes(file, 0, error);
    ByteImage image{read.width, read.height, std::vector<std::uint8_t>(read.rgba.size())};
    constexpr std::size_t kOrder[4]{2, 1, 0, 3};
    for (std::size_t i = 0; i < read.rgba.size(); ++i) image.bgra[i] = static_cast<std::uint8_t>(std::lround(std::clamp(read.rgba[i - i % 4 + kOrder[i % 4]], 0.0f, 1.0f) * 255.0f));
    return image;
}

//@own: a grey PNG as it is, and a HEIF picture's planes before any conversion, by libheif
PlanarImage LoadPlanarImage(const std::wstring& path, std::string* error) {
    const std::vector<std::uint8_t> bytes = ReadAll(std::filesystem::path(path));
    PlanarImage image;
    if (IsPng(bytes)) {
        if (!ReadPng(bytes, PNG_FORMAT_GRAY, 1, &image.width, &image.height, &image.luma, error)) return {};
        return image;
    }
    Asset::HeifPicture about;
    if (!Asset::ReadHeif(bytes, &about, error)) return {};
    const auto planes = ReadHeif(bytes, heif_colorspace_undefined, heif_chroma_undefined, false, error);   // as they are in the file
    if (!planes) return {};
    image.width = heif_image_get_width(planes.get(), heif_channel_Y), image.height = heif_image_get_height(planes.get(), heif_channel_Y);
    if (heif_image_get_colorspace(planes.get()) == heif_colorspace_monochrome) {
        image.luma = Packed(planes.get(), heif_channel_Y, image.width, image.height, 1);
        return image;
    }
    if (heif_image_get_chroma_format(planes.get()) != heif_chroma_420) {
        if (error != nullptr) *error = "libheif: a picture whose planes are not 4:2:0";
        return {};
    }
    image.chromaWidth = heif_image_get_width(planes.get(), heif_channel_Cb), image.chromaHeight = heif_image_get_height(planes.get(), heif_channel_Cb);
    image.matrix = about.matrix, image.fullRange = about.fullRange;
    image.luma = Packed(planes.get(), heif_channel_Y, image.width, image.height, 1);
    const std::vector<std::uint8_t> blue = Packed(planes.get(), heif_channel_Cb, image.chromaWidth, image.chromaHeight, 1),
                                    red = Packed(planes.get(), heif_channel_Cr, image.chromaWidth, image.chromaHeight, 1);
    if (image.luma.empty() || blue.empty() || blue.size() != red.size()) {
        if (error != nullptr) *error = "libheif: the picture has no planes of its own";
        return {};
    }
    image.chroma.resize(2 * blue.size());
    for (std::size_t i = 0; i < blue.size(); ++i) image.chroma[2 * i] = blue[i], image.chroma[2 * i + 1] = red[i];
    return image;
}

//@own: PNG decode, no Apple counterpart
Image LoadPng(const std::wstring& path, std::string* error) { return LoadImageFile(path, 0, error); }

//@own: the samples of a 16-bit PNG through libpng's rows, no gamma asked
WordImage LoadPngWords(const std::wstring& path, std::string* error) {
    const auto fail = [&](const char* why) {
        if (error != nullptr) *error = std::string("LoadPngWords: ") + why;
        return WordImage{};
    };
    std::FILE* const file = std::fopen(std::filesystem::path(path).c_str(), "rb");
    if (file == nullptr) return fail("the file cannot be read");
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, nullptr, nullptr, nullptr);
    png_infop info = png != nullptr ? png_create_info_struct(png) : nullptr;
    WordImage out;
    std::vector<png_bytep> rows;
    if (info == nullptr || setjmp(png_jmpbuf(png)) != 0) {
        png_destroy_read_struct(&png, &info, nullptr), std::fclose(file);
        return fail("the picture cannot be read");
    }
    png_init_io(png, file);
    png_read_info(png, info);
    const bool words = png_get_bit_depth(png, info) == 16 && png_get_color_type(png, info) == PNG_COLOR_TYPE_RGBA;
    if (words) {
        png_set_swap(png);
        png_read_update_info(png, info);
        out.width = static_cast<int>(png_get_image_width(png, info)), out.height = static_cast<int>(png_get_image_height(png, info));
        const std::size_t row = std::size_t{4} * static_cast<std::size_t>(out.width);
        out.rgba.resize(row * static_cast<std::size_t>(out.height));
        for (std::size_t y = 0; y < static_cast<std::size_t>(out.height); ++y) rows.push_back(reinterpret_cast<png_bytep>(out.rgba.data() + y * row));
        png_read_image(png, rows.data());
    }
    png_destroy_read_struct(&png, &info, nullptr), std::fclose(file);
    return words ? out : fail("not a 16-bit RGBA picture");
}

//@own: PNG encode through libpng, no Apple counterpart
static std::vector<std::uint8_t> StraightBytes(const Image& image) {
    std::vector<std::uint8_t> bytes(RowAt(image.height, image.width, 4));
    const auto quantize = [](float value) { return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f)); };
    for (std::size_t i = 0; i < bytes.size(); i += 4) {
        const float alpha = image.rgba[i + 3], scale = alpha > 0.0f ? 1.0f / alpha : 0.0f;
        for (std::size_t c = 0; c < 3; ++c) bytes[i + c] = quantize(image.rgba[i + c] * scale);
        bytes[i + 3] = quantize(alpha);
    }
    return bytes;
}

//@own: how libpng is told of a picture of that size
static png_image PngOf(const Image& image) {
    png_image out{};
    out.version = PNG_IMAGE_VERSION;
    out.width = static_cast<png_uint_32>(image.width), out.height = static_cast<png_uint_32>(image.height);
    out.format = PNG_FORMAT_RGBA;
    return out;
}

//@own: PNG encode through libpng
bool SavePng(const Image& image, const std::wstring& path) {
    if (image.width <= 0 || image.height <= 0) return false;
    const std::vector<std::uint8_t> bytes = StraightBytes(image);
    png_image out = PngOf(image);
    return png_image_write_to_file(&out, std::filesystem::path(path).c_str(), 0, bytes.data(), 0, nullptr) != 0;
}

//@own: the same into memory, whose size libpng tells first
std::vector<std::uint8_t> PngBytes(const Image& image) {
    if (image.width <= 0 || image.height <= 0) return {};
    const std::vector<std::uint8_t> bytes = StraightBytes(image);
    png_image out = PngOf(image);
    png_alloc_size_t size = 0;
    if (png_image_write_to_memory(&out, nullptr, &size, 0, bytes.data(), 0, nullptr) == 0) return {};
    std::vector<std::uint8_t> file(size);
    if (png_image_write_to_memory(&out, file.data(), &size, 0, bytes.data(), 0, nullptr) == 0) return {};
    file.resize(size);
    return file;
}

} // namespace Glassier
