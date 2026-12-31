#pragma once

// A layer's contents from a CPU rasterizer (T4, T8): a float sRGB premultiplied Image rounded to BGRA8 on the GPU and kept as
// one contents texture, whole or by the rectangles that changed (Glassier-Evidence Notes/QuartzCore/RenderUpdate26B131.md,
// Contents to textures and A contents change in part).

#include <Glassier/Render/Kernel.h>
#include <Glassier/Render/Types.h>
#include <Glassier/Types.h>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace Glassier::Render {

class Context;
class Frame;

class Contents {
public:
    static std::unique_ptr<Contents> Create(Context& context);
    ~Contents();
    Contents(const Contents&) = delete;
    Contents& operator=(const Contents&) = delete;

    // The whole image: its texture made at the image's size (the one before released when the size changed), every pixel rounded
    // by the GlassStoreTexels kernel from staged floats and copied in. Null and *error on a failure.
    Texture* Set(const Image& image, std::string* error);
    // The rectangles of `dirty` (in texels) alone, when the texture is of the image's size and holds an earlier image; else the
    // whole. The rectangles are clipped to the image, and Dirty() answers them.
    Texture* Set(const Image& image, std::span<const Bounds> dirty, std::string* error);
    // Texels that are numbers and no colours, four halves each (RGBA16Float, two words a pixel, rows of `width`), as they are.
    // The picture's own bytes, B, G, R and A premultiplied in rows of `width`, as they are: for one that is large.
    Texture* SetTexels(std::span<const std::uint8_t> bgra, int width, int height, std::string* error);
    Texture* SetHalves(std::span<const std::uint32_t> words, int width, int height, std::string* error);
    // The texture as a compute kernel writes it (SiriEffect.comp): `uniforms` staged at the kernel's binding 0, its texel words
    // (BGRA8, one per pixel, rows of `width`; two per pixel, four halves, for Rgba16Float) at binding 1, then copied into the texture
    // made at width x height. `kept` is what a kernel reads that does not change from frame to frame, sent once by Context::CreateConstant: its binding 2.
    // Null and *error on a failure.
    Texture* Compute(KernelId kernel, std::span<const std::byte> uniforms, std::span<const std::byte> constants, int width,
                     int height, std::uint32_t groupsX, std::uint32_t groupsY, std::string* error,
                     PixelFormat format = PixelFormat::Bgra8Unorm, const std::optional<BufferRange>& kept = std::nullopt);
    // What the last Set uploaded in part, for Layer::SetContents; empty after a whole upload.
    std::span<const Bounds> Dirty() const { return dirty_; }
    Texture* Current() const { return texture_; }

private:
    explicit Contents(Context& context);
    Texture* Store(std::span<const std::byte> texels, int width, int height, PixelFormat format, std::string* error);
    Texture* Make(const Image& image, const std::vector<Bounds>* dirty, std::string* error);
    bool Upload(Frame& frame, const Image& image, const Bounds& rect, std::string* error);

    Context& context_;
    Texture* texture_ = nullptr;
    int width_ = 0, height_ = 0;
    PixelFormat format_ = PixelFormat::Bgra8Unorm;
    std::uint32_t seed_ = 0;
    KernelId store_ = 0;
    std::vector<Bounds> dirty_;
};

} // namespace Glassier::Render
