#include "GpuLinearHalves.h"

#include "Material/SrgbPowExceptions.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/GpuSurface.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Kernel.h>
#include <Glassier/Runtime/Parallel.h>
#include <Glassier/Runtime/Timing.h>

#include <algorithm>
#include <cstring>

namespace Glassier::Platform {

namespace {

// The kernel's push constants (LinearHalves.comp).
struct Arguments {
    std::uint32_t first = 0, count = 0;
};
static_assert(sizeof(Arguments) == 8);   // the registry's constantBytes for LinearHalves (Render/Kernels.cpp)

// The items of one dispatch: 64 per workgroup, at most 65535 workgroups (the least maxComputeWorkGroupCount[0] Vulkan allows).
constexpr std::uint32_t kDispatchItems = 64u * 65535u;

} // namespace

struct GpuLinearHalves::Impl {
    std::unique_ptr<Render::Context> context;
    Render::KernelId kernel {};
    Render::BufferRange exceptions {};

    bool Dispatch(Render::Frame& frame, const Render::BufferRange& input, const Render::BufferRange& output, std::uint32_t count);
};

//@own: the kernel dispatched over `count` items in dispatches of at most kDispatchItems, reading `input` and the exceptions and writing `output`, on Render::Context
bool GpuLinearHalves::Impl::Dispatch(Render::Frame& frame, const Render::BufferRange& input, const Render::BufferRange& output,
                                     std::uint32_t count) {
    const Render::BufferRange buffers[3] = {input, exceptions, output};
    for (std::uint32_t first = 0; first < count; first += kDispatchItems) {
        const std::uint32_t items = std::min(kDispatchItems, count - first);
        const Arguments arguments {first, count};
        if (!frame.Dispatch(kernel, buffers, std::as_bytes(std::span {&arguments, 1}), (items + 63u) / 64u, 1)) return false;
    }
    return true;
}

//@own: private constructor
GpuLinearHalves::GpuLinearHalves() : impl_(std::make_unique<Impl>()) {}

//@own: destructor defined where Impl is complete
GpuLinearHalves::~GpuLinearHalves() = default;

//@own: the converter on a device: a Render::Context, the LinearHalves kernel and the powf exceptions as a constant range
std::unique_ptr<GpuLinearHalves> GpuLinearHalves::Create(std::shared_ptr<GpuDevice> gpu, std::string* error) {
    if (!gpu) {
        if (error != nullptr) *error = "GpuLinearHalves: no device";
        return nullptr;
    }
    std::unique_ptr<GpuLinearHalves> halves(new GpuLinearHalves());
    Impl& impl = *halves->impl_;
    impl.context = Render::Context::Create(std::move(gpu), error);
    if (!impl.context) return nullptr;
    Render::RegisterKernels();
    impl.kernel = *Render::KernelRegistry::Find("LinearHalves");
    const std::span<const std::uint32_t> table = Material::SrgbPowExceptions();
    const std::optional<Render::BufferRange> exceptions = impl.context->CreateConstant(std::as_bytes(table), error);
    if (!exceptions) return nullptr;
    impl.exceptions = *exceptions;
    return halves;
}

// The rows of a large rectangle are staged in bands (a maximized window's content is 30 MB of floats).
//@own: a rectangle of an image staged, converted into scratch and copied into the surface by one frame with the surface as its present surface, on Render::Context
bool GpuLinearHalves::Convert(const Image& image, int x, int y, int width, int height, GpuSurface& surface, int toX, int toY,
                              std::string* error) {
    Impl& impl = *impl_;
    if (width <= 0 || height <= 0) return true;
    if (x < 0 || y < 0 || x + width > image.width || y + height > image.height || toX < 0 || toY < 0 || toX + width > surface.Width() ||
        toY + height > surface.Height()) {
        if (error != nullptr) *error = "GpuLinearHalves::Convert: the rectangle leaves the image or the surface";
        return false;
    }
    const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    // The conversion before the last one is waited for, so its staging is free when the frame begins: two large staging
    // buffers used in turn, as the two slots were, and none made after Prepare.
    const std::uint64_t submitted = impl.context->Submitted();
    if (submitted > 1 && !impl.context->WaitFor(submitted - 1, error)) return false;
    Render::Frame* frame = impl.context->BeginFrame(error, &surface);
    if (frame == nullptr) return false;
    bool done = false;
    std::optional<Render::BufferRange> staged, scratch;
    {
        Timing::Scope timing("halves.stage");
        staged = frame->Allocate(Render::Arena::Staging, pixels * 16, 16);
        scratch = frame->Allocate(Render::Arena::Scratch, pixels * 8, 16);
        if (staged && scratch) {
            float* floats = reinterpret_cast<float*>(frame->Bytes(*staged).data());
            const std::size_t row = 4 * static_cast<std::size_t>(width);
            const int bands = static_cast<int>(std::clamp<std::size_t>(pixels / 65536, 1, static_cast<std::size_t>(std::min(height, ParallelWidth()))));
            const int rows = (height + bands - 1) / bands;
            ParallelBands(bands, [&](int band) {
                for (int r = band * rows; r < std::min(height, (band + 1) * rows); ++r)
                    std::memcpy(floats + row * static_cast<std::size_t>(r), image.Pixel(x, y + r), row * sizeof(float));
            });
        }
    }
    Timing::Scope timing("halves.submit");
    if (staged && scratch)
        done = impl.Dispatch(*frame, *staged, *scratch, static_cast<std::uint32_t>(pixels)) &&
               frame->CopyToPresent(*scratch, toX, toY, width, height);
    std::string why;
    if (!impl.context->EndFrame(Render::FrameEnd::Submit, &why) || !done) {
        if (error != nullptr) *error = !why.empty() ? why : "GpuLinearHalves::Convert: the buffers could not be made";
        return false;
    }
    return true;
}

//@own: the buffer pool and the scratch arena made to hold `pixels` pixels of Convert, the staging written once (its pages faulted in), on Render::Context
bool GpuLinearHalves::Prepare(std::size_t pixels, std::string* error) {
    Impl& impl = *impl_;
    Render::Frame* frame = impl.context->BeginFrame(error);
    if (frame == nullptr) return false;
    bool done = true;
    for (int k = 0; k < 2 && done; ++k) {
        const std::optional<Render::BufferRange> staged = frame->Allocate(Render::Arena::Staging, pixels * 16, 16);
        done = staged.has_value();
        if (done) std::memset(frame->Bytes(*staged).data(), 0, static_cast<std::size_t>(staged->size));
    }
    done = done && frame->Allocate(Render::Arena::Scratch, pixels * 8, 16).has_value();
    std::string why;
    if (!impl.context->EndFrame(Render::FrameEnd::Wait, &why) || !done) {
        if (error != nullptr) *error = !why.empty() ? why : "GpuLinearHalves::Prepare: the buffers could not be made";
        return false;
    }
    impl.context->Collect();
    return true;
}

//@own: the context's counters, for the proof that a warmed conversion allocates nothing
const Render::Statistics& GpuLinearHalves::Stats() const {
    return impl_->context->Stats();
}

//@own: the half texels of `rgba` made by the kernel and read back, on Render::Context
bool GpuLinearHalves::ConvertWords(std::span<const float> rgba, std::vector<std::uint32_t>& texels, std::string* error) {
    const std::size_t pixels = rgba.size() / 4;
    if (pixels == 0) return texels.clear(), true;
    Render::Context& context = *impl_->context;
    Render::Frame* frame = context.BeginFrame(error);
    if (frame == nullptr) return false;
    const std::optional<Render::BufferRange> staged = frame->Allocate(Render::Arena::Staging, pixels * 16, 16);
    const std::optional<Render::BufferRange> read = frame->Allocate(Render::Arena::Read, pixels * 8, 16);
    bool done = staged && read;
    if (done) {
        std::memcpy(frame->Bytes(*staged).data(), rgba.data(), pixels * 16);
        done = impl_->Dispatch(*frame, *staged, *read, static_cast<std::uint32_t>(pixels));
    }
    std::string why;
    if (!context.EndFrame(Render::FrameEnd::Wait, &why) || !done) {
        if (error != nullptr) *error = !why.empty() ? why : "GpuLinearHalves::ConvertWords: the buffers could not be made";
        return false;
    }
    texels.resize(2 * pixels);
    std::memcpy(texels.data(), context.Read(*read).data(), pixels * 8);
    return true;
}

} // namespace Glassier::Platform
