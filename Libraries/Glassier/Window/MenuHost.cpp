#include <Glassier/Window/MenuHost.h>

#include <Glassier/Runtime/Timing.h>
#include <Glassier/Window/Frame.h>
#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <exception>
#include <utility>

namespace Glassier::Platform {

namespace {

//@own: the steady clock in seconds
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

} // namespace

//@own: menus over a host, with the font and the symbols they are drawn with
MenuHost::MenuHost(WindowHost& host, std::filesystem::path font, std::filesystem::path symbols)
    : host_(host), font_(std::move(font)), symbols_(std::move(symbols)) {}

//@own: the layers given back
void MenuHost::Release() {
    for (const std::unique_ptr<Components::MenuLayers>& layers : layers_) layers->Release();
    session_.reset();
    shown_.clear();
}

//@own: an action goes the way of an event
std::vector<Runtime::AccessibilityNode> MenuHost::Accessibility(std::uint64_t space) {
    if (!session_) return {};
    return session_->Accessibility(space, Now(), [this](const std::function<void(Components::MenuSession&)>& run) {
        // What it chooses may let go of the session.
        if (const std::shared_ptr<Components::MenuSession> session = session_) run(*session), Follow();
    });
}

// The shadow is black: over white a pixel of it is one less its opacity.
// The reference is no larger than the menu, so the corners its edges are stretched between always fit.
//@own: the menu glass's shadow of a reference menu, the menu itself cut out, kept by appearance, scale and size
bool MenuHost::Shadow(std::size_t level, Size menu, double scale, ShadowImage* out, std::string* error) {
    constexpr double largest = 200.0, side = 56.0, below = 72.0;
    const int bodyWidth = static_cast<int>(std::lround(std::min(menu.width, largest) * scale)), bodyHeight = static_cast<int>(std::lround(std::min(menu.height, largest) * scale));
    ShadowImage& kept = shadows_[{appearance_ == Appearance::Dark, scale, bodyWidth, bodyHeight}];
    if (kept.shadow.width == 0) {
        Timing::Scope timing("menu.shadow");
        const int sidePx = static_cast<int>(std::lround(side * scale)), belowPx = static_cast<int>(std::lround(below * scale));
        const int width = bodyWidth + 2 * sidePx, height = bodyHeight + sidePx + belowPx;
        WindowRenderer* renderer = host_.PopupRenderer(base_ + level, error);
        if (renderer == nullptr || !renderer->Resize(width, height, error)) return false;
        renderer->SetDeviceScale(scale);
        Image white = Image::Make(width, height);
        for (float& v : white.rgba) v = 1.0f;
        Components::MenuLayers& layers = *layers_[level];
        layers.UpdateGlass(renderer->Layers(), {bodyWidth / scale, bodyHeight / scale}, {width / scale, height / scale}, {sidePx / scale, sidePx / scale}, white,
                            "white " + std::to_string(width) + " " + std::to_string(height), appearance_, scale);
        renderer->Layers().SetRoot(&layers.Root());
        WindowRenderer::Drawn drawn;
        Image over;
        if (!renderer->Draw(Now(), &drawn, error) || !renderer->ReadBack(over, error)) return false;
        Image shadow = Image::Make(width, height);
        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x) shadow.Pixel(x, y)[3] = 1.0f - over.Pixel(x, y)[0];
        const Margins margins{static_cast<double>(sidePx), static_cast<double>(sidePx), static_cast<double>(sidePx), static_cast<double>(belowPx)};
        Window::CutBodyOutOfShadow(shadow, bodyWidth, bodyHeight, scale * Components::MenuCornerRadius / Window::CornerRadius, margins);
        kept = {std::move(shadow), margins};
    }
    *out = kept;
    return true;
}

//@own: the session begun, its first menu shown
bool MenuHost::Show(Components::MenuRequest request, const Components::LabelMeasure& measure, Appearance appearance,
                    std::function<void(const std::function<void()>&)> perform, std::string* error, std::size_t base) {
    Timing::Scope timing("menu.open");
    if (session_) Close(0.0);
    // The layers are of the renderers of the levels they were made on.
    if (base != base_) {
        Release();
        layers_.clear();
        base_ = base;
    }
    perform_ = std::move(perform);
    appearance_ = appearance;
    const std::function<void()> closed = request.closed;
    const bool read = [&] {
        Timing::Scope reading("menu.body");
        return host_.ReadBody(body_, error);
    }();
    if (!read) {
        if (closed) perform_(closed);
        return false;
    }
    session_ = std::make_shared<Components::MenuSession>(std::move(request), measure, host_.Scale(), host_.PopupArea(), Now());
    PopupEvents events;
    events.pointer = [this](const PointerEvent& event) {
        if (!session_) return;
        using Type = PointerEvent::Type;
        const Runtime::PointerPhase phase = event.type == Type::Down ? Runtime::PointerPhase::Down : event.type == Type::Up ? Runtime::PointerPhase::Up : Runtime::PointerPhase::Move;
        session_->OnPointer(phase, event.position, Now());
        Follow();
    };
    events.wheel = [this](Point position, double lines) {
        if (session_) session_->OnWheel(position, lines, Now());
        Follow();
    };
    events.key = [this](Runtime::Key key, Runtime::KeyPhase phase) {
        if (session_) session_->OnKey(key, phase, Now());
        Follow();
    };
    events.modifiers = [this](Runtime::KeyModifiers held) { Hold(held); };
    events.tick = [this] {
        if (session_) session_->Tick(Now());
        Follow();
    };
    events.dismissed = [this] { Close(0.0); };
    host_.BeginPopups(std::move(events), base_);
    if (Sync(error)) return true;
    Close(0.0);
    return false;
}

//@own: the modifiers told to the session
void MenuHost::Hold(Runtime::KeyModifiers held) {
    if (session_) session_->Hold(held);
    Follow();
}

//@own: one level's window at the session's frame, over a picture of what is behind it
bool MenuHost::ShowLevel(std::size_t level, std::string* error) {
    const Components::MenuSession::Level& at = *session_->Levels()[level];
    const double scale = host_.Scale();
    WindowRenderer* renderer = host_.PopupRenderer(base_ + level, error);
    if (renderer == nullptr) return false;
    while (layers_.size() <= level) layers_.push_back(std::make_unique<Components::MenuLayers>());
    if (!layers_[level]->Prepare(renderer->Context(), font_, symbols_, error)) return false;
    if (shown_.size() <= level) shown_.resize(level + 1);
    PopupRequest popup;
    // Whole pixels: the glass, its mask and what is behind it are one grid.
    popup.frame = at.menu.Frame();
    popup.frame.x = std::lround(popup.frame.x * scale) / scale, popup.frame.y = std::lround(popup.frame.y * scale) / scale;
    if (!Shadow(level, {popup.frame.width, popup.frame.height}, scale, &popup.shadow, error)) return false;
    // What is behind a menu that leaves the body is the screen's, as it was when the menu came: for a cut menu the whole column it may
    // grow into, as later the screen shows the menu itself.
    Shown now{at.id, at.version, popup.frame, {}, {}, {}, {}, {}};
    const bool same = shown_[level].id == at.id;
    if (same) now.room = shown_[level].room, now.column = shown_[level].column, now.screen = std::move(shown_[level].screen);
    const bool cut = at.menu.HiddenAbove() || at.menu.HiddenBelow();
    const Rect area = host_.PopupArea();
    const Rect column = cut ? Rect{popup.frame.x, area.y, popup.frame.width, area.height} : popup.frame;
    if (!same) now.room = column;
    popup.room = now.room;
    // Over a popover the screen has it, and the body does not.
    if (!same && (base_ > 0 || Components::MenuLeavesBody(body_, column, scale))) {
        std::string why;
        if (host_.ReadScreen(column, now.screen, &why)) now.column = column;
        else now.screen = {};
    }
    const auto pixels = [scale](double points) { return static_cast<int>(std::lround(points * scale)); };
    Image part;
    if (now.screen.width > 0) {
        part = Image::Make(pixels(popup.frame.width), pixels(popup.frame.height));
        const int down = pixels(popup.frame.y) - pixels(now.column.y);
        for (int y = 0; y < part.height; ++y) {
            const float* from = now.screen.Pixel(0, std::clamp(down + y, 0, now.screen.height - 1));
            std::copy(from, from + 4 * static_cast<std::ptrdiff_t>(std::min(part.width, now.screen.width)), part.Pixel(0, y));
        }
    }
    Image behind = Components::MenuBackdrop(body_, popup.frame, scale, part.width > 0 ? &part : nullptr);
    if (base_ > 0 && part.width > 0) behind = std::move(part);
    for (std::size_t under = 0; under < level; ++under) {
        WindowRenderer* below = host_.PopupRenderer(base_ + under, error);
        Image menu;
        if (below == nullptr || !below->ReadBack(menu, error)) return false;
        const int dx = pixels(shown_[under].frame.x) - pixels(popup.frame.x), dy = pixels(shown_[under].frame.y) - pixels(popup.frame.y);
        for (int y = std::max(0, dy); y < std::min(behind.height, dy + menu.height); ++y)
            for (int x = std::max(0, dx); x < std::min(behind.width, dx + menu.width); ++x) {
                const float* from = menu.Pixel(x - dx, y - dy);
                std::copy(from, from + 4, behind.Pixel(x, y));
            }
    }
    now.behind = std::move(behind), now.key = "behind " + std::to_string(++pictures_);
    shown_[level] = std::move(now);
    popup.cornerRadius = Components::MenuCornerRadius;
    popup.layers = [this, level](WindowRenderer& to, double scaleNow, std::string*) {
        if (!session_ || level >= session_->Levels().size()) return true;
        layers_[level]->Update(to.Layers(), session_->Levels()[level]->menu, shown_[level].behind, shown_[level].key, appearance_, scaleNow);
        to.Layers().SetRoot(&layers_[level]->Root());
        return true;
    };
    return host_.ShowPopup(base_ + level, std::move(popup), error);
}

//@own: each level shown, moved or drawn again where it differs, the ones that are gone closed, the next time asked for
bool MenuHost::Sync(std::string* error) {
    // What the glass does not support is thrown by name.
    try {
        const std::vector<std::unique_ptr<Components::MenuSession::Level>>& levels = session_->Levels();
        if (shown_.size() > levels.size()) {
            host_.ClosePopups(base_ + levels.size(), 0.0);
            shown_.resize(levels.size());
        }
        for (std::size_t i = 0; i < levels.size(); ++i) {
            const Rect& frame = levels[i]->menu.Frame();
            const bool fresh = i >= shown_.size() || shown_[i].id != levels[i]->id;
            const bool moved = !fresh && (std::fabs(shown_[i].frame.y - frame.y) > 0.75 || std::fabs(shown_[i].frame.height - frame.height) > 0.5);
            if (fresh || moved) {
                if (!ShowLevel(i, error)) return false;
            } else if (shown_[i].version != levels[i]->version) {
                shown_[i].version = levels[i]->version;
                if (!host_.UpdatePopup(base_ + i, error)) return false;
            }
        }
    } catch (const std::exception& e) {
        if (error != nullptr) *error = e.what();
        return false;
    }
    const std::optional<double> next = session_->Next();
    host_.RequestPopupTick(next ? std::max(*next - Now(), 0.0) : -1.0, base_);
    return true;
}

//@own: after an event: the end, or the windows brought to the session
void MenuHost::Follow() {
    if (!session_) return;
    if (session_->Ended()) {
        Close(Components::MenuFadeSeconds);
        return;
    }
    std::string error;
    if (Sync(&error)) return;
    std::fprintf(stderr, "MenuHost: %s\n", error.c_str());
    Close(0.0);
}

//@own: the windows' end, then the chosen item's action and the owner told
void MenuHost::Close(double fade) {
    const std::shared_ptr<Components::MenuSession> session = std::exchange(session_, nullptr);
    if (!session) return;
    host_.EndPopups(base_);
    host_.ClosePopups(base_, fade);
    shown_.clear();
    if (session->Ended() && session->Action()) perform_(session->Action());
    if (session->Closed()) perform_(session->Closed());
    host_.RequestFrame();
}

} // namespace Glassier::Platform
