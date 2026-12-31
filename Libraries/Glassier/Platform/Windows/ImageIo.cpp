#include "../HevcStill.h"
#include <Glassier/Platform/ImageIo.h>

#include "Asset/Heif.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <vector>

#include <wincodec.h>
#include <windows.h>
#include <wrl/client.h>

namespace Glassier {

namespace {

using Microsoft::WRL::ComPtr;

// Initializes COM for the calling thread when it is not yet; undoes only what it did.
struct ComScope {
    //@own: COM lifetime for WIC
    ComScope() : result(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    //@own: COM lifetime for WIC
    ~ComScope() {
        if (SUCCEEDED(result)) {
            CoUninitialize();
        }
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
    HRESULT result;
};

//@own: error text naming the failing call and its HRESULT
std::string Failure(const char* call, HRESULT hr) {
    char text[96];
    std::snprintf(text, sizeof(text), "%s failed: 0x%08lX", call, static_cast<unsigned long>(hr));
    return text;
}

// The EXIF orientation (1 to 8) of a frame that has one, as the transform WIC turns it by; none for 1 or no tag.
//@own: the frame's orientation tag read through WIC's metadata query
std::optional<WICBitmapTransformOptions> OrientationOf(IWICBitmapFrameDecode* frame) {
    ComPtr<IWICMetadataQueryReader> reader;
    if (FAILED(frame->GetMetadataQueryReader(&reader))) return std::nullopt;
    PROPVARIANT value;
    PropVariantInit(&value);
    USHORT orientation = 1;
    for (const wchar_t* query : {L"/app1/ifd/{ushort=274}", L"/ifd/{ushort=274}", L"System.Photo.Orientation"})
        if (SUCCEEDED(reader->GetMetadataByName(query, &value))) {
            if (value.vt == VT_UI2) orientation = value.uiVal;
            PropVariantClear(&value);
            break;
        }
    switch (orientation) {
    case 2: return WICBitmapTransformFlipHorizontal;
    case 3: return WICBitmapTransformRotate180;
    case 4: return WICBitmapTransformFlipVertical;
    case 5: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate90 | WICBitmapTransformFlipHorizontal);
    case 6: return WICBitmapTransformRotate90;
    case 7: return static_cast<WICBitmapTransformOptions>(WICBitmapTransformRotate270 | WICBitmapTransformFlipHorizontal);
    case 8: return WICBitmapTransformRotate270;
    default: return std::nullopt;
    }
}

//@own: an image, a file or its bytes when there is no path, as straight B, G, R and A, decoded through WIC (its codecs: PNG, JPEG, HEIF when installed), turned by its orientation and its longest side brought down to maxPixelSize, as ImageIO's thumbnail options WithTransform and MaxPixelSize ask
ByteImage DecodeBytes(const wchar_t* path, std::span<const std::uint8_t> file, int maxPixelSize, std::string* error) {
    const auto fail = [&](const char* call, HRESULT hr) {
        if (error != nullptr) {
            *error = Failure(call, hr);
        }
        return ByteImage{};
    };
    ComScope com;
    if (FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) {
        return fail("CoInitializeEx", com.result);
    }
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(factory.GetAddressOf()));
    if (FAILED(hr)) {
        return fail("CoCreateInstance(WICImagingFactory)", hr);
    }
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICStream> stream;
    if (path != nullptr) {
        hr = factory->CreateDecoderFromFilename(path, nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder);
    } else if (SUCCEEDED(hr = factory->CreateStream(&stream)) && SUCCEEDED(hr = stream->InitializeFromMemory(const_cast<BYTE*>(file.data()), static_cast<DWORD>(file.size())))) {
        hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    }
    if (FAILED(hr)) {
        return fail("CreateDecoder", hr);
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) {
        return fail("GetFrame", hr);
    }
    ComPtr<IWICBitmapSource> source = frame;
    UINT width = 0;
    UINT height = 0;
    if (FAILED(hr = source->GetSize(&width, &height))) {
        return fail("GetSize", hr);
    }
    if (maxPixelSize > 0 && std::max(width, height) > static_cast<UINT>(maxPixelSize)) {
        const double ratio = static_cast<double>(maxPixelSize) / std::max(width, height);
        const UINT w = std::max(1u, static_cast<UINT>(std::lround(width * ratio))), h = std::max(1u, static_cast<UINT>(std::lround(height * ratio)));
        ComPtr<IWICBitmapScaler> scaler;
        if (FAILED(hr = factory->CreateBitmapScaler(&scaler)) || FAILED(hr = scaler->Initialize(source.Get(), w, h, WICBitmapInterpolationModeHighQualityCubic))) {
            return fail("IWICBitmapScaler", hr);
        }
        source = scaler;
    }
    if (const std::optional<WICBitmapTransformOptions> turn = OrientationOf(frame.Get())) {
        ComPtr<IWICBitmapFlipRotator> rotator;
        if (FAILED(hr = factory->CreateBitmapFlipRotator(&rotator)) || FAILED(hr = rotator->Initialize(source.Get(), *turn))) {
            return fail("IWICBitmapFlipRotator", hr);
        }
        source = rotator;
    }
    ComPtr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(&converter);
    if (FAILED(hr)) {
        return fail("CreateFormatConverter", hr);
    }
    hr = converter->Initialize(source.Get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                               WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) {
        return fail("IWICFormatConverter::Initialize", hr);
    }
    hr = converter->GetSize(&width, &height);
    if (FAILED(hr)) {
        return fail("GetSize", hr);
    }
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(width) * height * 4);
    hr = converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(bytes.size()), bytes.data());
    if (FAILED(hr)) {
        return fail("CopyPixels", hr);
    }
    return {static_cast<int>(width), static_cast<int>(height), std::move(bytes)};
}

//@own: the same, premultiplied as floats
Image Decode(const wchar_t* path, std::span<const std::uint8_t> file, int maxPixelSize, std::string* error) {
    const ByteImage read = DecodeBytes(path, file, maxPixelSize, error);
    const std::vector<std::uint8_t>& bytes = read.bgra;
    if (bytes.empty()) return {};
    Image image = Image::Make(read.width, read.height);
    for (std::size_t i = 0; i < bytes.size() / 4; ++i) {
        const float alpha = bytes[4 * i + 3] / 255.0f;
        float* d = image.rgba.data() + 4 * i;
        d[0] = bytes[4 * i + 2] / 255.0f * alpha;
        d[1] = bytes[4 * i + 1] / 255.0f * alpha;
        d[2] = bytes[4 * i + 0] / 255.0f * alpha;
        d[3] = alpha;
    }
    return image;
}

} // namespace

//@own: WIC's decoders over a file
Image LoadImageFile(const std::wstring& path, int maxPixelSize, std::string* error) { return Decode(path.c_str(), {}, maxPixelSize, error); }

//@own: WIC's decoders over bytes
Image LoadImageBytes(std::span<const std::uint8_t> file, int maxPixelSize, std::string* error) { return Decode(nullptr, file, maxPixelSize, error); }

//@own: WIC's decoders over bytes, premultiplied where the picture is not opaque
ByteImage LoadImageTexels(std::span<const std::uint8_t> file, std::string* error) {
    ByteImage image = DecodeBytes(nullptr, file, 0, error);
    for (std::size_t i = 0; i < image.bgra.size(); i += 4)
        if (const unsigned alpha = image.bgra[i + 3]; alpha != 255)
            for (std::size_t c = 0; c < 3; ++c) image.bgra[i + c] = static_cast<std::uint8_t>((image.bgra[i + c] * alpha + 127) / 255);
    return image;
}

//@own: an HEVC picture's tiles decoded one by one and set side by side; a grey one through WIC, which gives it as it is
PlanarImage LoadPlanarImage(const std::wstring& path, std::string* error) {
    const auto fail = [&](const char* call, HRESULT hr) {
        if (error != nullptr) *error = Failure(call, hr);
        return PlanarImage {};
    };
    PlanarImage image;
    {
        ComScope com;
        if (FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) return fail("CoInitializeEx", com.result);
        ComPtr<IWICImagingFactory> factory;
        HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(factory.GetAddressOf()));
        if (FAILED(hr)) return fail("CoCreateInstance(WICImagingFactory)", hr);
        ComPtr<IWICBitmapDecoder> decoder;
        if (FAILED(hr = factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))) return fail("CreateDecoderFromFilename", hr);
        ComPtr<IWICBitmapFrameDecode> frame;
        if (FAILED(hr = decoder->GetFrame(0, &frame))) return fail("GetFrame", hr);
        UINT width = 0, height = 0;
        WICPixelFormatGUID format {};
        if (FAILED(hr = frame->GetSize(&width, &height)) || FAILED(hr = frame->GetPixelFormat(&format))) return fail("GetSize", hr);
        if (format == GUID_WICPixelFormat8bppGray) {
            image.width = static_cast<int>(width), image.height = static_cast<int>(height);
            image.luma.resize(std::size_t {width} * height);
            if (FAILED(hr = frame->CopyPixels(nullptr, width, static_cast<UINT>(image.luma.size()), image.luma.data()))) return fail("CopyPixels", hr);
            return image;
        }
    }
    std::ifstream file(std::filesystem::path(path), std::ios::binary);
    const std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    Asset::HeifPicture picture;
    if (!Asset::ReadHeif(bytes, &picture, error)) return {};
    image.width = picture.width, image.height = picture.height;
    image.chromaWidth = (picture.width + 1) / 2, image.chromaHeight = (picture.height + 1) / 2;
    image.matrix = picture.matrix, image.fullRange = picture.fullRange;
    const auto at = [](int x, int y, int width) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x); };
    image.luma.resize(at(0, image.height, image.width)), image.chroma.resize(2 * at(0, image.chromaHeight, image.chromaWidth));
    for (int row = 0; row < picture.rows; ++row)
        for (int column = 0; column < picture.columns; ++column) {
            HevcPlanes tile;
            if (!DecodeHevcStill(picture.tiles[at(column, row, picture.columns)], picture.tileWidth, picture.tileHeight, &tile, error)) return {};
            // A plane's tile into the picture, less what lies past its edges.
            const auto place = [&](const std::vector<std::uint8_t>& from, std::vector<std::uint8_t>& into, int tileWidth, int tileHeight, int width, int height, std::size_t channels) {
                const int x = column * tileWidth, y = row * tileHeight, w = std::min(tileWidth, width - x), h = std::min(tileHeight, height - y);
                for (int j = 0; w > 0 && j < h; ++j) std::memcpy(into.data() + channels * at(x, y + j, width), from.data() + channels * at(0, j, tileWidth), channels * static_cast<std::size_t>(w));
            };
            place(tile.luma, image.luma, picture.tileWidth, picture.tileHeight, image.width, image.height, 1);
            place(tile.chroma, image.chroma, picture.tileWidth / 2, picture.tileHeight / 2, image.chromaWidth, image.chromaHeight, 2);
        }
    return image;
}

//@own: PNG decode through WIC, no Apple counterpart
Image LoadPng(const std::wstring& path, std::string* error) { return LoadImageFile(path, 0, error); }

//@own: the samples of a 16-bit PNG through WIC, copied in the format its decoder names, no conversion asked
WordImage LoadPngWords(const std::wstring& path, std::string* error) {
    const auto fail = [&](const char* why) {
        if (error != nullptr) *error = std::string("LoadPngWords: ") + why;
        return WordImage{};
    };
    ComScope com;
    if (FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) return fail("COM is not available");
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(factory.GetAddressOf()))))
        return fail("no imaging factory");
    ComPtr<IWICBitmapDecoder> decoder;
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder)) || FAILED(decoder->GetFrame(0, &frame)))
        return fail("the file cannot be read");
    WICPixelFormatGUID format{};
    UINT width = 0, height = 0;
    if (FAILED(frame->GetPixelFormat(&format)) || format != GUID_WICPixelFormat64bppRGBA || FAILED(frame->GetSize(&width, &height))) return fail("not a 16-bit RGBA picture");
    WordImage out{static_cast<int>(width), static_cast<int>(height), std::vector<std::uint16_t>(std::size_t{4} * width * height)};
    if (FAILED(frame->CopyPixels(nullptr, width * 8, static_cast<UINT>(out.rgba.size() * 2), reinterpret_cast<BYTE*>(out.rgba.data())))) return fail("the pixels cannot be read");
    return out;
}

//@own: WIC's factory; null without one
static ComPtr<IWICImagingFactory> ImagingFactory() {
    ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory, reinterpret_cast<void**>(factory.GetAddressOf())))) return nullptr;
    return factory;
}

//@own: PNG encode through WIC, no Apple counterpart
static bool EncodePng(IWICImagingFactory& factory, IStream* stream, const Image& image) {
    ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory.CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) ||
        FAILED(encoder->Initialize(stream, WICBitmapEncoderNoCache))) {
        return false;
    }
    ComPtr<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(&frame, nullptr)) || FAILED(frame->Initialize(nullptr)) ||
        FAILED(frame->SetSize(static_cast<UINT>(image.width), static_cast<UINT>(image.height)))) {
        return false;
    }
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    if (FAILED(frame->SetPixelFormat(&format)) || format != GUID_WICPixelFormat32bppBGRA) {
        return false;
    }
    const std::size_t count = static_cast<std::size_t>(image.width) * image.height;
    std::vector<std::uint8_t> bytes(count * 4);
    const auto quantize = [](float value) {
        return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
    };
    for (std::size_t i = 0; i < count; ++i) {
        const float* s = image.rgba.data() + 4 * i;
        const float alpha = s[3];
        const float scale = alpha > 0.0f ? 1.0f / alpha : 0.0f;
        bytes[4 * i + 0] = quantize(s[2] * scale);
        bytes[4 * i + 1] = quantize(s[1] * scale);
        bytes[4 * i + 2] = quantize(s[0] * scale);
        bytes[4 * i + 3] = quantize(alpha);
    }
    if (FAILED(frame->WritePixels(static_cast<UINT>(image.height), static_cast<UINT>(image.width) * 4,
                                  static_cast<UINT>(bytes.size()), bytes.data())) ||
        FAILED(frame->Commit()) || FAILED(encoder->Commit())) {
        return false;
    }
    return true;
}

//@own: the encoded picture in a file
bool SavePng(const Image& image, const std::wstring& path) {
    if (image.width <= 0 || image.height <= 0) return false;
    ComScope com;
    if (FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) return false;
    const ComPtr<IWICImagingFactory> factory = ImagingFactory();
    ComPtr<IWICStream> stream;
    if (!factory || FAILED(factory->CreateStream(&stream)) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE))) return false;
    return EncodePng(*factory.Get(), stream.Get(), image);
}

//@own: the encoded picture in memory
std::vector<std::uint8_t> PngBytes(const Image& image) {
    if (image.width <= 0 || image.height <= 0) return {};
    ComScope com;
    if (FAILED(com.result) && com.result != RPC_E_CHANGED_MODE) return {};
    const ComPtr<IWICImagingFactory> factory = ImagingFactory();
    ComPtr<IStream> stream;
    if (!factory || FAILED(CreateStreamOnHGlobal(nullptr, TRUE, &stream)) || !EncodePng(*factory.Get(), stream.Get(), image)) return {};
    STATSTG about{};
    if (FAILED(stream->Stat(&about, STATFLAG_NONAME)) || FAILED(stream->Seek({}, STREAM_SEEK_SET, nullptr))) return {};
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(about.cbSize.QuadPart));
    ULONG read = 0;
    if (FAILED(stream->Read(bytes.data(), static_cast<ULONG>(bytes.size()), &read)) || read != bytes.size()) return {};
    return bytes;
}

} // namespace Glassier
