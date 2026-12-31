#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include <Glassier/Render/GpuDevice.h>

#ifdef _WIN32
struct ID3D11Texture2D;
struct ID3D11Fence;
#endif

namespace Glassier::Render {
struct Bounds;
}

namespace Glassier::Platform {

// An image Vulkan renders and the window's compositor shows: linear premultiplied half floats (R16G16B16A16, the format of
// every piece) or the screen's bytes. On Windows it is allocated by D3D11 on the GPU device's adapter and imported into Vulkan, with a
// fence D3D11 and Vulkan share (a timeline semaphore on the Vulkan side); on Linux it is Vulkan's own, copied into a swapchain's. Render records into it and signals the fence's next value; the compositor waits
// for that value before it copies the image (Compositor::UpdatePiece). Every failure names the failing call with its HRESULT
// or VkResult in *error.
class GpuSurface {
public:
    // What the image holds: a piece's half floats, or what D3D11 writes and Vulkan reads: the screen's own bytes (B8G8R8A8), or a
    // picture of ten bits a channel (R10G10B10A2, red in a word's low bits).
    enum class Kind : std::uint8_t { Piece, Screen, Deep };
    static std::unique_ptr<GpuSurface> Create(std::shared_ptr<GpuDevice> gpu, int widthPx, int heightPx, std::string* error, Kind kind = Kind::Piece);
#ifdef _WIN32
    // The same on another D3D11 device of the adapter (GpuDevice::WaitingD3D11), whose textures CopyFrom and CopyTo then take.
    static std::unique_ptr<GpuSurface> Create(std::shared_ptr<GpuDevice> gpu, ID3D11Device5* writer, int widthPx, int heightPx, std::string* error, Kind kind);
#endif
    ~GpuSurface();
    GpuSurface(const GpuSurface&) = delete;
    GpuSurface& operator=(const GpuSurface&) = delete;

    int Width() const;
    int Height() const;
    VkImage Image() const;
    VkFormat Format() const;
    // Where the standard white is in a piece's half floats, in scRGB: 1, or the level of a monitor in HDR (MonitorColor). What is copied into
    // the image by Frame::CopyToPresent from then on is brought to it.
    double White() const { return white_; }
    void SetWhite(double white) { white_ = white; }
    // Records `record` into a command buffer, submits it on the device's queue and signals the fence's next value. The command
    // buffer finds the image in VK_IMAGE_LAYOUT_GENERAL and must leave it there; the image's earlier content is kept. The
    // renders are ordered on the GPU; the CPU waits only when several before this one are still running.
    bool Render(const std::function<void(VkCommandBuffer)>& record, std::string* error);
    // Render that also signals `also`, a timeline semaphore of the caller's, to `value` when its commands are done (the caller
    // then knows when the buffers its commands read may be written again).
    bool Render(const std::function<void(VkCommandBuffer)>& record, std::string* error, VkSemaphore also, uint64_t value);
    // The fence value the last Render signals (0 before the first).
    uint64_t Value() const;

#ifdef _WIN32
    // Copies the image, once the last Render's commands are done, to `destination` at (x, y), on the GPU device's D3D11
    // context (which must be the destination's), and hands the image back to Vulkan once the copy is done.
    bool CopyTo(ID3D11Texture2D* destination, int x, int y, std::string* error);
    // CopyTo of the rectangle (sourceX, sourceY, width, height) of the image alone, to `destination` at (x, y).
    bool CopyRegionTo(ID3D11Texture2D* destination, int x, int y, int sourceX, int sourceY, int width, int height, std::string* error);
    // A rectangle of a D3D11 texture of the image's format at (sourceX, sourceY), as large as the image, copied into it after the last
    // use; the next Render waits for it.
    bool CopyFrom(ID3D11Texture2D* source, int sourceX, int sourceY, std::string* error);
    // The same, of a part of this surface alone.
    bool CopyFrom(ID3D11Texture2D* source, int sourceX, int sourceY, const Render::Bounds& part, std::string* error);
    // The D3D11 texture the image is (for a test that reads it back on the D3D11 side).
    ID3D11Texture2D* Texture() const;
#else
    // The renders that may run at once before one waits on the CPU.
    static constexpr std::size_t kRendersInFlight = 6;
    // Render between two binary semaphores: `wait` before its commands, `signal` once they are done (the image copied into a swapchain's).
    bool RenderBetween(const std::function<void(VkCommandBuffer)>& record, VkSemaphore wait, VkSemaphore signal, std::string* error);
#endif

private:
    GpuSurface();
    struct Impl;
    std::unique_ptr<Impl> impl_;
    double white_ = 1.0;
};

} // namespace Glassier::Platform
