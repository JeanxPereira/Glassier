#include "ContextImpl.h"
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Kernel.h>

#include <algorithm>
#include <cstring>

namespace Glassier::Render {

namespace {

// GlassStoreTexels.comp's push constants (StoreTexelsArguments): the first pixel, the pixels, the format's code (BGRA8 is 0).
struct StoreTexelsConstants {
    std::uint32_t first, count, format;
};

constexpr std::size_t kDispatchPixels = std::size_t {64} * 65535;

} // namespace

//@own: the hand between a CPU Image and a layer's texture, made over a context
Contents::Contents(Context& context) : context_(context) {}

//@own: the context's texture released with the hand
Contents::~Contents() {
    if (texture_ != nullptr) context_.ReleaseTexture(texture_);
}

//@own: a hand over `context`
std::unique_ptr<Contents> Contents::Create(Context& context) {
    RegisterKernels();
    std::unique_ptr<Contents> contents(new Contents(context));
    contents->store_ = *KernelRegistry::Find("GlassStoreTexels");
    return contents;
}

//@own: the pixels of `rect` (rows of the image) rounded to BGRA8 by GlassStoreTexels from staged floats, and copied into the texture
bool Contents::Upload(Frame& frame, const Image& image, const Bounds& rect, std::string* error) {
    const std::size_t pixels = std::size_t {static_cast<std::uint32_t>(rect.w)} * static_cast<std::uint32_t>(rect.h);
    const std::optional<BufferRange> floats = frame.Allocate(Arena::Staging, pixels * 16, 256);
    const std::optional<BufferRange> texels = frame.Allocate(Arena::Staging, pixels * 4, 256);
    if (!floats || !texels) {
        if (error != nullptr) *error = "Contents: the buffer pool could not make a buffer";
        return false;
    }
    float* out = reinterpret_cast<float*>(frame.Bytes(*floats).data());
    for (int row = 0; row < rect.h; ++row)
        std::memcpy(out + std::size_t {static_cast<std::uint32_t>(row)} * rect.w * 4,
                    image.rgba.data() + (std::size_t {static_cast<std::uint32_t>(rect.y + row)} * image.width + rect.x) * 4,
                    std::size_t {static_cast<std::uint32_t>(rect.w)} * 16);
    const BufferRange buffers[2] = {*floats, *texels};
    for (std::size_t first = 0; first < pixels; first += kDispatchPixels) {
        const std::size_t count = std::min(kDispatchPixels, pixels - first);
        const StoreTexelsConstants constants {static_cast<std::uint32_t>(first), static_cast<std::uint32_t>(pixels), 0u};
        if (!frame.Dispatch(store_, buffers, std::as_bytes(std::span {&constants, 1}), static_cast<std::uint32_t>((count + 63) / 64), 1)) {
            if (error != nullptr) *error = context_.Failure();
            return false;
        }
    }
    if (!frame.CopyToSurface(*texels, &texture_->record->surface, rect)) {
        if (error != nullptr) *error = context_.Failure();
        return false;
    }
    return true;
}

//@own: the image as the texture, whole when `dirty` is null or the texture cannot take a part, else the rectangles
Texture* Contents::Make(const Image& image, const std::vector<Bounds>* dirty, std::string* error) {
    if (image.width <= 0 || image.height <= 0 || image.rgba.size() != std::size_t {4} * static_cast<std::uint32_t>(image.width) * static_cast<std::uint32_t>(image.height)) {
        if (error != nullptr) *error = "Contents: an image of no pixels, or of a size its floats do not fill";
        return nullptr;
    }
    const bool part = dirty != nullptr && texture_ != nullptr && texture_->uploaded && width_ == image.width && height_ == image.height && format_ == PixelFormat::Bgra8Unorm;
    if (!part) {
        if (texture_ != nullptr) context_.ReleaseTexture(texture_);
        texture_ = context_.CreateTexture({image.width, image.height, PixelFormat::Bgra8Unorm, 1}, error);
        if (texture_ == nullptr) return nullptr;
        width_ = image.width, height_ = image.height, format_ = PixelFormat::Bgra8Unorm;
    }
    std::vector<Bounds> rects;
    if (part) {
        for (const Bounds& b : *dirty) {
            const int x0 = std::max(b.x, 0), y0 = std::max(b.y, 0);
            const int x1 = std::min(b.x + b.w, image.width), y1 = std::min(b.y + b.h, image.height);
            if (x1 > x0 && y1 > y0) rects.push_back({x0, y0, x1 - x0, y1 - y0});
        }
    } else {
        rects.push_back({0, 0, image.width, image.height});
    }
    dirty_ = part ? rects : std::vector<Bounds> {};
    if (rects.empty()) return texture_;
    if (!context_.MakeTextureImage(texture_, error)) return nullptr;
    const bool inside = context_.impl_->frameOpen;
    Frame* frame = inside ? context_.impl_->frame.get() : context_.BeginFrame(error);
    if (frame == nullptr) return nullptr;
    bool done = true;
    for (const Bounds& rect : rects) done = done && Upload(*frame, image, rect, error);
    Surface& surface = texture_->record->surface;
    if (done && surface.levels > 1) done = frame->GenerateMipmaps(&surface);
    if (!done && error != nullptr && error->empty()) *error = context_.Failure();
    if (!inside && !context_.EndFrame(FrameEnd::Submit, error)) done = false;
    if (!done) return nullptr;
    texture_->uploaded = true;
    texture_->seed = ++seed_;
    return texture_;
}

//@own: a texture a compute kernel writes in whole, through staged texel words copied in, as Upload does for a CPU image
Texture* Contents::Compute(KernelId kernel, std::span<const std::byte> uniforms, std::span<const std::byte> constants, int width,
                           int height, std::uint32_t groupsX, std::uint32_t groupsY, std::string* error, PixelFormat format,
                           const std::optional<BufferRange>& kept) {
    if (width <= 0 || height <= 0) {
        if (error != nullptr) *error = "Contents: a kernel's texture of no pixels";
        return nullptr;
    }
    if (texture_ == nullptr || width_ != width || height_ != height || format_ != format) {
        if (texture_ != nullptr) context_.ReleaseTexture(texture_);
        texture_ = context_.CreateTexture({width, height, format, 1}, error);
        if (texture_ == nullptr) return nullptr;
        width_ = width, height_ = height, format_ = format;
    }
    dirty_.clear();
    if (!context_.MakeTextureImage(texture_, error)) return nullptr;
    const bool inside = context_.impl_->frameOpen;
    Frame* frame = inside ? context_.impl_->frame.get() : context_.BeginFrame(error);
    if (frame == nullptr) return nullptr;
    const std::size_t pixels = std::size_t {static_cast<std::uint32_t>(width)} * static_cast<std::uint32_t>(height);
    const std::optional<BufferRange> staged = frame->Allocate(Arena::Staging, std::max<std::size_t>(uniforms.size(), 16), 256);
    const std::optional<BufferRange> texels = frame->Allocate(Arena::Scratch, pixels * (format == PixelFormat::Rgba16Float ? 8 : 4), 256);
    bool done = staged && texels;
    if (done) {
        std::memcpy(frame->Bytes(*staged).data(), uniforms.data(), uniforms.size());
        const BufferRange buffers[3] = {*staged, *texels, kept.value_or(BufferRange{})};
        done = frame->Dispatch(kernel, std::span(buffers).first(kept ? 3 : 2), constants, groupsX, groupsY) &&
               frame->CopyToSurface(*texels, &texture_->record->surface, {0, 0, width, height});
    }
    if (!done && error != nullptr && error->empty()) *error = staged && texels ? context_.Failure() : "Contents: the buffer pool could not make a buffer";
    if (!inside && !context_.EndFrame(FrameEnd::Submit, error)) done = false;
    if (!done) return nullptr;
    texture_->uploaded = true;
    texture_->seed = ++seed_;
    return texture_;
}

//@own: a half-float texture filled from the caller's texel words, staged and copied in
Texture* Contents::SetHalves(std::span<const std::uint32_t> words, int width, int height, std::string* error) {
    if (width <= 0 || height <= 0 || words.size() != std::size_t {2} * static_cast<std::uint32_t>(width) * static_cast<std::uint32_t>(height)) {
        if (error != nullptr) *error = "Contents: words that do not fill the texture";
        return nullptr;
    }
    return Store(std::as_bytes(words), width, height, PixelFormat::Rgba16Float, error);
}

//@own: a texture filled from the caller's bytes, staged and copied in
Texture* Contents::SetTexels(std::span<const std::uint8_t> bgra, int width, int height, std::string* error) {
    if (width <= 0 || height <= 0 || bgra.size() != std::size_t {4} * static_cast<std::uint32_t>(width) * static_cast<std::uint32_t>(height)) {
        if (error != nullptr) *error = "Contents: bytes that do not fill the texture";
        return nullptr;
    }
    return Store(std::as_bytes(bgra), width, height, PixelFormat::Bgra8Unorm, error);
}

//@own: texels of any format, as they are
Texture* Contents::Store(std::span<const std::byte> bytes, int width, int height, PixelFormat format, std::string* error) {
    if (texture_ == nullptr || width_ != width || height_ != height || format_ != format) {
        if (texture_ != nullptr) context_.ReleaseTexture(texture_);
        texture_ = context_.CreateTexture({width, height, format, 1}, error);
        if (texture_ == nullptr) return nullptr;
        width_ = width, height_ = height, format_ = format;
    }
    dirty_.clear();
    if (!context_.MakeTextureImage(texture_, error)) return nullptr;
    const bool inside = context_.impl_->frameOpen;
    Frame* frame = inside ? context_.impl_->frame.get() : context_.BeginFrame(error);
    if (frame == nullptr) return nullptr;
    const std::optional<BufferRange> texels = frame->Allocate(Arena::Staging, bytes.size(), 256);
    bool done = texels.has_value();
    if (done) {
        std::memcpy(frame->Bytes(*texels).data(), bytes.data(), bytes.size());
        done = frame->CopyToSurface(*texels, &texture_->record->surface, {0, 0, width, height});
    }
    if (!done && error != nullptr && error->empty()) *error = texels ? context_.Failure() : "Contents: the buffer pool could not make a buffer";
    if (!inside && !context_.EndFrame(FrameEnd::Submit, error)) done = false;
    if (!done) return nullptr;
    texture_->uploaded = true;
    texture_->seed = ++seed_;
    return texture_;
}

//@own: the whole image as the texture
Texture* Contents::Set(const Image& image, std::string* error) {
    return Make(image, nullptr, error);
}

//@own: the dirty rectangles of the image as the texture
Texture* Contents::Set(const Image& image, std::span<const Bounds> dirty, std::string* error) {
    const std::vector<Bounds> rects(dirty.begin(), dirty.end());
    return Make(image, &rects, error);
}

} // namespace Glassier::Render
