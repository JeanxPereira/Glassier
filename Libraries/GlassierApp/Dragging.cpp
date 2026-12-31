#include <GlassierApp/Dragging.h>

#include <cmath>
#include <optional>
#include <utility>

namespace Glassier::App {

struct Dragging::Impl {
    struct Drag {
        Runtime::Transfer transfer;
        Rect frame{};      // the view when it was lifted
        Point pressed{}, at{};
        bool runs = false;   // the system has it
    };
    std::shared_ptr<Impl*> self = std::make_shared<Impl*>(this);
    std::function<Runtime::DropOperation(Runtime::DropPhase, Point, const Runtime::Transfer&)> drop;
    std::function<void()> wake;
    Platform::WindowHost* host = nullptr;
    std::optional<Drag> drag;
    std::unique_ptr<Components::ViewPicture> picture;

    ~Impl() { *self = nullptr; }
    //@own: the image where the pointer has taken it
    Rect Frame() const { return {drag->frame.x + drag->at.x - drag->pressed.x, drag->frame.y + drag->at.y - drag->pressed.y, drag->frame.width, drag->frame.height}; }
    void Run();
    void End();
};

//@own: no drag yet
Dragging::Dragging(std::function<Runtime::DropOperation(Runtime::DropPhase, Point, const Runtime::Transfer&)> drop) : impl_(std::make_unique<Impl>()) { impl_->drop = std::move(drop); }
//@own: with what it holds
Dragging::~Dragging() = default;
//@own: the window the image is of
void Dragging::SetHost(Platform::WindowHost* host) { impl_->host = host; }
//@own: what asks for a frame
void Dragging::SetWake(std::function<void()> wake) { impl_->wake = std::move(wake); }
//@own: whether a drag goes on within the window
bool Dragging::Holds() const { return impl_->drag && !impl_->drag->runs; }

//@own: see the header
bool Dragging::Take(Components::HostingView& view, Point offset) {
    const std::optional<Runtime::DragLift> lift = view.Input().TakeLift();
    if (!lift || impl_->drag) return false;
    Runtime::Transfer transfer = lift->carries();
    view.OnPointer(Runtime::PointerPhase::Cancel, lift->pressed);
    if (transfer.Empty()) return true;
    impl_->picture = view.PictureOf(*lift, transfer.group);
    Rect frame = lift->frame;
    if (lift->transform) {
        // The view's own size about where its middle is.
        const Rect around = lift->transform->Around(frame);
        frame.x = around.x + (around.width - frame.width) * 0.5, frame.y = around.y + (around.height - frame.height) * 0.5;
    }
    const Point pressed{lift->pressed.x + offset.x, lift->pressed.y + offset.y};
    impl_->drag = Impl::Drag{std::move(transfer), {frame.x + offset.x, frame.y + offset.y, frame.width, frame.height}, pressed, pressed, impl_->host != nullptr && Platform::WindowHost::HasDrags()};
    // The system's loop runs until the drag is over: between two events, not inside this one.
    if (impl_->drag->runs)
        impl_->host->Perform([held = std::weak_ptr<Impl*>(impl_->self)] {
            const std::shared_ptr<Impl*> there = held.lock();
            if (there && *there) (*there)->Run();
        });
    return true;
}

//@own: the system's drag, to its end
void Dragging::Impl::Run() {
    if (!drag || !host) return End();
    Platform::DragPicture shown;
    const Rect room = picture ? picture->Extent() : Rect{0.0, 0.0, drag->frame.width, drag->frame.height};
    shown.frame = {drag->frame.x + room.x, drag->frame.y + room.y, room.width, room.height}, shown.pressed = drag->pressed;
    shown.layers = [this, room](Platform::WindowRenderer& to, double scale, std::string*) {
        if (!picture) return true;
        picture->Update(to.Context(), to.Layers(), {-room.x, -room.y}, {room.width, room.height}, scale);
        to.Layers().SetRoot(&picture->Root());
        return true;
    };
    // The window, and this with it, may be gone when the drag is over.
    const std::weak_ptr<Impl*> held = self;
    const Runtime::Transfer transfer = drag->transfer;
    bool released = false;
    host->RunDrag(transfer, std::move(shown), &released);
    const std::shared_ptr<Impl*> there = held.lock();
    if (!there || !*there) return;
    End();
    if (transfer.ended) transfer.ended(released);
}

//@own: the drag over, its image gone
void Dragging::Impl::End() {
    drag.reset();
    // The host's renderer keeps the layers of its last picture until the next one.
    if (!host || !Platform::WindowHost::HasDrags()) picture.reset();
    if (wake) wake();
}

//@own: a drag within the window: over the views, and let go
void Dragging::Pointer(const Platform::PointerEvent& event) {
    if (!Holds()) return;
    using Phase = Runtime::PointerPhase;
    const Phase phase = Platform::PhaseOf(event.type);
    if (phase == Phase::Cancel) return Cancel();
    if (phase == Phase::Leave) return;
    impl_->drag->at = event.position;
    if (phase != Phase::Up) {
        impl_->drop(Runtime::DropPhase::Over, event.position, impl_->drag->transfer);
        return;
    }
    const Runtime::Transfer transfer = impl_->drag->transfer;
    impl_->End();
    impl_->drop(Runtime::DropPhase::Drop, event.position, transfer);
    if (transfer.ended) transfer.ended(true);
}

//@own: a drag within the window given up
void Dragging::Cancel() {
    if (!Holds()) return;
    const Runtime::Transfer transfer = impl_->drag->transfer;
    impl_->End();
    impl_->drop(Runtime::DropPhase::Leave, {}, transfer);
    if (transfer.ended) transfer.ended(false);
}

//@own: see the header
std::vector<Render::Layer*> Dragging::Layers(Platform::WindowRenderer& renderer, Size body, double scale) {
    if (!Holds() || !impl_->picture) return {};
    const Rect frame = impl_->Frame();
    const auto snapped = [&](double at) { return std::lround(at * scale) / scale; };
    impl_->picture->Update(renderer.Context(), renderer.Layers(), {snapped(frame.x), snapped(frame.y)}, body, scale);
    return {&impl_->picture->Root()};
}

//@own: see the header
void Dragging::Release() { impl_->drag.reset(), impl_->picture.reset(); }

} // namespace Glassier::App
