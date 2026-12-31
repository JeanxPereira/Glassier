#pragma once

// What a monitor shows at a moment, by ext-image-copy-capture: the desktop with every window on it and no pointer.
#include <Glassier/Types.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct ext_image_copy_capture_manager_v1;
struct ext_output_image_capture_source_manager_v1;
struct wl_display;
struct wl_output;
struct wl_shm;

namespace Glassier::Platform {

struct OutputPicture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> texels;   // BGRA8, opaque, as the monitor is turned
};

struct CaptureGlobals {
    wl_display* display = nullptr;
    wl_shm* shm = nullptr;
    ext_image_copy_capture_manager_v1* copies = nullptr;
    ext_output_image_capture_source_manager_v1* outputs = nullptr;
};

// The monitor's next picture, waited for; the connection's other events wait too. False with *error where the compositor gives none.
bool TakeOutputPicture(const CaptureGlobals& globals, wl_output* output, OutputPicture* picture, std::string* error);

} // namespace Glassier::Platform
