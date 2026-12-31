#include <doctest/doctest.h>

#include "Material/SdfEffect/UberSpec.h"
#include "Render/Blend.h"
#include <Glassier/Render/Kernel.h>
#include <Glassier/Render/PipelineSpec.h>

#include <GlassierKernels.h>

#include <cstdint>
#include <cstring>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

using namespace Glassier;
using namespace Glassier::Render;

namespace {

// Every (texture function, image function) GlassDraw draws.
std::vector<std::pair<std::uint8_t, std::uint8_t>> DrawnKeys() {
    std::vector<std::pair<std::uint8_t, std::uint8_t>> keys = {{1, 0}, {1, 20}, {1, 21}, {1, 22}};
    for (std::uint8_t tf : {std::uint8_t {67}, std::uint8_t {68}, std::uint8_t {60}, std::uint8_t {61}, std::uint8_t {65}})
        for (std::uint8_t image : {std::uint8_t {0}, std::uint8_t {20}, std::uint8_t {21}, std::uint8_t {22}}) keys.emplace_back(tf, image);
    for (std::uint8_t tf : {63, 64}) keys.emplace_back(tf, 0);
    for (std::uint8_t tf : {39, 40, 27, 33, 34, 35, 36, 37, 38, 45}) keys.emplace_back(tf, 0);
    for (int tf = 70; tf <= 87; ++tf) keys.emplace_back(static_cast<std::uint8_t>(tf), 0);
    return keys;
}

// The Binding decorations of a SPIR-V module (OpDecorate <id> Binding <n>).
std::set<std::uint32_t> BindingsIn(std::span<const std::uint32_t> words) {
    std::set<std::uint32_t> bindings;
    for (std::size_t at = 5; at < words.size();) {
        const std::uint32_t count = words[at] >> 16;
        const std::uint32_t opcode = words[at] & 0xFFFFu;
        if (count == 0) break;
        if (opcode == 71 && count >= 4 && words[at + 2] == 33) bindings.insert(words[at + 3]);
        at += count;
    }
    return bindings;
}

const Kernel& KernelOf(std::uint8_t function, std::uint8_t imageFunction = 0) {
    const std::optional<KernelId> id = KernelRegistry::Find(function, imageFunction);
    REQUIRE(id.has_value());
    return KernelRegistry::Of(*id);
}

std::set<std::uint32_t> BindingsOf(std::uint8_t function, std::uint8_t imageFunction = 0) {
    std::set<std::uint32_t> bindings;
    for (const KernelBinding& binding : KernelOf(function, imageFunction).bindings) bindings.insert(binding.binding);
    return bindings;
}

std::set<std::uint32_t> Union(std::span<const std::uint32_t> a, std::span<const std::uint32_t> b) {
    std::set<std::uint32_t> all = BindingsIn(a);
    const std::set<std::uint32_t> more = BindingsIn(b);
    all.insert(more.begin(), more.end());
    return all;
}

template <class T>
T At(std::span<const std::uint8_t> bytes, std::size_t offset) {
    T value {};
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

} // namespace

TEST_CASE("KernelRegistry: every texture function GlassDraw draws is registered") {
    RegisterKernels();
    RegisterKernels();
    for (const auto& [tf, image] : DrawnKeys()) {
        CAPTURE(int {tf});
        CAPTURE(int {image});
        const std::optional<KernelId> id = KernelRegistry::Find(tf, image);
        REQUIRE(id.has_value());
        const Kernel& kernel = KernelRegistry::Of(*id);
        CHECK(!kernel.bindings.empty());
        const bool three = (tf >= 70 && tf <= 87);
        CHECK(kernel.vertexAttributes == (three ? 3 : 2));
        CHECK(!kernel.vertex.empty());
        CHECK(!kernel.fragment.empty());
    }
    const std::optional<KernelId> halves = KernelRegistry::Find("LinearHalves");
    REQUIRE(halves.has_value());
    CHECK(KernelRegistry::Of(*halves).textureFunction == 0xFF);
    CHECK(!KernelRegistry::Of(*halves).compute.empty());
    CHECK(KernelRegistry::Find("GlassStoreTexels").has_value());
    CHECK_FALSE(KernelRegistry::Find(2).has_value());
    Kernel twin;
    twin.name = "twin";
    twin.textureFunction = 1;
    twin.imageFunction = 0;
    CHECK_THROWS_AS(KernelRegistry::Register(twin), std::logic_error);
}

TEST_CASE("KernelRegistry: what the kernels declare, binding for binding, and their samplers") {
    using namespace Glassier::Kernels;
    RegisterKernels();
    CHECK(BindingsOf(1) == Union(UberCopyVert(), UberCopyFrag()));
    CHECK(BindingsOf(39) == Union(DownsampleBlurVert(), VariableBlurDownsampleFrag()));
    CHECK(BindingsOf(40) == Union(DownsampleBlurVert(), VariableBlurClampDownsampleFrag()));
    for (std::uint8_t v = 0; v < 8; ++v)
        CHECK(BindingsOf(static_cast<std::uint8_t>(0x4E + v)) == Union(SdfFilterVert(), GlassBackgroundSdfFrag()));
    CHECK(BindingsOf(87) == Union(SdfFilterVert(), GlassForegroundSdfFrag()));
    CHECK(BindingsOf(1) == std::set<std::uint32_t> {2, 3, 33, 34, 67, 192});
    CHECK(BindingsOf(39) == std::set<std::uint32_t> {2, 3, 33, 67});
    CHECK(BindingsOf(0x4E) == std::set<std::uint32_t> {2, 33, 38, 41, 67});
    // The SDF effects over an analytic field through blend 43: the uber vertex function, the Uniform and the destination.
    for (std::uint8_t f = 20; f <= 22; ++f) {
        CHECK(BindingsOf(67, f) == Union(UberCopyVert(), UberSdfEffectBlendedFrag()));
        CHECK(BindingsOf(68, f) == Union(UberCopyVert(), UberSdfEffectBlendedFrag()));
    }
    CHECK(BindingsOf(68, 21) == std::set<std::uint32_t> {1, 2, 3, 33});
    for (const KernelBinding& binding : KernelOf(68, 21).bindings)
        if (binding.binding == 1) CHECK((binding.kind == BindingKind::InputAttachment && binding.resource == BindingResource::Destination));
    // Over a field surface (image function 0, bind_filter_surface's sample of unit 0): the image and its sampler too.
    CHECK(BindingsOf(67, 0) == Union(UberCopyVert(), UberSdfEffectBlendedFieldFrag()));
    CHECK(BindingsOf(68, 0) == Union(UberCopyVert(), UberSdfEffectBlendedFieldFrag()));
    CHECK(BindingsOf(68, 0) == std::set<std::uint32_t> {1, 2, 3, 33, 34, 67, 192});
    for (const KernelBinding& binding : KernelOf(68, 0).bindings) {
        if (binding.binding == 67) CHECK((binding.kind == BindingKind::SampledImage && binding.resource == BindingResource::SeparateTexture));
        if (binding.binding == 192) CHECK(binding.kind == BindingKind::Sampler);
    }
    // The shadows, over a field alone, and the lone lobe of light.
    CHECK(BindingsOf(64, 0) == BindingsOf(68, 0));
    CHECK_FALSE(KernelRegistry::Find(64, 21).has_value());
    CHECK(BindingsOf(65, 21) == BindingsOf(68, 21));
    CHECK_FALSE(KernelRegistry::Find(68, 42).has_value());
    // The gradient under blend 43, a kernel of its own beside blend 42's: the backdrop is not bound.
    for (const std::uint8_t f : {0, 20, 21, 22}) {
        const Kernel& vibrant = KernelRegistry::Of(KernelRegistry::Find(61, f, 43).value());
        CHECK(KernelRegistry::Find(61, f) != KernelRegistry::Find(61, f, 43));
        std::set<std::uint32_t> bound;
        for (const KernelBinding& binding : vibrant.bindings) bound.insert(binding.binding);
        CHECK(bound == (f == 0 ? Union(UberCopyVert(), UberSdfGradientVibrantFieldFrag()) : Union(UberCopyVert(), UberSdfGradientVibrantFrag())));
    }
    // The texture kernels of the glass over a field surface (a group's field): variable_blur_vert, two texture matrices,
    // the source at texture(3) and the field at texture(4).
    for (std::uint8_t v = 0; v < 8; ++v)
        CHECK(BindingsOf(static_cast<std::uint8_t>(0x46 + v)) == Union(VariableBlurVert(), GlassBackgroundFrag()));
    CHECK(BindingsOf(86) == Union(VariableBlurVert(), GlassForegroundFrag()));
    CHECK(BindingsOf(0x46) == std::set<std::uint32_t> {2, 3, 33, 38, 41, 67, 68});
    for (const KernelBinding& binding : KernelOf(0x46).bindings) {
        if (binding.binding == 3) CHECK(binding.resource == BindingResource::TextureMatrices);
        if (binding.binding == 68) CHECK(binding.resource == BindingResource::FieldTexture);
    }
    // An SDF element drawn into its group's field: texture function 1 over image function 20, 21 or 22.
    for (std::uint8_t f = 20; f <= 22; ++f)
        CHECK(BindingsOf(1, f) == Union(UberCopyVert(), UberSdfElementFrag()));
    CHECK(BindingsOf(1, 21) == std::set<std::uint32_t> {1, 2, 3, 33});
    for (const KernelBinding& binding : KernelOf(0x4E).bindings) {
        if (binding.binding == 41) CHECK(binding.resource == BindingResource::DataBuffer);
        if (binding.binding == 38) CHECK(binding.resource == BindingResource::EdrScale);
        if (binding.binding == 2) CHECK(binding.vertex);
        if (binding.binding == 67) CHECK(binding.kind == BindingKind::CombinedImageSampler);
    }
    CHECK(KernelOf(39).sampler == SamplerKind::ClampToZeroNearestMip);
    CHECK(KernelOf(0x4E).sampler == SamplerKind::ClampToEdgeLinearMip);
    CHECK(KernelOf(1).sampler == SamplerKind::ClampToEdgeNoMip);
    // The copy's source is bound with bind_surface(source, 0, 1, 1, 0.0): linear both ways, clamp-to-edge, no mip.
    CHECK(BoundSamplerOf(1, 1, 0.0f) == std::optional<SamplerKind> {SamplerKind::ClampToEdgeNoMip});
    CHECK_FALSE(BoundSamplerOf(0, 1, 0.0f).has_value());
    // bind_filter_surface at scale 1 binds with bind_surface(surface, unit, 0, 0, 0.0): nearest both ways, clamp-to-edge.
    CHECK(BoundSamplerOf(0, 0, 0.0f) == std::optional<SamplerKind> {SamplerKind::ClampToEdgeNearest});
    CHECK_FALSE(BoundSamplerOf(1, 1, 1.0f).has_value());
}
