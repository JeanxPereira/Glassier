#include <Glassier/Platform/Clipboard.h>

#include <Glassier/Platform/ImageIo.h>

#include <windows.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace Glassier::Platform {

namespace {

//@own: the clipboard opened; another program (a clipboard history, a remote desktop) holds it for some milliseconds after each change, waited for 50 at most
bool OpenWaiting() {
    for (int tries = 0; tries < 10; ++tries) {
        if (OpenClipboard(nullptr)) return true;
        Sleep(5);
    }
    return OpenClipboard(nullptr) != FALSE;
}

} // namespace

//@own: CF_UNICODETEXT as UTF-8
std::string ClipboardText() {
    std::string out;
    if (!OpenWaiting()) return out;
    if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
        if (const auto* text = static_cast<const wchar_t*>(GlobalLock(data))) {
            const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
            if (size > 1) {
                out.resize(static_cast<std::size_t>(size));
                WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
                out.pop_back();
            }
            GlobalUnlock(data);
        }
    }
    CloseClipboard();
    return out;
}

//@own: UTF-8 as CF_UNICODETEXT, the system's from then on
bool SetClipboardText(const std::string& utf8) {
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0);
    if (size <= 0) return false;
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, static_cast<std::size_t>(size) * sizeof(wchar_t));
    if (memory == nullptr) return false;
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, static_cast<wchar_t*>(GlobalLock(memory)), size);
    GlobalUnlock(memory);
    if (!OpenWaiting()) return GlobalFree(memory), false;
    EmptyClipboard();
    const bool set = SetClipboardData(CF_UNICODETEXT, memory) != nullptr;
    CloseClipboard();
    if (!set) GlobalFree(memory);
    return set;
}

namespace {

//@own: a file's bytes as browsers and editors put a PNG on the clipboard
UINT PngFormat() {
    static const UINT format = RegisterClipboardFormatW(L"PNG");
    return format;
}

//@own: what the open clipboard has in a format
std::vector<std::uint8_t> BytesOf(UINT format) {
    const HANDLE data = GetClipboardData(format);
    const auto* const at = data != nullptr ? static_cast<const std::uint8_t*>(GlobalLock(data)) : nullptr;
    if (at == nullptr) return {};
    std::vector<std::uint8_t> bytes(at, at + GlobalSize(data));
    GlobalUnlock(data);
    return bytes;
}

//@own: bytes given to the open clipboard
bool Give(UINT format, std::span<const std::uint8_t> bytes) {
    const HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes.size());
    if (memory == nullptr) return false;
    std::memcpy(GlobalLock(memory), bytes.data(), bytes.size());
    GlobalUnlock(memory);
    if (SetClipboardData(format, memory) != nullptr) return true;
    GlobalFree(memory);
    return false;
}

//@own: a DIB with the header that makes it a .bmp file
std::vector<std::uint8_t> BitmapFile(const std::vector<std::uint8_t>& dib) {
    if (dib.size() < sizeof(BITMAPINFOHEADER)) return {};
    BITMAPINFOHEADER info;
    std::memcpy(&info, dib.data(), sizeof info);
    std::size_t colors = info.biClrUsed;
    if (colors == 0 && info.biBitCount <= 8) colors = std::size_t{1} << info.biBitCount;
    const std::size_t masks = info.biSize == sizeof(BITMAPINFOHEADER) && info.biCompression == BI_BITFIELDS ? 12 : 0;
    BITMAPFILEHEADER header{};
    header.bfType = 0x4D42;
    header.bfSize = static_cast<DWORD>(sizeof header + dib.size());
    header.bfOffBits = static_cast<DWORD>(sizeof header + info.biSize + masks + colors * sizeof(RGBQUAD));
    std::vector<std::uint8_t> file(sizeof header + dib.size());
    std::memcpy(file.data(), &header, sizeof header);
    std::ranges::copy(dib, file.begin() + sizeof header);
    return file;
}

} // namespace

//@own: a PNG, which has its alpha, then a bitmap, then a file
Image ClipboardImage(int maxPixelSize) {
    if (!OpenWaiting()) return {};
    std::vector<std::uint8_t> file = BytesOf(PngFormat());
    if (file.empty()) file = BitmapFile(BytesOf(CF_DIB));
    std::array<wchar_t, 32768> path{};
    if (const HANDLE drop = file.empty() ? GetClipboardData(CF_HDROP) : nullptr) DragQueryFileW(static_cast<HDROP>(drop), 0, path.data(), static_cast<UINT>(path.size()));
    CloseClipboard();
    if (!file.empty()) return LoadImageBytes(file, maxPixelSize, nullptr);
    return path[0] != 0 ? LoadImageFile(path.data(), maxPixelSize, nullptr) : Image{};
}

//@own: a PNG for the programs that read its alpha, and a bitmap over white, which the others know, bottom row first
bool SetClipboardImage(const Image& image) {
    const std::vector<std::uint8_t> png = PngBytes(image);
    if (png.empty()) return false;
    BITMAPINFOHEADER info{};
    info.biSize = sizeof info, info.biWidth = image.width, info.biHeight = image.height, info.biPlanes = 1, info.biBitCount = 32;
    std::vector<std::uint8_t> dib(sizeof info + image.rgba.size());
    std::memcpy(dib.data(), &info, sizeof info);
    std::uint8_t* out = dib.data() + sizeof info;
    for (int y = image.height - 1; y >= 0; --y)
        for (int x = 0; x < image.width; ++x, out += 4) {
            const float* const from = image.Pixel(x, y);
            for (int c = 0; c < 3; ++c) out[2 - c] = static_cast<std::uint8_t>(std::clamp(from[c] + 1.0f - from[3], 0.0f, 1.0f) * 255.0f + 0.5f);
        }
    if (!OpenWaiting()) return false;
    EmptyClipboard();
    const bool rich = Give(PngFormat(), png), plain = Give(CF_DIB, dib);
    CloseClipboard();
    return rich || plain;
}

//@own: a PNG or a bitmap
bool ClipboardHasImage() { return IsClipboardFormatAvailable(PngFormat()) || IsClipboardFormatAvailable(CF_DIB); }

//@own: CF_HDROP's paths
std::vector<std::filesystem::path> ClipboardFiles() {
    std::vector<std::filesystem::path> files;
    if (!IsClipboardFormatAvailable(CF_HDROP) || !OpenWaiting()) return files;
    if (const auto drop = static_cast<HDROP>(GetClipboardData(CF_HDROP)); drop != nullptr) {
        const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);
        for (UINT i = 0; i < count; ++i) {
            std::wstring path(DragQueryFileW(drop, i, nullptr, 0), L'\0');
            DragQueryFileW(drop, i, path.data(), static_cast<UINT>(path.size() + 1));
            files.emplace_back(std::move(path));
        }
    }
    CloseClipboard();
    return files;
}

//@own: the system's own count
std::uint64_t ClipboardChanges() { return GetClipboardSequenceNumber(); }

} // namespace Glassier::Platform
