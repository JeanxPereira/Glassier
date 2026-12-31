#include <Glassier/Window/PopoverHost.h>

#include <Glassier/Components/Menu.h>
#include <Glassier/Render/PathField.h>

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

//@own: popovers over a host
PopoverHost::PopoverHost(WindowHost& host) : host_(host) {}

//@own: nothing of the host's is left open
PopoverHost::~PopoverHost() = default;

//@own: the layers given back
void PopoverHost::Release() {
    layers_.reset();
    open_ = going_ = moving_ = false;
}

// -[NSPopover showRelativeToRect:ofView:preferredEdge:]: the frame placed in the screen's visible frame, the window ordered in on its
// transform animation (type 18), the events its own while it is open.
//@own: the popover placed, drawn over what is behind it and shown at the start of its spring
bool PopoverHost::Show(PopoverRequest request, Appearance appearance, std::function<void(const std::function<void()>&)> perform, std::string* error) {
    if (open_) End();
    request_ = std::move(request);
    perform_ = std::move(perform);
    appearance_ = appearance;
    screen_ = {};
    if (!host_.ReadBody(body_, error)) return false;
    Place();
    std::string why;
    if (Components::MenuLeavesBody(body_, placement_.frame, host_.Scale()) && host_.ReadScreen(placement_.frame, screen_, &why)) {
        screenFrame_ = placement_.frame;
        Place();
    }

    PopupEvents events;
    events.windowKeys = request_.windowKeys;
    events.pointer = [this](const PointerEvent& event) {
        if (!open_ || going_) return;
        using Type = PointerEvent::Type;
        const Point in{event.position.x - placement_.frame.x, event.position.y - placement_.frame.y};
        const bool inside = Render::PathWinding(outline_, in) != 0;
        if (event.type == Type::Down) {
            // A transient popover closes for a press outside it.
            if (!inside) {
                Close();
                return;
            }
            pressed_ = true;
        }
        const bool left = inside_ && !inside && !pressed_;
        inside_ = inside;
        if ((inside || pressed_ || left) && request_.pointer) {
            PointerEvent forwarded = event;
            if (left) forwarded.type = Type::Leave;
            const Rect content = placement_.Content();
            forwarded.position = {event.position.x - content.x, event.position.y - content.y};
            request_.pointer(forwarded);
        }
        if (event.type == Type::Up || event.type == Type::Cancel) pressed_ = false;
    };
    events.wheel = [this](Point position, double lines) {
        if (!open_ || going_ || !request_.wheel) return;
        const Rect content = placement_.Content();
        if (Render::PathWinding(outline_, {position.x - placement_.frame.x, position.y - placement_.frame.y}) != 0)
            request_.wheel({position.x - content.x, position.y - content.y}, lines);
    };
    events.key = [this](Runtime::Key key, Runtime::KeyPhase phase) {
        if (!open_ || going_) return;
        if (request_.key && request_.key(key, phase)) return;
        if (key == Runtime::Key::Escape && phase == Runtime::KeyPhase::Down) Close();
    };
    events.tick = [this] { Tick(); };
    events.dismissed = [this] { End(); };
    host_.BeginPopups(std::move(events));
    open_ = true, going_ = false, moving_ = true, pressed_ = inside_ = false;
    since_ = Now();
    if (Draw(error)) {
        host_.RequestPopupTick(0.001);
        return true;
    }
    End();
    return false;
}

//@own: the frame, the outline and the picture behind for the request's content; outside the body the screen is the one the popover came over
void PopoverHost::Place() {
    const double scale = host_.Scale();
    const Rect area = host_.PopupArea();
    placement_ = Components::PlacePopover(request_.positioning, request_.content, request_.preferred, area, area);
    const Rect frame = placement_.frame;
    outline_ = Render::FlattenPath(Material::PopoverPath({0.0, 0.0, frame.width, frame.height}, placement_.edge, placement_.position), scale);
    Image screen;
    if (screen_.width > 0) {
        screen.width = static_cast<int>(std::lround(frame.width * scale)), screen.height = static_cast<int>(std::lround(frame.height * scale));
        screen.rgba.resize(static_cast<std::size_t>(screen.width) * static_cast<std::size_t>(screen.height) * 4);
        const int left = static_cast<int>(std::lround((frame.x - screenFrame_.x) * scale)), top = static_cast<int>(std::lround((frame.y - screenFrame_.y) * scale));
        for (int y = 0; y < screen.height; ++y)
            for (int x = 0; x < screen.width; ++x) {
                const int fromX = std::clamp(x + left, 0, screen_.width - 1), fromY = std::clamp(y + top, 0, screen_.height - 1);
                std::copy_n(screen_.rgba.begin() + (static_cast<std::ptrdiff_t>(fromY) * screen_.width + fromX) * 4, 4,
                            screen.rgba.begin() + (static_cast<std::ptrdiff_t>(y) * screen.width + x) * 4);
            }
    }
    behind_ = Components::MenuBackdrop(body_, frame, scale, screen.width > 0 ? &screen : nullptr);
    key_ = "popover behind " + std::to_string(++pictures_);
}

//@own: the popover placed and drawn again for a content of another size
void PopoverHost::Resize(Size content) {
    if (!open_ || going_ || (content.width == request_.content.width && content.height == request_.content.height)) return;
    request_.content = content;
    PlaceAgain();
}

//@own: the popover placed and drawn again about a rectangle that moved
void PopoverHost::Move(Rect positioning) {
    const Rect& was = request_.positioning;
    if (!open_ || going_ || (positioning.x == was.x && positioning.y == was.y && positioning.width == was.width && positioning.height == was.height)) return;
    request_.positioning = positioning;
    PlaceAgain();
}

//@own: see the header
std::optional<Rect> PopoverHost::Content() const {
    if (!open_ || going_) return std::nullopt;
    return placement_.Content();
}

//@own: an open popover's new place drawn
void PopoverHost::PlaceAgain() {
    Place();
    std::string error;
    if (!Draw(&error)) {
        std::fprintf(stderr, "PopoverHost: %s\n", error.c_str());
        End();
        return;
    }
    host_.RequestPopupTick(0.001);
}

//@own: the popup shown or drawn again: the layers at the placement, the shadow of its shape
bool PopoverHost::Draw(std::string* error) {
    try {
        WindowRenderer* renderer = host_.PopupRenderer(0, error);
        if (renderer == nullptr) return false;
        if (!layers_) layers_ = Components::PopoverLayers::Create(renderer->Context());
        const double scale = host_.Scale();
        PopupRequest popup;
        popup.frame = placement_.frame;
        popup.frame.x = std::lround(popup.frame.x * scale) / scale, popup.frame.y = std::lround(popup.frame.y * scale) / scale;
        popup.cornerRadius = 0.0;
        const Components::PopoverShadow shadow = Components::PopoverShadowOf(placement_, appearance_, ActiveState::Active, scale);
        popup.shadow = {shadow.image, shadow.marginPx};
        const Components::PopoverMotion motion = Components::PopoverShowMotion(going_ ? 1.0e9 : Now() - since_);
        popup.pivot = placement_.pivot, popup.scale = motion.scale, popup.opacity = motion.alpha;
        popup.layers = [this](WindowRenderer& to, double scaleNow, std::string* why) {
            if (!open_ || !layers_) return true;
            const Rect content = placement_.Content();
            const Rect inFrame{content.x - placement_.frame.x, content.y - placement_.frame.y, content.width, content.height};
            Render::Layer* const over =
                request_.layers ? request_.layers(to, inFrame, layers_->Adapted().value_or(appearance_), scaleNow, why) : nullptr;
            if (request_.layers && over == nullptr) return false;
            if (!layers_->Update(to.Layers(), placement_, behind_, key_, appearance_, scaleNow, over, Now(), why)) return false;
            to.Layers().SetRoot(&layers_->Root());
            return true;
        };
        return host_.ShowPopup(0, std::move(popup), error);
    } catch (const std::exception& e) {
        if (error != nullptr) *error = e.what();
        return false;
    }
}

//@own: the content drawn again
void PopoverHost::Invalidate() {
    if (!open_ || going_) return;
    std::string error;
    if (!host_.UpdatePopup(0, &error)) {
        std::fprintf(stderr, "PopoverHost: %s\n", error.c_str());
        End();
        return;
    }
    host_.RequestPopupTick(0.001);
}

// Types 18 and 19 of the window transform animation, about the anchor point.
//@own: a step of the spring the window comes or goes on, and of the glass's adaptation
void PopoverHost::Tick() {
    if (!open_) return;
    std::string error;
    const double now = Now();
    if (moving_) {
        const Components::PopoverMotion motion = going_ ? Components::PopoverCloseMotion(now - since_) : Components::PopoverShowMotion(now - since_);
        if (going_ && motion.done) {
            End();
            return;
        }
        if (!host_.SetPopupEffect(0, placement_.pivot, motion.scale, motion.alpha, &error)) {
            std::fprintf(stderr, "PopoverHost: %s\n", error.c_str());
            End();
            return;
        }
        moving_ = !motion.done;
    }
    // The glass measures what is behind it and changes its scheme on its own times.
    const bool adapting = !going_ && layers_ && layers_->Adapting();
    const std::optional<double> due = !going_ && layers_ ? layers_->AdaptationDue() : std::nullopt;
    const bool changed = std::exchange(woken_, false);
    const bool content = !going_ && request_.moving && request_.moving();
    if (!going_ && (adapting || content || changed || (due && *due <= now)) && !host_.UpdatePopup(0, &error)) {
        std::fprintf(stderr, "PopoverHost: %s\n", error.c_str());
        End();
        return;
    }
    const std::optional<double> wake = !going_ && request_.wake ? request_.wake() : std::nullopt;
    if (moving_ || adapting || content) {
        host_.RequestPopupTick(0.001);
        return;
    }
    double next = -1.0;
    if (due) next = std::max(*due - now, 0.001);
    if (wake && (next < 0.0 || *wake < next)) next = std::max(*wake, 0.001), woken_ = true;
    host_.RequestPopupTick(next);
}

// _NSPopoverCloseAndAnimate: the order-out animation, then the end.
//@own: the spring the window goes on begun
void PopoverHost::Close() {
    if (!open_ || going_) return;
    going_ = true, moving_ = true;
    since_ = Now();
    host_.RequestPopupTick(0.001);
}

//@own: the window gone, the events the body's again, the owner told
void PopoverHost::End() {
    if (!open_) return;
    open_ = going_ = moving_ = false;
    host_.EndPopups();
    host_.ClosePopups(0, 0.0);
    const std::function<void()> closed = std::exchange(request_.closed, nullptr);
    request_ = {};
    if (closed && perform_) perform_(closed);
    host_.RequestFrame();
}

} // namespace Glassier::Platform
