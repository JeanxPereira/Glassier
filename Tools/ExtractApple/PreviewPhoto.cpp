#include "PreviewPhoto.h"

#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Types.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string_view>

#ifdef _WIN32
#include <wincodec.h>
#include <windows.h>
#include <wrl/client.h>
#endif

namespace PreviewPhoto {

namespace {

//@own: the value of a base64 character, -1 outside the alphabet
int Base64Value(char c) {
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

} // namespace

//@own: the literal located in a cache file by the prefix and the length read in the framework
bool FindLiteral(const std::vector<std::uint8_t>& file, const std::string& prefix, std::size_t length, std::string* literal) {
    if (prefix.empty() || length < prefix.size() || file.size() < length) return false;
    const auto* begin = reinterpret_cast<const char*>(file.data());
    const std::string_view view(begin, file.size());
    std::size_t at = view.find(prefix);
    while (at != std::string_view::npos) {
        if (at + length <= view.size()) {
            const std::string_view run = view.substr(at, length);
            const bool whole = std::all_of(run.begin(), run.end(), [](char c) { return Base64Value(c) >= 0 || c == '='; });
            // The literal ends where base64 ends: the next byte is not a base64 character.
            const bool ends = at + length == view.size() || (Base64Value(view[at + length]) < 0 && view[at + length] != '=');
            if (whole && ends) {
                if (literal != nullptr) literal->assign(run);
                return true;
            }
        }
        at = view.find(prefix, at + 1);
    }
    return false;
}

//@re D AppearancePreferencesFramework sub_2612D24FC
bool DecodeLiteral(const std::string& literal, std::vector<std::uint8_t>* bytes, std::string* error) {
    std::vector<std::uint8_t> out;
    std::uint32_t buffer = 0;
    int bits = 0;
    for (char c : literal) {
        if (c == '=') break;
        const int value = Base64Value(c);
        if (value < 0) {
            if (error != nullptr) *error = std::string("not base64: the character '") + c + "'";
            return false;
        }
        buffer = (buffer << 6) | static_cast<std::uint32_t>(value);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            // sub_2612D24FC appends each byte of the Data less 16.
            out.push_back(static_cast<std::uint8_t>(((buffer >> bits) & 0xff) - 16));
        }
    }
    *bytes = std::move(out);
    return true;
}

//@own: the head of a HEIF file: a box of at least 8 bytes of type ftyp
bool LooksLikeHeif(const std::vector<std::uint8_t>& bytes) {
    return bytes.size() >= 12 && std::memcmp(bytes.data() + 4, "ftyp", 4) == 0;
}

#ifdef _WIN32

//@own: the photograph decoded by WIC (the HEIF extension) to a premultiplied float image and written as a PNG
bool WriteHeifAsPng(const std::vector<std::uint8_t>& heif, const std::string& path, std::string* error) {
    using Microsoft::WRL::ComPtr;
    const auto fail = [&](const char* call, HRESULT hr) {
        if (error != nullptr) {
            char text[96];
            std::snprintf(text, sizeof(text), "%s failed: 0x%08lX (is the HEIF image extension installed?)", call, static_cast<unsigned long>(hr));
            *error = text;
        }
        return false;
    };
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    const bool initialized = SUCCEEDED(com);
    struct Uninitialize {
        bool active;
        ~Uninitialize() {
            if (active) CoUninitialize();
        }
    } guard{initialized};
    ComPtr<IWICImagingFactory> factory;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_IWICImagingFactory,
                                  reinterpret_cast<void**>(factory.GetAddressOf()));
    if (FAILED(hr)) return fail("CoCreateInstance(WICImagingFactory)", hr);
    ComPtr<IWICStream> stream;
    hr = factory->CreateStream(&stream);
    if (FAILED(hr)) return fail("CreateStream", hr);
    hr = stream->InitializeFromMemory(const_cast<BYTE*>(heif.data()), static_cast<DWORD>(heif.size()));
    if (FAILED(hr)) return fail("InitializeFromMemory", hr);
    ComPtr<IWICBitmapDecoder> decoder;
    hr = factory->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
    if (FAILED(hr)) return fail("CreateDecoderFromStream", hr);
    ComPtr<IWICBitmapFrameDecode> frame;
    hr = decoder->GetFrame(0, &frame);
    if (FAILED(hr)) return fail("GetFrame", hr);
    ComPtr<IWICFormatConverter> converter;
    hr = factory->CreateFormatConverter(&converter);
    if (FAILED(hr)) return fail("CreateFormatConverter", hr);
    hr = converter->Initialize(frame.Get(), GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) return fail("FormatConverter.Initialize", hr);
    UINT width = 0, height = 0;
    hr = converter->GetSize(&width, &height);
    if (FAILED(hr)) return fail("GetSize", hr);
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(width) * height * 4);
    hr = converter->CopyPixels(nullptr, width * 4, static_cast<UINT>(pixels.size()), pixels.data());
    if (FAILED(hr)) return fail("CopyPixels", hr);
    Glassier::Image image = Glassier::Image::Make(static_cast<int>(width), static_cast<int>(height));
    for (std::size_t i = 0; i < static_cast<std::size_t>(width) * height; ++i) {
        const float a = static_cast<float>(pixels[4 * i + 3]) / 255.0f;
        for (std::size_t k = 0; k < 3; ++k) image.rgba[4 * i + k] = static_cast<float>(pixels[4 * i + k]) / 255.0f * a;
        image.rgba[4 * i + 3] = a;
    }
    if (!Glassier::SavePng(image, std::wstring(path.begin(), path.end()))) {
        if (error != nullptr) *error = "SavePng failed: " + path;
        return false;
    }
    return true;
}

#else

//@own: no HEIF decoder on this platform
bool WriteHeifAsPng(const std::vector<std::uint8_t>&, const std::string&, std::string* error) {
    if (error != nullptr) *error = "NOT VERIFIED: no HEIF decoder on this platform";
    return false;
}

#endif

} // namespace PreviewPhoto
