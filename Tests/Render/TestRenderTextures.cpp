#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Frame.h>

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

Surface* Make(Context& context, int w, int h) {
    std::string error;
    Surface* surface = context.CreateSurface({0, 0, w, h}, kExactSize | kPersistent | 0xF, {}, "test", &error);
    REQUIRE_MESSAGE(surface != nullptr, error);
    return surface;
}

Texture* MakeTexture(Context& context, int w, int h, std::uint32_t levels = 1) {
    std::string error;
    Texture* texture = context.CreateTexture({w, h, PixelFormat::Bgra8Unorm, levels}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    return texture;
}

std::vector<std::uint8_t> Pattern(std::size_t count, unsigned multiplier, unsigned offset = 0) {
    std::vector<std::uint8_t> bytes(count);
    for (std::size_t k = 0; k < count; ++k) bytes[k] = static_cast<std::uint8_t>((k * multiplier + offset) % 256);
    return bytes;
}

std::span<const std::byte> AsBytes(const std::vector<std::uint8_t>& bytes) {
    return std::as_bytes(std::span {bytes});
}

// The copy of a whole w x h texture into the current target, texel for texel: unit 0 bound with filters 1 and 1,
// texture function 1, blend 1, the coordinates over the texture's unit square clamped to its texel centres.
void CopyTexture(Frame& frame, Texture* texture, int w, int h) {
    frame.BindTexture(texture, 0, 1, 1, 0.0f);
    Material::Filter::DrawState& state = frame.State();
    state.fragment_shader = 1;
    state.blend = 1;
    float (&coord)[4] = frame.CoordFunctionArguments();
    coord[0] = 0.5f / static_cast<float>(w);
    coord[1] = 0.5f / static_cast<float>(h);
    coord[2] = (static_cast<float>(w) - 0.5f) / static_cast<float>(w);
    coord[3] = (static_cast<float>(h) - 0.5f) / static_cast<float>(h);
    frame.ArrayStart();
    frame.array_rect(0.0f, 0.0f, static_cast<float>(w), static_cast<float>(h));
    Material::Filter::Vertex* v = frame.array.vertices + frame.array.vertex_count - 4;
    v[0].s0 = 0.0f, v[0].t0 = 0.0f;
    v[1].s0 = 1.0f, v[1].t0 = 0.0f;
    v[2].s0 = 1.0f, v[2].t0 = 1.0f;
    v[3].s0 = 0.0f, v[3].t0 = 1.0f;
    frame.array_flush();
}

// The texture drawn into a fresh surface of its size and read back.
std::vector<float> Drawn(Context& context, Texture* texture, int w, int h) {
    Surface* target = Make(context, w, h);
    std::string error;
    Frame* frame = context.BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    frame->PushSurface(target, true, 0);
    CopyTexture(*frame, texture, w, h);
    frame->PopSurface();
    REQUIRE_MESSAGE(context.EndFrame(FrameEnd::Wait, &error), error);
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context.ReadBack(target, 0, {0, 0, w, h}, rgba, &error), error);
    context.ReleaseSurface(target);
    return rgba;
}

std::vector<float> Floats(const std::vector<std::uint8_t>& bytes) {
    std::vector<float> rgba(bytes.size());
    Context::FromTexels(PixelFormat::Bgra8Unorm, bytes, rgba);
    return rgba;
}

} // namespace

TEST_CASE("Render::Texture: an image uploaded whole is drawn texel for texel") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Texture* texture = MakeTexture(*context, 8, 4);
    const std::vector<std::uint8_t> bytes = Pattern(8 * 4 * 4, 37, 1);
    std::string error;
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(bytes), 1, &error), error);
    CHECK(Drawn(*context, texture, 8, 4) == Floats(bytes));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Texture: the same seed uploads nothing") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Texture* texture = MakeTexture(*context, 8, 4);
    const std::vector<std::uint8_t> first = Pattern(8 * 4 * 4, 37, 1), changed = Pattern(8 * 4 * 4, 11, 5);
    std::string error;
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(first), 1, &error), error);
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(changed), 1, &error), error);
    CHECK(Drawn(*context, texture, 8, 4) == Floats(first));
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(changed), 2, &error), error);
    CHECK(Drawn(*context, texture, 8, 4) == Floats(changed));
}

TEST_CASE("Render::Texture: a region upload keeps the rest") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Texture* texture = MakeTexture(*context, 8, 4);
    const std::vector<std::uint8_t> whole = Pattern(8 * 4 * 4, 37, 1), region = Pattern(3 * 2 * 4, 11, 5);
    std::string error;
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(whole), 2, &error), error);
    REQUIRE_MESSAGE(context->UpdateTextureRegion(texture, {2, 1, 3, 2}, AsBytes(region), 3, &error), error);
    std::vector<std::uint8_t> expected = whole;
    for (int y = 0; y < 2; ++y)
        std::memcpy(expected.data() + ((1 + y) * 8 + 2) * 4, region.data() + y * 3 * 4, 3 * 4);
    CHECK(Drawn(*context, texture, 8, 4) == Floats(expected));
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::Texture: a texture released inside a frame stays until the frame completed") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    Texture* texture = MakeTexture(*context, 8, 4);
    const std::vector<std::uint8_t> bytes = Pattern(8 * 4 * 4, 37, 1);
    std::string error;
    REQUIRE_MESSAGE(context->UpdateTexture(texture, AsBytes(bytes), 1, &error), error);
    Surface* target = Make(*context, 8, 4);
    Frame* frame = context->BeginFrame(&error);
    REQUIRE_MESSAGE(frame != nullptr, error);
    frame->PushSurface(target, true, 0);
    CopyTexture(*frame, texture, 8, 4);
    frame->PopSurface();
    context->ReleaseTexture(texture);
    REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
    std::vector<float> rgba;
    REQUIRE_MESSAGE(context->ReadBack(target, 0, {0, 0, 8, 4}, rgba, &error), error);
    CHECK(rgba == Floats(bytes));
    context->Collect();
    CHECK(Platform::GetValidationCounts().errors == 0);
}
