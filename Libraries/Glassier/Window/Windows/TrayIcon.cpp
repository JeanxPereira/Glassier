#include <Glassier/Window/TrayIcon.h>

#include "Platform/Windows/WideText.h"

#include <windows.h>
#include <shellapi.h>
#include <windowsx.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <utility>
#include <vector>

namespace Glassier::Platform {

namespace {

constexpr UINT kTrayMessage = WM_APP + 1;
constexpr UINT kIcon = 1;
constexpr wchar_t kClass[] = L"GlassierTrayIcon";

//@own: the taskbar's theme, which is not the programs'
bool BarIsDark() {
    DWORD light = 1, size = sizeof light;
    const LSTATUS status = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &light, &size);
    return status == ERROR_SUCCESS && light == 0;
}

//@own: a small icon's side on the taskbar's monitor
int IconPixels() {
    const HWND bar = FindWindowW(L"Shell_TrayWnd", nullptr);
    return GetSystemMetricsForDpi(SM_CXSMICON, bar != nullptr ? GetDpiForWindow(bar) : GetDpiForSystem());
}

// Straight alpha, eight bits a channel, as an icon's colours are.
//@own: a picture as an icon of the system's, null on a failure
HICON IconOf(const Image& picture) {
    if (picture.width <= 0 || picture.height <= 0) return nullptr;
    BITMAPV5HEADER header{};
    header.bV5Size = sizeof header;
    header.bV5Width = picture.width, header.bV5Height = -picture.height;
    header.bV5Planes = 1, header.bV5BitCount = 32, header.bV5Compression = BI_BITFIELDS;
    header.bV5RedMask = 0x00FF0000, header.bV5GreenMask = 0x0000FF00, header.bV5BlueMask = 0x000000FF, header.bV5AlphaMask = 0xFF000000;
    void* bits = nullptr;
    const HBITMAP color = CreateDIBSection(nullptr, reinterpret_cast<const BITMAPINFO*>(&header), DIB_RGB_COLORS, &bits, nullptr, 0);
    const HBITMAP mask = CreateBitmap(picture.width, picture.height, 1, 1, nullptr);
    HICON icon = nullptr;
    if (color != nullptr && mask != nullptr) {
        auto* const out = static_cast<std::uint8_t*>(bits);
        const auto byte = [](float value) { return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f); };
        for (std::size_t i = 0; i < static_cast<std::size_t>(picture.width) * picture.height; ++i) {
            const float* const from = &picture.rgba[i * 4];
            const float alpha = from[3];
            const float over = alpha > 0.0f ? 1.0f / alpha : 0.0f;
            out[i * 4] = byte(from[2] * over), out[i * 4 + 1] = byte(from[1] * over), out[i * 4 + 2] = byte(from[0] * over), out[i * 4 + 3] = byte(alpha);
        }
        ICONINFO info{};
        info.fIcon = TRUE, info.hbmMask = mask, info.hbmColor = color;
        icon = CreateIconIndirect(&info);
    }
    if (color != nullptr) DeleteObject(color);
    if (mask != nullptr) DeleteObject(mask);
    return icon;
}

} // namespace

struct TrayIcon::Impl {
    Options options;
    HWND window = nullptr;
    HICON icon = nullptr;
    int pixels = 0;
    bool dark = false, there = false;

    //@own: the picture taken from the bar, then the window
    ~Impl() {
        if (window != nullptr) {
            NOTIFYICONDATAW data = Data();
            Shell_NotifyIconW(NIM_DELETE, &data);
            SetWindowLongPtrW(window, GWLP_USERDATA, 0);
            DestroyWindow(window);
        }
        if (icon != nullptr) DestroyIcon(icon);
    }

    //@own: what names it for the shell
    NOTIFYICONDATAW Data() const {
        NOTIFYICONDATAW data{};
        data.cbSize = sizeof data, data.hWnd = window, data.uID = kIcon;
        return data;
    }

    //@own: the picture drawn as the bar is now
    void Draw() {
        pixels = IconPixels(), dark = BarIsDark();
        const HICON made = options.picture ? IconOf(options.picture(pixels, dark)) : nullptr;
        if (icon != nullptr) DestroyIcon(icon);
        icon = made;
    }

    // The shell may not be there yet, or have forgotten it: it is told when it comes (TaskbarCreated).
    //@own: the shell told of it, or of what changed
    void Tell() {
        NOTIFYICONDATAW data = Data();
        data.uFlags = NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP | (icon != nullptr ? NIF_ICON : 0u);
        data.uCallbackMessage = kTrayMessage, data.hIcon = icon;
        const std::wstring title = WideOf(options.title);
        const std::size_t length = std::min(title.size(), std::size(data.szTip) - 1);
        std::memcpy(data.szTip, title.data(), length * sizeof(wchar_t));
        if (there && Shell_NotifyIconW(NIM_MODIFY, &data)) return;
        there = Shell_NotifyIconW(NIM_ADD, &data) != FALSE;
        if (!there) return;
        data.uVersion = NOTIFYICON_VERSION_4;
        Shell_NotifyIconW(NIM_SETVERSION, &data);
    }

    //@own: where the shell has it
    std::optional<Rect> Frame() const {
        NOTIFYICONIDENTIFIER which{};
        which.cbSize = sizeof which, which.hWnd = window, which.uID = kIcon;
        RECT at{};
        if (FAILED(Shell_NotifyIconGetRect(&which, &at)) || at.right <= at.left || at.bottom <= at.top) return std::nullopt;
        return Rect{static_cast<double>(at.left), static_cast<double>(at.top), static_cast<double>(at.right - at.left), static_cast<double>(at.bottom - at.top)};
    }

    //@own: its messages from the shell, and the changes of the bar
    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
        Impl* const self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (self == nullptr) return DefWindowProcW(window, message, wp, lp);
        static const UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
        if (message == taskbar) {
            self->there = false;
            self->Draw(), self->Tell();
            return 0;
        }
        switch (message) {
        case kTrayMessage: {
            const UINT event = LOWORD(lp);
            if (event != NIN_SELECT && event != NIN_KEYSELECT && event != WM_CONTEXTMENU) return 0;
            std::optional<Rect> at = self->Frame();
            if (!at) at = Rect{static_cast<double>(GET_X_LPARAM(wp)), static_cast<double>(GET_Y_LPARAM(wp)), 1.0, 1.0};
            if (self->options.pressed) self->options.pressed(at);
            return 0;
        }
        case WM_SETTINGCHANGE:
        case WM_DISPLAYCHANGE:
        case WM_DPICHANGED:
            if (self->dark != BarIsDark() || self->pixels != IconPixels()) self->Draw(), self->Tell();
            break;
        default: break;
        }
        return DefWindowProcW(window, message, wp, lp);
    }
};

//@own: defined where Impl is complete
TrayIcon::TrayIcon() : impl_(std::make_unique<Impl>()) {}
//@own: it leaves the bar
TrayIcon::~TrayIcon() = default;

// A window that never shows, of the top level: one for messages alone is told nothing of the taskbar's return.
//@own: see the header
std::unique_ptr<TrayIcon> TrayIcon::Create(Options options, std::string* error) {
    static const ATOM registered = [] {
        WNDCLASSEXW description{};
        description.cbSize = sizeof description;
        description.lpfnWndProc = Impl::Procedure;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = kClass;
        return RegisterClassExW(&description);
    }();
    std::unique_ptr<TrayIcon> tray(new TrayIcon());
    Impl& impl = *tray->impl_;
    impl.options = std::move(options);
    if (registered != 0) impl.window = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, kClass, WideOf(impl.options.title).c_str(), WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (impl.window == nullptr) {
        char text[80];
        std::snprintf(text, sizeof text, "the tray icon's window failed: error %lu", GetLastError());
        if (error != nullptr) *error = text;
        return nullptr;
    }
    SetWindowLongPtrW(impl.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&impl));
    // A program that runs as administrator hears of the taskbar's return too.
    ChangeWindowMessageFilterEx(impl.window, RegisterWindowMessageW(L"TaskbarCreated"), MSGFLT_ALLOW, nullptr);
    impl.Draw(), impl.Tell();
    return tray;
}

//@own: see the header
void TrayIcon::Update() { impl_->Draw(), impl_->Tell(); }
//@own: see the header
void TrayIcon::SetTitle(std::string title) {
    impl_->options.title = std::move(title);
    impl_->Tell();
}
//@own: see the header
std::optional<Rect> TrayIcon::Frame() const { return impl_->Frame(); }

} // namespace Glassier::Platform
