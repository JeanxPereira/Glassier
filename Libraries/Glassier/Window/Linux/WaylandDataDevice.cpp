#include "WaylandDataDevice.h"

#include <Glassier/Platform/Clipboard.h>
#include <Glassier/Platform/ImageIo.h>
#include "Platform/UriList.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <random>
#include <span>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

#include <csignal>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#include <wayland-client.h>

namespace Glassier::Platform {

namespace {

// The text types, the best first; the last three are what X11's programs name it.
constexpr std::array<const char*, 5> kTextTypes = {"text/plain;charset=utf-8", "text/plain", "UTF8_STRING", "TEXT", "STRING"};

constexpr const char* kFilesType = "text/uri-list";
// A picture is read in the first of them that it is offered in, and offered in the first.
constexpr std::array<const char*, 2> kPictureTypes = {"image/png", "image/jpeg"};

// This program's own drag, whose value is known by the type it is offered as: that type is of this drag alone.
struct OwnDrag {
    static inline std::mutex mutex;
    static inline std::string type;
    static inline std::optional<Runtime::Transfer> transfer;
};

thread_local WaylandDataDevice* t_device = nullptr;

// Something another program offers, and the types it can be had in.
struct Offer {
    wl_data_offer* offer = nullptr;
    std::vector<std::string> types;
    std::uint32_t action = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;   // a drag's, as the compositor settled it
    //@own: the offer given back
    ~Offer() {
        if (offer != nullptr) wl_data_offer_destroy(offer);
    }
    //@own: whether it can be had in a type
    bool Has(const char* type) const { return std::ranges::find(types, type) != types.end(); }
    //@own: the best of its text types, null without one
    const char* TextType() const {
        const auto known = std::ranges::find_if(kTextTypes, [&](const char* type) { return Has(type); });
        return known != kTextTypes.end() ? *known : nullptr;
    }
};

//@own: the text written to a reader's pipe on a thread of its own: a reader may be slow, or this very program
void Send(std::shared_ptr<const std::string> text, int pipe) {
    std::thread([text = std::move(text), pipe] {
        sigset_t broken;
        sigemptyset(&broken);
        sigaddset(&broken, SIGPIPE);
        pthread_sigmask(SIG_BLOCK, &broken, nullptr);
        for (std::size_t at = 0; at < text->size();) {
            const ssize_t written = write(pipe, text->data() + at, text->size() - at);
            if (written > 0) at += static_cast<std::size_t>(written);
            else if (errno != EINTR) break;
        }
        close(pipe);
    }).detach();
}

} // namespace

struct WaylandDataDevice::Impl {
    wl_display* display = nullptr;
    wl_data_device_manager* manager = nullptr;
    wl_data_device* device = nullptr;
    std::uint32_t serial = 0;
    std::unique_ptr<Offer> coming, selection;
    wl_data_source* source = nullptr;             // this window's own, while it is the selection
    std::shared_ptr<const std::string> text;      // what it is, or a picture's file
    bool picture = false;
    std::uint64_t changes = 0;

    // A drag over the window. What another program's carries is read through a pipe, a type after the other, before the window is told of it.
    struct Incoming {
        std::unique_ptr<Offer> offer;
        std::uint32_t serial = 0;
        const wl_surface* over = nullptr;
        Point at{};
        Runtime::Transfer carried;
        std::vector<const char*> toRead;
        std::string type;                      // what it is accepted as
        std::string got;
        int pipe = -1;
        bool told = false, dropped = false;
        std::optional<Runtime::DropOperation> accepted;
        //@own: the pipe closed on whoever still writes
        ~Incoming() {
            if (pipe >= 0) close(pipe);
        }
    };
    std::unique_ptr<Incoming> incoming;
    Drops drops;

    // A drag out of the window, until who took it is done.
    struct Outgoing {
        wl_data_source* source = nullptr;
        std::shared_ptr<const std::string> text, files;
        std::uint32_t action = WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
        bool dropped = false;
        //@own: the source given back, which ends a drag that goes on; its value is no one's any more
        ~Outgoing() {
            wl_data_source_destroy(source);
            const std::lock_guard<std::mutex> lock(OwnDrag::mutex);
            OwnDrag::transfer.reset();
        }
    };
    std::unique_ptr<Outgoing> outgoing;
    Runtime::DropOperation result = Runtime::DropOperation::None;

    //@own: the offer just introduced, when it is `offer`
    std::unique_ptr<Offer> Take(wl_data_offer* offer) { return offer != nullptr && coming && coming->offer == offer ? std::move(coming) : nullptr; }
    void Enter(std::uint32_t with, const wl_surface* over, Point at, std::unique_ptr<Offer> offer);
    void Accept(Runtime::DropOperation as);
    void ReadNext();
    void Tell(Runtime::DropPhase phase);
    void Finish();
    std::string Read(const char* type);
    bool Select(std::string bytes, std::span<const char* const> types);
};

//@own: the selection in a type, read through a pipe, given up on a second after its owner stops writing
std::string WaylandDataDevice::Impl::Read(const char* type) {
    int ends[2];
    if (type == nullptr || !selection || pipe2(ends, O_CLOEXEC) != 0) return {};
    wl_data_offer_receive(selection->offer, type, ends[1]);
    close(ends[1]);
    wl_display_flush(display);
    std::string bytes;
    char part[4096];
    for (pollfd wait{ends[0], POLLIN, 0}; poll(&wait, 1, 1000) > 0;) {
        const ssize_t got = read(ends[0], part, sizeof part);
        if (got <= 0) break;
        bytes.append(part, static_cast<std::size_t>(got));
    }
    close(ends[0]);
    return bytes;
}

//@own: the bytes offered as the selection until another program's takes its place
bool WaylandDataDevice::Impl::Select(std::string bytes, std::span<const char* const> types) {
    if (serial == 0) return false;
    static constexpr wl_data_source_listener sources = {
        [](void*, wl_data_source*, const char*) {},
        [](void* data, wl_data_source*, const char*, std::int32_t pipe) { Send(static_cast<Impl*>(data)->text, pipe); },
        [](void* data, wl_data_source* source) {
            auto& impl = *static_cast<Impl*>(data);
            wl_data_source_destroy(source);
            if (impl.source == source) impl.source = nullptr;
        },
        [](void*, wl_data_source*) {},
        [](void*, wl_data_source*) {},
        [](void*, wl_data_source*, std::uint32_t) {},
    };
    wl_data_source* const before = source;
    text = std::make_shared<const std::string>(std::move(bytes));
    source = wl_data_device_manager_create_data_source(manager);
    wl_data_source_add_listener(source, &sources, this);
    for (const char* type : types) wl_data_source_offer(source, type);
    wl_data_device_set_selection(device, source, serial);
    if (before != nullptr) wl_data_source_destroy(before);
    wl_display_flush(display);
    return true;
}

//@own: a drag came over the window: what it carries is this program's own, or asked for
void WaylandDataDevice::Impl::Enter(std::uint32_t with, const wl_surface* over, Point at, std::unique_ptr<Offer> offer) {
    incoming.reset();
    if (!offer) return;
    incoming = std::make_unique<Incoming>();
    incoming->offer = std::move(offer), incoming->serial = with, incoming->over = over, incoming->at = at;
    if (!drops) return Accept(Runtime::DropOperation::None);
    {
        const std::lock_guard<std::mutex> lock(OwnDrag::mutex);
        if (OwnDrag::transfer && incoming->offer->Has(OwnDrag::type.c_str())) incoming->carried = *OwnDrag::transfer, incoming->type = OwnDrag::type;
    }
    if (incoming->type.empty()) {
        if (incoming->offer->Has(kFilesType)) incoming->toRead.push_back(kFilesType);
        if (const char* const type = incoming->offer->TextType()) incoming->toRead.push_back(type);
        if (incoming->toRead.empty()) return Accept(Runtime::DropOperation::None);
        incoming->type = incoming->toRead.front();
        // Taken until it is known: a drop before then waits for it.
        Accept(true);
    }
    ReadNext();
}

//@own: the drag's program and the compositor told whether a drop would be taken
void WaylandDataDevice::Impl::Accept(Runtime::DropOperation as) {
    if (incoming->accepted == as) return;
    incoming->accepted = as;
    const bool takes = as != Runtime::DropOperation::None;
    wl_data_offer* const offer = incoming->offer->offer;
    wl_data_offer_accept(offer, incoming->serial, takes ? incoming->type.c_str() : nullptr);
    if (wl_data_offer_get_version(offer) < WL_DATA_OFFER_SET_ACTIONS_SINCE_VERSION) return;
    const std::uint32_t action = as == Runtime::DropOperation::Move ? WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE : takes ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY : WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE;
    wl_data_offer_set_actions(offer, action, action);
}

//@own: the next type asked for; with none left the window is told of the drag, and of the drop that waited
void WaylandDataDevice::Impl::ReadNext() {
    while (!incoming->toRead.empty()) {
        int ends[2];
        if (pipe2(ends, O_CLOEXEC) == 0) {
            fcntl(ends[0], F_SETFL, O_NONBLOCK);
            wl_data_offer_receive(incoming->offer->offer, incoming->toRead.front(), ends[1]);
            close(ends[1]);
            incoming->pipe = ends[0];
            return;
        }
        incoming->toRead.erase(incoming->toRead.begin());
    }
    Tell(Runtime::DropPhase::Enter);
    if (incoming && incoming->dropped) Finish();
}

//@own: the window told of the drag, its answer the drag's
void WaylandDataDevice::Impl::Tell(Runtime::DropPhase phase) {
    if (incoming->carried.Empty()) return Accept(Runtime::DropOperation::None);
    incoming->told = true;
    const Runtime::DropOperation answer = drops(phase, incoming->over, incoming->at, incoming->carried);
    if (incoming && phase != Runtime::DropPhase::Leave) Accept(answer);
}

//@own: the drop; a program whose drag was taken is told that it is done with
void WaylandDataDevice::Impl::Finish() {
    const std::unique_ptr<Incoming> drag = std::move(incoming);
    if (drag->carried.Empty()) return;
    const bool taken = drops(Runtime::DropPhase::Drop, drag->over, drag->at, drag->carried) != Runtime::DropOperation::None;
    wl_data_offer* const offer = drag->offer->offer;
    // To finish what the compositor settled no action for is an error of the protocol.
    if (taken && drag->accepted.value_or(Runtime::DropOperation::None) != Runtime::DropOperation::None && drag->offer->action != WL_DATA_DEVICE_MANAGER_DND_ACTION_NONE && wl_data_offer_get_version(offer) >= WL_DATA_OFFER_FINISH_SINCE_VERSION)
        wl_data_offer_finish(offer);
}

//@own: the seat's data device listened to
WaylandDataDevice::WaylandDataDevice(wl_display* display, wl_data_device_manager* manager, wl_seat* seat) : impl_(std::make_unique<Impl>()) {
    impl_->display = display, impl_->manager = manager;
    impl_->device = wl_data_device_manager_get_data_device(manager, seat);
    static constexpr wl_data_offer_listener offers = {
        [](void* data, wl_data_offer* offer, const char* type) {
            auto& impl = *static_cast<Impl*>(data);
            if (impl.coming && impl.coming->offer == offer) impl.coming->types.emplace_back(type);
        },
        [](void*, wl_data_offer*, std::uint32_t) {},
        [](void* data, wl_data_offer* offer, std::uint32_t action) {
            auto& impl = *static_cast<Impl*>(data);
            if (impl.incoming && impl.incoming->offer->offer == offer) impl.incoming->offer->action = action;
        },
    };
    static constexpr wl_data_device_listener devices = {
        [](void* data, wl_data_device*, wl_data_offer* offer) {
            auto& impl = *static_cast<Impl*>(data);
            impl.coming = std::make_unique<Offer>();
            impl.coming->offer = offer;
            wl_data_offer_add_listener(offer, &offers, data);
        },
        [](void* data, wl_data_device*, std::uint32_t serial, wl_surface* over, wl_fixed_t x, wl_fixed_t y, wl_data_offer* offer) {
            auto& impl = *static_cast<Impl*>(data);
            impl.Enter(serial, over, {wl_fixed_to_double(x), wl_fixed_to_double(y)}, impl.Take(offer));
        },
        [](void* data, wl_data_device*) {
            auto& impl = *static_cast<Impl*>(data);
            if (!impl.incoming || impl.incoming->dropped) return;
            if (impl.incoming->told) impl.Tell(Runtime::DropPhase::Leave);
            impl.incoming.reset();
        },
        [](void* data, wl_data_device*, std::uint32_t, wl_fixed_t x, wl_fixed_t y) {
            auto& impl = *static_cast<Impl*>(data);
            if (!impl.incoming || impl.incoming->dropped) return;
            impl.incoming->at = {wl_fixed_to_double(x), wl_fixed_to_double(y)};
            if (impl.incoming->told) impl.Tell(Runtime::DropPhase::Over);
        },
        [](void* data, wl_data_device*) {
            auto& impl = *static_cast<Impl*>(data);
            if (!impl.incoming) return;
            impl.incoming->dropped = true;
            if (impl.incoming->told) impl.Finish();
            else if (impl.incoming->pipe < 0) impl.incoming.reset();
        },
        [](void* data, wl_data_device*, wl_data_offer* offer) {
            auto& impl = *static_cast<Impl*>(data);
            impl.selection = impl.Take(offer);
            ++impl.changes;
        },
    };
    wl_data_device_add_listener(impl_->device, &devices, impl_.get());
    t_device = this;
}

//@own: the device and what it holds given back
WaylandDataDevice::~WaylandDataDevice() {
    if (t_device == this) t_device = nullptr;
    if (impl_->source != nullptr) wl_data_source_destroy(impl_->source);
    impl_->outgoing.reset(), impl_->coming.reset(), impl_->selection.reset(), impl_->incoming.reset();
    if (wl_data_device_get_version(impl_->device) >= WL_DATA_DEVICE_RELEASE_SINCE_VERSION) wl_data_device_release(impl_->device);
    else wl_data_device_destroy(impl_->device);
}

//@own: see the header
void WaylandDataDevice::SetDrops(Drops drops) { impl_->drops = std::move(drops); }

//@own: accessor
int WaylandDataDevice::Descriptor() const { return impl_->incoming ? impl_->incoming->pipe : -1; }

//@own: what the drag's program wrote; at its end the type is whole
void WaylandDataDevice::ReadDrag() {
    if (Descriptor() < 0) return;
    Impl::Incoming& drag = *impl_->incoming;
    char part[4096];
    ssize_t got = 0;
    while ((got = read(drag.pipe, part, sizeof part)) > 0) drag.got.append(part, static_cast<std::size_t>(got));
    if (got < 0 && (errno == EAGAIN || errno == EINTR)) return;
    close(std::exchange(drag.pipe, -1));
    const std::string whole = std::exchange(drag.got, {});
    if (std::strcmp(drag.toRead.front(), kFilesType) == 0) drag.carried.files = PathsOfUriList(whole);
    else drag.carried.text = whole;
    drag.toRead.erase(drag.toRead.begin());
    impl_->ReadNext();
}

//@own: the drag's source, in the types of what it carries and in the program's own
bool WaylandDataDevice::StartDrag(const Runtime::Transfer& transfer, wl_surface* origin, wl_surface* icon, std::uint32_t serial) {
    Impl& impl = *impl_;
    impl.outgoing.reset();
    impl.result = Runtime::DropOperation::None;
    if (wl_data_device_manager_get_version(impl.manager) < WL_DATA_SOURCE_DND_FINISHED_SINCE_VERSION) return false;
    static constexpr wl_data_source_listener sources = {
        [](void*, wl_data_source*, const char*) {},
        [](void* data, wl_data_source*, const char* type, std::int32_t pipe) {
            const Impl::Outgoing& drag = *static_cast<Impl*>(data)->outgoing;
            const std::shared_ptr<const std::string> asked = std::strcmp(type, kFilesType) == 0 ? drag.files : std::ranges::any_of(kTextTypes, [&](const char* each) { return std::strcmp(each, type) == 0; }) ? drag.text : nullptr;
            if (asked) Send(asked, pipe);
            else close(pipe);
        },
        [](void* data, wl_data_source*) {
            static_cast<Impl*>(data)->result = Runtime::DropOperation::None;
            static_cast<Impl*>(data)->outgoing.reset();
        },
        [](void* data, wl_data_source*) {
            auto& impl = *static_cast<Impl*>(data);
            impl.outgoing->dropped = true;
            if (impl.outgoing->action == WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY) impl.result = Runtime::DropOperation::Copy;
            if (impl.outgoing->action == WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE) impl.result = Runtime::DropOperation::Move;
        },
        [](void* data, wl_data_source*) { static_cast<Impl*>(data)->outgoing.reset(); },
        [](void* data, wl_data_source*, std::uint32_t action) { static_cast<Impl*>(data)->outgoing->action = action; },
    };
    impl.outgoing = std::make_unique<Impl::Outgoing>();
    wl_data_source* const source = impl.outgoing->source = wl_data_device_manager_create_data_source(impl.manager);
    wl_data_source_add_listener(source, &sources, &impl);
    {
        std::random_device random;
        char type[64];
        std::snprintf(type, sizeof type, "application/x-glassier-drag.%08x%08x", random(), random());
        const std::lock_guard<std::mutex> lock(OwnDrag::mutex);
        OwnDrag::type = type, OwnDrag::transfer = transfer;
        wl_data_source_offer(source, type);
    }
    if (!transfer.files.empty()) {
        impl.outgoing->files = std::make_shared<const std::string>(UriListOf(transfer.files));
        wl_data_source_offer(source, kFilesType);
    }
    if (transfer.text) {
        impl.outgoing->text = std::make_shared<const std::string>(*transfer.text);
        for (const char* type : kTextTypes) wl_data_source_offer(source, type);
    }
    // Another program that is allowed a move would take the file away.
    const bool ours = !transfer.text && transfer.files.empty();
    wl_data_source_set_actions(source, ours ? WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY | WL_DATA_DEVICE_MANAGER_DND_ACTION_MOVE : WL_DATA_DEVICE_MANAGER_DND_ACTION_COPY);
    wl_data_device_start_drag(impl.device, source, origin, icon, serial);
    return true;
}

//@own: given up
void WaylandDataDevice::CancelDrag() {
    impl_->outgoing.reset();
    impl_->result = Runtime::DropOperation::None;
}

//@own: accessor
WaylandDataDevice::DragState WaylandDataDevice::Drag() const { return !impl_->outgoing ? DragState::None : impl_->outgoing->dropped ? DragState::Dropped : DragState::Held; }

//@own: accessor
Runtime::DropOperation WaylandDataDevice::DragResult() const { return impl_->result; }

//@own: accessor
void WaylandDataDevice::SetSerial(std::uint32_t serial) { impl_->serial = serial; }

//@own: accessor
WaylandDataDevice* WaylandDataDevice::OfThread() { return t_device; }

//@own: the selection's text, this window's own as it is
std::string WaylandDataDevice::Text() {
    if (impl_->source != nullptr) return impl_->picture ? std::string() : *impl_->text;
    return impl_->selection ? impl_->Read(impl_->selection->TextType()) : std::string();
}

//@own: a text in every type it goes by
bool WaylandDataDevice::SetText(std::string text) { return impl_->Select(std::move(text), kTextTypes) && (impl_->picture = false, true); }

//@own: the selection's picture, this window's own as it is
std::string WaylandDataDevice::Picture() {
    if (impl_->source != nullptr) return impl_->picture ? *impl_->text : std::string();
    if (!impl_->selection) return {};
    const auto known = std::ranges::find_if(kPictureTypes, [&](const char* type) { return impl_->selection->Has(type); });
    return known != kPictureTypes.end() ? impl_->Read(*known) : std::string();
}

//@own: a PNG file as such
bool WaylandDataDevice::SetPicture(std::string png) { return impl_->Select(std::move(png), std::span(kPictureTypes).first(1)) && (impl_->picture = true); }

//@own: the same types, not read
bool WaylandDataDevice::HasPicture() const {
    if (impl_->source != nullptr) return impl_->picture;
    return impl_->selection && std::ranges::any_of(kPictureTypes, [&](const char* type) { return impl_->selection->Has(type); });
}

//@own: another program's files
std::vector<std::filesystem::path> WaylandDataDevice::Files() {
    return impl_->source == nullptr && impl_->selection && impl_->selection->Has(kFilesType) ? PathsOfUriList(impl_->Read(kFilesType)) : std::vector<std::filesystem::path>();
}

//@own: accessor
std::uint64_t WaylandDataDevice::Changes() const { return impl_->changes; }

//@own: the calling thread's window's selection
std::string ClipboardText() {
    WaylandDataDevice* const device = WaylandDataDevice::OfThread();
    return device != nullptr ? device->Text() : std::string();
}

//@own: the calling thread's window's selection
bool SetClipboardText(const std::string& utf8) {
    WaylandDataDevice* const device = WaylandDataDevice::OfThread();
    return device != nullptr && device->SetText(utf8);
}

//@own: the calling thread's window's selection decoded
Image ClipboardImage(int maxPixelSize) {
    WaylandDataDevice* const device = WaylandDataDevice::OfThread();
    const std::string file = device != nullptr ? device->Picture() : std::string();
    return file.empty() ? Image{} : LoadImageBytes({reinterpret_cast<const std::uint8_t*>(file.data()), file.size()}, maxPixelSize, nullptr);
}

//@own: the calling thread's window's selection
bool SetClipboardImage(const Image& image) {
    WaylandDataDevice* const device = WaylandDataDevice::OfThread();
    const std::vector<std::uint8_t> png = device != nullptr ? PngBytes(image) : std::vector<std::uint8_t>();
    return !png.empty() && device->SetPicture(std::string(png.begin(), png.end()));
}

//@own: the calling thread's window's selection
bool ClipboardHasImage() {
    const WaylandDataDevice* const device = WaylandDataDevice::OfThread();
    return device != nullptr && device->HasPicture();
}

//@own: the calling thread's window's selection
std::vector<std::filesystem::path> ClipboardFiles() {
    WaylandDataDevice* const device = WaylandDataDevice::OfThread();
    return device != nullptr ? device->Files() : std::vector<std::filesystem::path>();
}

//@own: the calling thread's window's selections
std::uint64_t ClipboardChanges() {
    const WaylandDataDevice* const device = WaylandDataDevice::OfThread();
    return device != nullptr ? device->Changes() : 0;
}

} // namespace Glassier::Platform
