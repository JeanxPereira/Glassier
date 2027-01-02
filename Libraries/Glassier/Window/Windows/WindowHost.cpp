#include <Glassier/Runtime/UnitCurve.h>
#include <Glassier/Window/WindowHost.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>

#include "Accessibility.h"
#include "DropTarget.h"
#include "EventLoop.h"
#include "Input.h"
#include "TouchInput.h"

#include <windows.h>
#include <windowsx.h>
#include <imm.h>
#include <dwmapi.h>
#include <dcomp.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cmath>
#include <cwchar>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <exception>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include <Glassier/Runtime/ScrollPhysics.h>
#include <Glassier/Material/ContinuousCorner.h>
#include <Glassier/Window/Compositor.h>
#include "Window/MonitorColor.h"
#include "Window/TouchpadInput.h"
#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Runtime/Timing.h>
#include <Glassier/Window/Frame.h>
#include <Glassier/Window/FrameKit.h>
#include <Glassier/Window/HitTest.h>
#include "Material/ImageOps.h"
#include "Window/FullScreen.h"
#include <Glassier/Window/FullScreenTransition.h>
#include <Glassier/Window/TitleBarMaterial.h>
#include <Glassier/Window/Metrics.h>
#include <Glassier/Window/Zoom.h>

namespace Glassier::Platform {

namespace {

constexpr const wchar_t* kMainClass = L"GlassierWindowHostMain";
constexpr const wchar_t* kShadowClass = L"GlassierWindowHostShadow";
constexpr const wchar_t* kOverlayClass = L"GlassierWindowHostOverlay";

//@own: the compositor's refresh period in counter ticks, 1/60 s when DWM does not say, kept within 1/240 s and 1/24 s
std::int64_t RefreshPeriodTicks() {
    LARGE_INTEGER frequency{};
    QueryPerformanceFrequency(&frequency);
    DWM_TIMING_INFO timing{};
    timing.cbSize = sizeof timing;
    std::int64_t period = frequency.QuadPart / 60;
    if (SUCCEEDED(DwmGetCompositionTimingInfo(nullptr, &timing)) && timing.qpcRefreshPeriod != 0) period = static_cast<std::int64_t>(timing.qpcRefreshPeriod);
    return std::clamp(period, frequency.QuadPart / 240, frequency.QuadPart / 24);
}

// The clock thread's floor between two frames: DCompositionWaitForCompositorClock can return at once (a display without a
// compositor clock, a virtual display, a failed wait), and the host would then draw as fast as it can, taking the GPU from the
// rest of the system. A frame is never asked for sooner than nine tenths of the refresh period after the one before.
class FrameFloor {
public:
    //@own: a high-resolution waitable timer for the short waits
    FrameFloor() : timer_(CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS)) {}
    //@own: the timer closed
    ~FrameFloor() {
        if (timer_ != nullptr) CloseHandle(timer_);
    }
    FrameFloor(const FrameFloor&) = delete;
    FrameFloor& operator=(const FrameFloor&) = delete;

    //@own: waits out what is left of the floor since the last frame, then marks this one
    void Wait() {
        LARGE_INTEGER now{}, frequency{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&frequency);
        if (++sinceRead_ >= 120 || period_ == 0) period_ = RefreshPeriodTicks(), sinceRead_ = 0;
        const std::int64_t floor = period_ * 9 / 10;
        const std::int64_t left = last_ + floor - now.QuadPart;
        if (last_ != 0 && left > 0) {
            if (timer_ != nullptr) {
                LARGE_INTEGER due{};
                due.QuadPart = -std::max<std::int64_t>(1, left * 10000000 / frequency.QuadPart); // relative, 100 ns units
                if (SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(timer_, 100);
            } else {
                Sleep(static_cast<DWORD>(std::max<std::int64_t>(1, left * 1000 / frequency.QuadPart)));
            }
            QueryPerformanceCounter(&now);
        }
        last_ = now.QuadPart;
    }

private:
    HANDLE timer_;
    std::int64_t last_ = 0, period_ = 0;
    int sinceRead_ = 0;
};

constexpr std::size_t kDragLevel = 14;   // a drag's picture: under the tool tips' level, over the menus'

// Posted to the main window to run one frame.
constexpr UINT kFrameMessage = WM_APP + 1;

// Posted to the main window to resize it to a body of WPARAM x LPARAM whole points.
constexpr UINT kResizeMessage = WM_APP + 2;

// Posted to the main window to grow to a body WPARAM whole points wide over kGrowSeconds; LPARAM 1 keeps its right edge, 0 its left.
constexpr UINT kGrowMessage = WM_APP + 11;
constexpr double kGrowSeconds = 0.25;   // the split view item's collapse (NSSplitView 0x18a5fd0b0)

// Sent to the main window to run one click of the zoom button on the thread of Run.
constexpr UINT kZoomMessage = WM_APP + 3;
//@own: posted to the main window to go to the tiling position WPARAM
constexpr UINT kTileMessage = WM_APP + 12;
// Posted to the main window when Perform has been given something to run.
constexpr UINT kPerformMessage = WM_APP + 13;
// What a screen reader asked for, and what is told to it (AccessibilityBridge::Run).
constexpr UINT kAccessibilityMessage = WM_APP + 14;
//@own: posted to the main window when a short wait for a frame is over
constexpr UINT kSoonMessage = WM_APP + 15;

// Posted to the main window to close it at once (close:), to close it as the close button does (performClose:), and to restore it (deminiaturize:).
constexpr UINT kCloseMessage = WM_APP + 4;
constexpr UINT kRequestCloseMessage = WM_APP + 5;
constexpr UINT kRestoreMessage = WM_APP + 6;

// Sent to the main window to toggle full screen on the thread of Run.
constexpr UINT kFullScreenMessage = WM_APP + 9;
// The colour of the window's monitor changed.
constexpr UINT kColorMessage = WM_APP + 10;

// The timer that asks for the next step of a zoom when the last one left the frame where it was.
constexpr UINT_PTR kZoomTimer = 1;

// The timer that shows the shadow window again once the system's restore animation is over.
constexpr UINT_PTR kRestoreTimer = 2;
// The frame a throttled backdrop of the tree asked for (Update::NextTime).
constexpr UINT_PTR kBackdropTimer = 3;
constexpr UINT_PTR kCaretTimer = 4;
constexpr UINT_PTR kPopupTimer = 5;
//@own: the timer of CallIn
constexpr UINT_PTR kCallTimer = 7;
constexpr UINT_PTR kTouchTimer = 9;
// The same as kAccessibilityMessage, a little later.
constexpr UINT_PTR kAccessibilityTimer = 8;
// A covered window that wants a frame looks again after this long whether it can be seen; one that is seen, no more often.
constexpr UINT_PTR kCoverTimer = 6;
constexpr UINT kCoverLookMs = 100;
constexpr UINT kPopupFadeMessage = WM_APP + 40;

//@own: how long the shadow window waits after a restore before it shows, in ms. The system animates the restore of a captioned window and gives no word of its end; measured with GlassierDemo --window-capture minimize-restore (75 Hz display), the animation's last changed desktop frame came 189 to 211 ms after the request, about 23 ms of which pass before the main window's WM_WINDOWPOSCHANGED starts this wait
constexpr UINT kRestoreAnimationMs = 220;

//@own: the main window's styles, Notes\Platform\DirectCompositionAlpha.md "What was built" and Notes\Platform\WindowPlacement.md
constexpr DWORD kMainStyle = WS_POPUP | WS_THICKFRAME | WS_SYSMENU | WS_MAXIMIZEBOX | WS_MINIMIZEBOX;

//@own: error text for a failure that has no result code
bool Fail(std::string* error, const char* what) {
    if (error != nullptr) *error = what;
    return false;
}

//@own: error text naming the failing call and its Win32 error
bool FailWin32(std::string* error, const char* call) {
    char text[160];
    std::snprintf(text, sizeof(text), "%s failed: GetLastError %lu", call, static_cast<unsigned long>(GetLastError()));
    if (error != nullptr) *error = text;
    return false;
}

//@own: the Zone of the window code as the Win32 hit-test code
LRESULT HitCode(Window::Zone zone) {
    switch (zone) {
    case Window::Zone::Transparent: return HTTRANSPARENT;
    case Window::Zone::Client: return HTCLIENT;
    case Window::Zone::Caption: return HTCAPTION;
    case Window::Zone::Left: return HTLEFT;
    case Window::Zone::Right: return HTRIGHT;
    case Window::Zone::Top: return HTTOP;
    case Window::Zone::Bottom: return HTBOTTOM;
    case Window::Zone::TopLeft: return HTTOPLEFT;
    case Window::Zone::TopRight: return HTTOPRIGHT;
    case Window::Zone::BottomLeft: return HTBOTTOMLEFT;
    case Window::Zone::BottomRight: return HTBOTTOMRIGHT;
    }
    return HTCLIENT;
}

//@own: the sizing direction of a resize hit-test code, 0 when it is not one
WPARAM SizingDirection(WPARAM hit) {
    switch (hit) {
    case HTLEFT: return WMSZ_LEFT;
    case HTRIGHT: return WMSZ_RIGHT;
    case HTTOP: return WMSZ_TOP;
    case HTTOPLEFT: return WMSZ_TOPLEFT;
    case HTTOPRIGHT: return WMSZ_TOPRIGHT;
    case HTBOTTOM: return WMSZ_BOTTOM;
    case HTBOTTOMLEFT: return WMSZ_BOTTOMLEFT;
    case HTBOTTOMRIGHT: return WMSZ_BOTTOMRIGHT;
    default: return 0;
    }
}

//@own: whether a hit-test code is one of the eight resize codes
bool IsResizeCode(LRESULT hit) {
    return SizingDirection(static_cast<WPARAM>(hit)) != 0;
}

//@own: a window rectangle as the zoom's frame
Rect FrameOf(const RECT& r) {
    return {static_cast<double>(r.left), static_cast<double>(r.top), static_cast<double>(r.right - r.left),
            static_cast<double>(r.bottom - r.top)};
}

//@own: the zoom's frame as a window rectangle
RECT RectOf(const Rect& f) {
    const LONG left = static_cast<LONG>(std::lround(f.x)), top = static_cast<LONG>(std::lround(f.y));
    return {left, top, left + static_cast<LONG>(std::lround(f.width)), top + static_cast<LONG>(std::lround(f.height))};
}

//@own: a window's frame as it is seen, without the invisible borders the system puts around another program's
RECT SeenFrame(HWND window) {
    RECT r{};
    if (FAILED(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r))) GetWindowRect(window, &r);
    return r;
}

// What fills the window manager's own list is not read: here every ordinary window of the monitor that can be sized.
//@own: the windows right behind one, front to back, that an arrangement may move
std::vector<HWND> WindowsBehind(HWND window, std::size_t count) {
    std::vector<HWND> found;
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    for (HWND w = GetWindow(window, GW_HWNDNEXT); w != nullptr && found.size() < count; w = GetWindow(w, GW_HWNDNEXT)) {
        const LONG_PTR style = GetWindowLongPtrW(w, GWL_STYLE), extended = GetWindowLongPtrW(w, GWL_EXSTYLE);
        if (!IsWindowVisible(w) || IsIconic(w) || (style & WS_THICKFRAME) == 0 || (extended & (WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST)) != 0) continue;
        DWORD cloaked = 0;
        DwmGetWindowAttribute(w, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
        if (cloaked == 0 && GetWindow(w, GW_OWNER) == nullptr && MonitorFromWindow(w, MONITOR_DEFAULTTONEAREST) == monitor) found.push_back(w);
    }
    return found;
}

//@own: whether the system asks for less motion (client area animations off); the Windows counterpart of Reduce Motion, which ends the zoom animation
bool ReduceMotion() {
    BOOL animations = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animations, 0);
    return animations == FALSE;
}

//@own: no rounded corners and no DWM border, Notes\Platform\DirectCompositionAlpha.md "What was built"
void NoRoundNoBorder(HWND hwnd) {
    const DWM_WINDOW_CORNER_PREFERENCE corner = DWMWCP_DONOTROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corner, sizeof corner);
    const COLORREF none = DWMWA_COLOR_NONE;
    DwmSetWindowAttribute(hwnd, DWMWA_BORDER_COLOR, &none, sizeof none);
}

// What may let something through does not cover: a layered or click-through window, one with a region, one without a redirection surface (its
// pixels carry an alpha). A window drawn through by other means (a terminal's blur behind) says so to nobody and is taken for opaque.
//@own: whether a window hides what is under it
bool Covers(HWND window) {
    if (!IsWindowVisible(window) || IsIconic(window)) return false;
    if ((GetWindowLongPtrW(window, GWL_EXSTYLE) & (WS_EX_TRANSPARENT | WS_EX_LAYERED | WS_EX_NOREDIRECTIONBITMAP)) != 0) return false;
    DWORD cloaked = 0;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    RECT region{};
    return cloaked == 0 && GetWindowRgnBox(window, &region) == ERROR;
}

// The windows over it are taken from its rectangle one by one, each without the corners the system rounds.
//@own: whether nothing of the window is on the screen: other windows cover all of it, or it is on another virtual desktop
bool Covered(HWND window) {
    DWORD cloaked = 0;
    DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof cloaked);
    if (cloaked != 0) return true;
    RECT own{};
    GetWindowRect(window, &own);
    const auto freed = [](HRGN region) { DeleteObject(region); };
    using Region = std::unique_ptr<std::remove_pointer_t<HRGN>, decltype(freed)>;
    const Region left(CreateRectRgnIndirect(&own), freed), part(CreateRectRgn(0, 0, 0, 0), freed);
    for (HWND over = GetWindow(window, GW_HWNDPREV); over != nullptr; over = GetWindow(over, GW_HWNDPREV)) {
        RECT r{}, both{};
        if (!Covers(over) || FAILED(DwmGetWindowAttribute(over, DWMWA_EXTENDED_FRAME_BOUNDS, &r, sizeof r)) || !IntersectRect(&both, &r, &own)) continue;
        const int corner = IsZoomed(over) ? 0 : MulDiv(8, static_cast<int>(GetDpiForWindow(over)), 96);
        SetRectRgn(part.get(), r.left + corner, r.top, r.right - corner, r.bottom);
        CombineRgn(left.get(), left.get(), part.get(), RGN_DIFF);
        SetRectRgn(part.get(), r.left, r.top + corner, r.right, r.bottom - corner);
        if (CombineRgn(left.get(), left.get(), part.get(), RGN_DIFF) == NULLREGION) return true;
    }
    return false;
}

} // namespace

struct WindowHost::Impl {
    HostCallbacks callbacks;
    HWND main = nullptr;
    HWND shadow = nullptr;
    std::unique_ptr<Compositor> compositor;
    std::unique_ptr<WindowColor> color;
    int mainTarget = -1, shadowTarget = -1;
    // The shadow layer depends on the appearance, the active state and the scale only: it is painted once per such change and
    // cut into pieces that are stretched to any size.
    struct ShadowKit {
        bool valid = false;
        bool onRenderer = false;                 // the renderer holds these pieces, for the snapshots
        double scale = 0.0;
        Window::NinePatch patch;
        double borderAlpha = 0.0, borderWidthPt = 0.0;   // the inner rim (ShadowImage)
        bool borderWhite = false;
        std::array<int, 9> ids{-1, -1, -1, -1, -1, -1, -1, -1, -1};
        std::array<Image, 9> kept;
    };
    std::array<ShadowKit, 2> kits;               // by the active state: both are kept, so a window that changes its state paints nothing
    // The body on the render tree (HostCallbacks::layers): one renderer and one piece of the body's size, fed the damage's bounds
    // through one tile.
    std::shared_ptr<GpuDevice> gpu;
    std::unique_ptr<WindowRenderer> renderer;
    bool owesWhole = false;                      // a frame was lost: the next one is handed over whole
    std::string lostFrame;                       // why the last one was
    double treeWhite = 1.0;                      // the standard white the body was last handed with
    int treeRimState = -2;                       // the state whose inner rim the body was last handed with, -1 none
    std::unique_ptr<GpuSurface> tile;
    int treePiece = -1;
    int treeWidth = 0, treeHeight = 0;
    double treeCornerScale = -1.0;               // the scale of the corner the renderer holds, 0 for none (full screen)
    Image treeCorner;
    double pendingDrawMs = 0.0, pendingHandOffMs = 0.0;
    int pendingDamagePx = 0;

    bool active = false;
    std::atomic<bool> frameWanted{false};        // a frame was asked for and none has been run since
    std::atomic<bool> messageOutstanding{false}; // the posted frame message is in the queue
    int presentedWidth = 0, presentedHeight = 0; // body size of the last frame flipped, pixels
    int preparedWidth = 0, preparedHeight = 0;   // body size of the last frame uploaded (flipped or not), pixels
    int pendingWidth = 0, pendingHeight = 0;     // body size of the uploaded frame that is not flipped yet
    bool pendingFlip = false, pendingHasShadow = false;
    bool drawsCovered = false;                   // SetDrawsCovered
    bool covered = false;                        // nothing of the window could be seen when it was last looked at
    double coverLooked = -1.0;                   // when that was
    int notifiedWidth = 0, notifiedHeight = 0;   // body size the caller was last told, pixels
    bool haveFirstFrame = false;
    LARGE_INTEGER firstCounter{};
    LARGE_INTEGER frequency{};
    bool trackingLeave = false;
    bool trackingBarLeave = false;               // the same over the title bar's empty part, which is not client
    TouchInput touch;
    std::unique_ptr<TouchpadInput> touchpad;      // the precision touchpad's pans (Platform/TouchpadInput.h); empty without Direct Manipulation
    unsigned pointerDown = 0;   // the buttons held, a bit each
    DropTarget* dropTarget = nullptr;
    std::unique_ptr<AccessibilityBridge> accessibility;   // once a screen reader has asked
    bool ole = false;
    bool optionDown = false;
    bool inFrame = false;
    bool preparedShadow = true;                  // the last frame uploaded carried a shadow
    Window::ZoomController zoom;                 // the zoom button's animation and state
    std::atomic<bool> zoomActive{false};         // zoom.Active(), readable from any thread
    std::atomic<bool> fullScreen{false};         // the style mask's full-screen bit, readable from any thread
    RECT fullScreenSavedFrame{};                 // the frame before full screen, the one the exit restores
    RECT fullScreenSavedNormal{};                // the restore rectangle of a maximized window that entered full screen
    bool fullScreenSavedMaximized = false;
    bool titleBarShown = false;                  // in full screen, whether the companion title bar is down
    Window::TitlebarToolbar toolbar;             // where the traffic lights are hit
    bool fixedSize = false;                      // no edge sizes it (SetFixedSize)
    HWND overlay = nullptr;                      // the full-screen transition's overlay over the monitor, made on first use
    int overlayTarget = -1;
    RECT overlayRect{};
    std::optional<Window::FullScreenTransition> transition;
    double transitionStart = 0.0;
    double transitionScale = 1.0;
    int beforePiece = -1, afterPiece = -1;
    double transitionBeforeRadius = 0.0;         // the before snapshot's clip radius in points, the window's on exit
    bool enteringMaximized = false;              // the zoom is putting the window into the maximized state: the shadow is already gone
    bool keepFrame = false;                      // a state change in place: the frame on the screen stays, nothing is painted for the sizes the system passes through
    bool enterPending = false;                   // the last frame of a zoom in is on its way to the screen; the maximized state follows it
    std::atomic<bool> zoomAnimated{true};        // false: a zoom changes the frame at once
    bool inSizeMove = false;                     // the system's size or move loop runs
    bool clockedFlip = false;                    // PrepareBeforeSizing waited for the compositor clock: the size change commits at once
    bool placingTogether = false;                // PlaceTogether's own positioning of both windows runs
    bool atClock = false;                        // the caller has just waited for the compositor's frame (MoveAndFlip)
    RECT normalRect{};                           // the window outside the maximized state, screen pixels
    SIZE workspaceOffset{};                      // the window rectangle minus WINDOWPLACEMENT::rcNormalPosition, measured while the window is normal
    double lastStepSeconds = 0.0;                // the clock of the last zoom step, for the interval timing
    std::atomic<int> presentedWidthAtomic{0}, presentedHeightAtomic{0};
    std::unique_ptr<Window::WindowStateMachine> states; // the window's state, notifications and the effects the host carries out
    Window::TransformAnimation transform;               // the order-in or order-out transform
    bool transformClockPending = false;                 // an order-in whose first frame is not on the screen yet: its clock starts when it is
    std::uint64_t transformId = 0;
    std::atomic<bool> transformActive{false};
    std::atomic<bool> transformsAnimated{true};         // false: the window is ordered in and out without the transform, as with Reduce Motion
    std::atomic<bool> miniaturizedFlag{false}, orderedInFlag{false}, closedFlag{false};
    std::function<void(const AnimationTrace&)> animationTrace;
    std::function<void(const SnapshotTrace&)> snapshotTrace;
    std::atomic<std::uint64_t> framesPresented{0};
    int exitCode = 0;
    bool gone = false;   // the main window was destroyed
    std::shared_ptr<char> life = std::make_shared<char>();   // what a loop of the system's outlives the host by
    std::function<void(const FrameTrace&)> trace; // verification: one call per frame handed over
    RECT intended{};                              // the last rectangle the main window was asked to have
    double pendingWorkMs = 0.0;                   // the work of the uploaded frame that is not flipped yet
    bool framing = false;                         // a frame is being prepared (Frame), which may flip it before it returns
    std::chrono::steady_clock::time_point frameStarted; // when that frame began
    int pendingShadowW = 0, pendingShadowH = 0;   // the shadow image size of that frame, 0 without shadow
    std::int64_t lastFlipCounter = 0;             // QueryPerformanceCounter as the last frame was handed to the compositor
    std::int64_t lastFrameCounter = 0;            // and as that frame began
    std::atomic<bool> clockTicked{false};         // the clock thread posted the frame message: a compositor frame has begun
    bool lastFlipTaken = false;                   // the hand-over was waited for: the compositor has the frame
    // A frame asked for in the compositor frame that already took one waits for the next compositor frame on this thread, which
    // then posts the frame message; the thread of Run stays free for the size changes and the input meanwhile.
    std::thread clockThread;
    HANDLE soonTimer = nullptr, soonWait = nullptr;   // RequestFrameIn's for a short wait
    std::mutex clockMutex;
    std::condition_variable clockSignal;
    bool clockArmed = false, clockStop = false;
    bool restoring = false;                       // the system's restore animation runs: the shadow window, which it does not animate, waits
    double restoreEndsAt = 0.0;                   // NowSeconds when it is over

    //@own: device pixels per point of the main window, O6
    double ScaleOfWindow() const {
        const UINT dpi = main != nullptr ? GetDpiForWindow(main) : 0;
        return (dpi != 0 ? dpi : 96) / 96.0;
    }

    //@own: the main window's client size in pixels
    SIZE ClientSize() const {
        RECT client{};
        GetClientRect(main, &client);
        return {client.right - client.left, client.bottom - client.top};
    }

    //@own: the body size in points
    Size BodyPoints() const {
        const SIZE client = ClientSize();
        const double scale = ScaleOfWindow();
        return {client.cx / scale, client.cy / scale};
    }

    //@own: the shadow margins of the main window's scale, in whole pixels
    RECT MarginsPx() const {
        const Margins m = Window::ShadowMargins(ScaleOfWindow());
        return {static_cast<LONG>(m.left), static_cast<LONG>(m.top), static_cast<LONG>(m.right), static_cast<LONG>(m.bottom)};
    }

    //@own: the shadow window around a body rectangle, Notes\Platform\WindowPlacement.md option B
    void PlaceShadow(const RECT& r) {
        const RECT m = MarginsPx();
        SetWindowPos(shadow, main, r.left - m.left, r.top - m.top, (r.right - r.left) + m.left + m.right,
                     (r.bottom - r.top) + m.top + m.bottom, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }

    //@own: a move or a size change of the main window while its shadow shows is taken over and made for both windows in one positioning (DeferWindowPos), so the compositor gets the two new rectangles together; placed one after the other, a frame could show the window at its new place or size and its shadow at the old one. True when it was taken over: the change asked for is then removed from `pos`
    bool PlaceTogether(WINDOWPOS* pos) {
        if (placingTogether || shadow == nullptr || !IsWindowVisible(shadow) || !ShadowWanted()) return false;
        if ((pos->flags & (SWP_SHOWWINDOW | SWP_HIDEWINDOW)) != 0) return false;
        RECT now{};
        GetWindowRect(main, &now);
        RECT next = now;
        if ((pos->flags & SWP_NOMOVE) == 0) OffsetRect(&next, pos->x - now.left, pos->y - now.top);
        if ((pos->flags & SWP_NOSIZE) == 0) {
            next.right = next.left + pos->cx;
            next.bottom = next.top + pos->cy;
        }
        if (EqualRect(&next, &now) || next.right <= next.left || next.bottom <= next.top) return false;
        const UINT flags = pos->flags;
        pos->flags |= SWP_NOMOVE | SWP_NOSIZE;
        const RECT m = MarginsPx();
        // The two rectangles reach the compositor one after the other; made at the start of its frame they reach the same frame.
        // A size change has waited already (PrepareBeforeSizing, MoveAndFlip); a move alone waits here.
        const bool moveOnly = (next.right - next.left) == (now.right - now.left) && (next.bottom - next.top) == (now.bottom - now.top);
        if (moveOnly && !atClock && compositor) compositor->WaitForClock();
        placingTogether = true;
        HDWP positions = BeginDeferWindowPos(2);
        if (positions != nullptr) {
            positions = DeferWindowPos(positions, main, nullptr, next.left, next.top, next.right - next.left, next.bottom - next.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
        if (positions != nullptr) {
            positions = DeferWindowPos(positions, shadow, main, next.left - m.left, next.top - m.top, (next.right - next.left) + m.left + m.right,
                                       (next.bottom - next.top) + m.top + m.bottom, SWP_NOACTIVATE);
        }
        const bool placed = positions != nullptr && EndDeferWindowPos(positions) != FALSE;
        placingTogether = false;
        if (!placed) pos->flags = flags; // the change goes on alone, as before
        return placed;
    }

    //@own: whether the shadow window shows. Windows draws a maximized window's shadow over the taskbar and the neighbouring monitors, where macOS's zoomed window spills it only over the system's own bars, so the shadow is hidden (not painted, not presented) while the window is in the maximized state, and also while a zoom is putting it there
    bool ShadowWanted() const {
        return !enteringMaximized && !::IsZoomed(main) && !fullScreen;
    }

    //@own: the shadow window follows the main window, Notes\Platform\WindowPlacement.md option B; it stays hidden while its last image is not the current shadow
    void SyncShadow(bool forceVisible) {
        if (shadow == nullptr || main == nullptr) return;
        if (IsIconic(main) || restoring || (!forceVisible && !IsWindowVisible(main)) || !ShadowWanted() || !preparedShadow) {
            ShowWindow(shadow, SW_HIDE);
            return;
        }
        RECT r{};
        GetWindowRect(main, &r);
        PlaceShadow(r);
    }

    //@own: a piece of the compositor takes the pixels of an image, created on first use and left alone when the pixels did not change
    bool SetPiece(int* id, Image* kept, const Image& image, std::string* error) {
        if (image.width == 0 || image.height == 0) return true;
        // Bit for bit: a piece whose bits are the same needs no upload.
        if (*id >= 0 && kept->width == image.width && kept->height == image.height && kept->rgba.size() == image.rgba.size() &&
            std::memcmp(kept->rgba.data(), image.rgba.data(), image.rgba.size() * sizeof(float)) == 0)
            return true;
        Timing::Scope timing("piece.upload");
        if (*id < 0) {
            *id = compositor->AddPiece(image, error);
            if (*id < 0) return false;
        } else if (!compositor->UpdatePiece(*id, image, error)) {
            return false;
        }
        // Kept in the storage it holds, grown half as much again when it must grow (a content the size of the body takes a new
        // size at every step of a zoom): the copy below writes every value.
        if (kept->rgba.capacity() < image.rgba.size()) kept->Reshape(image.width, image.height);
        *kept = image;
        return true;
    }

    //@own: the window's monitor is one of another colour, or its colour changed: every piece is handed over again at its white
    void TakeColor(bool another) {
        if (!another) return;
        compositor->SetWhite(color->Get().white);
        for (ShadowKit& kit : kits) {
            kit.valid = false;
            for (Image& kept : kit.kept) kept = {};
        }
        RequestFrame();
        std::string error;
        for (std::size_t level = 0; level < popups.size(); ++level)
            if (popups[level]->request && !UpdatePopup(level, &error)) LoseFrame("popup: " + error);
    }

    //@own: the pieces of the state the window is not in, built while nothing moves so that a change of state paints nothing
    void PrepareOtherState() {
        std::string error;
        if (!ShadowWanted() || zoom.Active() || inFrame) return;
        if (!EnsureKit(!active, &error) || !EnsureRendererShadow(active, &error) || !EnsureRendererShadow(!active, &error)) LoseFrame("shadow: " + error);
    }

    //@own: a state's shadow pieces given to the renderer, which composes the window over them for a full-screen snapshot; done while nothing moves, so that a toggle uploads nothing
    bool EnsureRendererShadow(bool forActive, std::string* error) {
        ShadowKit& kit = kits[forActive ? 1 : 0];
        if (kit.onRenderer || !kit.valid || !renderer) return true;
        Timing::Scope timing("kit.renderer");
        const RECT m = MarginsPx();
        if (!renderer->SetShadow(forActive ? 1 : 0, kit.patch, {m.left, m.top, m.right, m.bottom}, error)) return false;
        if (kit.borderWidthPt > 0.0) {
            const Image border = Material::CornerBorderImage(kit.scale, kit.borderWidthPt);
            renderer->SetBorder(forActive ? 1 : 0, &border, kit.borderAlpha, kit.borderWhite);
        } else {
            renderer->SetBorder(forActive ? 1 : 0, nullptr, 0.0, false);
        }
        kit.onRenderer = true;
        return true;
    }

    //@own: the shadow pieces for the active state and scale the windows have now, painted once at a size that holds every piece
    bool EnsureKit(bool forActive, std::string* error) {
        const double scale = ScaleOfWindow();
        ShadowKit& kit = kits[forActive ? 1 : 0];
        if (kit.valid && kit.scale == scale) return true;
        Timing::Scope timing("kit.build");
        FrameRequest request{};
        request.bodyWidthPx = static_cast<int>(std::ceil(420.0 * scale));
        request.bodyHeightPx = request.bodyWidthPx;
        request.scale = scale;
        request.active = forActive;
        request.timeSeconds = 0.0;
        ShadowImage image = callbacks.shadow(request);
        if (image.shadow.width == 0) {
            *error = "no shadow was painted for the reference frame of the shadow pieces";
            return false;
        }
        Window::CutBodyOutOfShadow(image.shadow, request.bodyWidthPx, request.bodyHeightPx, scale, image.marginPx);
        Window::NinePatch patch;
        if (!Window::MakeShadowPatch(image.shadow, &patch, error)) return false;
        for (std::size_t i = 0; i < patch.pieces.size(); ++i) {
            if (!SetPiece(&kit.ids[i], &kit.kept[i], patch.pieces[i], error)) return false;
        }
        kit.patch = std::move(patch);
        kit.borderAlpha = image.borderAlpha, kit.borderWidthPt = image.borderWidthPt, kit.borderWhite = image.borderWhite;
        kit.onRenderer = false;
        kit.valid = true;
        kit.scale = scale;
        return true;
    }

    //@own: the body for `request` drawn on the tree and its damage handed to the body's piece: a new size takes a new destination and a new piece, drawn and handed over whole; an unchanged tree hands over nothing
    bool PlaceTree(const FrameRequest& request, SIZE body, std::string* error) {
        if (!renderer) {
            renderer = WindowRenderer::Create(gpu, error);
            if (!renderer) return false;
            tile = GpuSurface::Create(gpu, WindowRenderer::kTileWidth, WindowRenderer::kTileHeight, error);
            if (!tile) return false;
        }
        if (treeWidth != body.cx || treeHeight != body.cy) {
            if (!renderer->Resize(body.cx, body.cy, error)) return false;
            if (treePiece < 0) treePiece = compositor->AddPiece(body.cx, body.cy, error);
            else if (!compositor->SizePiece(treePiece, body.cx, body.cy, error)) return false;
            if (treePiece < 0) return false;
            treeWidth = body.cx, treeHeight = body.cy;
        }
        renderer->SetDeviceScale(request.scale);
        const double corner = request.fullScreen ? 0.0 : request.scale;
        bool whole = std::exchange(owesWhole, false);
        if (treeCornerScale != corner) {
            if (corner > 0.0) treeCorner = Material::CornerMaskImage(corner);
            renderer->SetCorner(corner > 0.0 ? &treeCorner : nullptr, corner > 0.0 ? (treeCorner.width - 1) / 2 : 0);
            treeCornerScale = corner;
            whole = true;
        }
        // The inner rim of the window's state is drawn over the window by the hand-off: its pieces on the renderer first, and the whole
        // window handed again when the rim it shows changes.
        const int rimState = ShadowWanted() && !request.fullScreen ? (request.active ? 1 : 0) : -1;
        if (rimState >= 0 && !kits[static_cast<std::size_t>(rimState)].onRenderer) {
            if (!EnsureKit(request.active, error) || !EnsureRendererShadow(request.active, error)) return false;
            whole = true;
        }
        if (rimState != treeRimState) {
            renderer->SetActiveState(rimState);
            treeRimState = rimState;
            whole = true;
        }
        if (treeWhite != color->Get().white) treeWhite = color->Get().white, whole = true;
        {
            Timing::Scope timing("tree.layers");
            if (!callbacks.layers(request, *renderer, error)) return false;
        }
        // The update's time is the machine's (CACurrentMediaTime), not the host's since its first frame: a backdrop never captured has 0 for
        // its last capture, and must be past its interval.
        const double drawTime = MachineSeconds();
        const auto drawStarted = std::chrono::steady_clock::now();
        WindowRenderer::Drawn drawn;
        {
            Timing::Scope timing("tree.draw");
            if (!renderer->Draw(drawTime, &drawn, error)) return false;
        }
        const auto handOffStarted = std::chrono::steady_clock::now();
        Render::Bounds damage = whole ? Render::Bounds{0, 0, body.cx, body.cy} : drawn.drew ? drawn.presented : Render::Bounds{};
        const int x0 = std::clamp(damage.x, 0, static_cast<int>(body.cx)), y0 = std::clamp(damage.y, 0, static_cast<int>(body.cy));
        const int x1 = std::clamp(damage.x + std::max(damage.w, 0), 0, static_cast<int>(body.cx)), y1 = std::clamp(damage.y + std::max(damage.h, 0), 0, static_cast<int>(body.cy));
        {
            Timing::Scope timing("tree.handOff");
            if (x1 > x0 && y1 > y0 &&
                !compositor->UpdatePieceTiled(treePiece, x0, y0, x1 - x0, y1 - y0, *tile,
                                              [&](int x, int y, int w, int h) { return renderer->HandOff({x, y, w, h}, *tile, error); }, error))
                return false;
        }
        pendingDrawMs = std::chrono::duration<double, std::milli>(handOffStarted - drawStarted).count();
        pendingHandOffMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - handOffStarted).count();
        pendingDamagePx = std::max(0, x1 - x0) * std::max(0, y1 - y0);
        if (Timing::Enabled()) Timing::Record("tree.damage (px)", pendingDamagePx); // pixels in the table's columns
        // A throttled backdrop wants a frame at a time of its own (Update::NextTime): the window sleeps until then.
        if (std::isfinite(drawn.nextTime)) {
            const double wait = std::clamp(std::ceil((drawn.nextTime - MachineSeconds()) * 1000.0), 1.0, 60000.0);
            SetTimer(main, kBackdropTimer, static_cast<UINT>(wait), nullptr);
        } else {
            KillTimer(main, kBackdropTimer);
        }
        return compositor->Place(mainTarget, {{treePiece, 0, 0, static_cast<int>(body.cx), static_cast<int>(body.cy)}}, error);
    }

    //@own: the machine's time in seconds, the performance counter's
    static double MachineSeconds() {
        LARGE_INTEGER now{}, rate{};
        QueryPerformanceCounter(&now);
        QueryPerformanceFrequency(&rate);
        return static_cast<double>(now.QuadPart) / static_cast<double>(rate.QuadPart);
    }

    //@own: the body on the tree as an image: the destination read back, the window's corner applied as the hand-off applies it
    bool TreeBody(Image& out, std::string* error) {
        if (!renderer || !renderer->ReadBack(out, error)) return false;
        if (treeCornerScale <= 0.0) return true;
        std::vector<float> coverage(static_cast<std::size_t>(out.width));
        for (int y = 0; y < out.height; ++y) {
            Material::BodyMaskRow(out.width, out.height, treeCornerScale, y, coverage.data());
            float* p = out.Pixel(0, y);
            for (int x = 0; x < out.width; ++x, p += 4)
                for (int c = 0; c < 4; ++c) p[c] *= coverage[static_cast<std::size_t>(x)];
        }
        return true;
    }

    //@own: the tiles of the shadow window for a body of `body` pixels
    bool PlaceShadowTiles(SIZE body, std::string* error) {
        const RECT m = MarginsPx();
        const int w = body.cx + m.left + m.right, h = body.cy + m.top + m.bottom;
        std::vector<PlacedPiece> placed;
        for (const Window::KitTile& tile : Window::LayoutNinePatch(kits[active ? 1 : 0].patch, w, h)) {
            placed.push_back({kits[active ? 1 : 0].ids[static_cast<std::size_t>(tile.piece)], tile.x, tile.y, tile.width, tile.height});
        }
        if (placed.empty()) {
            *error = "the shadow is smaller than the pieces of its frame";
            return false;
        }
        return compositor->Place(shadowTarget, placed, error);
    }

    //@own: file drags from other programs, when the caller takes them (OLE on this thread for RegisterDragDrop)
    void BeginDrops() {
        if ((!callbacks.drop && !callbacks.transfer) || FAILED(OleInitialize(nullptr))) return;
        ole = true;
        dropTarget = new DropTarget([this](DropPhase phase, POINTL at, const Runtime::Transfer& carried, Runtime::KeyModifiers held) -> DWORD {
            POINT point{at.x, at.y};
            ScreenToClient(main, &point);
            const double scale = ScaleOfWindow();
            const Point where{point.x / scale, point.y / scale};
            RequestFrame();
            const Runtime::DropOperation taken = callbacks.transfer ? callbacks.transfer(phase, where, carried) : Runtime::DropOperation::None;
            if (taken != Runtime::DropOperation::None) return taken == Runtime::DropOperation::Move ? DROPEFFECT_MOVE : DROPEFFECT_COPY;
            return callbacks.drop && !carried.files.empty() && callbacks.drop(phase, where, carried.files, held) ? DROPEFFECT_LINK : DROPEFFECT_NONE;
        });
        if (FAILED(RegisterDragDrop(main, dropTarget))) dropTarget->Release(), dropTarget = nullptr;
    }

    //@own: a screen reader's question, or another's; the bridge is made with the first
    std::optional<LRESULT> Accessible(WPARAM wp, LPARAM lp) {
        if (!AccessibilityBridge::Asks(lp) || !callbacks.accessibility) return std::nullopt;
        if (!accessibility) {
            AccessibilityBridge::Window window;
            window.handle = main, window.tree = callbacks.accessibility, window.perform = callbacks.acts, window.acted = [this] { RequestFrame(); };
            window.scale = [this] { return ScaleOfWindow(); }, window.message = kAccessibilityMessage, window.timer = kAccessibilityTimer;
            accessibility = std::make_unique<AccessibilityBridge>(std::move(window));
        }
        return accessibility->Answer(wp, lp);
    }

    //@own: the drop target taken off the window before it goes
    void EndDrops() {
        if (dropTarget != nullptr) RevokeDragDrop(main), dropTarget->Release(), dropTarget = nullptr;
        if (std::exchange(ole, false)) OleUninitialize();
    }

    // The window goes on showing the last frame it has, whole, and the next one asked for is drawn anew. One that never showed anything, or
    // whose device is gone, has nothing to go on with.
    //@own: a frame that could not be drawn, told once for each reason
    void LoseFrame(const std::string& what) {
        if (framesPresented.load() == 0 || gpu->Lost()) {
            FailFrame(gpu->Lost() ? "the graphics device was lost: " + what : what);
            return;
        }
        if (renderer) renderer->Invalidate();
        owesWhole = true;
        if (what == lostFrame) return;
        lostFrame = what;
        std::fprintf(stderr, "WindowHost: a frame was not drawn: %s\n", what.c_str());
        if (callbacks.frameLost) callbacks.frameLost(what);
    }

    //@own: a failed call names itself, ends the run with exit code 1 and closes the window
    void FailFrame(const std::string& what) {
        std::fprintf(stderr, "WindowHost: %s\n", what.c_str());
        exitCode = 1;
        DestroyWindow(main);
    }

    //@own: frame request, safe from any thread; requests coalesce into one posted message
    void RequestFrame() {
        if (main == nullptr) return;
        frameWanted = true;
        PostFrameMessage();
    }

    //@own: the frame message is posted once until it is dispatched
    void PostFrameMessage() {
        if (!messageOutstanding.exchange(true) && !PostMessageW(main, kFrameMessage, 0, 0)) messageOutstanding = false;
    }

    //@own: tell the caller a body size in pixels at the window's scale, once per size
    void NotifySize(SIZE body, bool force) {
        if (!compositor || !callbacks.resized) return;
        if (!force && body.cx == notifiedWidth && body.cy == notifiedHeight) return;
        notifiedWidth = body.cx;
        notifiedHeight = body.cy;
        const double scale = ScaleOfWindow();
        callbacks.resized({body.cx / scale, body.cy / scale}, scale);
    }

    //@own: the window has a size (or a scale); the caller is told and a frame is asked for unless a frame of this size is already prepared
    void NotifyResized(bool force) {
        const SIZE client = ClientSize();
        NotifySize(client, force);
        if (force || client.cx != preparedWidth || client.cy != preparedHeight || preparedShadow != ShadowWanted()) RequestFrame();
    }

    // What it shows stands: when it is seen again the picture is at most one look old.
    //@own: whether a frame asked for is left undrawn because nobody can see it; the window then looks again by its timer
    bool RestsCovered(SIZE body) {
        if (drawsCovered || trace || !haveFirstFrame || body.cx != preparedWidth || body.cy != preparedHeight) return false;
        if (const double now = NowSeconds(); coverLooked < 0.0 || now - coverLooked >= kCoverLookMs / 1000.0) covered = Covered(main), coverLooked = now;
        if (covered) SetTimer(main, kCoverTimer, kCoverLookMs, nullptr);
        return covered;
    }

    //@own: the posted message: first the flip of a frame that was uploaded before a size was applied, then a requested frame
    void OnFrame() {
        messageOutstanding = false;
        if (restoring && NowSeconds() >= restoreEndsAt) EndRestore();
        if (pendingFlip && !inFrame) FlipPending();
        if (enterPending && !pendingFlip && !inFrame) FinishEnter();
        if (zoom.Active() && !inFrame) StepZoom();
        if (grow && !inFrame) StepGrow();
        if (tiling && !inFrame) StepTile();
        if (transform.Running() && !inFrame) StepTransform();
        if (transition && !inFrame) StepTransition();
        // The window is cloaked behind the full-screen transition's overlay until its last step: a frame asked for meanwhile (the
        // traffic lights' change, the content's own motion) is painted after it, not in between its steps, where a glass frame of
        // the monitor's size (5 to 13 ms) cost the transition a refresh.
        if (transition) return;
        if (!frameWanted.load()) return;
        // The clock thread's own message is the next compositor frame, whatever the blank's estimate says of a time this close to it.
        if (!clockTicked.exchange(false) && FlippedThisCompositorFrame()) {
            PostFrameAtNextCompositorFrame();
            return;
        }
        frameWanted = false;
        if (!compositor || IsIconic(main) || !IsWindowVisible(main) || !callbacks.layers || inFrame) return;
        const SIZE client = ClientSize();
        // A restore from the minimized state passes through the minimized rectangle with the window no longer iconic; the size message that ends it asks for the frame.
        const Size minimum = Window::MinBodySize();
        if (client.cx < Window::CeilToInt(minimum.width * ScaleOfWindow()) || client.cy < Window::CeilToInt(minimum.height * ScaleOfWindow())) return;
        if (RestsCovered(client)) return;
        RECT rect{};
        GetWindowRect(main, &rect);
        if (!Frame(client, rect, false)) return;
        const SIZE now = ClientSize();
        if (now.cx != client.cx || now.cy != client.cy) RequestFrame();
        PrepareOtherState();
    }

    //@own: one frame of a body of `body` pixels for a main window at `mainRect`, flipped now or left uploaded for FlipPending; a size change that lands while the frame runs (DXGI may dispatch sent messages inside Present or ResizeBuffers) is left to the next frame
    bool Frame(SIZE body, const RECT& mainRect, bool deferFlip) {
        frameWanted = false;
        if (body.cx <= 0 || body.cy <= 0 || !callbacks.layers) return true;
        Timing::Scope timing("frame.total");
        Timing::TakeBlocked();
        const auto started = std::chrono::steady_clock::now();
        inFrame = true;
        framing = true;
        frameStarted = started;
        const bool ok = RunFrame(body, mainRect, deferFlip);
        framing = false;
        inFrame = false;
        if (Timing::Enabled()) {
            const double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            Timing::Record("frame.work", elapsed - Timing::TakeBlocked()); // the frame without its waits for the display
        }
        if (trace) {
            const double elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            pendingWorkMs = elapsed;
        }
        return ok;
    }

    //@own: the frame itself, O22: the layers brought to the request's state with an explicit time, the damage drawn and handed over, the shadow's tiles placed, then commit (or leave the placement uncommitted for FlipPending)
    bool RunFrame(SIZE body, const RECT& mainRect, bool deferFlip) {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        if (!haveFirstFrame) {
            haveFirstFrame = true;
            firstCounter = now;
        }
        lastFrameCounter = now.QuadPart;
        std::string error;
        const bool hasShadow = ShadowWanted();
        if (hasShadow && !EnsureKit(active, &error)) {
            LoseFrame("shadow: " + error);
            return false;
        }
        const double scale = ScaleOfWindow();
        FrameRequest request{};
        request.bodyWidthPx = body.cx;
        request.bodyHeightPx = body.cy;
        request.scale = scale;
        request.active = active;
        request.fullScreen = fullScreen;
        request.titleBarShown = titleBarShown;
        request.timeSeconds = static_cast<double>(now.QuadPart - firstCounter.QuadPart) / static_cast<double>(frequency.QuadPart);
        // A path the render port has not read throws, naming itself; it must not leave the window procedure.
        bool bodyPlaced = false;
        try {
            bodyPlaced = PlaceTree(request, body, &error);
        } catch (const std::exception& e) {
            error = e.what();
        }
        if (!bodyPlaced) {
            LoseFrame("body: " + error);
            return false;
        }
        if (hasShadow) {
            Timing::Scope timing("shadow.place");
            if (!PlaceShadowTiles(body, &error)) {
                FailFrame("shadow: " + error);
                return false;
            }
        }
        preparedWidth = body.cx;
        preparedHeight = body.cy;
        preparedShadow = hasShadow;
        pendingWidth = body.cx;
        pendingHeight = body.cy;
        pendingHasShadow = hasShadow;
        const RECT m = MarginsPx();
        pendingShadowW = hasShadow ? body.cx + m.left + m.right : 0;
        pendingShadowH = hasShadow ? body.cy + m.top + m.bottom : 0;
        pendingFlip = true;
        // A deferred flip leaves the shadow window as it is: the geometry change that follows hides it (SyncShadow), and so does
        // the flip, so it goes away in the compositor frame that takes the frame painted without it, not in the one before.
        if (deferFlip) return true;
        // Both windows hold their tiles: the shadow window takes its place and one commit shows both (after the restore's
        // animation, EndRestore).
        if (hasShadow && !restoring) {
            PlaceShadow(mainRect);
        } else if (!hasShadow) {
            ShowWindow(shadow, SW_HIDE);
        }
        FlipPending();
        return true;
    }

    //@own: verification, the state of both windows as one frame is handed over
    void EmitTrace(double workMs, double commitMs) {
        FrameTrace t;
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        t.counter = counter.QuadPart;
        RECT r{};
        t.intended = {intended.left, intended.top, intended.right, intended.bottom};
        GetWindowRect(main, &r);
        t.main = {r.left, r.top, r.right, r.bottom};
        GetWindowRect(shadow, &r);
        t.shadow = {r.left, r.top, r.right, r.bottom};
        t.shadowVisible = IsWindowVisible(shadow) != FALSE;
        t.active = active;
        t.bodyWidthPx = pendingWidth;
        t.bodyHeightPx = pendingHeight;
        t.shadowWidthPx = pendingShadowW;
        t.shadowHeightPx = pendingShadowH;
        t.workMs = workMs;
        t.commitMs = commitMs;
        t.drawMs = pendingDrawMs, t.handOffMs = pendingHandOffMs, t.damagePx = pendingDamagePx;
        trace(t);
    }

    // A live resize hands a frame over in every compositor frame from WM_WINDOWPOSCHANGED, and a running animation asks for a frame of
    // its own after each. That frame, painted at once, cannot reach the screen before the next compositor frame, where the next size's
    // frame (painted with the same clock) goes; it only took the thread of Run from the size change waiting, so each size was shown
    // one compositor frame in two (measured, GlassierDemo --liquid-glass --window-capture resize: 417 hand-overs for 200 sizes,
    // desktop frames 26.7 ms apart; with the card's peek off, 200 hand-overs and 13.3 ms). So a frame asked for in the compositor
    // frame that took the last hand-over is run at the start of the next one, unless a size change's frame takes its place.
    //@own: whether the last frame was handed to the compositor after the last vertical blank (DwmGetCompositionTimingInfo), else within the floor's time
    bool FlippedThisCompositorFrame() const {
        if (lastFlipCounter == 0) return false;
        DWM_TIMING_INFO timing{};
        timing.cbSize = sizeof timing;
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        // A frame the compositor has taken up, begun a refresh ago, is behind: the next one goes to the next compositor frame. The wait
        // for it ends close to the vertical blank, on either side of it; asked of the blank alone, a wait that ended just before it
        // cost a whole refresh more, frame after frame (measured: the settings window's first 35 frames 26.7 ms apart at 75 Hz).
        if (lastFlipTaken && now.QuadPart - lastFrameCounter >= RefreshPeriodTicks() * 9 / 10) return false;
        // Without DWM's timing the last flip is too recent while less than nine tenths of a refresh period has passed: the frame
        // waits for the clock thread's floor instead of running at once, frame after frame (FrameFloor).
        if (FAILED(DwmGetCompositionTimingInfo(nullptr, &timing)) || timing.qpcRefreshPeriod == 0)
            return now.QuadPart - lastFlipCounter < RefreshPeriodTicks() * 9 / 10;
        const auto period = static_cast<std::int64_t>(timing.qpcRefreshPeriod);
        const std::int64_t sinceBlank = ((now.QuadPart - static_cast<std::int64_t>(timing.qpcVBlank)) % period + period) % period;
        return lastFlipCounter >= now.QuadPart - sinceBlank;
    }

    //@own: the frame message posted by the clock thread once the next compositor frame begins (DCompositionWaitForCompositorClock, 100 ms at most)
    void PostFrameAtNextCompositorFrame() {
        std::lock_guard<std::mutex> lock(clockMutex);
        clockArmed = true;
        if (!clockThread.joinable()) {
            clockThread = std::thread([this] {
                FrameFloor floor;
                std::unique_lock<std::mutex> held(clockMutex);
                for (;;) {
                    clockSignal.wait(held, [this] { return clockArmed || clockStop; });
                    if (clockStop) return;
                    clockArmed = false;
                    held.unlock();
                    DCompositionWaitForCompositorClock(0, nullptr, 100);
                    floor.Wait();
                    clockTicked = true;
                    PostFrameMessage();
                    held.lock();
                }
            });
        }
        clockSignal.notify_one();
    }

    //@own: no callback of the timer runs once this returns
    void StopSoonTimer() {
        if (soonWait != nullptr) UnregisterWaitEx(std::exchange(soonWait, nullptr), INVALID_HANDLE_VALUE);
        if (soonTimer != nullptr) CloseHandle(std::exchange(soonTimer, nullptr));
    }

    //@own: the clock thread ends before the windows go
    void StopClockThread() {
        {
            std::lock_guard<std::mutex> lock(clockMutex);
            clockStop = true;
        }
        clockSignal.notify_one();
        if (clockThread.joinable()) clockThread.join();
    }

    //@own: flips the frames that are uploaded, now that the window has the size they are for; a frame for a size the window did not get is dropped and the window's own size asked for; `wait` false leaves the pacing to the caller (MoveAndFlip waits for the compositor clock)
    void FlipPending(bool wait = true) {
        if (!pendingFlip) return;
        pendingFlip = false;
        const SIZE client = ClientSize();
        if (client.cx != pendingWidth || client.cy != pendingHeight) {
            preparedWidth = presentedWidth;
            preparedHeight = presentedHeight;
            RequestFrame();
            return;
        }
        if (!pendingHasShadow && IsWindowVisible(shadow)) ShowWindow(shadow, SW_HIDE);
        inFrame = true;
        std::string error;
        bool ok = true;
        const auto flipStarted = std::chrono::steady_clock::now();
        {
            LARGE_INTEGER counter{};
            QueryPerformanceCounter(&counter);
            lastFlipCounter = counter.QuadPart;
            Timing::Scope timing("flip.both");
            // A frame that changed nothing is not handed over: the next one waits for the compositor's clock on the clock thread.
            // Nor is one waited for, but the first of an order-in, whose clock starts with it: held until the compositor confirmed each
            // (13.5 ms on average, 26 at most, at 75 Hz), the thread let a 60 Hz film's pictures come due two at a time.
            wait = wait && transformClockPending;
            const bool handed = compositor->Changed();
            ok = compositor->Commit(&error, wait);
            lastFlipTaken = ok && wait && handed;
            if (!ok) FailFrame(error);
        }
        inFrame = false;
        if (!ok) return;
        // The frame's work: up to this flip when the frame flips as it is prepared, else what Frame measured before it returned.
        if (trace)
            EmitTrace(framing ? std::chrono::duration<double, std::milli>(flipStarted - frameStarted).count() : pendingWorkMs,
                      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - flipStarted).count());
        StartPendingTransformClock();
        presentedWidth = pendingWidth;
        presentedHeight = pendingHeight;
        presentedWidthAtomic = pendingWidth;
        presentedHeightAtomic = pendingHeight;
        framesPresented.fetch_add(1);
        if (accessibility) accessibility->Changed();
    }

    //@own: the clock of the zoom, seconds on the performance counter
    double NowSeconds() const {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return static_cast<double>(now.QuadPart) / static_cast<double>(frequency.QuadPart);
    }

    //@own: where the window is outside the maximized state, kept while it is in it, and how far the placement's workspace coordinates are from the screen's; not touched while a zoom runs, whose frames are not places the window rests at
    void TrackNormal() {
        if (::IsZoomed(main) || IsIconic(main) || !IsWindowVisible(main) || fullScreen) return;
        RECT rect{};
        GetWindowRect(main, &rect);
        WINDOWPLACEMENT placement{};
        placement.length = sizeof placement;
        if (GetWindowPlacement(main, &placement)) {
            workspaceOffset = {rect.left - placement.rcNormalPosition.left, rect.top - placement.rcNormalPosition.top};
        }
        if (!zoom.Active() && !enterPending) normalRect = rect;
    }

    //@own: the work area of the monitor the window is on, the standard frame of the zoom (the note's screen visibleFrame)
    Rect StandardFrame() const {
        MONITORINFO monitor{};
        monitor.cbSize = sizeof monitor;
        if (!GetMonitorInfoW(MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), &monitor)) return {};
        return FrameOf(monitor.rcWork);
    }

    //@own: the window's state and its restore rectangle in one call, which keeps the system's restore (Win+Down, the title bar's double click) going to `normal`
    void PlaceWindow(UINT showCommand, const RECT& normal) {
        WINDOWPLACEMENT placement{};
        placement.length = sizeof placement;
        GetWindowPlacement(main, &placement);
        placement.showCmd = showCommand;
        placement.rcNormalPosition = {normal.left - workspaceOffset.cx, normal.top - workspaceOffset.cy,
                                      normal.right - workspaceOffset.cx, normal.bottom - workspaceOffset.cy};
        SetWindowPlacement(main, &placement);
    }

    //@own: WS_CAPTION on the main window or off. The system animates a minimize and a restore only for a window with a caption (without one the window vanishes, or comes back, in one frame), and the caption draws nothing here, the whole window being client (WM_NCCALCSIZE). It is on from the minimize to the restore only: a captioned window is placed with the system's invisible borders around it (SetWindowPlacement put the zoom's restore rectangle 8 pixels out on every side). The shadow window, which the system does not animate, waits for the restore's animation (BeginRestore)
    void SetCaption(bool on) {
        const LONG_PTR style = GetWindowLongPtrW(main, GWL_STYLE);
        const LONG_PTR wanted = on ? (style | WS_CAPTION) : (style & ~static_cast<LONG_PTR>(WS_CAPTION));
        if (wanted != style) SetWindowLongPtrW(main, GWL_STYLE, wanted);
    }

    //@own: the main window has left the minimized state with its caption on, so the system animates it out of the taskbar: the caption goes, and the shadow window stays hidden until the animation is over (kRestoreAnimationMs), when the body stands where the shadow belongs; with the system's window animations off the shadow shows at once
    void BeginRestore() {
        SetCaption(false);
        ANIMATIONINFO animation{sizeof animation, 0};
        SystemParametersInfoW(SPI_GETANIMATION, sizeof animation, &animation, 0);
        if (animation.iMinAnimate == 0) return;
        restoring = true;
        restoreEndsAt = NowSeconds() + kRestoreAnimationMs / 1000.0;
        // The timer ends the wait in a window at rest; it is not dispatched while frame messages keep the queue busy (an animation
        // in the content), so a frame that finds the time past ends it too (OnFrame).
        SetTimer(main, kRestoreTimer, kRestoreAnimationMs, nullptr);
    }

    //@own: the restore's animation is over: the shadow window shows around the body again
    void EndRestore() {
        KillTimer(main, kRestoreTimer);
        if (!restoring) return;
        restoring = false;
        SyncShadow(false);
    }

    //@own: whether the main window carries WS_CAPTION, which it does from a minimize to the restore
    bool Captioned() const {
        return (GetWindowLongPtrW(main, GWL_STYLE) & WS_CAPTION) == WS_CAPTION;
    }

    //@own: one frame of the zoom on the window. A zoom out leaves the maximized state with its first frame, in place, so the window is a normal one from there on and the shadow is back; a zoom in enters the state with its last frame, the shadow gone before the frame is painted. Every other frame is a plain move and resize, which the host paints and presents as it does any size change
    void ApplyZoomStep(const Window::ZoomStep& step) {
        const RECT frame = RectOf(step.frame);
        if (step.leaveMaximized) {
            PlaceWindow(SW_SHOWNORMAL, frame);
        }
        if (step.enterMaximized) {
            // The last frame is a plain size step with the shadow already gone; the maximized state follows once that frame is on
            // the screen, in the same place, so entering it paints and presents nothing more. Entering it in the same call as the
            // size left the paint of the new size waiting a second for the frame before it (the swapchain's latency wait).
            enteringMaximized = true;
            enterPending = true;
        }
        RECT now{};
        GetWindowRect(main, &now);
        if (now.left == frame.left && now.top == frame.top && now.right == frame.right && now.bottom == frame.bottom) {
            if (enterPending) PostFrameMessage();
            return;
        }
        MoveAndFlip(frame);
        if (enterPending) PostFrameMessage();
    }

    //@own: one step of an animated frame change. The compositor shows a window's new geometry with whatever content it holds when the geometry reaches it, so a geometry change and the commit of the content for it must reach it in the same frame: the frame for the new size is painted and uploaded first, which takes the time, then the geometry and the commit are made together at the start of a compositor frame. A slow paint costs steps of the animation, never a frame whose position and size belong to different steps. True when a frame was painted for the new size
    // A window that is cloaked (the full-screen toggle, behind its overlay) is not on the screen: nothing it shows can be out of
    // step, so `atClockEdge` false makes the change without waiting for the compositor frame (up to a refresh, 13 ms at 75 Hz).
    // A frame for the new size already painted and uploaded (PrepareFrameAt) is flipped as it is, and counts as painted.
    bool MoveAndFlip(const RECT& frame, bool atClockEdge = true) {
        const SIZE size{frame.right - frame.left, frame.bottom - frame.top};
        const SIZE client = ClientSize();
        const bool resize = size.cx != client.cx || size.cy != client.cy;
        const bool prepared = resize && pendingFlip && pendingWidth == size.cx && pendingHeight == size.cy && pendingHasShadow == ShadowWanted();
        const bool paint = resize && !prepared && compositor && callbacks.layers && !inFrame && IsWindowVisible(main) && !IsIconic(main);
        if (paint) {
            NotifySize(size, false);
            Frame(size, frame, true);
        }
        if (compositor && atClockEdge) compositor->WaitForClock();
        {
            Timing::Scope timing("zoom.geometry");
            atClock = true;
            SetWindowPos(main, nullptr, frame.left, frame.top, size.cx, size.cy, SWP_NOZORDER | SWP_NOACTIVATE);
            atClock = false;
        }
        if (pendingFlip && !inFrame) FlipPending(false);
        return paint || prepared;
    }

    //@own: the frame for a main window at `frame` painted and uploaded, not flipped, while the window keeps its geometry; MoveAndFlip to that frame then flips it with the change. Nothing when the size does not change (MoveAndFlip paints nothing then either)
    void PrepareFrameAt(const RECT& frame) {
        const SIZE size{frame.right - frame.left, frame.bottom - frame.top};
        const SIZE client = ClientSize();
        if (size.cx == client.cx && size.cy == client.cy) return;
        if (!compositor || !callbacks.layers || inFrame || !IsWindowVisible(main) || IsIconic(main)) return;
        NotifySize(size, false);
        Frame(size, frame, true);
    }

    //@own: the end of a zoom in: the window, already at the work area and showing its last frame, takes the maximized state, first with the rectangle it has as the restore rectangle so that the system's change passes through no other size (the compositor would show a size the frame was not made for), then with the frame it had before, which changes nothing on the screen; the frame is committed again for the state it ended in
    void FinishEnter() {
        keepFrame = true;
        RECT rect{};
        GetWindowRect(main, &rect);
        PlaceWindow(SW_SHOWMAXIMIZED, rect);
        PlaceWindow(SW_SHOWMAXIMIZED, RectOf(zoom.SavedFrame()));
        keepFrame = false;
        enterPending = false;
        enteringMaximized = false;
        zoomActive = zoom.Active();
        GetWindowRect(main, &rect);
        Frame(ClientSize(), rect, false);
    }

    //@own: a state notification straight to the caller, for the transitions the state machine does not run
    void Notify(Window::Notification notification) {
        if (callbacks.notification) callbacks.notification(notification);
    }

    //@own: hides a window from the screen while it keeps its place and size, the overlay standing in for it
    static void Cloak(HWND hwnd, bool cloaked) {
        const BOOL value = cloaked ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd, DWMWA_CLOAK, &value, sizeof value);
    }

    //@own: an image of the window as it is shown now, the shadow included when it shows, as the transition's snapshots hold it: made from the shadow's tiles and the destination, so it is what is on the screen and no frame is painted for it; *margins are the shadow's around the body, none without it
    // Made in `canvas`, in the storage it holds: a toggle's snapshots are the window's and the monitor's size, so after the first
    // toggle none allocates (a monitor-sized image allocated anew is 33 MB of floats to fault in, most of a snapshot's time).
    Image& Snapshot(Image& canvas, bool withShadow, Margins* margins) {
        Timing::Scope timing("snapshot");
        const SIZE body = ClientSize();
        *margins = {};
        int x = 0, y = 0;
        const ShadowKit& kit = kits[active ? 1 : 0];
        if (withShadow && kit.valid) {
            const RECT m = MarginsPx();
            Window::ComposeNinePatch(canvas, kit.patch, body.cx + m.left + m.right, body.cy + m.top + m.bottom);
            *margins = {static_cast<double>(m.left), static_cast<double>(m.top), static_cast<double>(m.right), static_cast<double>(m.bottom)};
            x = m.left;
            y = m.top;
            if (std::string error; !TreeBody(snapshotBody, &error)) std::fprintf(stderr, "WindowHost: snapshot: %s\n", error.c_str());
            CompositeOver(canvas, snapshotBody, x, y);
        } else if (std::string error; !TreeBody(canvas, &error)) {
            std::fprintf(stderr, "WindowHost: snapshot: %s\n", error.c_str());
        }
        return canvas;
    }

    //@own: the window as it is shown now into a transition's piece, its size and margins: the destination goes from the GPU to the piece by the hand-off the window itself shows it by, composed there over the shadow's pieces when the shadow shows, with nothing read back. `image` is made too when the snapshots are traced
    bool TakeSnapshot(int* id, Image& image, SIZE* size, Margins* margins, std::string* error) {
        if (!renderer) {
            *error = "no frame was drawn to take a snapshot of";
            return false;
        }
        const ShadowKit& kit = kits[active ? 1 : 0];
        const bool withShadow = ShadowWanted() && kit.valid;
        if (snapshotTrace) Snapshot(image, withShadow, margins);
        Timing::Scope timing("snapshot.gpu");
        *margins = {};
        *size = {treeWidth, treeHeight};
        if (withShadow) {
            const RECT m = MarginsPx();
            *margins = {static_cast<double>(m.left), static_cast<double>(m.top), static_cast<double>(m.right), static_cast<double>(m.bottom)};
            *size = {treeWidth + m.left + m.right, treeHeight + m.top + m.bottom};
            if (!EnsureRendererShadow(active, error)) return false;
        }
        if (*id < 0) *id = compositor->AddPiece(size->cx, size->cy, error);
        else if (!compositor->SizePiece(*id, size->cx, size->cy, error)) return false;
        return *id >= 0 && compositor->UpdatePieceTiled(*id, 0, 0, size->cx, size->cy, *tile,
                                                        [&](int x, int y, int w, int h) {
                                                            const Render::Bounds part{x, y, w, h};
                                                            return withShadow ? renderer->HandOffShadowed(active ? 1 : 0, part, *tile, error) : renderer->HandOff(part, *tile, error);
                                                        }, error);
    }

    Image snapshotBefore, snapshotAfter, snapshotBody; // the storage the traced snapshots are made in, kept between toggles

    //@own: the overlay window, made on first use: topmost, click-through, not activated, on the compositor like the others
    bool EnsureOverlay(std::string* error) {
        if (overlay != nullptr) return true;
        overlay = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP,
                                  kOverlayClass, L"GlassierFullScreenOverlay", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
                                  GetModuleHandleW(nullptr), nullptr);
        if (overlay == nullptr) return FailWin32(error, "CreateWindowExW(overlay)");
        NoRoundNoBorder(overlay);
        overlayTarget = compositor->AddTarget(overlay, error);
        return overlayTarget >= 0;
    }

    //@own: the overlay's pieces for one moment of the transition, rectangles from points to the overlay's pixels
    bool PlaceTransition(double seconds, std::string* error) {
        const Window::TransitionFrame frame = transition->At(seconds);
        const auto place = [&](int piece, const Window::TransitionLayer& layer) {
            const double s = transitionScale;
            const int left = static_cast<int>(std::lround(layer.frame.x * s)) - overlayRect.left;
            const int top = static_cast<int>(std::lround(layer.frame.y * s)) - overlayRect.top;
            const int right = static_cast<int>(std::lround((layer.frame.x + layer.frame.width) * s)) - overlayRect.left;
            const int bottom = static_cast<int>(std::lround((layer.frame.y + layer.frame.height) * s)) - overlayRect.top;
            PlacedPiece placed{piece, left, top, std::max(right - left, 1), std::max(bottom - top, 1), layer.opacity, true, 0.0};
            // The layer's rectangle as the transition gives it, not rounded to whole pixels (rounded, the slow end of the curve moved
            // a pixel every few refreshes and left the others unchanged).
            placed.exactX = layer.frame.x * s - overlayRect.left;
            placed.exactY = layer.frame.y * s - overlayRect.top;
            placed.exactWidth = std::max(layer.frame.width * s, 1.0);
            placed.exactHeight = std::max(layer.frame.height * s, 1.0);
            return placed;
        };
        std::vector<PlacedPiece> placed;
        PlacedPiece before = place(beforePiece, frame.before);
        before.cornerRadius = transitionBeforeRadius * transitionScale;
        if (frame.afterBelow) {
            placed = {place(afterPiece, frame.after), before};
        } else {
            placed = {before, place(afterPiece, frame.after)};
        }
        return compositor->Place(overlayTarget, placed, error);
    }

    //@own: one step of the full-screen transition, paced by the compositor's frames as the window transforms are (commit, then the wait until the compositor has it): nothing on the screen changes geometry, so nothing is held for the compositor clock, which, waited for before the commit, let every other frame miss its composition (desktop frames 27 ms apart at 75 Hz); the last brings the window back under the overlay before the overlay goes
    void StepTransition() {
        std::string error;
        const double seconds = NowSeconds() - transitionStart;
        if (!PlaceTransition(seconds, &error)) {
            FailFrame(error);
            return;
        }
        if (!compositor->Commit(&error)) {
            FailFrame(error);
            return;
        }
        if (!transition->Done(seconds)) {
            PostFrameMessage();
            return;
        }
        const bool entered = transition->Enter();
        transition.reset();
        Cloak(main, false);
        Cloak(shadow, false);
        SyncShadow(false);
        compositor->WaitForClock();
        if (!compositor->Place(overlayTarget, {}, &error) || !compositor->Commit(&error)) FailFrame(error);
        ShowWindow(overlay, SW_HIDE);
        Notify(entered ? Window::Notification::DidEnterFullScreen : Window::Notification::DidExitFullScreen);
    }

    //@re D AppKit -[NSWindow toggleFullScreen:]
    void ToggleFullScreenNow() {
        // Enter when not in full screen, exit when in it. Enter: will-enter, the full-screen bit, the frame set to the full-screen
        // frame (the tile rect, or the screen's frame when there is none: the monitor's rectangle here), the transition, did-enter.
        // Exit: will-exit, the bit cleared, the frame saved before entering restored, the transition, did-exit. The transition is
        // AppKit's in-process one: the window swapped for an overlay holding a snapshot before the change and one after it.
        if (IsIconic(main) || !IsWindowVisible(main) || inSizeMove || transition) return;
        MONITORINFO monitor{};
        monitor.cbSize = sizeof monitor;
        if (!GetMonitorInfoW(MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), &monitor)) return;
        std::string error;
        if (!EnsureOverlay(&error)) {
            FailFrame(error);
            return;
        }
        const bool entering = !fullScreen;
        Notify(entering ? Window::Notification::WillEnterFullScreen : Window::Notification::WillExitFullScreen);
        // The before snapshot on the overlay, then the window hidden behind it.
        RECT from{};
        GetWindowRect(main, &from);
        Margins fromMargins{};
        SIZE beforeSize{};
        if (!TakeSnapshot(&beforePiece, snapshotBefore, &beforeSize, &fromMargins, &error)) {
            FailFrame(error);
            return;
        }
        overlayRect = monitor.rcMonitor;
        {
            Timing::Scope timing("fullScreen.overlayShow");
            SetWindowPos(overlay, HWND_TOPMOST, overlayRect.left, overlayRect.top, overlayRect.right - overlayRect.left,
                         overlayRect.bottom - overlayRect.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        {
            Timing::Scope timing("fullScreen.beforeShown");
            const int x = from.left - static_cast<int>(fromMargins.left) - overlayRect.left;
            const int y = from.top - static_cast<int>(fromMargins.top) - overlayRect.top;
            // Not waited for here: the frame for the new size is painted while the compositor takes the overlay up, and the window
            // is cloaked once it has (the wait came first, and the paint after it: 10 to 14 ms of the toggle spent twice).
            if (!compositor->Place(overlayTarget, {PlacedPiece{beforePiece, x, y, beforeSize.cx, beforeSize.cy}}, &error) ||
                !compositor->Commit(&error, false)) {
                FailFrame(error);
                return;
            }
        }
        std::optional<Timing::Scope> timingChange(std::in_place, "fullScreen.change");
        // The state first, then the frame of the new size painted and uploaded (not flipped: the window shows the frame it has
        // until it is cloaked and moved).
        if (entering) {
            EndZoom();
            GetWindowRect(main, &fullScreenSavedFrame);
            fullScreenSavedMaximized = ::IsZoomed(main) != FALSE;
            fullScreenSavedNormal = normalRect;
            fullScreen = true;
            titleBarShown = false;
            PrepareFrameAt(monitor.rcMonitor);
        } else {
            fullScreen = false;
            titleBarShown = false;
            // Back to the maximized state, the frame for the saved size is painted without the shadow that state takes away (as the
            // zoom's last frame is), not with it and then again without it.
            enteringMaximized = fullScreenSavedMaximized;
            PrepareFrameAt(fullScreenSavedFrame);
        }
        {
            Timing::Scope timing("fullScreen.cloak");
            if (!compositor->WaitForCommits(&error)) {
                FailFrame(error);
                return;
            }
            Cloak(main, true);
            Cloak(shadow, true);
        }
        if (entering) {
            if (fullScreenSavedMaximized) {
                keepFrame = true;
                PlaceWindow(SW_SHOWNORMAL, fullScreenSavedFrame); // out of the maximized state where it stands
                keepFrame = false;
            }
            SyncShadow(false);
            MoveAndFlip(monitor.rcMonitor, false); // cloaked: no compositor frame to wait for
        } else {
            const bool painted = MoveAndFlip(fullScreenSavedFrame, false);
            if (fullScreenSavedMaximized) {
                keepFrame = true;
                PlaceWindow(SW_SHOWMAXIMIZED, fullScreenSavedFrame);
                PlaceWindow(SW_SHOWMAXIMIZED, fullScreenSavedNormal);
                keepFrame = false;
                enteringMaximized = false;
                normalRect = fullScreenSavedNormal;
            } else {
                normalRect = fullScreenSavedFrame;
            }
            // The frame painted for the saved size is the window's unless the maximized state took the shadow away.
            if (!painted || preparedShadow != ShadowWanted()) {
                RECT rect{};
                GetWindowRect(main, &rect);
                Frame(ClientSize(), rect, false);
            }
            SyncShadow(false);
        }
        timingChange.reset();
        // The after snapshot, and the transition between the two in points.
        RECT to{};
        GetWindowRect(main, &to);
        Margins toMargins{};
        SIZE afterSize{};
        if (!TakeSnapshot(&afterPiece, snapshotAfter, &afterSize, &toMargins, &error)) {
            FailFrame(error);
            return;
        }
        const double s = ScaleOfWindow();
        transitionScale = s;
        const auto points = [s](const RECT& r) {
            return Rect{r.left / s, r.top / s, (r.right - r.left) / s, (r.bottom - r.top) / s};
        };
        const auto marginPoints = [s](const Margins& m) { return Margins{m.left / s, m.top / s, m.right / s, m.bottom / s}; };
        transition.emplace(entering, ReduceMotion(), points(from), marginPoints(fromMargins), points(to), marginPoints(toMargins),
                           Window::FullScreenTransitionDuration);
        transitionStart = NowSeconds();
        // -[_NSFullScreenTransitionOverlayWindow startExitFullScreenAnimationWithDuration:reduced:cornerRadii:completionHandler:]
        // gives the before layer the window's corner radii and masksToBounds before the animation starts (the animation sets the same
        // radii again, which CA::Layer::setter ignores as unchanged); the layer's corner curve is CA's default, circular. On enter
        // the window is already in full screen when the radii are read, so they are 0.
        transitionBeforeRadius = entering ? 0.0 : Window::CornerRadius;
        if (snapshotTrace) snapshotTrace({entering, snapshotBefore, snapshotAfter, fromMargins, toMargins});
        PostFrameMessage();
    }

    //@own: one click of the zoom button, on the thread of Run
    void BeginZoom() {
        if (IsIconic(main) || fullScreen) return;
        {
            std::string error;
            if (!EnsureKit(active, &error) || !EnsureKit(!active, &error)) {
                FailFrame(error);
                return;
            }
        }
        RECT rect{};
        GetWindowRect(main, &rect);
        const bool maximized = ::IsZoomed(main) != FALSE;
        grow.reset();
        tiling.reset();
        const bool animate = zoomAnimated && IsWindowVisible(main) && !inSizeMove && !ReduceMotion();
        const Rect standard = StandardFrame();
        const double now = NowSeconds();
        lastStepSeconds = now;
        const Window::ZoomStep step = zoom.Begin(FrameOf(rect), standard, maximized, FrameOf(normalRect), animate, now);
        zoomActive = zoom.Active() || step.enterMaximized;
        ApplyZoomStep(step);
        if (zoom.Active()) {
            PostFrameMessage();
        }
    }

    //@own: the next frame of a running zoom, after the flip of the one before; a frame that leaves the window where it is waits a moment instead of spinning
    void StepZoom() {
        if (IsIconic(main)) {
            EndZoom();
            return;
        }
        Timing::Scope timing("zoom.step");
        const double now = NowSeconds();
        if (Timing::Enabled()) Timing::Record("zoom.interval", (now - lastStepSeconds) * 1000.0);
        lastStepSeconds = now;
        RECT before{};
        GetWindowRect(main, &before);
        const std::optional<Window::ZoomStep> step = zoom.Step(now);
        zoomActive = zoom.Active() || (step && step->enterMaximized);
        if (!step) return;
        ApplyZoomStep(*step);
        if (!zoom.Active()) {
            return;
        }
        RECT after{};
        GetWindowRect(main, &after);
        if (after.left == before.left && after.top == before.top && after.right == before.right && after.bottom == before.bottom) {
            SetTimer(main, kZoomTimer, 2, nullptr);
        } else {
            PostFrameMessage();
        }
    }

    // Windows on their way to their sections: this one, and with an arrangement others.
    struct Tiling {
        struct Other {
            HWND window;
            RECT from, to;   // as seen
        };
        RECT from, to;
        std::vector<Other> others;
        double began;
    };
    std::optional<Tiling> tiling;
    // The section this window is in and the frame it had before it was first tiled.
    struct Tiled {
        Window::TilingSection section;
        RECT untiled;
    };
    std::optional<Tiled> tiled;
    std::optional<SIZE> dragged;   // the size a tiled window took back as its drag began

    //@own: this window's frame in a section
    Rect SectionFrame(Window::TilingSection section) const {
        const double scale = ScaleOfWindow();
        const Size least = Window::MinBodySize();
        return Window::TiledFrame(section, StandardFrame(), std::round(Window::TiledSpacing * scale), {std::ceil(least.width * scale), std::ceil(least.height * scale)});
    }

    //@own: what the window was before it was tiled, while it still is where that put it
    std::optional<RECT> Untiled() {
        if (!tiled) return std::nullopt;
        RECT now{};
        GetWindowRect(main, &now);
        if (!Window::StillTiled(FrameOf(tiling ? tiling->to : now), SectionFrame(tiled->section), 8.0 * ScaleOfWindow())) tiled.reset();
        return tiled ? std::optional(tiled->untiled) : std::nullopt;
    }

    // The frame of before is kept from the first tiling on; the middle keeps the size of before and is no tiling.
    //@re D WindowManager sub_100362DF4
    void BeginTile(Window::TilingPosition position) {
        if (IsIconic(main) || fullScreen || transition || inSizeMove || fixedSize || !IsWindowVisible(main)) return;
        const std::optional<RECT> before = Untiled();
        if (position == Window::TilingPosition::Untile && !before) return;
        EndZoom();
        RECT now{};
        GetWindowRect(main, &now);
        if (::IsZoomed(main)) PlaceWindow(SW_SHOWNORMAL, now);
        Tiling next{now, now, {}, NowSeconds()};
        const Window::TilingPlan plan = Window::TilingPlanOf(position);
        const Rect area = StandardFrame();
        std::optional<Window::TilingSection> own = plan.own;
        if (!plan.others.empty()) {
            const std::vector<HWND> behind = WindowsBehind(main, plan.others.size() - (own ? 0 : 1));
            MONITORINFO monitor{};
            monitor.cbSize = sizeof monitor;
            GetMonitorInfoW(MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), &monitor);
            const auto middle = [](const RECT& r) { return Point{(r.left + r.right) / 2.0, (r.top + r.bottom) / 2.0}; };
            std::vector<Point> middles;
            if (!own) middles.push_back(middle(now));
            for (HWND w : behind) middles.push_back(middle(SeenFrame(w)));
            std::vector<Window::TilingSection> taken = Window::AssignSections(middles, plan.others, FrameOf(monitor.rcMonitor));
            if (!own) own = taken.front(), taken.erase(taken.begin());
            for (std::size_t i = 0; i < behind.size(); ++i) {
                const HWND w = behind[i];
                const RECT seen = SeenFrame(w);
                if (::IsZoomed(w)) {
                    WINDOWPLACEMENT placement{};
                    placement.length = sizeof placement;
                    GetWindowPlacement(w, &placement);
                    placement.showCmd = SW_SHOWNOACTIVATE, placement.flags = WPF_ASYNCWINDOWPLACEMENT;
                    SetWindowPlacement(w, &placement);
                }
                const double spacing = std::round(Window::TiledSpacing * ScaleOfWindow());
                next.others.push_back({w, seen, RectOf(Window::TiledFrame(taken[i], area, spacing))});
            }
        }
        if (own) {
            next.to = RectOf(SectionFrame(*own));
            tiled = Tiled{*own, before.value_or(now)};
        } else {
            const RECT kept = before.value_or(now);
            next.to = position == Window::TilingPosition::Untile
                          ? kept
                          : RectOf(Window::CenteredFrame({static_cast<double>(kept.right - kept.left), static_cast<double>(kept.bottom - kept.top)}, area));
            tiled.reset();
        }
        tiling = std::move(next);
        PostFrameMessage();
    }

    //@own: one frame of the windows' way
    void StepTile() {
        const double seconds = NowSeconds() - tiling->began;
        double part = zoomAnimated && !ReduceMotion() ? Window::TilingFraction(seconds) : 1.0;
        // On the screen the end is there when what is left is under half a pixel of the longest way.
        const auto longest = [](const RECT& a, const RECT& b) {
            return std::max({std::labs(a.left - b.left), std::labs(a.top - b.top), std::labs(a.right - b.right), std::labs(a.bottom - b.bottom)});
        };
        LONG way = longest(tiling->from, tiling->to);
        for (const Tiling::Other& other : tiling->others) way = std::max(way, longest(other.from, other.to));
        if ((1.0 - part) * static_cast<double>(way) < 0.5) part = 1.0;
        const auto between = [part](const RECT& a, const RECT& b) {
            const auto at = [part](LONG from, LONG to) { return from + static_cast<LONG>(std::lround(static_cast<double>(to - from) * part)); };
            return RECT{at(a.left, b.left), at(a.top, b.top), at(a.right, b.right), at(a.bottom, b.bottom)};
        };
        for (const Tiling::Other& other : tiling->others) {
            // Its rectangle is out from what is seen by the invisible borders, which it has once it is no longer maximized.
            RECT whole{};
            if (!IsWindow(other.window) || ::IsZoomed(other.window) || !GetWindowRect(other.window, &whole)) continue;
            const RECT seen = SeenFrame(other.window), at = between(other.from, other.to);
            const RECT border{seen.left - whole.left, seen.top - whole.top, whole.right - seen.right, whole.bottom - seen.bottom};
            SetWindowPos(other.window, nullptr, at.left - border.left, at.top - border.top, at.right - at.left + border.left + border.right,
                         at.bottom - at.top + border.top + border.bottom, SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_ASYNCWINDOWPOS);
        }
        const RECT frame = between(tiling->from, tiling->to);
        const bool ends = part >= 1.0;
        if (ends) tiling.reset();
        RECT before{};
        GetWindowRect(main, &before);
        const bool moves = !EqualRect(&before, &frame);
        if (moves) MoveAndFlip(frame);
        if (!tiling) TrackNormal();
        else if (moves) PostFrameMessage();
        else SetTimer(main, kZoomTimer, 2, nullptr);
    }

    // Where the window goes under a pointer its old size does not reach is not read: here the pointer keeps its place across the title bar.
    //@re D WindowManager sub_10035E744
    void KeepUntiledSize(RECT& frame) {
        if (const std::optional<RECT> before = dragged ? std::nullopt : Untiled()) {
            dragged = SIZE{before->right - before->left, before->bottom - before->top};
            tiled.reset();
        }
        if (!dragged) return;
        POINT pointer{};
        GetCursorPos(&pointer);
        const LONG width = frame.right - frame.left;
        if (pointer.x >= frame.left + dragged->cx && width > 0) frame.left = pointer.x - MulDiv(pointer.x - frame.left, dragged->cx, width);
        frame.right = frame.left + dragged->cx, frame.bottom = frame.top + dragged->cy;
    }

    // A window made wider for a column shown again (-[NSSplitViewController _growingWindow...]): its thickness runs with the column's own.
    struct Grow {
        double fromWidth, toWidth, began;   // pixels, and the clock's seconds
        bool keepsRight;
    };
    std::optional<Grow> grow;

    //@own: the window to a body this wide, one edge held
    void BeginGrow(double width, bool keepsRight) {
        if (IsIconic(main) || ::IsZoomed(main) || fullScreen || inSizeMove || transition) return;
        EndZoom();
        grow = Grow{static_cast<double>(ClientSize().cx), std::round(width * ScaleOfWindow()), NowSeconds(), keepsRight};
        PostFrameMessage();
    }

    //@re D AppKit +[NSSplitViewItem defaultAnimationForKey:]
    void StepGrow() {
        const Grow g = *grow;
        const double at = NowSeconds() - g.began;
        const double part = ReduceMotion() || !IsWindowVisible(main) || at >= kGrowSeconds ? 1.0 : Runtime::EaseInOutFraction(at, kGrowSeconds);
        if (part >= 1.0) grow.reset();
        RECT frame{};
        GetWindowRect(main, &frame);
        const LONG width = static_cast<LONG>(std::lround(g.fromWidth + (g.toWidth - g.fromWidth) * part));
        if (frame.right - frame.left == width) {
            if (grow) SetTimer(main, kZoomTimer, 2, nullptr);
            return;
        }
        if (g.keepsRight) frame.left = frame.right - width;
        else frame.right = frame.left + width;
        MoveAndFlip(frame);
        if (grow) PostFrameMessage();
        else TrackNormal();
    }

    //@own: the system took over (a minimize, a size or move loop, a maximize or restore of its own): the zoom ends where the window is
    void EndZoom() {
        grow.reset();
        tiling.reset();
        if (!zoom.Active() && !enterPending) return;
        zoom.Cancel();
        zoomActive = false;
        enterPending = false;
        enteringMaximized = false;
        KillTimer(main, kZoomTimer);
        TrackNormal();
    }

    //@own: whether an order-in or order-out runs its transform: the system's client area animations are on and the application has not turned them off
    bool AnimateTransforms() const {
        return transformsAnimated && !ReduceMotion();
    }

    //@own: the state machine's flags, readable from any thread
    void MirrorStates() {
        if (!states) return;
        miniaturizedFlag = states->Miniaturized();
        orderedInFlag = states->Visible();
        closedFlag = states->Closed();
    }

    //@own: the size of the screen the window is on, in pixels, which the order-in's bounce compares the window with
    Size ScreenPixels() const {
        MONITORINFO monitor{};
        monitor.cbSize = sizeof monitor;
        if (!GetMonitorInfoW(MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), &monitor)) return {1.0, 1.0};
        return {static_cast<double>(monitor.rcMonitor.right - monitor.rcMonitor.left), static_cast<double>(monitor.rcMonitor.bottom - monitor.rcMonitor.top)};
    }

    //@own: shows the main window, not activated when it carries WS_EX_NOACTIVATE
    void ShowMain() {
        if (!IsWindowVisible(main)) {
            const bool noActivate = (GetWindowLongPtrW(main, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0;
            ShowWindow(main, noActivate ? SW_SHOWNOACTIVATE : SW_SHOWNORMAL);
        }
        RequestFrame();
    }

    //@own: a transform's scale and alpha on both windows and its content blur on the body, as the compositor holds them until the next commit. The pivot is the body's centre, the window's own anchor (0.5, 0.5); the shadow window is larger than the body, so the same point in its coordinates is the pivot there. What the shadow does under a transform is unread on the Apple side (Notes AppKit\WindowAnimations.md "Shadow under a transform"): it scales and fades with the body, so the window stays one picture
    bool ApplyTransform(double scale, double alpha, double blurRadius, std::string* error) {
        const SIZE body = ClientSize();
        const double backing = ScaleOfWindow();
        const double sx = Window::SnapScale(scale, body.cx / backing, backing);
        const double sy = Window::SnapScale(scale, body.cy / backing, backing);
        const RECT m = MarginsPx();
        // The content blur is a filter on the window's content layer (SkyLight puts it on CAWindowContent's content layer, the
        // shadow is on another): the body is blurred, the shadow is not. Its radius is a standard deviation in points.
        const RootEffect bodyEffect{body.cx / 2.0, body.cy / 2.0, sx, sy, alpha, blurRadius * backing};
        const RootEffect shadowEffect{m.left + body.cx / 2.0, m.top + body.cy / 2.0, sx, sy, alpha};
        return compositor->SetRootEffect(mainTarget, bodyEffect, error) && compositor->SetRootEffect(shadowTarget, shadowEffect, error);
    }

    //@own: verification, what both windows hold for one frame of the transform
    void EmitTransformTrace(const Window::TransformSample& sample, bool first, bool last) {
        if (!animationTrace) return;
        AnimationTrace t;
        t.kind = transform.Kind();
        t.id = transformId;
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        t.counter = counter.QuadPart;
        t.seconds = sample.progress * transform.Parameters().duration;
        t.progress = sample.progress;
        t.spring = sample.spring;
        t.scale = sample.scale;
        t.alpha = sample.alpha;
        t.blurRadius = sample.blurRadius;
        t.body = compositor->RootEffectOf(mainTarget);
        t.shadow = compositor->RootEffectOf(shadowTarget);
        t.scaleX = t.body.scaleX;
        t.scaleY = t.body.scaleY;
        t.shadowShown = IsWindowVisible(shadow) != FALSE;
        t.first = first;
        t.last = last;
        animationTrace(t);
    }

    //@own: one frame of the running transform: both windows take the sample and one commit shows them
    bool ShowTransformFrame(const Window::TransformSample& sample, bool first, bool last) {
        std::string error;
        if (!ApplyTransform(sample.scale, sample.alpha, sample.blurRadius, &error) || !compositor->Commit(&error)) {
            FailFrame(error);
            return false;
        }
        EmitTransformTrace(sample, first, last);
        return true;
    }

    //@own: the window at rest again on both windows, the properties a transform wrote reset (AppKit's _resetWindowProperties)
    void ResetTransform(bool commit) {
        std::string error;
        if (!ApplyTransform(1.0, 1.0, 0.0, &error) || (commit && !compositor->Commit(&error))) FailFrame(error);
    }

    //@own: starts a transform and shows its first frame, the animation's progress 0, at once; an order-in of a window that is not on the screen yet leaves the frame to the first commit and starts its clock there. Slow motion is the Shift key (AppKit's NSSlowMotionKey is Shift or Fn, and Fn has no counterpart)
    void BeginTransform(Window::TransformKind kind) {
        const SIZE body = ClientSize();
        const bool slowMotion = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
        const Window::TransformParameters parameters = kind == Window::TransformKind::OrderIn
                                                           ? Window::OrderInParameters({static_cast<double>(body.cx), static_cast<double>(body.cy)}, ScreenPixels(), slowMotion)
                                                           : Window::OrderOutParameters(slowMotion);
        ++transformId;
        const bool onScreen = IsWindowVisible(main) != FALSE && !IsIconic(main);
        transformClockPending = kind == Window::TransformKind::OrderIn && !onScreen;
        transform.Start(kind, parameters, NowSeconds());
        transformActive = true;
        const Window::TransformSample first = Window::TransformAt(kind, parameters, 0.0);
        if (transformClockPending) {
            std::string error;
            if (!ApplyTransform(first.scale, first.alpha, first.blurRadius, &error)) FailFrame(error);
        } else {
            ShowTransformFrame(first, true, false);
            PostFrameMessage();
        }
    }

    //@own: the first frame of an order-in is on the screen: the animation's clock starts
    void StartPendingTransformClock() {
        if (!transformClockPending) return;
        transformClockPending = false;
        transform.Restart(NowSeconds());
        EmitTransformTrace(Window::TransformAt(transform.Kind(), transform.Parameters(), 0.0), true, false);
        PostFrameMessage();
    }

    //@own: the transform ends, the properties reset on the window if it stays, and the state machine is told
    void FinishTransform() {
        const Window::TransformKind kind = transform.Kind();
        const Window::TransformSample last = Window::TransformAt(kind, transform.Parameters(), 1.0);
        if (!ShowTransformFrame(last, false, true)) return;
        transform.Stop();
        transformActive = false;
        if (kind == Window::TransformKind::OrderIn) ResetTransform(true);
        states->TransformFinished();
        MirrorStates();
    }

    //@own: the next frame of the running transform at the clock's time
    void StepTransform() {
        if (!transform.Running() || transformClockPending) return;
        const double now = NowSeconds();
        if (transform.FinishedAt(now)) {
            FinishTransform();
            return;
        }
        if (ShowTransformFrame(transform.SampleAt(now), false, false)) PostFrameMessage();
    }

    //@own: what the state machine asks of the window. The minimize and restore effects are Windows' own: the Dock's genie and scale effect are outside the corpus, so no value of them is carried (Notes AppKit\WindowAnimations.md "Minimize")
    void OnEffect(const Window::Effect& effect) {
        switch (effect.kind) {
        case Window::EffectKind::OrderInAnimated:
            BeginTransform(Window::TransformKind::OrderIn);
            ShowMain();
            break;
        case Window::EffectKind::OrderIn:
            transform.Stop();
            transformActive = false;
            ShowMain();
            break;
        case Window::EffectKind::OrderOutAnimated:
            BeginTransform(Window::TransformKind::OrderOut);
            break;
        case Window::EffectKind::OrderOut:
            transform.Stop();
            transformActive = false;
            if (IsWindowVisible(main)) ShowWindow(main, SW_HIDE);
            ResetTransform(true);
            break;
        case Window::EffectKind::StopTransform:
            transform.Stop();
            transformActive = false;
            ResetTransform(true);
            break;
        case Window::EffectKind::Minimize:
            EndZoom();
            if (!IsIconic(main)) {
                SetCaption(true);
                ShowWindow(main, SW_MINIMIZE);
            }
            if (IsIconic(main)) {
                states->MinimizeFinished();
            } else {
                SetCaption(false);
                states->MinimizeFailed();
            }
            break;
        case Window::EffectKind::Restore:
            if (IsIconic(main)) {
                // A window that never takes the focus comes back without it.
                const bool noActivate = (GetWindowLongPtrW(main, GWL_EXSTYLE) & WS_EX_NOACTIVATE) != 0;
                ShowWindow(main, noActivate ? SW_SHOWNOACTIVATE : SW_RESTORE);
                RequestFrame();
            }
            states->RestoreFinished();
            break;
        case Window::EffectKind::Destroy:
            transform.Stop();
            transformActive = false;
            if (IsWindow(main)) DestroyWindow(main);
            break;
        }
        MirrorStates();
    }

    // The compositor holds a window's new geometry until the window presents after the change, and shows a frame
    // presented before the geometry reaches it in the old geometry (measured, SyncCheck). So the frame for a new size is
    // painted and uploaded before the size is applied, which takes the time; then the compositor clock is waited for, and the
    // geometry and the commit follow it together (the commit in WM_WINDOWPOSCHANGED). Measured with --frame-check sweep: a
    // commit posted after the size call returned landed a compositor frame apart from the geometry in 3 runs of 8, never since.
    //@own: a size change about to happen to the main window: the frame for the new size is painted and uploaded, not flipped
    void PrepareBeforeSizing(const WINDOWPOS* pos) {
        if (!compositor || !callbacks.layers || inFrame || keepFrame) return;
        if ((pos->flags & (SWP_NOSIZE | SWP_HIDEWINDOW)) != 0 || pos->cx <= 0 || pos->cy <= 0) return;
        if (IsIconic(main) || !IsWindowVisible(main)) return;
        if (pos->cx == preparedWidth && pos->cy == preparedHeight && preparedShadow == ShadowWanted()) return;
        RECT next{};
        GetWindowRect(main, &next);
        if ((pos->flags & SWP_NOMOVE) == 0) {
            next.left = pos->x;
            next.top = pos->y;
        }
        next.right = next.left + pos->cx;
        next.bottom = next.top + pos->cy;
        NotifySize({pos->cx, pos->cy}, false);
        Frame({pos->cx, pos->cy}, next, true);
        // As in MoveAndFlip: the geometry is applied when this returns, at the start of a compositor frame, and the commit follows
        // it at once in WM_WINDOWPOSCHANGED, so both reach the same frame; a commit posted for later could land a frame apart.
        if (pendingFlip) {
            compositor->WaitForClock();
            clockedFlip = true;
        }
    }

    //@own: a press counted with the one before it when the system's double-click time and distance put them together
    void CountClick(LPARAM lp, int button) {
        const LONG now = GetMessageTime();
        const POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
        const bool again = button == clickButton && static_cast<UINT>(now - clickTime) <= GetDoubleClickTime() &&
                           std::abs(at.x - clickAt.x) <= GetSystemMetrics(SM_CXDOUBLECLK) / 2 && std::abs(at.y - clickAt.y) <= GetSystemMetrics(SM_CYDOUBLECLK) / 2;
        clicks = again ? clicks + 1 : 1;
        clickButton = button, clickTime = now, clickAt = at;
    }
    int clicks = 1, clickButton = -1;
    LONG clickTime = 0;
    POINT clickAt{};

    //@own: a key message to the caller; true when it was taken, and a frame is then asked for
    bool KeyMessage(UINT msg, WPARAM wp, LPARAM lp) {
        const std::optional<Runtime::Key> key = callbacks.key ? KeyOf(wp) : std::nullopt;
        const bool alt = msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP;
        if (!key || (alt && SystemKeepsWithAlt(wp))) return false;
        const Runtime::KeyPhase phase = msg == WM_KEYUP || msg == WM_SYSKEYUP ? Runtime::KeyPhase::Up : (lp & 0x40000000) != 0 ? Runtime::KeyPhase::Repeat : Runtime::KeyPhase::Down;
        if (!callbacks.key(*key, phase, Modifiers())) return false;
        if (alt && phase != Runtime::KeyPhase::Up) altTaken = true;
        RequestFrame();
        return true;
    }

    //@own: a WM_CHAR to the caller
    void Typed(wchar_t unit) {
        const std::optional<std::string> text = typedText.Take(unit);
        if (!text) return;
        callbacks.text(*text);
        RequestFrame();
    }
    TypedText typedText;
    bool altTaken = false;   // the key with Alt was the program's: the letter it types is not the system's to look for in a menu

    //@own: an input method's string of one kind as UTF-16
    static std::wstring ImeString(HIMC context, DWORD kind) {
        const LONG bytes = ImmGetCompositionStringW(context, kind, nullptr, 0);
        std::wstring out(static_cast<std::size_t>(std::max<LONG>(bytes, 0)) / sizeof(wchar_t), L'\0');
        if (bytes > 0) ImmGetCompositionStringW(context, kind, out.data(), static_cast<DWORD>(bytes));
        return out;
    }

    //@own: an input method's message: the text it commits, then the text it composes, its windows put by the caret
    void Composing(LPARAM what) {
        HIMC context = ImmGetContext(main);
        if (context == nullptr) return;
        if ((what & GCS_RESULTSTR) != 0) {
            const std::wstring result = ImeString(context, GCS_RESULTSTR);
            callbacks.composition({}, 0);
            if (!result.empty()) callbacks.text(Utf8(result.data(), result.size()));
        }
        if ((what & GCS_COMPSTR) != 0) {
            const std::wstring composed = ImeString(context, GCS_COMPSTR);
            const LONG at = (what & GCS_CURSORPOS) != 0 ? ImmGetCompositionStringW(context, GCS_CURSORPOS, nullptr, 0) : static_cast<LONG>(composed.size());
            const std::size_t caret = std::min(static_cast<std::size_t>(std::max<LONG>(at, 0)), composed.size());
            callbacks.composition(Utf8(composed.data(), composed.size()), Utf8(composed.data(), caret).size());
        }
        ImmReleaseContext(main, context);
        PlaceInputMethod();
        RequestFrame();
    }

    //@own: the input method's composition and candidate windows under the caret
    void PlaceInputMethod() {
        const std::optional<Rect> caret = callbacks.caret ? callbacks.caret() : std::nullopt;
        HIMC context = caret ? ImmGetContext(main) : nullptr;
        if (context == nullptr) return;
        const double scale = ScaleOfWindow();
        const POINT under{static_cast<LONG>(caret->x * scale), static_cast<LONG>((caret->y + caret->height) * scale)};
        COMPOSITIONFORM form{CFS_POINT, {under.x, static_cast<LONG>(caret->y * scale)}, {}};
        ImmSetCompositionWindow(context, &form);
        CANDIDATEFORM candidates{0, CFS_CANDIDATEPOS, under, {}};
        ImmSetCandidateWindow(context, &candidates);
        ImmReleaseContext(main, context);
    }

    // A popup's window over the main one, its renderer and the one piece it is shown by. Kept for the next popup of its level.
    struct Popup {
        std::optional<PopupRequest> request;   // while it is open
        HWND window = nullptr;
        int target = -1, piece = -1;
        std::unique_ptr<WindowRenderer> renderer;
        SIZE size{};       // the body and the shadow's margins
        Image corner;
        double cornerScale = 0.0;   // what `corner` was made at
        Image shadow;               // the reference its renderer has
        double fadeStart = 0.0, fadeSeconds = 0.0;
        bool fading = false;
        struct Slide {
            Rect from, to;
            double start = 0.0;
        };
        std::optional<Slide> slide;   // a drag nobody took, on its way back before it fades
        int inX = 0, inY = 0;       // the frame's place in the window's client area, pixels
    };
    std::vector<std::unique_ptr<Popup>> popups;
    // Who opened popups from which level, the front one last: the events are its own.
    struct PopupOwner {
        std::size_t base = 0;
        PopupEvents events;
        double tickAt = -1.0;   // on NowSeconds, none under 0
    };
    std::vector<PopupOwner> popupOwners;
    bool dragging = false;   // the system's drag loop has the pointer
    std::function<void()> callIn;                // CallIn's, until its time
    double callAt = 0.0;                         // when, on NowSeconds
    std::mutex performMutex;
    std::vector<std::function<void()>> performs; // Perform's, until the message comes
    std::unique_ptr<GpuSurface> popupTile;

    //@own: a level's popup, made on first use
    Popup& PopupAt(std::size_t level) {
        while (popups.size() <= level) popups.push_back(std::make_unique<Popup>());
        return *popups[level];
    }

    //@own: a level's renderer, made on first use
    WindowRenderer* PopupRenderer(std::size_t level, std::string* error) {
        Popup& popup = PopupAt(level);
        if (!popup.renderer) popup.renderer = WindowRenderer::Create(gpu, error);
        if (popup.renderer && !popupTile) popupTile = GpuSurface::Create(gpu, WindowRenderer::kTileWidth, WindowRenderer::kTileHeight, error);
        return popupTile ? popup.renderer.get() : nullptr;
    }

    //@own: a popup's layers drawn and handed over whole, over their shadow
    bool UpdatePopup(std::size_t level, std::string* error) {
        // What the draw does not support is thrown by name, and an exception may not cross the window procedure.
        try {
            return DrawPopup(PopupAt(level), error);
        } catch (const std::exception& e) {
            if (error != nullptr) *error = e.what();
            return false;
        }
    }

    //@own: UpdatePopup's work
    bool DrawPopup(Popup& popup, std::string* error) {
        if (!popup.request) return true;
        if (!popup.request->layers(*popup.renderer, ScaleOfWindow(), error)) return false;
        WindowRenderer::Drawn drawn;
        if (!popup.renderer->Draw(MachineSeconds(), &drawn, error)) return false;
        if (!compositor->UpdatePieceTiled(popup.piece, 0, 0, popup.size.cx, popup.size.cy, *popupTile,
                                          [&](int x, int y, int w, int h) {
                                              const Render::Bounds part{x, y, w, h};
                                              return popup.shadow.width > 0 ? popup.renderer->HandOffShadowed(0, part, *popupTile, error) : popup.renderer->HandOff(part, *popupTile, error);
                                          }, error))
            return false;
        return compositor->Commit(error, false);
    }

    //@own: the pointer and the keys the popups' from here
    void BeginPopups(PopupEvents events, std::size_t base) {
        for (std::size_t i = base; i < popups.size(); ++i) HidePopup(*popups[i]);
        std::erase_if(popupOwners, [base](const PopupOwner& owner) { return owner.base >= base; });
        popupOwners.push_back({base, std::move(events)});
        if (GetCapture() != main) SetCapture(main);
    }

    //@own: a popup's window made, sized and shown without taking the activation
    bool ShowPopup(std::size_t level, PopupRequest request, std::string* error) {
        Timing::Scope timing("popup.show");
        if (PopupRenderer(level, error) == nullptr) return false;
        Popup& popup = PopupAt(level);
        const double scale = ScaleOfWindow();
        const Margins& m = request.shadow.marginPx;
        const SIZE body{static_cast<LONG>(std::lround(request.frame.width * scale)), static_cast<LONG>(std::lround(request.frame.height * scale))};
        popup.size = {body.cx + static_cast<LONG>(m.left + m.right), body.cy + static_cast<LONG>(m.top + m.bottom)};
        if (!popup.renderer->Resize(body.cx, body.cy, error)) return false;
        popup.renderer->SetDeviceScale(scale);
        // The window's corner mask at another radius: the same curve at another scale.
        if (const double at = scale * request.cornerRadius / Window::CornerRadius; popup.cornerScale != at) {
            if (at > 0.0) {
                popup.corner = Material::CornerMaskImage(at);
                popup.renderer->SetCorner(&popup.corner, (popup.corner.width - 1) / 2);
            } else {
                popup.renderer->SetCorner(nullptr, 0);
            }
            popup.cornerScale = at;
        }
        if (request.shadow.shadow.width <= 0) popup.shadow = {};
        else if (popup.shadow.width != request.shadow.shadow.width || popup.shadow.height != request.shadow.shadow.height || popup.shadow.rgba != request.shadow.shadow.rgba) {
            Window::NinePatch patch;
            if (!Window::MakeShadowPatch(request.shadow.shadow, &patch, error) ||
                !popup.renderer->SetShadow(0, patch, {static_cast<int>(m.left), static_cast<int>(m.top), static_cast<int>(m.right), static_cast<int>(m.bottom)}, error))
                return false;
            popup.shadow = std::move(request.shadow.shadow);
        }
        const Rect room = request.room.value_or(request.frame);
        POINT corner{static_cast<LONG>(std::lround(room.x * scale) - std::lround(m.left)), static_cast<LONG>(std::lround(room.y * scale) - std::lround(m.top))};
        const int inX = static_cast<int>(std::lround(request.frame.x * scale) - std::lround(room.x * scale)), inY = static_cast<int>(std::lround(request.frame.y * scale) - std::lround(room.y * scale));
        const SIZE window{std::max(static_cast<LONG>(std::lround(room.width * scale)) + static_cast<LONG>(m.left + m.right), inX + popup.size.cx),
                          std::max(static_cast<LONG>(std::lround(room.height * scale)) + static_cast<LONG>(m.top + m.bottom), inY + popup.size.cy)};
        ClientToScreen(main, &corner);
        if (popup.window == nullptr) {
            // A layered window that is transparent is none to the system's look for what is under the pointer, another program's windows included.
            popup.window = CreateWindowExW((request.passes ? WS_EX_LAYERED | WS_EX_TOPMOST : 0) | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, kOverlayClass, L"GlassierPopup", WS_POPUP,
                                           corner.x, corner.y, window.cx, window.cy, main, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (popup.window == nullptr) return FailWin32(error, "CreateWindowExW(popup)");
            if (request.passes && !SetLayeredWindowAttributes(popup.window, 0, 255, LWA_ALPHA)) return FailWin32(error, "SetLayeredWindowAttributes(popup)");
            NoRoundNoBorder(popup.window);
            popup.target = compositor->AddTarget(popup.window, error);
            if (popup.target < 0) return false;
        }
        popup.fading = false;
        if (popup.piece < 0) popup.piece = compositor->AddPiece(popup.size.cx, popup.size.cy, error);
        else if (!compositor->SizePiece(popup.piece, popup.size.cx, popup.size.cy, error)) return false;
        popup.inX = inX + static_cast<int>(m.left), popup.inY = inY + static_cast<int>(m.top);
        if (popup.piece < 0 || !compositor->SetRootEffect(popup.target, PopupEffectOf(popup, request.pivot, request.scale, request.opacity, scale), error) ||
            !compositor->Place(popup.target, {{popup.piece, inX, inY, popup.size.cx, popup.size.cy}}, error))
            return false;
        // A window that comes waits until the compositor has its picture; one that is there takes the next when it is ready.
        const bool comes = !IsWindowVisible(popup.window);
        popup.request = std::move(request), popup.slide.reset();
        if (!UpdatePopup(level, error) || (comes && !compositor->WaitForCommits(error))) {
            HidePopup(popup);
            return false;
        }
        RECT at{};
        GetWindowRect(popup.window, &at);
        if (!IsWindowVisible(popup.window) || at.left != corner.x || at.top != corner.y || at.right - at.left != window.cx || at.bottom - at.top != window.cy)
            SetWindowPos(popup.window, HWND_TOP, corner.x, corner.y, window.cx, window.cy, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        return true;
    }

    //@own: a shown popup's window elsewhere
    void MovePopup(std::size_t level, const Rect& frame) {
        if (level >= popups.size() || !popups[level]->request) return;
        Popup& popup = *popups[level];
        const double scale = ScaleOfWindow();
        popup.request->frame = frame;
        POINT corner{static_cast<LONG>(std::lround(frame.x * scale)) - popup.inX, static_cast<LONG>(std::lround(frame.y * scale)) - popup.inY};
        ClientToScreen(main, &corner);
        SetWindowPos(popup.window, nullptr, corner.x, corner.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    }

    // The system's loop takes the pointer, which ends the press here (WM_CAPTURECHANGED), and hands out the other messages: frames go on.
    //@own: a drag out of the window
    Runtime::DropOperation RunDrag(const Runtime::Transfer& transfer, DragPicture picture, bool* released) {
        if (transfer.Empty() || FAILED(OleInitialize(nullptr))) return Runtime::DropOperation::None;
        PopupRequest shown;
        shown.frame = picture.frame, shown.passes = true, shown.layers = std::move(picture.layers);
        std::string error;
        if (!ShowPopup(kDragLevel, std::move(shown), &error)) std::fprintf(stderr, "WindowHost: drag: %s\n", error.c_str());
        DWORD effect = DROPEFFECT_NONE;
        POINT last{LONG_MIN, LONG_MIN};
        // The window may be closed, and the host with it, before the drag is over.
        const std::weak_ptr<char> living = life;
        auto* const data = new DragData(transfer);
        auto* const source = new DragSource([&] {
            POINT at{};
            if (living.expired() || !GetCursorPos(&at) || (at.x == last.x && at.y == last.y)) return;
            last = at;
            ScreenToClient(main, &at);
            const double scale = ScaleOfWindow();
            MovePopup(kDragLevel, {picture.frame.x + at.x / scale - picture.pressed.x, picture.frame.y + at.y / scale - picture.pressed.y, picture.frame.width, picture.frame.height});
        });
        // Another program that is allowed a move would take the file away.
        const bool ours = !transfer.text && transfer.files.empty();
        dragging = true;
        const HRESULT ended = DoDragDrop(data, source, ours ? DROPEFFECT_COPY | DROPEFFECT_MOVE : DROPEFFECT_COPY, &effect);
        if (released) *released = source->Released();
        source->Release(), data->Release();
        const bool refused = ended != DRAGDROP_S_DROP || effect == DROPEFFECT_NONE;
        if (!living.expired()) dragging = false, TakePopupsBack();
        if (!living.expired() && !(refused && transfer.slidesBack && SlideBack(picture.frame))) ClosePopups(kDragLevel, 0.0);
        OleUninitialize();
        if (refused) return Runtime::DropOperation::None;
        return effect == DROPEFFECT_MOVE ? Runtime::DropOperation::Move : Runtime::DropOperation::Copy;
    }

    // The popups that were open have the pointer again, the press a drag took over.
    //@own: what a drag out of a popup leaves
    void TakePopupsBack() {
        if (popupOwners.empty()) return;
        pointerDown = 0;
        if (GetCapture() != main) SetCapture(main);
        PointerEvent event;
        event.type = PointerEvent::Type::Cancel;
        if (const auto told = popupOwners.back().events.pointer) told(event);
    }

    // Back in 0.3 s on Core Animation's own curve, then gone in 0.25.
    //@re D HIToolbox sub_18F03D9BC
    bool SlideBack(const Rect& home) {
        if (popups.size() <= kDragLevel || !popups[kDragLevel]->request || !AnimateTransforms()) return false;
        Popup& popup = *popups[kDragLevel];
        popup.slide = Popup::Slide{popup.request->frame, home, MachineSeconds()};
        PostMessageW(main, kPopupFadeMessage, 0, 0);
        return true;
    }

    //@own: the window's transform about a point of the popup's frame
    static RootEffect PopupEffectOf(const Popup& popup, Point pivot, double by, double opacity, double scale) {
        RootEffect effect;
        effect.pivotX = popup.inX + pivot.x * scale, effect.pivotY = popup.inY + pivot.y * scale;
        effect.scaleX = effect.scaleY = std::max(by, 0.001);
        effect.opacity = std::clamp(opacity, 0.0, 1.0);
        return effect;
    }

    //@own: a shown popup's window scaled and faded
    bool SetPopupEffect(std::size_t level, Point pivot, double by, double opacity, std::string* error) {
        if (level >= popups.size() || !popups[level]->request) return true;
        const Popup& popup = *popups[level];
        return compositor->SetRootEffect(popup.target, PopupEffectOf(popup, pivot, by, opacity, ScaleOfWindow()), error) && compositor->Commit(error, false);
    }

    //@own: a popup gone at once
    static void HidePopup(Popup& popup) {
        popup.request.reset(), popup.slide.reset();
        popup.fading = false;
        if (popup.window != nullptr) ShowWindow(popup.window, SW_HIDE);
    }

    //@own: the popups from a level gone, or their fade begun
    void ClosePopups(std::size_t level, double seconds) {
        const bool fades = seconds > 0.0 && AnimateTransforms();
        bool any = false;
        for (std::size_t i = level; i < popups.size(); ++i) {
            Popup& popup = *popups[i];
            if (!popup.request) continue;
            if (!fades) {
                HidePopup(popup);
                continue;
            }
            popup.request.reset();
            popup.fadeSeconds = seconds, popup.fadeStart = MachineSeconds(), popup.fading = any = true;
        }
        if (any) PostMessageW(main, kPopupFadeMessage, 0, 0);
    }

    //@own: the pointer and the keys the popups' under a level, or the window's again
    void EndPopups(std::size_t base) {
        if (std::erase_if(popupOwners, [base](const PopupOwner& owner) { return owner.base >= base; }) == 0) return;
        SetPopupTimer();
        if (!popupOwners.empty()) return;
        pointerDown = 0;
        if (GetCapture() == main) ReleaseCapture();
    }

    //@own: an owner's next time
    void RequestPopupTick(double seconds, std::size_t base) {
        for (PopupOwner& owner : popupOwners)
            if (owner.base == base) owner.tickAt = seconds < 0.0 ? -1.0 : NowSeconds() + seconds;
        SetPopupTimer();
    }

    //@own: the timer at the first of the owners' times
    void SetPopupTimer() {
        double next = -1.0;
        for (const PopupOwner& owner : popupOwners)
            if (owner.tickAt >= 0.0 && (next < 0.0 || owner.tickAt < next)) next = owner.tickAt;
        if (next < 0.0) KillTimer(main, kPopupTimer);
        else SetTimer(main, kPopupTimer, static_cast<UINT>(std::clamp(std::ceil((next - NowSeconds()) * 1000.0), 1.0, 60000.0)), nullptr);
    }

    //@own: the owners whose time has come told, any of which may end itself
    void TickPopups() {
        KillTimer(main, kPopupTimer);
        const double now = NowSeconds() + 0.0005;
        std::vector<std::function<void()>> due;
        for (PopupOwner& owner : popupOwners)
            if (owner.tickAt >= 0.0 && owner.tickAt <= now) owner.tickAt = -1.0, due.push_back(owner.events.tick);
        for (const std::function<void()>& tick : due) tick();
        SetPopupTimer();
    }

    //@own: every owner told that its popups are over, the front one first
    void DismissPopups() {
        std::vector<std::function<void()>> all;
        for (std::size_t i = popupOwners.size(); i-- > 0;) all.push_back(popupOwners[i].events.dismissed);
        for (const std::function<void()>& dismissed : all) dismissed();
    }

    // NSAnimationContext's default timing is taken for the fade (seam MenuFadeCurve): a cosine's ease in and out.
    //@own: one step of the fades, paced by the compositor
    void StepPopupFade() {
        constexpr double kSlideSeconds = 0.3, kSlideFades = 0.25;
        std::string error;
        bool any = false;
        for (std::size_t i = 0; i < popups.size(); ++i) {
            if (!popups[i]->slide) continue;
            const Popup::Slide slide = *popups[i]->slide;
            const double t = std::clamp((MachineSeconds() - slide.start) / kSlideSeconds, 0.0, 1.0), by = Runtime::UnitCurveBezier{0.25, 0.1, 0.25, 1.0}.ValueAt(t);
            MovePopup(i, {slide.from.x + (slide.to.x - slide.from.x) * by, slide.from.y + (slide.to.y - slide.from.y) * by, slide.to.width, slide.to.height});
            any = true;
            if (t >= 1.0) popups[i]->slide.reset(), ClosePopups(i, kSlideFades);
        }
        for (const std::unique_ptr<Popup>& popup : popups) {
            if (!popup->fading) continue;
            const double t = std::clamp((MachineSeconds() - popup->fadeStart) / popup->fadeSeconds, 0.0, 1.0);
            RootEffect effect;
            effect.opacity = 0.5 + 0.5 * std::cos(t * 3.14159265358979323846);
            if (t >= 1.0 || !compositor->SetRootEffect(popup->target, effect, &error)) HidePopup(*popup);
            else any = true;
        }
        if (!any) return;
        if (!compositor->Commit(&error)) {
            for (const std::unique_ptr<Popup>& popup : popups)
                if (popup->fading) HidePopup(*popup);
            return;
        }
        PostMessageW(main, kPopupFadeMessage, 0, 0);
    }

    //@own: a rectangle of the screen copied as the compositor shows it
    bool ReadScreen(const Rect& frame, Image& out, std::string* error) const {
        Timing::Scope timing("menu.screen");
        const double scale = ScaleOfWindow();
        const int width = static_cast<int>(std::lround(frame.width * scale)), height = static_cast<int>(std::lround(frame.height * scale));
        if (width <= 0 || height <= 0) return false;
        POINT corner{static_cast<LONG>(std::lround(frame.x * scale)), static_cast<LONG>(std::lround(frame.y * scale))};
        ClientToScreen(main, &corner);
        BITMAPINFO info{};
        info.bmiHeader.biSize = sizeof info.bmiHeader;
        info.bmiHeader.biWidth = width, info.bmiHeader.biHeight = -height;
        info.bmiHeader.biPlanes = 1, info.bmiHeader.biBitCount = 32, info.bmiHeader.biCompression = BI_RGB;
        HDC screen = GetDC(nullptr), memory = CreateCompatibleDC(screen);
        void* bits = nullptr;
        HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ before = bitmap != nullptr ? SelectObject(memory, bitmap) : nullptr;
        const bool copied = bitmap != nullptr && BitBlt(memory, 0, 0, width, height, screen, corner.x, corner.y, SRCCOPY) != FALSE;
        if (copied) {
            GdiFlush();
            out = Image::Make(width, height);
            const auto* from = static_cast<const std::uint8_t*>(bits);
            for (int y = 0; y < height; ++y)
                for (int x = 0; x < width; ++x, from += 4) {
                    float* to = out.Pixel(x, y);
                    to[0] = static_cast<float>(from[2]) / 255.0f, to[1] = static_cast<float>(from[1]) / 255.0f, to[2] = static_cast<float>(from[0]) / 255.0f, to[3] = 1.0f;
                }
        }
        if (bitmap != nullptr) SelectObject(memory, before), DeleteObject(bitmap);
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
        return copied || FailWin32(error, "BitBlt(screen)");
    }

    //@own: the work area around the window in body points
    Rect PopupArea() const {
        MONITORINFO monitor{};
        monitor.cbSize = sizeof monitor;
        GetMonitorInfoW(MonitorFromWindow(main, MONITOR_DEFAULTTONEAREST), &monitor);
        POINT corner{};
        ClientToScreen(main, &corner);
        const double scale = ScaleOfWindow();
        const RECT& r = fullScreen ? monitor.rcMonitor : monitor.rcWork;
        return {(r.left - corner.x) / scale, (r.top - corner.y) / scale, (r.right - r.left) / scale, (r.bottom - r.top) / scale};
    }

    //@own: a message of the main window while popups are open: the pointer and the keys are theirs; true when it was taken
    bool PopupMessage(UINT msg, WPARAM wp, LPARAM lp) {
        // A handler may end the popups, and with them itself.
        const PopupEvents events = popupOwners.back().events;
        const double scale = ScaleOfWindow();
        const auto pointer = [&](PointerEvent::Type type, int button) {
            if (type == PointerEvent::Type::Down) CountClick(lp, button);
            const bool counted = type == PointerEvent::Type::Down || type == PointerEvent::Type::Up;
            events.pointer({type, {GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale}, button, counted ? clicks : 1, Modifiers()});
            return true;
        };
        switch (msg) {
        case WM_MOUSEMOVE: return pointer(PointerEvent::Type::Move, 0);
        case WM_LBUTTONDOWN: return pointer(PointerEvent::Type::Down, 0);
        case WM_RBUTTONDOWN: return pointer(PointerEvent::Type::Down, 1);
        case WM_LBUTTONUP: pointerDown &= ~1u; return pointer(PointerEvent::Type::Up, 0);
        case WM_RBUTTONUP: pointerDown &= ~2u; return pointer(PointerEvent::Type::Up, 1);
        case WM_MOUSEWHEEL: {
            POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
            ScreenToClient(main, &at);
            events.wheel({at.x / scale, at.y / scale}, static_cast<double>(GET_WHEEL_DELTA_WPARAM(wp)) / WHEEL_DELTA);
            return true;
        }
        case WM_MBUTTONUP: pointerDown &= ~4u; return true;
        case WM_MBUTTONDOWN: return true;
        case WM_CHAR: return !events.windowKeys;
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            if (events.windowKeys) return false;
            // Alt alone: the window hears of it too, and the system's menu does not come at its release.
            if (wp != VK_MENU) return false;
            SetOptionDown(Modifiers().option);
            if (events.modifiers) events.modifiers(Modifiers());
            return true;
        case WM_KEYDOWN:
        case WM_KEYUP: {
            if (events.windowKeys) return false;
            if (IsModifier(wp)) SetOptionDown(Modifiers().option);
            if (IsModifier(wp) && events.modifiers) events.modifiers(Modifiers());
            const std::optional<Runtime::Key> key = KeyOf(wp);
            if (key) events.key(*key, msg == WM_KEYUP ? Runtime::KeyPhase::Up : (lp & 0x40000000) != 0 ? Runtime::KeyPhase::Repeat : Runtime::KeyPhase::Down);
            return true;
        }
        case WM_TIMER:
            if (wp != kPopupTimer) return false;
            TickPopups();
            return true;
        case WM_ACTIVATE:
            if (LOWORD(wp) == WA_INACTIVE) DismissPopups();
            return false;
        case WM_CAPTURECHANGED:
        case WM_CANCELMODE:
            if (dragging) return false;   // the system's loop has it, and gives it back
            DismissPopups();
            return false;
        case WM_SIZE: DismissPopups(); return false;
        default: return false;
        }
    }

    // The window's timer goes by the system's clock, whose steps are 16 ms: a wait of that order, a picture's drawn thirty times in a second, is a
    // high-resolution timer's.
    //@own: a frame asked for later, on the host's thread
    void RequestFrameIn(double seconds) {
        if (main == nullptr) return;
        if (seconds < 0.2 && soonTimer == nullptr) {
            soonTimer = CreateWaitableTimerExW(nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS);
            const WAITORTIMERCALLBACK soon = [](void* impl, BOOLEAN) { PostMessageW(static_cast<Impl*>(impl)->main, kSoonMessage, 0, 0); };
            if (soonTimer != nullptr && !RegisterWaitForSingleObject(&soonWait, soonTimer, soon, this, INFINITE, WT_EXECUTEINWAITTHREAD)) CloseHandle(std::exchange(soonTimer, nullptr));
        }
        if (seconds < 0.2 && soonTimer != nullptr) {
            LARGE_INTEGER due{};
            due.QuadPart = -std::max<std::int64_t>(1, static_cast<std::int64_t>(seconds * 1.0e7));   // relative, 100 ns units
            KillTimer(main, kCaretTimer);
            if (SetWaitableTimer(soonTimer, &due, 0, nullptr, nullptr, FALSE)) return;
        } else if (soonTimer != nullptr) {
            CancelWaitableTimer(soonTimer);
        }
        SetTimer(main, kCaretTimer, static_cast<UINT>(std::clamp(std::ceil(seconds * 1000.0), 1.0, 60000.0)), nullptr);
    }

    //@own: a call for the host's thread, its message posted once for all that wait
    void Perform(std::function<void()> run) {
        if (main == nullptr || !run) return;
        const std::lock_guard<std::mutex> lock(performMutex);
        performs.push_back(std::move(run));
        if (performs.size() == 1) PostMessageW(main, kPerformMessage, 0, 0);
    }

    //@own: what Perform was given; a message that came inside a frame waits for another
    void RunPerforms() {
        std::vector<std::function<void()>> now;
        {
            const std::lock_guard<std::mutex> lock(performMutex);
            if (inFrame) {
                PostMessageW(main, kPerformMessage, 0, 0);
                return;
            }
            now.swap(performs);
        }
        for (const std::function<void()>& run : now) run();
    }

    //@own: a call asked for later, on the host's thread
    void CallIn(double seconds, std::function<void()> run) {
        if (main == nullptr) return;
        callIn = std::move(run), callAt = NowSeconds() + seconds;
        if (callIn) SetTimer(main, kCallTimer, static_cast<UINT>(std::clamp(std::ceil(seconds * 1000.0), 1.0, 60000.0)), nullptr);
        else KillTimer(main, kCallTimer);
    }

    // The timer comes only when the queue is empty, which a moving pointer or a content that never rests may never leave it: the messages
    // that keep it full look at the time too.
    //@own: CallIn's call, once it is due
    void RunDueCall() {
        if (!callIn || inFrame || NowSeconds() < callAt) return;
        KillTimer(main, kCallTimer);
        std::exchange(callIn, nullptr)();
    }

    //@own: a pointer event in body points from client pixels
    void Pointer(PointerEvent::Type type, LPARAM lp, int button) {
        if (!callbacks.pointer) return;
        const double scale = ScaleOfWindow();
        PointerEvent event{type, {GET_X_LPARAM(lp) / scale, GET_Y_LPARAM(lp) / scale}, button, 1, Modifiers()};
        if (type == PointerEvent::Type::Down) CountClick(lp, button);
        if (type == PointerEvent::Type::Down || type == PointerEvent::Type::Up) event.clicks = clicks;
        if (fullScreen) {
            // The buttons are in the title bar: the pointer reaches them only while it is shown. A held button keeps it shown.
            if (pointerDown == 0 || type == PointerEvent::Type::Down) SetTitleBarShown(Window::FullScreenTitleBarShown(titleBarShown, event.position, scale));
            if (!titleBarShown) {
                if (callbacks.contentPointer) callbacks.contentPointer(event);
                return;
            }
        }
        callbacks.pointer(event);
    }

    //@own: a finger's press, where a pointer's goes: an open popup's, else the caller's
    void Touched(const PointerEvent& event) {
        if (!popupOwners.empty()) return popupOwners.back().events.pointer(event);
        if (fullScreen) {
            if (event.type == PointerEvent::Type::Down) SetTitleBarShown(Window::FullScreenTitleBarShown(titleBarShown, event.position, ScaleOfWindow()));
            if (!titleBarShown) {
                if (callbacks.contentPointer) callbacks.contentPointer(event);
                return;
            }
        }
        if (callbacks.pointer) callbacks.pointer(event);
    }

    //@own: a wheel message to the caller; in full screen with the title bar up only to one that takes the content's pointer, and not while the touchpad pans
    void Wheel(WPARAM wp, LPARAM lp, bool tilted) {
        const int delta = GET_WHEEL_DELTA_WPARAM(wp);
        if (!callbacks.scroll || (fullScreen && !titleBarShown && !callbacks.contentPointer) || delta == 0 || (touchpad && touchpad->ConsumesWheel() && Components::WheelIsPrecise(delta))) return;
        callbacks.scroll(WheelEventOf(main, wp, lp, ScaleOfWindow(), tilted));
    }

    //@own: a precision touchpad's pan (Direct Manipulation, Platform/TouchpadInput.h) as a ScrollEvent with a phase, at the cursor in body points; in full screen as the wheel
    void Pan(const TouchpadPan& pan) {
        ScrollEvent event;
        if (!callbacks.scroll || (fullScreen && !titleBarShown && !callbacks.contentPointer) || !ScrollEventOfPan(pan, main, ScaleOfWindow(), &event)) return;
        callbacks.scroll(event);
    }

    //@own: a pointer event without a position
    void PointerNoPosition(PointerEvent::Type type) {
        if (fullScreen && type == PointerEvent::Type::Leave) SetTitleBarShown(false);
        if (callbacks.pointer) callbacks.pointer(PointerEvent{type, {}, 0});
    }

    //@own: whether the pointer that left one part of the window is over its other part, the title bar or the rest: it did not leave the window
    bool PointerStays(LRESULT part) const {
        POINT at{};
        return GetCursorPos(&at) && WindowFromPoint(at) == main && MainHitTest(MAKELPARAM(at.x, at.y)) == part;
    }

    //@own: the full-screen title bar goes down or up: a new frame, and a Leave to the caller when it goes up, its buttons out of reach
    void SetTitleBarShown(bool shown) {
        if (shown == titleBarShown) return;
        titleBarShown = shown;
        if (!shown && callbacks.pointer) callbacks.pointer(PointerEvent{PointerEvent::Type::Leave, {}, 0});
        RequestFrame();
    }

    //@own: the Option key's stand-in is Alt; the caller hears of a change only
    void SetOptionDown(bool down) {
        if (down == optionDown) return;
        optionDown = down;
        if (callbacks.optionKey) callbacks.optionKey(down);
    }

    //@own: the body hit test mapped to WM_NCHITTEST codes
    LRESULT MainHitTest(LPARAM lp) const {
        RECT r{};
        GetWindowRect(main, &r);
        const double scale = ScaleOfWindow();
        const Point p{(GET_X_LPARAM(lp) - r.left) / scale, (GET_Y_LPARAM(lp) - r.top) / scale};
        if (fullScreen) return HTCLIENT; // no title bar to drag and no edge to size in full screen
        return HitCode(Window::HitTest(BodyPoints(), p, !fixedSize && !::IsZoomed(main), toolbar, callbacks.takesPointer && callbacks.takesPointer(p)));
    }

    //@own: the shadow window answers the exterior resize band only, Notes\Platform\WindowPlacement.md option B
    LRESULT ShadowHitTest(LPARAM lp) const {
        RECT r{};
        GetWindowRect(main, &r);
        const double scale = ScaleOfWindow();
        const Size body = BodyPoints();
        const Point p{(GET_X_LPARAM(lp) - r.left) / scale, (GET_Y_LPARAM(lp) - r.top) / scale};
        const bool outside = p.x < 0.0 || p.y < 0.0 || p.x >= body.width || p.y >= body.height;
        if (!outside) return HTTRANSPARENT;
        const LRESULT code = HitCode(Window::HitTest(body, p, !fixedSize && !::IsZoomed(main), toolbar));
        return IsResizeCode(code) ? code : HTTRANSPARENT;
    }

    //@own: the main window's messages
    LRESULT MainMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (!popupOwners.empty() && PopupMessage(msg, wp, lp)) return 0;
        switch (msg) {
        case WM_NCCALCSIZE:
            if (wp) return 0; // the whole window is client
            break;
        case WM_NCHITTEST:
            return MainHitTest(lp);
        case WM_GETOBJECT:
            if (const std::optional<LRESULT> answer = Accessible(wp, lp)) return *answer;
            break;
        case kAccessibilityMessage:
            if (accessibility) accessibility->Run();
            return 0;
        case WM_GETMINMAXINFO: {
            // Option B with the work-area answer, exactly as the --minmax run of Notes\Platform\WindowPlacement.md did it,
            // per monitor: the maximized rectangle is the work area of the monitor the window is on.
            MONITORINFO monitor{};
            monitor.cbSize = sizeof monitor;
            auto* info = reinterpret_cast<MINMAXINFO*>(lp);
            if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                info->ptMaxPosition = {monitor.rcWork.left - monitor.rcMonitor.left, monitor.rcWork.top - monitor.rcMonitor.top};
                info->ptMaxSize = {monitor.rcWork.right - monitor.rcWork.left, monitor.rcWork.bottom - monitor.rcWork.top};
            }
            const Size minBody = Window::MinBodySize();
            const double scale = ScaleOfWindow();
            info->ptMinTrackSize = {Window::CeilToInt(minBody.width * scale), Window::CeilToInt(minBody.height * scale)};
            return 0;
        }
        case WM_SIZE:
            // The system minimized or restored the window itself (the taskbar, Win+D): the state machine hears of it as the Dock's effect done.
            // A minimize the system made itself (Win+D, another process's ShowWindow) is restored with the animation too.
            if (wp == SIZE_MINIMIZED) SetCaption(true);
            if (states) {
                if (wp == SIZE_MINIMIZED) {
                    if (!states->Miniaturized()) states->Miniaturize();
                } else if (states->Miniaturized()) {
                    states->Deminiaturize(true);
                }
                MirrorStates();
            }
            if (wp != SIZE_MINIMIZED && touchpad) touchpad->SetSize(LOWORD(lp), HIWORD(lp));
            if (wp != SIZE_MINIMIZED && compositor) NotifyResized(false);
            break;
        case WM_WINDOWPOSCHANGING: {
            // The size is not applied yet: the system clamps it (minimum, maximum), then the frame for it is painted and uploaded.
            const LRESULT result = DefWindowProcW(hwnd, msg, wp, lp);
            if (PlaceTogether(reinterpret_cast<WINDOWPOS*>(lp))) return result;
            {
                const auto* pos = reinterpret_cast<const WINDOWPOS*>(lp);
                RECT next{};
                GetWindowRect(hwnd, &next);
                if ((pos->flags & SWP_NOMOVE) == 0) OffsetRect(&next, pos->x - next.left, pos->y - next.top);
                if ((pos->flags & SWP_NOSIZE) == 0) {
                    next.right = next.left + pos->cx;
                    next.bottom = next.top + pos->cy;
                }
                intended = next;
            }
            PrepareBeforeSizing(reinterpret_cast<const WINDOWPOS*>(lp));
            return result;
        }
        case WM_WINDOWPOSCHANGED: {
            // Both windows take their geometry together; the uploaded frames are flipped here when PrepareBeforeSizing paced the
            // change by the compositor clock, else in the message posted here, after the size call has returned.
            const auto* pos = reinterpret_cast<const WINDOWPOS*>(lp);
            // The first change out of the minimized state, before the shadow window is placed (WM_SIZE comes after it).
            if (!IsIconic(hwnd) && Captioned()) BeginRestore();
            SyncShadow((pos->flags & SWP_SHOWWINDOW) != 0);
            TrackNormal();
            if (color) TakeColor(color->Moved());
            coverLooked = -1.0;   // moved, or brought over the others: looked at again now
            if (covered) RequestFrame();
            const LRESULT result = DefWindowProcW(hwnd, msg, wp, lp); // WM_SIZE and WM_MOVE
            if (clockedFlip) {
                clockedFlip = false;
                if (pendingFlip && !inFrame) FlipPending(false);
            }
            if (pendingFlip) PostFrameMessage();
            return result;
        }
        case WM_SHOWWINDOW: {
            const LRESULT result = DefWindowProcW(hwnd, msg, wp, lp);
            SyncShadow(wp != FALSE);
            return result;
        }
        case WM_DISPLAYCHANGE:
        case kColorMessage:
            if (color) TakeColor(color->Refresh());
            if (msg == kColorMessage) return 0;
            break;
        case WM_DPICHANGED: {
            const RECT* suggested = reinterpret_cast<const RECT*>(lp);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top, suggested->right - suggested->left,
                         suggested->bottom - suggested->top, SWP_NOZORDER | SWP_NOACTIVATE);
            NotifyResized(true); // the scale changed even when the pixel size did not
            return 0;
        }
        case WM_ACTIVATE:
            if (active != (LOWORD(wp) != WA_INACTIVE)) {
                active = LOWORD(wp) != WA_INACTIVE;
                if (callbacks.activation) callbacks.activation(active);
                RequestFrame();
            }
            break;
        case WM_KEYDOWN:
        case WM_KEYUP:
        case WM_SYSKEYDOWN:
        case WM_SYSKEYUP:
            if (IsModifier(wp)) SetOptionDown(Modifiers().option);
            // The Window menu's full-screen item (toggleFullScreen:, Control-Command-F on macOS) has F11 as its Windows stand-in,
            // the system's own convention for full screen.
            if (msg == WM_KEYDOWN && wp == VK_F11 && (lp & 0x40000000) == 0) {
                ToggleFullScreenNow();
                return 0;
            }
            if (KeyMessage(msg, wp, lp)) return 0;
            break;
        case WM_SYSCHAR:
            if (std::exchange(altTaken, false)) return 0;
            break;
        case WM_CHAR:
            if (!callbacks.text) break;
            Typed(static_cast<wchar_t>(wp));
            return 0;
        case WM_IME_SETCONTEXT:
            // The composition is drawn in the text: the system's own window for it stays away, its candidates do not.
            if (callbacks.composition) lp &= ~static_cast<LPARAM>(ISC_SHOWUICOMPOSITIONWINDOW);
            break;
        case WM_IME_STARTCOMPOSITION:
            if (!callbacks.composition || !callbacks.caret || !callbacks.caret()) break;
            PlaceInputMethod();
            return 0;
        case WM_IME_COMPOSITION:
            if (!callbacks.composition || !callbacks.text || !callbacks.caret || !callbacks.caret()) break;
            Composing(lp);
            return 0;
        case WM_IME_ENDCOMPOSITION:
            if (!callbacks.composition) break;
            callbacks.composition({}, 0);
            RequestFrame();
            break;
        case WM_SETCURSOR: {
            POINT at{};
            if (LOWORD(lp) != HTCLIENT || !GetCursorPos(&at) || !ScreenToClient(hwnd, &at)) break;
            const double scale = ScaleOfWindow();
            const Point point{at.x / scale, at.y / scale};
            // Windows has the one shape for each axis, whichever way it can go.
            const std::optional<ColumnResize> resizes = callbacks.columnResize ? callbacks.columnResize(point) : std::nullopt;
            if (!resizes && (!callbacks.overText || !callbacks.overText(point))) break;
            SetCursor(LoadCursorW(nullptr, !resizes ? IDC_IBEAM : *resizes >= ColumnResize::UpDown ? IDC_SIZENS : IDC_SIZEWE));
            return TRUE;
        }
        case WM_KILLFOCUS:
            SetOptionDown(false);
            break;
        case WM_SYSCOMMAND:
            // In full screen minimize is disabled (TrafficLights.md) and the frame is the full-screen frame: the system's own
            // minimize, maximize, restore, size and move do not apply.
            if (fullScreen) {
                switch (wp & 0xFFF0) {
                case SC_MINIMIZE:
                case SC_MAXIMIZE:
                case SC_RESTORE:
                case SC_SIZE:
                case SC_MOVE: return 0;
                default: break;
                }
            }
            switch (wp & 0xFFF0) {
            case SC_MINIMIZE:
                EndZoom();
                if (states && !states->Miniaturized()) {
                    states->Miniaturize();
                    return 0;
                }
                break;
            case SC_MAXIMIZE:
            case SC_RESTORE:
            case SC_SIZE:
            case SC_MOVE: EndZoom(); break; // the system's own transitions take over from a running zoom
            default: break;
            }
            break;
        case WM_ENTERSIZEMOVE:
        case WM_EXITSIZEMOVE:
            inSizeMove = msg == WM_ENTERSIZEMOVE;
            if (inSizeMove) EndZoom();
            dragged.reset();
            if (callbacks.liveResize) callbacks.liveResize(msg == WM_ENTERSIZEMOVE);
            break;
        case WM_MOVING:
            KeepUntiledSize(*reinterpret_cast<RECT*>(lp));
            return TRUE;
        case WM_SETTINGCHANGE:
            if (lp != 0 && std::wcscmp(reinterpret_cast<const wchar_t*>(lp), L"ImmersiveColorSet") == 0) {
                kits[0].valid = kits[1].valid = false;
                if (callbacks.themeChanged) callbacks.themeChanged();
                RequestFrame();
            }
            break;
        case WM_MOUSEMOVE:
            if (!trackingLeave) {
                TRACKMOUSEEVENT track{sizeof track, TME_LEAVE, hwnd, 0};
                trackingLeave = TrackMouseEvent(&track) != FALSE;
            }
            Pointer(PointerEvent::Type::Move, lp, 0);
            RunDueCall();
            break;
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERCAPTURECHANGED:
            if (touch.OnMessage(msg, wp)) return 0;
            break;
        case WM_POINTERDOWN:
            if (touch.OnMessage(msg, wp)) return 0;
            if (touchpad) touchpad->OnPointerDown(wp);
            break;
        case WM_MOUSEWHEEL:
        case WM_MOUSEHWHEEL:
            Wheel(wp, lp, msg == WM_MOUSEHWHEEL);
            return 0;
        case WM_NCMOUSEMOVE:
            // The title bar is over the content, which sees the pointer pass there as anywhere else in it.
            if (wp == HTCAPTION && !fullScreen) {
                if (!trackingBarLeave) {
                    TRACKMOUSEEVENT track{sizeof track, TME_LEAVE | TME_NONCLIENT, hwnd, 0};
                    trackingBarLeave = TrackMouseEvent(&track) != FALSE;
                }
                POINT at{GET_X_LPARAM(lp), GET_Y_LPARAM(lp)};
                ScreenToClient(hwnd, &at);
                Pointer(PointerEvent::Type::Move, MAKELPARAM(at.x, at.y), 0);
            }
            break;
        case WM_NCMOUSELEAVE:
            trackingBarLeave = false;
            if (!PointerStays(HTCLIENT)) PointerNoPosition(PointerEvent::Type::Leave);
            break;
        case WM_MOUSELEAVE:
            trackingLeave = false;
            if (!PointerStays(HTCAPTION)) PointerNoPosition(PointerEvent::Type::Leave);
            return 0;
        case WM_LBUTTONDOWN:
        case WM_RBUTTONDOWN:
        case WM_MBUTTONDOWN:
        {
            const int button = msg == WM_LBUTTONDOWN ? 0 : msg == WM_RBUTTONDOWN ? 1 : 2;
            pointerDown |= 1u << button;
            SetCapture(hwnd);
            Pointer(PointerEvent::Type::Down, lp, button);
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_RBUTTONUP:
        case WM_MBUTTONUP:
        {
            // The capture lasts until the last button goes up.
            const int button = msg == WM_LBUTTONUP ? 0 : msg == WM_RBUTTONUP ? 1 : 2;
            pointerDown &= ~(1u << button);
            if (pointerDown == 0 && GetCapture() == hwnd) ReleaseCapture();
            Pointer(PointerEvent::Type::Up, lp, button);
            return 0;
        }
        case WM_CANCELMODE:
        case WM_CAPTURECHANGED:
            if (pointerDown != 0) {
                pointerDown = 0;
                PointerNoPosition(PointerEvent::Type::Cancel);
            }
            break;
        case kResizeMessage: {
            const double scale = ScaleOfWindow();
            SetWindowPos(hwnd, nullptr, 0, 0, static_cast<int>(std::lround(static_cast<double>(wp) * scale)),
                         static_cast<int>(std::lround(static_cast<double>(lp) * scale)), SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case kGrowMessage:
            BeginGrow(static_cast<double>(wp), lp != 0);
            return 0;
        case kPopupFadeMessage:
            StepPopupFade();
            return 0;
        case kFrameMessage:
            OnFrame();
            RunDueCall();
            return 0;
        case kZoomMessage:
            BeginZoom();
            return 0;
        case kPerformMessage: RunPerforms(); return 0;
        case kSoonMessage: RequestFrame(); return 0;
        case kTileMessage:
            BeginTile(static_cast<Window::TilingPosition>(wp));
            return 0;
        case kFullScreenMessage:
            ToggleFullScreenNow();
            return 0;
        case WM_TIMER:
            if (wp == kAccessibilityTimer) {
                KillTimer(hwnd, kAccessibilityTimer);
                if (accessibility) accessibility->Run();
                return 0;
            }
            if (wp == kRestoreTimer) {
                EndRestore();
                return 0;
            }
            if (wp == kBackdropTimer || wp == kCaretTimer) {
                KillTimer(hwnd, wp);
                RequestFrame();
                return 0;
            }
            if (wp == kCallTimer) {
                KillTimer(hwnd, kCallTimer);
                RunDueCall();
                // The system's timer may come a little early.
                if (callIn) SetTimer(hwnd, kCallTimer, static_cast<UINT>(std::clamp(std::ceil((callAt - NowSeconds()) * 1000.0), 1.0, 60000.0)), nullptr);
                return 0;
            }
            if (wp == kTouchTimer) {
                touch.OnTimer();
                return 0;
            }
            if (wp == kCoverTimer) {
                KillTimer(hwnd, kCoverTimer);
                coverLooked = -1.0;
                RequestFrame();
                return 0;
            }
            if (wp == kZoomTimer) {
                KillTimer(hwnd, kZoomTimer);
                if (zoom.Active() || grow || tiling) PostFrameMessage();
                return 0;
            }
            break;
        case WM_NCLBUTTONDBLCLK:
            // The title bar's double click: the default action is Fill (WindowBehavior.md "Title bar double-click"), the zoom; Control suppresses it.
            if (wp == HTCAPTION) {
                if ((GetKeyState(VK_CONTROL) & 0x8000) == 0) BeginZoom();
                return 0;
            }
            break;
        case WM_CLOSE:
        case kRequestCloseMessage:
            if (states) {
                states->PerformClose(AnimateTransforms());
                MirrorStates();
            }
            return 0;
        case kCloseMessage:
            if (states) {
                states->Close(false);
                MirrorStates();
            }
            return 0;
        case kRestoreMessage:
            if (states) states->Deminiaturize(true);
            if (!IsIconic(main) && (GetWindowLongPtrW(main, GWL_EXSTYLE) & WS_EX_NOACTIVATE) == 0) SetForegroundWindow(main);
            return 0;
        case WM_DESTROY:
            touchpad.reset();
            accessibility.reset();
            EndDrops();
            if (shadow != nullptr) DestroyWindow(shadow);
            gone = true;
            if (callbacks.closed) callbacks.closed();
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    //@own: the shadow window's messages, Notes\Platform\WindowPlacement.md option B
    LRESULT ShadowMessage(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        switch (msg) {
        case WM_NCCALCSIZE:
            if (wp) return 0;
            break;
        case WM_NCHITTEST:
            return ShadowHitTest(lp);
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_NCLBUTTONDOWN: {
            // The press in the exterior band starts the system sizing loop of the main window.
            const WPARAM direction = SizingDirection(wp);
            if (direction != 0) {
                PostMessageW(main, WM_SYSCOMMAND, SC_SIZE + direction, lp);
                return 0;
            }
            break;
        }
        default:
            break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    //@own: window procedure of the main window, dispatching to its host
    static LRESULT CALLBACK MainProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* impl = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCDESTROY) SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (impl == nullptr) return DefWindowProcW(hwnd, msg, wp, lp);
        return impl->MainMessage(hwnd, msg, wp, lp);
    }

    //@own: window procedure of the shadow window, dispatching to its host
    // The system sends the wheel to the window under the pointer, and DefWindowProc hands it on to a parent only, never to an owner.
    //@own: an overlay's or a popup's messages: the wheel over it is its owner's (the main window's, whose popups take it)
    static LRESULT CALLBACK OverlayProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_MOUSEWHEEL || msg == WM_MOUSEHWHEEL)
            if (const HWND owner = GetWindow(hwnd, GW_OWNER); owner != nullptr) return SendMessageW(owner, msg, wp, lp);
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    static LRESULT CALLBACK ShadowProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
        }
        auto* impl = reinterpret_cast<Impl*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_NCDESTROY) SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (impl == nullptr) return DefWindowProcW(hwnd, msg, wp, lp);
        return impl->ShadowMessage(hwnd, msg, wp, lp);
    }

    //@own: registration of the three window classes (main, shadow, the full-screen overlay), once per process
    static bool RegisterClasses(std::string* error) {
        static std::once_flag once;
        static bool ok = true;
        static std::string message;
        std::call_once(once, [] {
            HINSTANCE instance = GetModuleHandleW(nullptr);
            WNDCLASSEXW c{};
            c.cbSize = sizeof c;
            c.hInstance = instance;
            c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            // The program's own icon, the first it carries, as the system shows the file; without one the system gives its own.
            EnumResourceNamesW(nullptr, RT_GROUP_ICON, [](HMODULE, LPCWSTR, LPWSTR name, LONG_PTR to) -> BOOL {
                auto& kind = *reinterpret_cast<WNDCLASSEXW*>(to);
                const auto load = [&](int across, int down) { return static_cast<HICON>(LoadImageW(kind.hInstance, name, IMAGE_ICON, GetSystemMetrics(across), GetSystemMetrics(down), LR_SHARED)); };
                kind.hIcon = load(SM_CXICON, SM_CYICON), kind.hIconSm = load(SM_CXSMICON, SM_CYSMICON);
                return FALSE;
            }, reinterpret_cast<LONG_PTR>(&c));
            c.lpfnWndProc = MainProc;
            c.lpszClassName = kMainClass;
            if (!RegisterClassExW(&c)) {
                ok = FailWin32(&message, "RegisterClassExW(main)");
                return;
            }
            c.lpfnWndProc = ShadowProc;
            c.lpszClassName = kShadowClass;
            if (!RegisterClassExW(&c)) {
                ok = FailWin32(&message, "RegisterClassExW(shadow)");
                return;
            }
            c.lpfnWndProc = OverlayProc;
            c.lpszClassName = kOverlayClass;
            if (!RegisterClassExW(&c)) ok = FailWin32(&message, "RegisterClassExW(overlay)");
        });
        if (!ok && error != nullptr) *error = message;
        return ok;
    }
};

//@own: private constructor of the host
WindowHost::WindowHost() : impl_(std::make_unique<Impl>()) {}

//@own: the clock thread first, then the compositor, then the windows
WindowHost::~WindowHost() {
    if (impl_->renderer && impl_->callbacks.layersReleased) impl_->callbacks.layersReleased();
    if (!impl_) return;
    impl_->StopClockThread();
    impl_->StopSoonTimer();
    impl_->compositor.reset();
    impl_->callbacks.closed = {};
    if (impl_->main != nullptr && IsWindow(impl_->main)) DestroyWindow(impl_->main);
    if (impl_->shadow != nullptr && IsWindow(impl_->shadow)) DestroyWindow(impl_->shadow);
    if (impl_->overlay != nullptr && IsWindow(impl_->overlay)) DestroyWindow(impl_->overlay);
}

//@own: window host creation, placement of Notes\Platform\WindowPlacement.md option B, composed on the caller's GPU device when it gives one
std::unique_ptr<WindowHost> WindowHost::Create(Size bodyPoints, const HostCallbacks& callbacks, std::string* error,
                                               std::shared_ptr<GpuDevice> gpu) {
    // Per-monitor DPI, version 2. Already set by the process is fine as long as it is this one.
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (!AreDpiAwarenessContextsEqual(GetThreadDpiAwarenessContext(), DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) {
        Fail(error, "the process is not per-monitor DPI aware (v2)");
        return nullptr;
    }
    if (!Impl::RegisterClasses(error)) return nullptr;
    if (bodyPoints.width <= 0.0 || bodyPoints.height <= 0.0) {
        Fail(error, "WindowHost::Create: invalid body size");
        return nullptr;
    }

    std::unique_ptr<WindowHost> host(new WindowHost());
    Impl& impl = *host->impl_;
    impl.callbacks = callbacks;
    impl.gpu = gpu ? std::move(gpu) : GpuDevice::Shared(error);
    if (!impl.gpu) return nullptr;
    QueryPerformanceFrequency(&impl.frequency);

    // O6: the first window is created at the system DPI; WM_DPICHANGED follows a window to other monitors.
    const double scale = GetDpiForSystem() / 96.0;
    const int bodyW = static_cast<int>(std::lround(bodyPoints.width * scale));
    const int bodyH = static_cast<int>(std::lround(bodyPoints.height * scale));
    const Margins margins = Window::ShadowMargins(scale);
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    const int x = work.left + ((work.right - work.left) - bodyW) / 2;
    const int y = work.top + ((work.bottom - work.top) - bodyH) / 2;

    HINSTANCE instance = GetModuleHandleW(nullptr);
    impl.main = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP, kMainClass, L"Glassier", kMainStyle, x, y, bodyW, bodyH, nullptr, nullptr,
                                instance, &impl);
    if (impl.main == nullptr) {
        FailWin32(error, "CreateWindowExW(main)");
        return nullptr;
    }
    NoRoundNoBorder(impl.main);
    impl.touch.Attach(impl.main, kTouchTimer, [&impl] { return impl.ScaleOfWindow(); },
                      {[&impl](Point at) { return impl.popupOwners.empty() && impl.callbacks.touch ? impl.callbacks.touch(at) : Runtime::TouchTarget{}; },
                       [&impl](const PointerEvent& event) { impl.Touched(event); },
                       [&impl](const ScrollEvent& event) { if (impl.callbacks.scroll) impl.callbacks.scroll(event); },
                       [&impl](const Runtime::TransformEvent& event) { if (impl.callbacks.transform) impl.callbacks.transform(event); }});
    impl.touchpad = TouchpadInput::Create(impl.main, [&impl](const TouchpadPan& pan) { impl.Pan(pan); });
    impl.BeginDrops();
    SetWindowPos(impl.main, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

    const int shadowX = x - static_cast<int>(margins.left), shadowY = y - static_cast<int>(margins.top);
    const int shadowW = bodyW + static_cast<int>(margins.left + margins.right);
    const int shadowH = bodyH + static_cast<int>(margins.top + margins.bottom);
    impl.shadow = CreateWindowExW(WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_NOREDIRECTIONBITMAP, kShadowClass,
                                  L"GlassierShadow", WS_POPUP, shadowX, shadowY, shadowW, shadowH, nullptr, nullptr, instance, &impl);
    if (impl.shadow == nullptr) {
        FailWin32(error, "CreateWindowExW(shadow)");
        return nullptr;
    }
    NoRoundNoBorder(impl.shadow);

    std::string message;
    {
        Impl* self = &impl;
        Window::StateCallbacks stateCallbacks;
        stateCallbacks.notify = [self](Window::Notification n) {
            self->MirrorStates();
            if (self->callbacks.notification) self->callbacks.notification(n);
        };
        stateCallbacks.shouldClose = [self] { return !self->callbacks.shouldClose || self->callbacks.shouldClose(); };
        stateCallbacks.effect = [self](const Window::Effect& e) { self->OnEffect(e); };
        impl.states = std::make_unique<Window::WindowStateMachine>(std::move(stateCallbacks));
    }
    impl.compositor = Compositor::Create(impl.gpu, &message);
    if (!impl.compositor) {
        if (error != nullptr) *error = message;
        return nullptr;
    }
    impl.color = std::make_unique<WindowColor>(impl.main, [target = impl.main] { PostMessageW(target, kColorMessage, 0, 0); });
    if (impl.color->Refresh()) impl.compositor->SetWhite(impl.color->Get().white);
    impl.mainTarget = impl.compositor->AddTarget(impl.main, &message);
    impl.shadowTarget = impl.mainTarget < 0 ? -1 : impl.compositor->AddTarget(impl.shadow, &message);
    if (impl.mainTarget < 0 || impl.shadowTarget < 0) {
        if (error != nullptr) *error = message;
        return nullptr;
    }
    return host;
}

//@own: frame request, safe from any thread
void WindowHost::RequestFrame() {
    impl_->RequestFrame();
}

//@own: the events given to popups
void WindowHost::BeginPopups(PopupEvents events, std::size_t base) {
    impl_->BeginPopups(std::move(events), base);
}

//@own: a popup shown
bool WindowHost::ShowPopup(std::size_t level, PopupRequest request, std::string* error) {
    return impl_->ShowPopup(level, std::move(request), error);
}

//@own: a popup drawn again
bool WindowHost::UpdatePopup(std::size_t level, std::string* error) {
    return impl_->UpdatePopup(level, error);
}

//@own: a popup's window scaled and faded
bool WindowHost::SetPopupEffect(std::size_t level, Point pivot, double scale, double opacity, std::string* error) {
    return impl_->SetPopupEffect(level, pivot, scale, opacity, error);
}

//@own: OLE's
bool WindowHost::HasDrags() { return true; }
//@own: a drag out of the window
Runtime::DropOperation WindowHost::RunDrag(const Runtime::Transfer& transfer, DragPicture picture, bool* released) { return impl_->RunDrag(transfer, std::move(picture), released); }

//@own: popups ended
void WindowHost::ClosePopups(std::size_t level, double seconds) {
    impl_->ClosePopups(level, seconds);
}

//@own: the events taken back
void WindowHost::EndPopups(std::size_t base) {
    impl_->EndPopups(base);
}

//@own: the popups' next time
void WindowHost::RequestPopupTick(double seconds, std::size_t base) {
    impl_->RequestPopupTick(seconds, base);
}

//@own: where a popup may be
Rect WindowHost::PopupArea() const {
    return impl_->PopupArea();
}

//@own: the popups' renderer
WindowRenderer* WindowHost::PopupRenderer(std::size_t level, std::string* error) {
    return impl_->PopupRenderer(level, error);
}

//@own: the body's last frame
bool WindowHost::ReadBody(Image& out, std::string* error) {
    return impl_->TreeBody(out, error);
}

//@own: the screen at a frame
bool WindowHost::ReadScreen(const Rect& frame, Image& out, std::string* error) const {
    return impl_->ReadScreen(frame, out, error);
}

//@own: a frame asked for later
void WindowHost::RequestFrameIn(double seconds) {
    impl_->RequestFrameIn(seconds);
}

//@own: a call for the thread of Run
void WindowHost::Perform(std::function<void()> run) {
    impl_->Perform(std::move(run));
}

//@own: windows of their own over this one
bool WindowHost::HasPopups() { return true; }

//@own: a call asked for later
void WindowHost::CallIn(double seconds, std::function<void()> run) {
    impl_->CallIn(seconds, std::move(run));
}

//@own: shows the windows (not activated when the main window carries WS_EX_NOACTIVATE)
void WindowHost::Show() {
    Impl& impl = *impl_;
    // The first show is an order-in: with animations on, the window comes up through the order-in transform.
    impl.states->OrderFront(impl.AnimateTransforms());
    impl.MirrorStates();
    impl.RequestFrame();
}

//@own: the thread's messages until this window is gone
int WindowHost::Run() {
    Show();
    return RunShown();
}

//@own: see the header
int WindowHost::RunShown() {
    PumpUntil([this] { return impl_->gone; });
    return impl_->exitCode;
}

//@own: as the system steps the windows of a program that leaves their place to it
void WindowHost::PlaceBeside(const WindowHost& other, double points) {
    RECT from{}, own{};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    if (!GetWindowRect(other.impl_->main, &from) || !GetWindowRect(impl_->main, &own) || !GetMonitorInfoW(MonitorFromWindow(other.impl_->main, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    const int step = static_cast<int>(std::lround(points * Scale()));
    int x = from.left + step, y = from.top + step;
    if (x + (own.right - own.left) > monitor.rcWork.right || y + (own.bottom - own.top) > monitor.rcWork.bottom) x = monitor.rcWork.left + step, y = monitor.rcWork.top + step;
    SetWindowPos(impl_->main, nullptr, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

//@own: see the header
int WindowHost::ExitCode() const { return impl_->exitCode; }

//@own: close at once, safe from any thread
void WindowHost::Close() {
    PostMessageW(impl_->main, kCloseMessage, 0, 0);
}

//@own: the close button's action, safe from any thread
void WindowHost::RequestClose() {
    PostMessageW(impl_->main, kRequestCloseMessage, 0, 0);
}

//@own: deminiaturize, safe from any thread
void WindowHost::Restore() {
    PostMessageW(impl_->main, kRestoreMessage, 0, 0);
}

//@own: orderWindow:relativeTo: below, through the system's z order; posted to the window's own thread, for the two may be on different ones
void WindowHost::OrderBelow(const WindowHost& other) {
    if (IsIconic(impl_->main)) return;
    SetWindowPos(impl_->main, other.impl_->main, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_ASYNCWINDOWPOS);
}

//@own: the order-in and order-out transforms on or off; off, a window is shown and hidden at once, as it is when the system asks for less motion
void WindowHost::SetTransformsAnimated(bool animated) {
    impl_->transformsAnimated = animated;
}

//@own: whether a window transform is running
bool WindowHost::IsTransforming() const {
    return impl_->transformActive.load();
}

//@own: the state machine's miniaturized flag
bool WindowHost::IsMiniaturized() const {
    return impl_->miniaturizedFlag.load();
}

//@own: the state machine's visible flag
bool WindowHost::IsOrderedIn() const {
    return impl_->orderedInFlag.load();
}

//@own: the state machine's closed flag
bool WindowHost::IsClosed() const {
    return impl_->closedFlag.load();
}

//@own: verification hook, set before Run
void WindowHost::SetAnimationTrace(std::function<void(const AnimationTrace&)> trace) {
    impl_->animationTrace = std::move(trace);
}

//@own: programmatic resize of the body, posted to the thread of Run
void WindowHost::ResizeBody(Size bodyPoints) {
    PostMessageW(impl_->main, kResizeMessage, static_cast<WPARAM>(std::lround(bodyPoints.width)),
                 static_cast<LPARAM>(std::lround(bodyPoints.height)));
}

//@own: the growth, on the thread of Run
void WindowHost::GrowBody(double width, bool keepsRight) {
    PostMessageW(impl_->main, kGrowMessage, static_cast<WPARAM>(std::lround(width)), keepsRight ? 1 : 0);
}

//@own: the window's text, which nothing of ours draws
void WindowHost::SetTitle(const std::string& utf8) {
    std::wstring wide(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), -1, wide.data(), static_cast<int>(wide.size()));
    SetWindowTextW(impl_->main, wide.c_str());
}

//@own: the toolbar the hit test places the traffic lights by
void WindowHost::SetTitlebarToolbar(const Window::TitlebarToolbar& toolbar) {
    impl_->toolbar = toolbar;
}

//@own: whether frames are drawn while nothing of the window can be seen
void WindowHost::SetDrawsCovered(bool draws) {
    impl_->drawsCovered = draws;
}

//@own: an OverlayHost's here (see the header)
void WindowHost::SetOwnFrame(const Margins&) {}

//@own: the system's snap and zoom go with the styles that ask for them, the edges with the hit test
void WindowHost::SetFixedSize() {
    impl_->fixedSize = true;
    SetWindowLongPtrW(impl_->main, GWL_STYLE, GetWindowLongPtrW(impl_->main, GWL_STYLE) & ~static_cast<LONG_PTR>(WS_THICKFRAME | WS_MAXIMIZEBOX));
}

// y from the bottom is min(round(0.75 of the free height), the free height).
//@re D AppKit -[NSWindow center]
void WindowHost::Center(double across) {
    RECT r{};
    MONITORINFO monitor{};
    monitor.cbSize = sizeof monitor;
    if (!GetWindowRect(impl_->main, &r) || !GetMonitorInfoW(MonitorFromWindow(impl_->main, MONITOR_DEFAULTTONEAREST), &monitor)) return;
    const RECT& work = monitor.rcWork;
    const LONG free = std::max<LONG>((work.bottom - work.top) - (r.bottom - r.top), 0);
    SetWindowPos(impl_->main, nullptr, work.left + ((work.right - work.left) - (r.right - r.left)) / 2 + std::lround(across * Scale()), work.top + free - std::min<LONG>(std::lround(0.75 * free), free), 0, 0,
                 SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

//@own: frames fully presented, for a verification run
std::uint64_t WindowHost::FramesPresented() const {
    return impl_->framesPresented.load();
}

//@own: verification hook, set before Run
void WindowHost::SetFrameTrace(std::function<void(const FrameTrace&)> trace) {
    impl_->trace = std::move(trace);
}

//@own: native minimize
void WindowHost::Minimize() {
    SendMessageW(impl_->main, WM_SYSCOMMAND, SC_MINIMIZE, 0);
}

//@own: the zoom animation on or off, for a verification run and for an application that wants none
void WindowHost::SetZoomAnimated(bool animated) {
    impl_->zoomAnimated = animated;
}

//@own: whether a zoom animation is running
bool WindowHost::IsAnimating() const {
    return impl_->zoomActive.load();
}

//@own: verification hook, set before Run
void WindowHost::SetSnapshotTrace(std::function<void(const SnapshotTrace&)> trace) {
    impl_->snapshotTrace = std::move(trace);
}

//@own: the body size of the last frame presented, for a verification run
Size WindowHost::PresentedBodyPixels() const {
    return {static_cast<double>(impl_->presentedWidthAtomic.load()), static_cast<double>(impl_->presentedHeightAtomic.load())};
}

//@own: whether the shadow window is shown, for a verification run
bool WindowHost::ShadowShown() const {
    return IsWindowVisible(impl_->shadow) != FALSE;
}

//@own: the zoom button's click: the zoom animation to the work area or back, carried out on the thread of Run
void WindowHost::ToggleZoom() {
    SendMessageW(impl_->main, kZoomMessage, 0, 0);
}

//@own: a position of the zoom button's menu, carried out on the thread of Run
void WindowHost::Tile(Window::TilingPosition position) {
    PostMessageW(impl_->main, kTileMessage, static_cast<WPARAM>(position), 0);
}

//@own: a window goes anywhere on Windows
bool WindowHost::CanTile(Window::TilingPosition) { return true; }

//@own: the green button's toggleFullScreen:, carried out on the thread of Run
void WindowHost::ToggleFullScreen() {
    SendMessageW(impl_->main, kFullScreenMessage, 0, 0);
}

//@own: whether the window is in full screen
bool WindowHost::IsFullScreen() const {
    return impl_->fullScreen.load();
}

//@own: whether the main window is maximized
bool WindowHost::IsZoomed() const {
    return ::IsZoomed(impl_->main) != FALSE;
}

//@own: the body size in points
Size WindowHost::BodyPoints() const {
    return impl_->BodyPoints();
}

//@own: device pixels per point, O6
double WindowHost::Scale() const {
    return impl_->ScaleOfWindow();
}

} // namespace Glassier::Platform
