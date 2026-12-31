#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <Glassier/Types.h>

namespace Glassier::Platform {

using NativeWindow = void*;

// Shows an Image on a window through a shared D3D11 image imported into Vulkan, a shared fence, a
// composition swapchain (flip sequential, premultiplied alpha, FP16 scRGB) and DirectComposition.
// Every failure names the failing call with its HRESULT or VkResult in *error and returns false.
class Presenter {
public:
    static std::unique_ptr<Presenter> Create(NativeWindow hwnd, int widthPx, int heightPx, std::string* error);
    bool Resize(int widthPx, int heightPx, std::string* error);
    // Keeps the buffers at least (widthPx, heightPx) large until it is called with (0, 0), so a run of frames of changing sizes up to that size does not re-create them as it grows (or shrinks) past their capacity.
    bool Reserve(int widthPx, int heightPx, std::string* error);
    // frame.width and frame.height must equal the current size.
    bool Present(const Image& frame, std::string* error);
    // Present is Upload then Flip. A host that shows two windows uploads both frames first and flips
    // them back to back, so the two flips reach the compositor together. The area of the swapchain
    // buffer beyond the frame is transparent. frame.width and frame.height must equal the current size.
    bool Upload(const Image& frame, std::string* error);
    bool Flip(std::string* error);
    ~Presenter();

private:
    Presenter();
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// What Present copies into the staging buffer: the frame as linear premultiplied half floats,
// 4 per pixel, row-major, top row first.
std::vector<std::uint16_t> StagingFromImage(const Image& frame);

// `staging`, StagingFromImage of `before`, made StagingFromImage of `now` (the same size): only the pixels of `now` whose bits
// differ from `before`'s are converted, each row from its first such pixel to its last; the rest is kept.
void RestageChangedPixels(const Image& before, const Image& now, std::vector<std::uint16_t>& staging);

} // namespace Glassier::Platform
