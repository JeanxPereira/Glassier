#include "OutputPicture.h"
#include "WaylandHandle.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <chrono>
#include <optional>
#include <span>
#include <utility>

#include <ext-image-capture-source-v1-client-protocol.h>
#include <ext-image-copy-capture-v1-client-protocol.h>
#include <poll.h>
#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

namespace Glassier::Platform {

namespace {

constexpr double kPatience = 1.0;   // seconds for all of it: a monitor that sleeps draws nothing

//@own: the steady clock in seconds
double Now() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

//@own: an error's text, and false
bool Fail(std::string* error, const char* what) {
    if (error != nullptr) *error = std::string("the desktop's picture: ") + what;
    return false;
}

// Where a format keeps its channels in a word.
struct Channels {
    std::uint32_t format;
    int red, green, blue, bits;
};
constexpr std::array kFormats{Channels{WL_SHM_FORMAT_XRGB8888, 16, 8, 0, 8},       Channels{WL_SHM_FORMAT_ARGB8888, 16, 8, 0, 8},       Channels{WL_SHM_FORMAT_XBGR8888, 0, 8, 16, 8},
                              Channels{WL_SHM_FORMAT_ABGR8888, 0, 8, 16, 8},       Channels{WL_SHM_FORMAT_XRGB2101010, 20, 10, 0, 10}, Channels{WL_SHM_FORMAT_ARGB2101010, 20, 10, 0, 10},
                              Channels{WL_SHM_FORMAT_XBGR2101010, 0, 10, 20, 10}, Channels{WL_SHM_FORMAT_ABGR2101010, 0, 10, 20, 10}};

struct Session {
    int width = 0, height = 0;
    std::vector<std::uint32_t> formats;
    bool told = false, stopped = false;
};
struct Frame {
    std::uint32_t transform = WL_OUTPUT_TRANSFORM_NORMAL;
    bool ready = false, failed = false;
};

struct Memory {
    int file = -1;
    void* bytes = MAP_FAILED;
    std::size_t size = 0;

    //@own: shared with the compositor
    explicit Memory(std::size_t wanted) : file(memfd_create("glassier-picture", MFD_CLOEXEC)), size(wanted) {
        if (file >= 0 && ftruncate(file, static_cast<off_t>(size)) == 0) bytes = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
    }
    //@own: given back
    ~Memory() {
        if (bytes != MAP_FAILED) munmap(bytes, size);
        if (file >= 0) close(file);
    }
    Memory(const Memory&) = delete;
    Memory& operator=(const Memory&) = delete;
};

// The queue's events until `done` answers true or the time is over.
template <class Done>
//@own: the connection read for this queue alone
bool WaitFor(wl_display* display, wl_event_queue* queue, double until, const Done& done) {
    while (!done()) {
        if (wl_display_prepare_read_queue(display, queue) != 0) {
            if (wl_display_dispatch_queue_pending(display, queue) < 0) return false;
            continue;
        }
        wl_display_flush(display);
        const double left = until - Now();
        pollfd file{wl_display_get_fd(display), POLLIN, 0};
        if (left <= 0.0 || poll(&file, 1, static_cast<int>(left * 1000.0) + 1) <= 0) {
            wl_display_cancel_read(display);
            if (left <= 0.0) return false;
            continue;
        }
        if (wl_display_read_events(display) < 0 || wl_display_dispatch_queue_pending(display, queue) < 0) return false;
    }
    return true;
}

//@own: the buffer's texels as they are seen, BGRA8: the buffer is the monitor's before its turn
void Read(const Session& session, const Channels& channels, std::uint32_t transform, std::span<const std::uint32_t> words, OutputPicture& out) {
    const bool across = (transform & 1) != 0, flipped = transform >= WL_OUTPUT_TRANSFORM_FLIPPED;
    const std::uint32_t turn = transform & 3;
    const int w = session.width, h = session.height;
    out.width = across ? h : w, out.height = across ? w : h;
    out.texels.resize(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(out.height) * 4);
    const std::uint32_t most = (1u << channels.bits) - 1;
    const auto byte = [&](std::uint32_t word, int shift) {
        const std::uint32_t value = (word >> shift) & most;
        return static_cast<std::uint8_t>(channels.bits == 8 ? value : (value * 255 + most / 2) / most);
    };
    std::uint8_t* to = out.texels.data();
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x, to += 4) {
            int u = x, v = y;
            switch (turn) {
            case WL_OUTPUT_TRANSFORM_90: u = y, v = h - 1 - x; break;
            case WL_OUTPUT_TRANSFORM_180: u = w - 1 - x, v = h - 1 - y; break;
            case WL_OUTPUT_TRANSFORM_270: u = w - 1 - y, v = x; break;
            default: break;
            }
            if (flipped) u = w - 1 - u;
            const std::uint32_t word = words[static_cast<std::size_t>(v) * static_cast<std::size_t>(w) + static_cast<std::size_t>(u)];
            to[0] = byte(word, channels.blue), to[1] = byte(word, channels.green), to[2] = byte(word, channels.red), to[3] = 255;
        }
}

} // namespace

//@own: a session of the monitor's for one frame, on a queue of its own
bool TakeOutputPicture(const CaptureGlobals& globals, wl_output* output, OutputPicture* picture, std::string* error) {
    if (globals.copies == nullptr || globals.outputs == nullptr || globals.shm == nullptr) return Fail(error, "the compositor has no ext-image-copy-capture");
    const double until = Now() + kPatience;
    const Owned<wl_event_queue, wl_event_queue_destroy> queue(wl_display_create_queue(globals.display));
    const auto manager = std::unique_ptr<ext_image_copy_capture_manager_v1, Released<wl_proxy_wrapper_destroy>>(static_cast<ext_image_copy_capture_manager_v1*>(wl_proxy_create_wrapper(globals.copies)));
    wl_proxy_set_queue(reinterpret_cast<wl_proxy*>(manager.get()), queue.get());
    const Owned<ext_image_capture_source_v1, ext_image_capture_source_v1_destroy> source(ext_output_image_capture_source_manager_v1_create_source(globals.outputs, output));
    const Owned<ext_image_copy_capture_session_v1, ext_image_copy_capture_session_v1_destroy> asked(ext_image_copy_capture_manager_v1_create_session(manager.get(), source.get(), 0));
    Session session;
    static constexpr ext_image_copy_capture_session_v1_listener sessions = {
        [](void* data, ext_image_copy_capture_session_v1*, std::uint32_t width, std::uint32_t height) {
            static_cast<Session*>(data)->width = static_cast<int>(width), static_cast<Session*>(data)->height = static_cast<int>(height);
        },
        [](void* data, ext_image_copy_capture_session_v1*, std::uint32_t format) { static_cast<Session*>(data)->formats.push_back(format); },
        [](void*, ext_image_copy_capture_session_v1*, wl_array*) {},
        [](void*, ext_image_copy_capture_session_v1*, std::uint32_t, wl_array*) {},
        [](void* data, ext_image_copy_capture_session_v1*) { static_cast<Session*>(data)->told = true; },
        [](void* data, ext_image_copy_capture_session_v1*) { static_cast<Session*>(data)->stopped = true; },
    };
    ext_image_copy_capture_session_v1_add_listener(asked.get(), &sessions, &session);
    if (!WaitFor(globals.display, queue.get(), until, [&] { return session.told || session.stopped; }) || session.stopped) return Fail(error, "the compositor refused it");
    const auto known = std::ranges::find_if(kFormats, [&](const Channels& each) { return std::ranges::find(session.formats, each.format) != session.formats.end(); });
    if (known == kFormats.end() || session.width <= 0 || session.height <= 0) return Fail(error, "in no format that is read");
    const std::size_t row = static_cast<std::size_t>(session.width) * 4, size = row * static_cast<std::size_t>(session.height);
    const Memory memory(size);
    if (memory.bytes == MAP_FAILED) return Fail(error, "no memory for it");
    const Owned<wl_shm_pool, wl_shm_pool_destroy> pool(wl_shm_create_pool(globals.shm, memory.file, static_cast<std::int32_t>(size)));
    const Owned<wl_buffer, wl_buffer_destroy> buffer(wl_shm_pool_create_buffer(pool.get(), 0, session.width, session.height, static_cast<std::int32_t>(row), known->format));
    const Owned<ext_image_copy_capture_frame_v1, ext_image_copy_capture_frame_v1_destroy> taken(ext_image_copy_capture_session_v1_create_frame(asked.get()));
    Frame frame;
    static constexpr ext_image_copy_capture_frame_v1_listener frames = {
        [](void* data, ext_image_copy_capture_frame_v1*, std::uint32_t transform) { static_cast<Frame*>(data)->transform = transform; },
        [](void*, ext_image_copy_capture_frame_v1*, std::int32_t, std::int32_t, std::int32_t, std::int32_t) {},
        [](void*, ext_image_copy_capture_frame_v1*, std::uint32_t, std::uint32_t, std::uint32_t) {},
        [](void* data, ext_image_copy_capture_frame_v1*) { static_cast<Frame*>(data)->ready = true; },
        [](void* data, ext_image_copy_capture_frame_v1*, std::uint32_t) { static_cast<Frame*>(data)->failed = true; },
    };
    ext_image_copy_capture_frame_v1_add_listener(taken.get(), &frames, &frame);
    ext_image_copy_capture_frame_v1_attach_buffer(taken.get(), buffer.get());
    ext_image_copy_capture_frame_v1_damage_buffer(taken.get(), 0, 0, session.width, session.height);
    ext_image_copy_capture_frame_v1_capture(taken.get());
    if (!WaitFor(globals.display, queue.get(), until, [&] { return frame.ready || frame.failed; })) return Fail(error, "none came");
    if (frame.failed) return Fail(error, "the compositor could not copy it");
    Read(session, *known, frame.transform, {static_cast<const std::uint32_t*>(memory.bytes), size / 4}, *picture);
    return true;
}

} // namespace Glassier::Platform
