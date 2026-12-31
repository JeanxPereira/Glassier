#include "../ReferenceGpu.h"

#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/DrawRecord.h>
#include <Glassier/Render/Frame.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iostream>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;

namespace {

std::unique_ptr<Context> MakeContext(std::shared_ptr<Platform::GpuDevice>& gpu) {
    std::string error;
    gpu = Platform::GpuDevice::Create(nullptr, &error);
    if (!gpu) {
        Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
        return nullptr;
    }
    std::unique_ptr<Context> context = Context::Create(gpu, &error);
    REQUIRE_MESSAGE(context != nullptr, error);
    return context;
}

constexpr std::uint32_t kKept = kExactSize | kPersistent | 0xF;

Surface* Make(Context& context, int w, int h, PixelFormat format = PixelFormat::Bgra8Unorm) {
    std::string error;
    SurfaceProperties properties;
    properties.format = format;
    const std::uint32_t flags = kKept | (format == PixelFormat::Rgba16Float ? std::uint32_t {kFloat16} : 0u);
    Surface* surface = context.CreateSurface({0, 0, w, h}, flags, properties, "test", &error);
    REQUIRE_MESSAGE(surface != nullptr, error);
    REQUIRE(surface->format == format);
    return surface;
}

Frame* Begin(Context& context) {
    std::string error;
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    return frame;
}

void End(Context& context, FrameEnd end = FrameEnd::Wait) {
    std::string error;
    REQUIRE_MESSAGE(context.EndFrame(end, &error), error);
}

std::vector<std::uint8_t> Pattern(std::size_t count, unsigned multiplier, unsigned offset = 0) {
    std::vector<std::uint8_t> bytes(count);
    for (std::size_t k = 0; k < count; ++k) bytes[k] = static_cast<std::uint8_t>((k * multiplier + offset) % 256);
    return bytes;
}

// A BGRA8 surface holding `bytes`, staged in a frame of its own.
Surface* Holding(Context& context, int w, int h, const std::vector<std::uint8_t>& bytes) {
    Surface* surface = Make(context, w, h);
    Frame* frame = Begin(context);
    const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, bytes.size(), 4);
    REQUIRE(range.has_value());
    std::memcpy(frame->Bytes(*range).data(), bytes.data(), bytes.size());
    REQUIRE(frame->CopyToSurface(*range, surface, {0, 0, w, h}));
    End(context);
    return surface;
}

std::vector<float> Back(Context& context, const Surface* surface) {
    std::vector<float> rgba;
    std::string error;
    REQUIRE_MESSAGE(context.ReadBack(surface, 0, {0, 0, surface->width, surface->height}, rgba, &error), error);
    return rgba;
}

std::vector<float> Floats(const std::vector<std::uint8_t>& bytes) {
    std::vector<float> rgba(bytes.size());
    Context::FromTexels(PixelFormat::Bgra8Unorm, bytes, rgba);
    return rgba;
}

// The copy of `rect` of `source` into the current target at the same place, as create_variable_blur_mip_surface draws
// level 0: unit 0 bound with filters 1 and 1, texture function 1, blend 1, the clamp of the source's texel centres.
void CopyDraw(Frame& frame, Surface* source, const Bounds& rect) {
    frame.bind_surface(source, 0, 1, Material::Filter::TextureFilter {1}, 0.0f);
    Material::Filter::DrawState& state = frame.State();
    state.fragment_shader = 1;
    state.state_13 = 5;
    state.blend = 1;
    const float sx = state.state_60[0], sy = state.state_60[1];
    float (&coord)[4] = frame.CoordFunctionArguments();
    coord[0] = sx * 0.5f;
    coord[1] = sy * 0.5f;
    coord[2] = static_cast<float>((static_cast<double>(source->width) - 0.5) * sx);
    coord[3] = static_cast<float>((static_cast<double>(source->height) - 0.5) * sy);
    frame.ArrayStartChecked();
    const float x0 = static_cast<float>(rect.x), y0 = static_cast<float>(rect.y);
    const float x1 = static_cast<float>(rect.x + rect.w), y1 = static_cast<float>(rect.y + rect.h);
    frame.array_rect(x0, y0, x1, y1);
    Material::Filter::Vertex* v = frame.array.vertices + frame.array.vertex_count - 4;
    v[0].s0 = x0, v[0].t0 = y0;
    v[1].s0 = x1, v[1].t0 = y0;
    v[2].s0 = x1, v[2].t0 = y1;
    v[3].s0 = x0, v[3].t0 = y1;
    frame.array_flush();
    frame.unbind_surface(source, 0);
}

} // namespace

TEST_CASE("Render::Frame: the copy draws a source texel for texel") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> bytes = Pattern(std::size_t {64} * 32 * 4, 37, 1);
    Surface* source = Holding(*context, 64, 32, bytes);
    Surface* target = Make(*context, 64, 32);
    const Statistics before = context->Stats();
    Frame* frame = Begin(*context);
    frame->PushSurface(target, true, 0);
    CopyDraw(*frame, source, {0, 0, 64, 32});
    frame->PopSurface();
    End(*context);
    REQUIRE(context->Draws().size() == 1);
    CHECK(context->Draws()[0].textureFunction == 1);
    CHECK(context->Draws()[0].indexCount == 6);
    CHECK(context->Stats().passes == before.passes + 1);
    CHECK(context->Stats().draws == before.draws + 1);
    CHECK(context->Stats().pipelines == before.pipelines + 1);
    CHECK(Back(*context, target) == Floats(bytes));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Frame: a pass begins at the first draw, on the surface pushed last") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> one = Pattern(std::size_t {32} * 16 * 4, 37, 1), two = Pattern(std::size_t {32} * 16 * 4, 11, 9);
    Surface* first = Holding(*context, 32, 16, one);
    Surface* second = Holding(*context, 32, 16, two);
    Surface* a = Make(*context, 32, 16);
    Surface* b = Make(*context, 32, 16);
    const std::uint64_t before = context->Stats().passes;
    Frame* frame = Begin(*context);
    frame->PushSurface(a, true, 0);
    frame->PushSurface(b, true, 0);
    CopyDraw(*frame, second, {0, 0, 32, 16});
    frame->PopSurface();
    CopyDraw(*frame, first, {0, 0, 32, 16});
    frame->PopSurface();
    End(*context);
    CHECK(context->Stats().passes == before + 2);
    CHECK(Back(*context, a) == Floats(one));
    CHECK(Back(*context, b) == Floats(two));
}

TEST_CASE("Render::Frame: a pass ended by a copy reopens with Load") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> bytes = Pattern(std::size_t {64} * 32 * 4, 37, 1);
    Surface* source = Holding(*context, 64, 32, bytes);
    Surface* target = Make(*context, 64, 32);
    Surface* other = Make(*context, 8, 8);
    const std::uint64_t before = context->Stats().passes;
    Frame* frame = Begin(*context);
    frame->PushSurface(target, true, 0);
    CopyDraw(*frame, source, {0, 0, 32, 32});
    const std::optional<BufferRange> range = frame->Allocate(Arena::Staging, 256, 4);
    REQUIRE(range.has_value());
    std::memset(frame->Bytes(*range).data(), 0x40, 256);
    REQUIRE(frame->CopyToSurface(*range, other, {0, 0, 8, 8}));
    CopyDraw(*frame, source, {32, 0, 32, 32});
    frame->PopSurface();
    End(*context);
    CHECK(context->Stats().passes == before + 1);
    CHECK(Back(*context, target) == Floats(bytes));
}

TEST_CASE("Render::Frame: past 16 pool buffers a frame submits in the middle of its pass and keeps its pixels") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> bytes = Pattern(std::size_t {80} * 4 * 4, 37, 1);
    Surface* source = Holding(*context, 80, 4, bytes);
    const auto round = [&](Surface* target, bool data) {
        Frame* frame = Begin(*context);
        frame->PushSurface(target, true, 0);
        for (int i = 0; i < 20; ++i) {
            if (data) {
                Material::Filter::Buffer* buffer = frame->create_buffer(0x40000, 16);
                REQUIRE(buffer != nullptr);
                frame->finalize_buffer(buffer);
                frame->set_data_buffer(buffer);
            }
            CopyDraw(*frame, source, {i * 4, 0, 4, 4});
            frame->set_data_buffer(nullptr);
        }
        frame->PopSurface();
        End(*context);
    };
    Surface* plain = Make(*context, 80, 4);
    std::uint64_t submits = context->Stats().submits;
    round(plain, false);
    CHECK(context->Stats().submits == submits + 1);
    Surface* carved = Make(*context, 80, 4);
    submits = context->Stats().submits;
    const std::uint64_t passes = context->Stats().passes;
    round(carved, true);
    // Each draw takes two pool buffers: its data buffer fills one, and its arguments start the next. The flush before a
    // draw past 16 buffers runs before the 9th and the 17th draws, then the frame ends: three submits.
    CHECK(context->Stats().submits == submits + 3);
    CHECK(context->Stats().passes == passes + 1);
    CHECK(Back(*context, carved) == Back(*context, plain));
    CHECK(Back(*context, carved) == Floats(bytes));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Frame: the buffers of the draw a flush comes before wait for the command buffer that draws it") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> bytes = Pattern(std::size_t {80} * 4 * 4, 37, 1);
    Surface* source = Holding(*context, 80, 4, bytes);
    Surface* target = Make(*context, 80, 4);
    std::string error;
    Frame* frame = Begin(*context);
    frame->PushSurface(target, true, 0);
    const std::uint64_t submits = context->Stats().submits;
    // The 9th draw's data buffer and arguments are carved before its encoder starts, and the flush past 16 buffers
    // submits the command buffer before it: the 9th draw is in the next one, which reads them.
    for (int i = 0; i < 9; ++i) {
        Material::Filter::Buffer* buffer = frame->create_buffer(0x40000, 16);
        REQUIRE(buffer != nullptr);
        frame->finalize_buffer(buffer);
        frame->set_data_buffer(buffer);
        CopyDraw(*frame, source, {i * 4, 0, 4, 4});
        frame->set_data_buffer(nullptr);
    }
    REQUIRE(context->Stats().submits == submits + 1);
    // The command buffer before the flush completes; the 9th draw's is not yet submitted.
    REQUIRE_MESSAGE(context->WaitFor(context->Submitted(), &error), error);
    frame->PopSurface();
    End(*context, FrameEnd::Submit);
    // The 9th draw's data buffer and the buffer its arguments took wait, and so does the 8th draw's arguments buffer,
    // retired by the 9th draw's data carve after the 8th draw was recorded (the deferral counts from the last draw).
    CHECK(context->Stats().stagingWaiting == 3);
    REQUIRE_MESSAGE(context->WaitFor(context->Submitted(), &error), error);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Frame: a call left by an exception leaves the frame at rest") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> bytes = Pattern(std::size_t {16} * 16 * 4, 37, 1);
    Surface* source = Holding(*context, 16, 16, bytes);
    Surface* target = Make(*context, 16, 16);
    Frame* frame = Begin(*context);
    try {
        const Frame::Guard guard(*frame);
        Material::Filter::Transform identity;
        identity.m[0] = identity.m[5] = identity.m[10] = identity.m[15] = 1.0;
        Material::Filter::Gstate state;
        state.transform = &identity;
        state.flags = 0x401u;
        state.parent = frame->set_gstate(&state);
        frame->PushSurface(target, true, 0);
        CopyDraw(*frame, source, {0, 0, 16, 16});
        throw std::runtime_error("an unread path");
    } catch (const std::runtime_error&) {
    }
    CHECK(frame->AtRest());
    std::string error;
    CHECK_FALSE(context->EndFrame(FrameEnd::Wait, &error));
    CHECK_FALSE(error.empty());
    frame = Begin(*context);
    frame->PushSurface(target, true, 0);
    CopyDraw(*frame, source, {0, 0, 16, 16});
    frame->PopSurface();
    End(*context);
    CHECK(Back(*context, target) == Floats(bytes));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Context: one pipeline per Spec") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> bytes = Pattern(std::size_t {16} * 16 * 4, 37, 1);
    Surface* source = Holding(*context, 16, 16, bytes);
    Surface* narrow = Make(*context, 16, 16);
    Surface* wide = Make(*context, 16, 16, PixelFormat::Rgba16Float);
    const std::size_t before = context->Stats().pipelines;
    for (Surface* target : {narrow, narrow, wide}) {
        Frame* frame = Begin(*context);
        frame->PushSurface(target, true, 0);
        CopyDraw(*frame, source, {0, 0, 16, 16});
        frame->PopSurface();
        End(*context);
        if (target == narrow) CHECK(context->Stats().pipelines == before + 1);
    }
    CHECK(context->Stats().pipelines == before + 2);
}
