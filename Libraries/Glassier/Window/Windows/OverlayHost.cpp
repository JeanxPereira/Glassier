#include <Glassier/Window/OverlayHost.h>
#include <Glassier/Render/GpuSurface.h>

#include <Glassier/Window/Compositor.h>
#include <Glassier/Render/GpuDevice.h>
#include "Window/MonitorColor.h"
#include <Glassier/Window/ScreenCapture.h>
#include "Render/ChangedParts.h"
#include <Glassier/Render/Context.h>
#include "Runtime/DoubleTap.h"
#include <Glassier/Runtime/Timing.h>

#include "DropTarget.h"
#include "Input.h"
#include "TouchInput.h"

#include <windows.h>
#include <ole2.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <windowsx.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <optional>
#include <utility>
#include <vector>
#include <string>
#include <functional>

namespace Glassier::Platform {

namespace {

constexpr wchar_t kClass[] = L"GlassierOverlayHost", kPictureClass[] = L"GlassierOverlayPicture";
constexpr UINT kFrameMessage = WM_APP + 1, kCloseMessage = WM_APP + 2, kSummonMessage = WM_APP + 3, kBarMessage = WM_APP + 4, kPlaceMessage = WM_APP + 5, kArrivedMessage = WM_APP + 6, kLiveMessage = WM_APP + 7, kOrderMessage = WM_APP + 8, kPressedMessage = WM_APP + 9, kColorMessage = WM_APP + 10;
constexpr UINT_PTR kWake = 1, kTouchTimer = 2;
constexpr std::size_t kParts = 6;        // the most updates of the overlay's surface in a frame
constexpr std::int64_t kWaste = 16384;   // the pixels drawn again for nothing that cost less than another update
constexpr double kAsked = 0.1;   // seconds at rest between two questions to a caller that does not say when
constexpr int kShortcut = 1;

//@own: the failing call and the system's error code
bool FailWin32(std::string* error, const char* call) {
    char text[160];
    std::snprintf(text, sizeof text, "%s failed: error %lu", call, GetLastError());
    if (error != nullptr) *error = text;
    return false;
}

//@own: a window's region, which the system keeps when it takes it; null for all of the window
bool SetRegion(HWND window, HRGN region, std::string* error) {
    if (SetWindowRgn(window, region, FALSE) != 0) return true;
    if (region != nullptr) DeleteObject(region);
    return FailWin32(error, "SetWindowRgn");
}

//@own: seconds on the machine's clock
double Seconds() {
    LARGE_INTEGER now{}, rate{};
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&rate);
    return static_cast<double>(now.QuadPart) / static_cast<double>(rate.QuadPart);
}

} // namespace

struct OverlayHost::Impl {
    Options options;
    OverlayCallbacks callbacks;
    TouchInput touch;
    // The system gives a press to a window by its region alone, which cuts what the window shows too: the window that takes the input shows
    // nothing, and what is shown is in one of its own, over it, that the pointer goes through.
    HWND window = nullptr, picture = nullptr;
    std::shared_ptr<GpuDevice> gpu;
    std::unique_ptr<Compositor> compositor;
    std::unique_ptr<WindowColor> color;
    bool recolored = false;   // the piece holds the pixels of another colour of the monitor
    std::unique_ptr<WindowRenderer> renderer;
    std::unique_ptr<GpuSurface> tile;
    std::unique_ptr<ScreenCapture> capture;
    bool linear = false;   // the monitor is composed in linear light
    Render::Texture* behind = nullptr;
    int target = -1, piece = -1;
    RECT frame{}, monitor{};   // on the virtual screen, in pixels
    double scale = 1.0;
    std::atomic<bool> asked = true, queued = false;
    bool busy = true;   // the last turn had something to do: the next follows it
    bool blind = false;   // the system gave no picture of the desktop, and the caller does without
    bool shown = false, tracking = false, pressed = false, failed = false, closing = false, waiting = false;
    bool dismissed = false;   // a press came to put it away before it was there: it goes once it is
    std::string failure, lostFrame;   // why the overlay ends, and why the last frame that was not drawn was not
    TypedText typed;
    DropTarget* dropTarget = nullptr;
    bool ole = false;
    HWND before = nullptr;   // the window in front when the focus was taken
    std::optional<RECT> beside;   // what it was brought from, on the virtual screen
    bool runs = false, told = false;   // Run is what sees its end; the caller was told of it
    bool reserved = false, covered = false, placing = false;   // an app bar of the system's; hidden under a full screen program; a new place asked for

    ~Impl();
    static LRESULT CALLBACK Procedure(HWND window, UINT message, WPARAM wp, LPARAM lp);
    static LRESULT Answer(HWND window, UINT message, WPARAM wp, LPARAM lp);
    bool Stays() const { return options.stays || options.shortcut.has_value(); }
    static LRESULT CALLBACK PictureProcedure(HWND window, UINT message, WPARAM wp, LPARAM lp);
    void Appear(int how);
    RECT Pixels(const Rect& part) const;
    bool SetHits(std::string* error);
    bool Create(std::string* error);
    bool Place(std::string* error);
    void Summon(int what = 0);
    bool Listen(USHORT usage, bool on, std::string* error);
    void Tapped(HRAWINPUT input);
    std::optional<Runtime::DoubleTap> taps;   // the Control key's, with Options::controlTwice
    bool buttons = false;                     // the mouse is listened to, while a tap waits for the second
    void Hide();
    void Reserve();
    void Cover(bool full);
    bool Follow(std::string* error);
    bool SetLive(bool live, std::string* error);
    bool Hides() const;
    std::vector<void*> Over() const;
    static void TellOrder();
    bool Show(const std::optional<Rect>& part, double reach, std::string* error);
    bool Reveal(const std::optional<Rect>& part, std::string* error);
    void Watch();
    void Rest();
    std::optional<Rect> revealed;   // the part that shows, all of the frame without one
    std::optional<std::vector<OverlayShape>> taken;   // what of it takes the pointer
    // A wider part shows once a frame has what lies behind it there, which was not followed: asked for, then due with the frame that is drawn.
    std::optional<std::optional<Rect>> widening, due;
    bool whole = false;   // the frame being drawn has what lies behind all of the overlay
    std::optional<Rect> watched;   // what of the frame a change behind counts in, in points
    bool Step(std::string* error);
    Point Mouse() const;
    bool Draw(std::vector<Render::Bounds> behindChanges, bool behindWhole, std::string* error);
    void TakeColor();
    void Queue();
    void Ask();
    void Pointer(PointerEvent::Type type, LPARAM lp, int button);
};

//@own: what was made on the renderer's context first, the window last
OverlayHost::Impl::~Impl() {
    if (renderer && callbacks.released) callbacks.released();
    if (behind != nullptr) renderer->Context().ReleaseTexture(behind);
    if (renderer) {
        std::string ignored;
        renderer->Context().Wait(&ignored);
    }
    capture.reset(), renderer.reset(), tile.reset(), compositor.reset();
    if (reserved) {
        APPBARDATA bar{};
        bar.cbSize = sizeof bar, bar.hWnd = window;
        SHAppBarMessage(ABM_REMOVE, &bar);
    }
    if (dropTarget != nullptr) {
        RevokeDragDrop(window);
        dropTarget->Release();
    }
    if (ole) OleUninitialize();
    if (window != nullptr) {
        SetWindowLongPtrW(window, GWLP_USERDATA, 0);
        DestroyWindow(window);
    }
}

//@own: the colour of the overlay's monitor, for the pixels handed over from here on; those there are, handed over again when it is another
void OverlayHost::Impl::TakeColor() {
    if (!color->Refresh()) return;
    compositor->SetWhite(color->Get().white), recolored = true;
    if (capture) capture->RefreshColor();
    linear = color->Get().linear;
    Ask();
}

//@own: the next frame's message, one at a time
void OverlayHost::Impl::Queue() {
    if (!queued.exchange(true)) PostMessageW(window, kFrameMessage, 0, 0);
}

//@own: a frame with the next turn
void OverlayHost::Impl::Ask() {
    asked = true;
    Queue();
}

//@own: a pointer message in the overlay's points
void OverlayHost::Impl::Pointer(PointerEvent::Type type, LPARAM lp, int button) {
    if (!callbacks.pointer) return;
    callbacks.pointer({type, {GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale}, button, 1, Modifiers()});
    Ask();
}

//@own: the window procedure; the end of an overlay no Run waits for is told once
LRESULT CALLBACK OverlayHost::Impl::Procedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    const LRESULT result = Answer(window, message, wp, lp);
    Impl* const self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self == nullptr || !self->options.stays || !self->closing || self->runs || std::exchange(self->told, true)) return result;
    self->Appear(SW_HIDE);
    if (self->callbacks.ended) self->callbacks.ended(self->failure);
    return result;
}

//@own: a message of the window's
LRESULT OverlayHost::Impl::Answer(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    Impl* self = reinterpret_cast<Impl*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (self == nullptr) return DefWindowProcW(window, message, wp, lp);
    // Explorer started again: it knows no app bars.
    static const UINT taskbar = RegisterWindowMessageW(L"TaskbarCreated");
    if (message == taskbar && self->options.reserves > 0.0) {
        self->reserved = false, self->Reserve();
        return 0;
    }
    switch (message) {
    case kFrameMessage: {
        self->queued = false;
        if (self->waiting || self->covered || self->closing) return 0;
        std::string error;
        bool good = false;
        // What the draw does not support is thrown by name, and an exception may not cross the window procedure.
        try {
            good = self->Step(&error);
        } catch (const std::exception& e) {
            error = e.what();
        }
        // A posted WM_QUIT waits behind every posted message, and there is always a frame's: the loop looks at `closing` instead.
        if (good && self->busy) self->Queue();
        else if (good) self->Rest();
        else self->failed = self->closing = true, self->failure = error;
        return 0;
    }
    case kArrivedMessage: self->Queue(); return 0;
    case kOrderMessage:
        if (self->capture && !self->capture->LeaveOut(self->Over(), &self->failure)) self->failed = self->closing = true;
        return 0;
    case kLiveMessage:
        if (!self->SetLive(wp != 0, &self->failure)) self->failed = self->closing = true;
        return 0;
    case WM_TIMER:
        if (wp == kTouchTimer) return self->touch.OnTimer(), 0;
        if (wp != kWake) break;
        KillTimer(window, kWake);
        self->Queue();
        return 0;
    case kCloseMessage:
        if (self->Stays()) self->Hide();
        else self->closing = true;
        return 0;
    case WM_INPUT:
        self->Tapped(reinterpret_cast<HRAWINPUT>(lp));
        break;   // the system frees it
    case WM_HOTKEY: self->Summon(); return 0;
    case kSummonMessage: self->Summon(static_cast<int>(wp)); return 0;
    case WM_ACTIVATE:
        if (self->callbacks.activation) self->callbacks.activation(LOWORD(wp) != WA_INACTIVE), self->Ask();
        if (LOWORD(wp) == WA_INACTIVE && self->shown && self->callbacks.deactivated) self->callbacks.deactivated(), self->Ask();
        return 0;
    case kPressedMessage:
        if (!self->shown) self->dismissed = !self->waiting;
        else if (self->callbacks.deactivated) self->callbacks.deactivated(), self->Ask();
        return 0;
    case WM_MOUSEACTIVATE: return self->options.activates ? MA_ACTIVATE : MA_NOACTIVATE;
    case WM_SETCURSOR: {
        POINT at{};
        const bool known = GetCursorPos(&at) && ScreenToClient(window, &at);
        const Point point{at.x / self->scale, at.y / self->scale};
        using Cursor = OverlayCallbacks::Cursor;
        const Cursor shape = known && self->callbacks.cursor ? self->callbacks.cursor(point) : Cursor::Default;
        if (shape != Cursor::Default) {
            SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(shape == Cursor::ResizeUpDown ? IDC_SIZENS : IDC_SIZEWE)));
            return TRUE;
        }
        const bool text = known && self->callbacks.overText && self->callbacks.overText(point);
        SetCursor(LoadCursorW(nullptr, reinterpret_cast<LPCWSTR>(text ? IDC_IBEAM : IDC_ARROW)));
        return TRUE;
    }
    case WM_MOUSEMOVE:
        if (!std::exchange(self->tracking, true)) {
            TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, window, 0};
            TrackMouseEvent(&track);
        }
        self->Pointer(PointerEvent::Type::Move, lp, 0);
        return 0;
    case WM_POINTERDOWN:
    case WM_POINTERUPDATE:
    case WM_POINTERUP:
    case WM_POINTERCAPTURECHANGED: return self->touch.OnMessage(message, wp) ? 0 : DefWindowProcW(window, message, wp, lp);
    case WM_MOUSELEAVE:
        self->tracking = false;
        if (!self->pressed) self->Pointer(PointerEvent::Type::Leave, MAKELPARAM(-1, -1), 0);
        return 0;
    case WM_LBUTTONDOWN:
        self->pressed = true;
        SetCapture(window);
        self->Pointer(PointerEvent::Type::Down, lp, 0);
        return 0;
    case WM_LBUTTONUP:
        if (std::exchange(self->pressed, false)) ReleaseCapture();
        self->Pointer(PointerEvent::Type::Up, lp, 0);
        return 0;
    case WM_CAPTURECHANGED:
        if (std::exchange(self->pressed, false)) self->Pointer(PointerEvent::Type::Cancel, MAKELPARAM(-1, -1), 0);
        return 0;
    case WM_RBUTTONDOWN: self->Pointer(PointerEvent::Type::Down, lp, 1); return 0;
    case WM_RBUTTONUP: self->Pointer(PointerEvent::Type::Up, lp, 1); return 0;
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
        if (!self->callbacks.modifiers || (wp != VK_MENU && (!KeyOf(wp) || !self->callbacks.key))) return DefWindowProcW(window, message, wp, lp);
        [[fallthrough]];
    case WM_KEYDOWN:
    case WM_KEYUP:
        if (self->callbacks.modifiers && IsModifier(wp)) {
            if ((lp & 0x40000000) == 0 || message == WM_KEYUP || message == WM_SYSKEYUP) self->callbacks.modifiers(Modifiers()), self->Ask();
            return 0;
        }
        if (const std::optional<Runtime::Key> key = KeyOf(wp); key && self->callbacks.key) {
            const Runtime::KeyPhase phase = message == WM_KEYUP || message == WM_SYSKEYUP ? Runtime::KeyPhase::Up : (lp & 0x40000000) != 0 ? Runtime::KeyPhase::Repeat : Runtime::KeyPhase::Down;
            if (self->callbacks.key(*key, phase, Modifiers())) self->asked = true;
            self->Queue();
        }
        return 0;
    case WM_CHAR:
        if (const std::optional<std::string> text = self->callbacks.text ? self->typed.Take(static_cast<wchar_t>(wp)) : std::nullopt) self->callbacks.text(*text), self->Ask();
        return 0;
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
        if (self->callbacks.scroll && GET_WHEEL_DELTA_WPARAM(wp) != 0) self->callbacks.scroll(WheelEventOf(window, wp, lp, self->scale, message == WM_MOUSEHWHEEL)), self->Ask();
        return 0;
    case kBarMessage:
        if (wp == ABN_POSCHANGED) self->Reserve();
        else if (wp == ABN_FULLSCREENAPP) self->Cover(lp != 0);
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DPICHANGED:
        self->TakeColor();
        // Once, after the messages a change comes in; Place moves the window and may bring another.
        if (self->options.reserves > 0.0 && !std::exchange(self->placing, true)) PostMessageW(window, kPlaceMessage, 0, 0);
        return 0;
    case kColorMessage: self->TakeColor(); return 0;
    case kPlaceMessage:
        if (!self->Place(&self->failure)) self->failed = self->closing = true;
        self->Reserve();
        self->placing = false, self->Ask();
        return 0;
    case WM_CLOSE: self->closing = true; return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(window, nullptr); return 0;
    default: break;
    }
    return DefWindowProcW(window, message, wp, lp);
}

//@own: nothing runs from here on until something asks for a frame, or the caller's own time comes
void OverlayHost::Impl::Rest() {
    const std::optional<double> wake = callbacks.wake ? callbacks.wake() : callbacks.moving ? std::optional(kAsked) : std::nullopt;
    if (wake) SetTimer(window, kWake, static_cast<UINT>(std::clamp(*wake * 1000.0, 1.0, 86400000.0)), nullptr);
}

//@own: what shows from now on: narrower at once, wider with the first frame that has what lies behind it
bool OverlayHost::Impl::Show(const std::optional<Rect>& part, double reach, std::string* error) {
    const auto& now = revealed;
    const bool within = !now || (part && part->x >= now->x && part->y >= now->y && part->x + part->width <= now->x + now->width && part->y + part->height <= now->y + now->height);
    watched = part && part->width > 0.0 && part->height > 0.0 ? std::optional<Rect>({part->x - reach, part->y - reach, part->width + 2.0 * reach, part->height + 2.0 * reach}) : part;
    Watch();
    widening.reset();
    if (shown && !within) return (whole ? due : widening).emplace(part), true;
    due.reset();
    return Reveal(part, error);
}

//@own: the window's region, its frame without one
bool OverlayHost::Impl::Reveal(const std::optional<Rect>& part, std::string* error) {
    revealed = part;
    HRGN region = nullptr;
    if (part) {
        const RECT r = Pixels(*part);
        region = CreateRectRgn(r.left, r.top, r.right, r.bottom);
        if (region == nullptr) return FailWin32(error, "CreateRectRgn");
    }
    return SetRegion(picture, region, error) && SetHits(error);
}

//@own: the pixels a part of the frame touches
RECT OverlayHost::Impl::Pixels(const Rect& part) const {
    return {static_cast<LONG>(std::floor(part.x * scale)), static_cast<LONG>(std::floor(part.y * scale)), static_cast<LONG>(std::ceil((part.x + part.width) * scale)),
            static_cast<LONG>(std::ceil((part.y + part.height) * scale))};
}

//@own: the input window's region: the shapes that take the pointer, in the part that shows
bool OverlayHost::Impl::SetHits(std::string* error) {
    const RECT all{0, 0, frame.right - frame.left, frame.bottom - frame.top}, part = revealed ? Pixels(*revealed) : all;
    HRGN region = CreateRectRgn(part.left, part.top, part.right, part.bottom);
    if (region == nullptr) return FailWin32(error, "CreateRectRgn");
    if (taken) {
        const HRGN shapes = CreateRectRgn(0, 0, 0, 0);
        for (const OverlayShape& shape : *taken) {
            const RECT r = Pixels(shape.frame);
            const int across = static_cast<int>(std::lround(2.0 * shape.corner * scale));
            // The round one leaves its last row and column out.
            const HRGN one = across > 0 ? CreateRoundRectRgn(r.left, r.top, r.right + 1, r.bottom + 1, across, across) : CreateRectRgn(r.left, r.top, r.right, r.bottom);
            CombineRgn(shapes, shapes, one, RGN_OR);
            DeleteObject(one);
        }
        CombineRgn(region, region, shapes, RGN_AND);
        DeleteObject(shapes);
    }
    return SetRegion(window, region, error);
}

//@own: this overlay and those of this library over it, which are not behind it; one below it is, and its glass shows it. The system lists the front first
std::vector<void*> OverlayHost::Impl::Over() const {
    std::vector<void*> over;
    for (HWND next = nullptr; (next = FindWindowExW(nullptr, next, kPictureClass, nullptr)) != nullptr;) {
        over.push_back(next);
        if (next == picture) break;
    }
    return over;
}

//@own: every overlay told that their order is another
void OverlayHost::Impl::TellOrder() {
    for (HWND next = nullptr; (next = FindWindowExW(nullptr, next, kClass, nullptr)) != nullptr;)
        PostMessageW(next, kOrderMessage, 0, 0);
}

//@own: whether the window has to be out of every capture for its own to follow the desktop
bool OverlayHost::Impl::Hides() const { return options.live && !ScreenCapture::LeavesOut(); }

//@own: the capture told of what counts
void OverlayHost::Impl::Watch() {
    if (!capture) return;
    if (!watched) return capture->Watch(std::nullopt);
    const int left = static_cast<int>(std::floor(watched->x * scale)), top = static_cast<int>(std::floor(watched->y * scale));
    capture->Watch(Render::Bounds{left, top, static_cast<int>(std::ceil((watched->x + watched->width) * scale)) - left, static_cast<int>(std::ceil((watched->y + watched->height) * scale)) - top});
}

//@own: an overlay that waits put on the pointer's monitor, its frames begun; the caller is told of the shortcut either way
void OverlayHost::Impl::Summon(int what) {
    const bool was = std::exchange(waiting, false);
    if (was && !Place(&failure)) {
        failed = closing = true;
        return;
    }
    if (what != 0 && callbacks.asked) callbacks.asked(was, what);
    else if (callbacks.summoned) callbacks.summoned(was);
    Ask();
}

//@own: the keyboard's (6) or the mouse's (2) raw input to this window while another has the focus: only seen, never kept from it
bool OverlayHost::Impl::Listen(USHORT usage, bool on, std::string* error) {
    const RAWINPUTDEVICE device{1, usage, on ? DWORD{RIDEV_INPUTSINK} : DWORD{RIDEV_REMOVE}, on ? window : nullptr};
    return RegisterRawInputDevices(&device, 1, sizeof device) || FailWin32(error, "RegisterRawInputDevices");
}

//@own: a key or a mouse button anywhere, for the double tap; the mouse's messages come only while a tap is on its way
void OverlayHost::Impl::Tapped(HRAWINPUT handle) {
    RAWINPUT input{};
    UINT size = sizeof input;
    if (!taps || GetRawInputData(handle, RID_INPUT, &input, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) return;
    // Finer than the tick count, whose 16 ms are as long as a quick tap's tenth.
    const double time = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
    bool twice = false;
    if (input.header.dwType == RIM_TYPEMOUSE) {
        if (input.data.mouse.usButtonFlags != 0) taps->Other();
    } else if (input.header.dwType == RIM_TYPEKEYBOARD) {
        const RAWKEYBOARD& key = input.data.keyboard;
        if (key.VKey != VK_CONTROL) taps->Other();
        else if ((key.Flags & RI_KEY_BREAK) == 0) twice = taps->Down(key.Flags & RI_KEY_E0, time);
        else taps->Up(key.Flags & RI_KEY_E0, time);
    }
    // Without the mouse the taps go on: a click between two is then missed.
    if (const bool wanted = taps->Pending(time); wanted != buttons) buttons = wanted && Listen(2, true, nullptr), wanted || Listen(2, false, nullptr);
    if (twice) Summon();
}

//@own: back to waiting: the desktop is not copied meanwhile
void OverlayHost::Impl::Hide() {
    if (std::exchange(waiting, true)) return;
    shown = pressed = tracking = dismissed = false;
    Appear(SW_HIDE);
    capture.reset();
}

//@own: both windows shown or hidden, what is shown first
void OverlayHost::Impl::Appear(int how) {
    ShowWindow(picture, how == SW_HIDE ? SW_HIDE : SW_SHOWNOACTIVATE);
    ShowWindow(window, how);
}

//@own: the window of what is shown: nothing is asked of it, and its place among the others is told
LRESULT CALLBACK OverlayHost::Impl::PictureProcedure(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    switch (message) {
    case WM_WINDOWPOSCHANGED:
        if ((reinterpret_cast<const WINDOWPOS*>(lp)->flags & SWP_NOZORDER) == 0) TellOrder();
        break;
    case WM_NCHITTEST: return HTTRANSPARENT;
    case WM_MOUSEACTIVATE: return MA_NOACTIVATE;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: ValidateRect(window, nullptr); return 0;
    default: break;
    }
    return DefWindowProcW(window, message, wp, lp);
}

//@own: the strip along the monitor's top edge taken from the work area, below what other app bars have there
void OverlayHost::Impl::Reserve() {
    if (options.reserves <= 0.0) return;
    APPBARDATA bar{};
    bar.cbSize = sizeof bar, bar.hWnd = window, bar.uCallbackMessage = kBarMessage;
    if (!reserved) reserved = SHAppBarMessage(ABM_NEW, &bar) != 0;
    if (!reserved) return;
    const LONG height = std::lround(options.reserves * scale);
    bar.uEdge = ABE_TOP, bar.rc = {monitor.left, monitor.top, monitor.right, monitor.top + height};
    SHAppBarMessage(ABM_QUERYPOS, &bar);
    bar.rc.bottom = bar.rc.top + height;
    SHAppBarMessage(ABM_SETPOS, &bar);
}

// The system tells of a program on any monitor, so the one in front is looked at.
//@own: out of sight while a program covers the overlay's monitor whole, and back
void OverlayHost::Impl::Cover(bool full) {
    if (full) {
        RECT front{};
        const HWND program = GetForegroundWindow();
        full = program != nullptr && program != window && program != GetShellWindow() && GetWindowRect(program, &front) && front.left <= monitor.left && front.top <= monitor.top && front.right >= monitor.right &&
               front.bottom >= monitor.bottom;
    }
    if (full == covered) return;
    covered = full;
    Appear(covered ? SW_HIDE : SW_SHOWNOACTIVATE);
    // The monitor is not duplicated under a program that has all of it.
    if (covered) return capture.reset();
    if (options.live && !Follow(&failure)) {
        failed = closing = true;
        return;
    }
    SetWindowPos(window, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    Ask();
}

//@own: the window, its renderer and its one piece; their place and their size are Place's
bool OverlayHost::Impl::Create(std::string* error) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    static const ATOM registered = [] {
        WNDCLASSEXW description{};
        description.cbSize = sizeof description;
        description.lpfnWndProc = Procedure;
        description.hInstance = GetModuleHandleW(nullptr);
        description.lpszClassName = kPictureClass;
        const WNDPROC input = std::exchange(description.lpfnWndProc, PictureProcedure);
        if (RegisterClassExW(&description) == 0) return ATOM{0};
        description.lpfnWndProc = input, description.lpszClassName = kClass;
        return RegisterClassExW(&description);
    }();
    if (registered == 0) return FailWin32(error, "RegisterClassExW");
    window = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | (options.activates ? 0u : static_cast<DWORD>(WS_EX_NOACTIVATE)), kClass,
                             options.name.c_str(), WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (window == nullptr) return FailWin32(error, "CreateWindowExW");
    SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    touch.Attach(window, kTouchTimer, [this] { return scale; },
                 {[this](Point at) { return callbacks.touch ? callbacks.touch(at) : Runtime::TouchTarget{}; },
                  [this](const PointerEvent& event) { if (callbacks.pointer) callbacks.pointer(event), Ask(); },
                  [this](const ScrollEvent& event) { if (callbacks.scroll) callbacks.scroll(event), Ask(); },
                  [this](const Runtime::TransformEvent& event) { if (callbacks.transform) callbacks.transform(event), Ask(); }});
    // Owned by the other, it stays right over it. Layered and transparent, the pointer goes through it to any program's window.
    picture = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP | WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE, kPictureClass, options.name.c_str(), WS_POPUP, 0, 0,
                              1, 1, window, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (picture == nullptr) return FailWin32(error, "CreateWindowExW");
    if (!SetLayeredWindowAttributes(picture, 0, 255, LWA_ALPHA)) return FailWin32(error, "SetLayeredWindowAttributes");
    // The compositor knows a window from the first time it shows, and leaves out only one it knows: empty, this one is not seen.
    ShowWindow(picture, SW_SHOWNOACTIVATE), ShowWindow(picture, SW_HIDE);
    TellOrder();
    // File drags from other programs, when the caller takes them (OLE on this thread for RegisterDragDrop).
    if (callbacks.drop && SUCCEEDED(OleInitialize(nullptr))) {
        ole = true;
        dropTarget = new DropTarget([this](DropPhase phase, POINTL at, const Runtime::Transfer& carried, Runtime::KeyModifiers held) -> DWORD {
            if (carried.files.empty()) return DROPEFFECT_NONE;
            POINT point{at.x, at.y};
            ScreenToClient(window, &point);
            const bool taken = callbacks.drop(phase, {point.x / scale, point.y / scale}, carried.files, held);
            Queue();
            return taken ? DROPEFFECT_LINK : DROPEFFECT_NONE;
        });
        if (FAILED(RegisterDragDrop(window, dropTarget))) dropTarget->Release(), dropTarget = nullptr;
    }
    const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_DONOTROUND;
    const COLORREF none = DWMWA_COLOR_NONE;
    // The host animates nothing of its own: the system's own open and close are off.
    const BOOL off = TRUE;
    for (const HWND each : {window, picture}) {
        DwmSetWindowAttribute(each, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof corner);
        DwmSetWindowAttribute(each, DWMWA_BORDER_COLOR, &none, sizeof none);
        DwmSetWindowAttribute(each, DWMWA_TRANSITIONS_FORCEDISABLED, &off, sizeof off);
    }
    if (Hides() && !SetWindowDisplayAffinity(picture, WDA_EXCLUDEFROMCAPTURE)) return FailWin32(error, "SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)");
    waiting = Stays();
    if (options.shortcut) {
        const Runtime::KeyModifiers& held = options.shortcut->modifiers;
        const UINT modifiers = MOD_NOREPEAT | (held.shift ? MOD_SHIFT : 0) | (held.control ? MOD_CONTROL : 0) | (held.option ? MOD_ALT : 0);
        if (!RegisterHotKey(window, kShortcut, modifiers, static_cast<UINT>(options.shortcut->key))) {
            if (GetLastError() != ERROR_HOTKEY_ALREADY_REGISTERED) return FailWin32(error, "RegisterHotKey");
            if (error != nullptr) *error = "another program has this shortcut already";
            return false;
        }
        if (options.controlTwice) {
            if (!Listen(6, true, error)) return false;
            taps.emplace();
        }
    }

    gpu = GpuDevice::Create(window, error);
    if (!gpu) return false;
    compositor = Compositor::Create(gpu, error);
    if (!compositor) return false;
    color = std::make_unique<WindowColor>(window, [target = window] { PostMessageW(target, kColorMessage, 0, 0); });
    renderer = WindowRenderer::Create(gpu, error);
    if (!renderer) return false;
    tile = GpuSurface::Create(gpu, WindowRenderer::kTileWidth, WindowRenderer::kTileHeight, error);
    if (!tile) return false;
    target = compositor->AddTarget(picture, error);
    if (target < 0 || !Place(error)) return false;
    Reserve();
    return true;
}

//@own: the desktop under the frame followed; a device duplicates an output once, so the one there was goes first
bool OverlayHost::Impl::Follow(std::string* error) {
    capture.reset();
    capture = ScreenCapture::Create(gpu, frame.left, frame.top, Over(), [target = window] { PostMessageW(target, kArrivedMessage, 0, 0); }, error);
    blind = false;
    if (!capture || !capture->SetRegion(frame.left, frame.top, frame.right - frame.left, frame.bottom - frame.top, error)) return blind = !options.needsDesktop, capture.reset(), blind;
    Watch();
    // A still one that is up takes its new picture without itself in it; Step ends that.
    if (!options.live && shown && !ScreenCapture::LeavesOut() && !SetWindowDisplayAffinity(picture, WDA_EXCLUDEFROMCAPTURE)) return FailWin32(error, "SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)");
    return true;
}

//@own: following the desktop, out of other captures where the system needs that, or seen by them over the picture it has of it
bool OverlayHost::Impl::SetLive(bool live, std::string* error) {
    if (options.live == live) return true;
    options.live = live;
    if (!SetWindowDisplayAffinity(picture, Hides() ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE)) return FailWin32(error, "SetWindowDisplayAffinity");
    // One that is not up yet takes its first picture either way.
    if (!shown || covered) return true;
    if (!live) return capture.reset(), true;
    if (!Follow(error)) return false;
    Ask();
    return true;
}

//@own: the window where the caller places it on the pointer's monitor, and what is as large as it: the renderer's picture, the piece and the desktop's
bool OverlayHost::Impl::Place(std::string* error) {
    POINT pointer{};
    GetCursorPos(&pointer);
    MONITORINFO info{};
    info.cbSize = sizeof info;
    // One that is placed again stays where it is.
    if (!GetMonitorInfoW(placing ? MonitorFromWindow(window, MONITOR_DEFAULTTOPRIMARY) : beside ? MonitorFromRect(&*beside, MONITOR_DEFAULTTOPRIMARY) : MonitorFromPoint(pointer, MONITOR_DEFAULTTOPRIMARY), &info)) return FailWin32(error, "GetMonitorInfoW");
    const SIZE before{frame.right - frame.left, frame.bottom - frame.top};
    // On the monitor first: its scale is the window's from then on.
    SetWindowPos(window, HWND_TOPMOST, info.rcWork.left, info.rcWork.top, 1, 1, SWP_NOACTIVATE);
    scale = GetDpiForWindow(window) / 96.0;
    const Size area{(info.rcWork.right - info.rcWork.left) / scale, (info.rcWork.bottom - info.rcWork.top) / scale};
    monitor = info.rcMonitor;
    const Rect display{(monitor.left - info.rcWork.left) / scale, (monitor.top - info.rcWork.top) / scale, (monitor.right - monitor.left) / scale, (monitor.bottom - monitor.top) / scale};
    const Rect wanted = options.place(area, display);
    frame.left = std::max(info.rcMonitor.left, info.rcWork.left + static_cast<LONG>(std::lround(wanted.x * scale)));
    frame.top = std::max(info.rcMonitor.top, info.rcWork.top + static_cast<LONG>(std::lround(wanted.y * scale)));
    frame.right = std::min(info.rcMonitor.right, info.rcWork.left + static_cast<LONG>(std::lround((wanted.x + wanted.width) * scale)));
    frame.bottom = std::min(info.rcMonitor.bottom, info.rcWork.top + static_cast<LONG>(std::lround((wanted.y + wanted.height) * scale)));
    const int width = frame.right - frame.left, height = frame.bottom - frame.top;
    if (width <= 0 || height <= 0) {
        if (error != nullptr) *error = "OverlayHost: the frame is not on the monitor";
        return false;
    }
    SetWindowPos(window, HWND_TOPMOST, frame.left, frame.top, width, height, SWP_NOACTIVATE);
    SetWindowPos(picture, nullptr, frame.left, frame.top, width, height, SWP_NOACTIVATE | SWP_NOZORDER);
    TakeColor();
    if (options.shows && !Show(options.shows(area, display), kReach, error)) return false;
    renderer->SetDeviceScale(scale);
    // One that waits copies nothing.
    capture.reset();
    if (!waiting && !covered && !Follow(error)) return false;
    if (before.cx == width && before.cy == height) return true;
    if (!renderer->Resize(width, height, error)) return false;
    if (piece < 0) piece = compositor->AddPiece(width, height, error);
    else if (!compositor->SizePiece(piece, width, height, error)) return false;
    if (piece < 0 || !compositor->Place(target, {{piece, 0, 0, width, height}}, error)) return false;
    if (behind != nullptr) {
        if (!renderer->Context().Wait(error)) return false;
        renderer->Context().ReleaseTexture(behind);
    }
    Render::TextureDescription description;
    description.width = width, description.height = height;
    behind = renderer->Context().CreateTexture(description, error);
    return behind != nullptr;
}

//@own: the pointer in the overlay's points
Point OverlayHost::Impl::Mouse() const {
    POINT at{};
    GetCursorPos(&at);
    return {(at.x - frame.left) / scale, (at.y - frame.top) / scale};
}

//@own: the layers brought to the frame, drawn, and what changed handed to the compositor
bool OverlayHost::Impl::Draw(std::vector<Render::Bounds> behindChanges, bool behindWhole, std::string* error) {
    Timing::Scope timing("overlay.draw");
    const int width = frame.right - frame.left, height = frame.bottom - frame.top;
    const Rect display{(monitor.left - frame.left) / scale, (monitor.top - frame.top) / scale, (monitor.right - monitor.left) / scale, (monitor.bottom - monitor.top) / scale};
    const OverlayFrame now{{width / scale, height / scale}, scale, Seconds(), display, Mouse(), behind, width, height, std::move(behindChanges), blind, behindWhole};
    {
        Timing::Scope layers("overlay.layers");
        whole = behindWhole;
        const bool made = callbacks.layers(*renderer, now, error);
        whole = false;
        if (!made) return false;
    }
    WindowRenderer::Drawn drawn;
    renderer->SetUnder(blind ? nullptr : behind, now.behindChanges, linear);
    if (!renderer->Draw(now.timeSeconds, &drawn, error)) return false;
    // In linear light what is translucent was made for what was behind it.
    for (const Render::Bounds& b : now.behindChanges)
        if (linear) drawn.parts.Unite(b);
    if (linear && revealed && shown) {
        const int left = static_cast<int>(std::floor(revealed->x * scale)), top = static_cast<int>(std::floor(revealed->y * scale));
        Render::Region seen(Render::Bounds{left, top, static_cast<int>(std::ceil((revealed->x + revealed->width) * scale)) - left, static_cast<int>(std::ceil((revealed->y + revealed->height) * scale)) - top});
        seen.Unite(drawn.presented);
        drawn.parts.Intersect(seen);
    }
    drawn.parts.Intersect({0, 0, width, height});
    if (drawn.parts.Empty() && !recolored) return !compositor->Changed() || compositor->Commit(error, false);
    std::vector<Render::Bounds> parts = Render::JoinedParts({drawn.parts.Rects().begin(), drawn.parts.Rects().end()}, kWaste, kParts);
    // A piece's first update is the whole of it.
    if (std::exchange(recolored, false) || !shown) parts = {{0, 0, width, height}};
    double area = 0.0;
    for (const Render::Bounds& d : parts) {
        area += static_cast<double>(d.w) * d.h;
        if (!compositor->UpdatePieceTiled(piece, d.x, d.y, d.w, d.h, *tile, [&](int x, int y, int w, int h) { return renderer->HandOff({x, y, w, h}, *tile, error); }, error)) return false;
    }
    if (Timing::Enabled()) Timing::Record("overlay.damage (px)", area);   // pixels in the table's columns
    return compositor->Commit(error, false);
}

//@own: one turn at the compositor's pace: the desktop's newest picture, and a frame when it, the caller or a request wants one
bool OverlayHost::Impl::Step(std::string* error) {
    const auto asks = [&] { return shown && callbacks.keeps && callbacks.keeps(); };
    bool keeps = asks();
    if (shown && !keeps) compositor->WaitForClock(), keeps = asks();
    Timing::Scope timing("overlay.turn");
    busy = true;
    if (std::optional<std::optional<Rect>> asks = std::exchange(widening, std::nullopt)) due = std::move(asks);
    bool changed = false;
    std::vector<Render::Bounds> changes;
    if (keeps && capture) {
        if (const std::optional<Render::Bounds> owed = capture->Owed();
            owed && !renderer->Context().UpdateTextureFrom(behind, capture->Surface(), capture->White(), *owed, &changes, error))
            return false;
        // A picture that came meanwhile is the next turn's.
        asked = true, Queue();
    } else if (capture) {
        // The first picture is waited for: the window must not come empty.
        for (int tries = 0; tries < (shown ? 1 : 20) && !changed; ++tries) {
            const ScreenCapture::Result result = capture->Acquire(shown ? 0 : 50, error);
            if (result == ScreenCapture::Result::Failed) {
                if (options.needsDesktop) return false;
                blind = true;
                break;
            }
            changed = result == ScreenCapture::Result::Changed;
        }
        if (!shown && !changed && !options.needsDesktop) blind = true;
        if (blind) capture.reset();
        else if (!shown && !changed) {
            if (error != nullptr) *error = "OverlayHost: the desktop gave no picture";
            return false;
        }
        // The overlay's own frames come back as changes of what is behind it: only a picture that is another makes a frame.
        if (changed) {
            Timing::Scope comparing("overlay.compare");
            if (!renderer->Context().UpdateTextureFrom(behind, capture->Surface(), capture->White(), capture->Changes(), &changes, error)) return false;
            linear = capture->Linear();
            if (Timing::Enabled()) Timing::Record("overlay.compared (px)", static_cast<double>(capture->Changes().w) * capture->Changes().h);
        }
    }
    if (shown && changed && !options.live) {
        capture.reset();
        if (!SetWindowDisplayAffinity(picture, WDA_NONE)) return FailWin32(error, "SetWindowDisplayAffinity(WDA_NONE)");
    }
    const bool moves = callbacks.moving && callbacks.moving();
    if (!keeps && !asked.exchange(false) && !moves && changes.empty() && !due) return busy = false, true;
    bool drawn = false;
    try {
        drawn = Draw(std::move(changes), keeps, error);
    } catch (const std::exception& e) {
        whole = false;
        if (error != nullptr) *error = e.what();
    }
    if (!drawn) {
        // What it shows stands, and the next frame is drawn and handed over whole.
        if (!shown || gpu->Lost()) return false;
        renderer->Invalidate(), recolored = true;
        const std::string why = error != nullptr ? *error : std::string();
        if (std::exchange(lostFrame, why) == why) return true;
        std::fprintf(stderr, "OverlayHost: a frame was not drawn: %s\n", why.c_str());
        if (callbacks.frameLost) callbacks.frameLost(why);
        return true;
    }
    if (due && !Reveal(*std::exchange(due, std::nullopt), error)) return false;
    if (shown) return true;
    if (!compositor->WaitForCommits(error)) return false;
    Appear(options.activates ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (options.activates) SetForegroundWindow(window);
    shown = true;
    if (std::exchange(dismissed, false) && callbacks.deactivated) callbacks.deactivated(), Ask();
    // A still picture is the only one.
    if (!options.live) capture.reset();
    return true;
}

//@own: defined where Impl is complete
OverlayHost::OverlayHost() : impl_(std::make_unique<Impl>()) {}

//@own: the window goes with it
OverlayHost::~OverlayHost() = default;

//@own: a hidden overlay
std::unique_ptr<OverlayHost> OverlayHost::Create(Options options, OverlayCallbacks callbacks, std::string* error) {
    std::unique_ptr<OverlayHost> host(new OverlayHost());
    host->impl_->options = std::move(options), host->impl_->callbacks = std::move(callbacks);
    return host->impl_->Create(error) ? std::move(host) : nullptr;
}

//@own: a frame with the next turn
void OverlayHost::RequestFrame() { impl_->Ask(); }

//@own: the window's own thread does it
void OverlayHost::SetLive(bool live) { PostMessageW(impl_->window, kLiveMessage, live ? 1 : 0, 0); }

//@own: as a frame has it
Point OverlayHost::Mouse() const { return impl_->Mouse(); }

//@own: a region that the system does not take leaves the one there was
void OverlayHost::Show(std::optional<Rect> part, double reach) {
    impl_->Show(part, reach, nullptr);
    RequestFrame();
}

//@own: as with Show, a region that the system does not take leaves the one there was
void OverlayHost::Take(std::optional<std::vector<OverlayShape>> shapes) {
    const auto same = [](const OverlayShape& a, const OverlayShape& b) {
        return a.frame.x == b.frame.x && a.frame.y == b.frame.y && a.frame.width == b.frame.width && a.frame.height == b.frame.height && a.corner == b.corner;
    };
    std::optional<std::vector<OverlayShape>>& now = impl_->taken;
    if (now.has_value() == shapes.has_value() && (!now || std::ranges::equal(*now, *shapes, same))) return;
    now = std::move(shapes);
    impl_->SetHits(nullptr);
}

// Allowed while the process had the last input, the click that asked for it.
//@own: an overlay made not to activate takes the keyboard from now on: its no-activate style dropped, brought to the foreground
void OverlayHost::TakeFocus() {
    impl_->options.activates = true;
    if (const HWND front = GetForegroundWindow(); front != impl_->window) impl_->before = front;
    const LONG_PTR style = GetWindowLongPtrW(impl_->window, GWL_EXSTYLE);
    SetWindowLongPtrW(impl_->window, GWL_EXSTYLE, style & ~static_cast<LONG_PTR>(WS_EX_NOACTIVATE));
    SetForegroundWindow(impl_->window);
    SetFocus(impl_->window);
}

//@own: the no-activate style again, and the front to the window that had it if it is still this one's
void OverlayHost::GiveFocusBack(bool inFront) {
    impl_->options.activates = false;
    SetWindowLongPtrW(impl_->window, GWL_EXSTYLE, GetWindowLongPtrW(impl_->window, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
    const HWND front = std::exchange(impl_->before, nullptr);
    if (inFront && front != nullptr && IsWindow(front) && GetForegroundWindow() == impl_->window) SetForegroundWindow(front);
}

//@own: the compositor's, in pixels; it goes with the frame's commit
void OverlayHost::SetEffect(Point pivot, double scaleX, double scaleY, double opacity, double blurRadius) {
    impl_->compositor->SetRootEffect(impl_->target, {pivot.x * impl_->scale, pivot.y * impl_->scale, scaleX, scaleY, opacity, blurRadius * impl_->scale}, nullptr);
}

//@own: the loop's end
void OverlayHost::Close() { PostMessageW(impl_->window, kCloseMessage, 0, 0); }

//@own: as a shortcut brings it
void OverlayHost::Bring(std::optional<Rect> beside) {
    if (impl_->closing) return;
    impl_->beside.reset();
    if (beside)
        impl_->beside = {static_cast<LONG>(std::lround(beside->x)), static_cast<LONG>(std::lround(beside->y)), static_cast<LONG>(std::lround(beside->x + beside->width)),
                         static_cast<LONG>(std::lround(beside->y + beside->height))};
    impl_->Summon();
}

//@own: from the frame's corner
std::optional<Rect> OverlayHost::Beside() const {
    if (!impl_->beside) return std::nullopt;
    const RECT &at = *impl_->beside, &frame = impl_->frame;
    const double scale = impl_->scale;
    return Rect{(at.left - frame.left) / scale, (at.top - frame.top) / scale, (at.right - at.left) / scale, (at.bottom - at.top) / scale};
}

//@own: a message to the overlay of a name, wherever it runs; a process that asks while it has the focus hands it on
bool OverlayHost::Summon(const std::wstring& name, int what) {
    const HWND window = FindWindowW(kClass, name.c_str());
    if (window == nullptr) return false;
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    AllowSetForegroundWindow(process);
    return PostMessageW(window, kSummonMessage, static_cast<WPARAM>(what), 0) != FALSE;
}

//@own: the end of the overlay of a name
bool OverlayHost::Dismiss(const std::wstring& name) {
    const HWND window = FindWindowW(kClass, name.c_str());
    return window != nullptr && PostMessageW(window, WM_CLOSE, 0, 0) != FALSE;
}

//@own: a press the system tells the overlay of a name nothing of, for the window that got it does not activate
bool OverlayHost::PressedOutside(const std::wstring& name) {
    const HWND window = FindWindowW(kClass, name.c_str());
    return window != nullptr && PostMessageW(window, kPressedMessage, 0, 0) != FALSE;
}

//@own: the messages, input before the frames it waits behind
int OverlayHost::Run(std::string* error) {
    Impl& impl = *impl_;
    impl.runs = true;
    if (!impl.waiting) impl.Queue();
    MSG message;
    while (!impl.closing) {
        if (!PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE | PM_QS_INPUT) && GetMessageW(&message, nullptr, 0, 0) <= 0) break;
        if (message.message == WM_QUIT) break;
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    impl.Appear(SW_HIDE);
    if (impl.failed && error != nullptr) *error = impl.failure;
    return impl.failed ? 1 : 0;
}

} // namespace Glassier::Platform
