#include <doctest/doctest.h>

#include <Glassier/Render/GpuDevice.h>
#include "Render/Blur.h"
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Filter.h>
#include <Glassier/Render/Frame.h>
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>
#include "../Unverified.h"

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;

namespace {

std::shared_ptr<const Filter> Blur(double radius) {
    auto f = Filter::Make(Filter::kGaussianBlur);
    f->values.set_numbers("inputRadius", {radius});
    return f;
}

std::shared_ptr<const Filter> Multiply(float r, float g, float b, float a) {
    auto f = Filter::Make(Filter::kMultiplyColor);
    f->values.set_numbers("inputColor", {r, g, b, a});
    return f;
}

} // namespace

TEST_CASE("Render::Filter: prepare_filters makes one record per primitive filter and per run of colour matrices") {
    constexpr std::uint64_t kOne = 0x3C003C003C003C00ull;
    SUBCASE("a multiplyColor at the head is folded into the colour: no record") {
        const FilterList list {Multiply(0.5f, 1, 1, 1)};
        const PreparedFilters p = PrepareFilters(list, kOne, false);
        CHECK(p.records.empty());
        CHECK(p.colour == 0x3C003C003C003800ull);   // r 0.5 (0x3800) in the first half
        CHECK_FALSE(p.translucentFold);
    }
    SUBCASE("its alpha below 1 marks the layer translucent") {
        const FilterList list {Multiply(1, 1, 1, 0.5f)};
        const PreparedFilters p = PrepareFilters(list, kOne, false);
        CHECK(p.records.empty());
        CHECK(p.translucentFold);
    }
    SUBCASE("as a background filter it is a matrix record") {
        const FilterList list {Multiply(0.5f, 1, 1, 1)};
        const PreparedFilters p = PrepareFilters(list, kOne, true);
        REQUIRE(p.records.size() == 1);
        CHECK(p.records[0].hasMatrix);
        CHECK(p.records[0].matrix[0] == 0.5f);
        CHECK(p.colour == kOne);
    }
    SUBCASE("a blur takes the colour matrices after it: one record") {
        const FilterList list {Blur(4), Filter::Make(Filter::kColorInvert), Multiply(0.5f, 0.5f, 0.5f, 1)};
        const PreparedFilters p = PrepareFilters(list, kOne, false);
        REQUIRE(p.records.size() == 1);
        CHECK(p.records[0].filter == list[0].get());
        REQUIRE(p.records[0].hasMatrix);
        // multiply after invert: r' = 0.5 (1 - r) = -0.5 r + 0.5.
        CHECK(p.records[0].matrix[0] == -0.5f);
        CHECK(p.records[0].matrix[4] == 0.5f);
        CHECK(p.records[0].matrix[18] == 1.0f);
        CHECK(p.requirement == 4);
        CHECK_FALSE(CanFilterInPlace(p.records[0]));
    }
    SUBCASE("an inputLinear blur does not: two records, the matrices one") {
        auto blur = Blur(4);
        std::const_pointer_cast<Filter>(blur)->values.set_numbers("inputLinear", {1});
        const FilterList list {blur, Filter::Make(Filter::kColorInvert), Multiply(0.5f, 0.5f, 0.5f, 1)};
        const PreparedFilters p = PrepareFilters(list, kOne, false);
        REQUIRE(p.records.size() == 2);
        CHECK_FALSE(p.records[0].hasMatrix);
        REQUIRE(p.records[1].hasMatrix);
        CHECK(p.records[1].matrix[0] == -0.5f);
        CHECK(p.records[1].matrix[4] == 0.5f);
        CHECK(p.requirement == 4);
        CHECK_FALSE(CanFilterInPlace(p.records[0]));
        CHECK(CanFilterInPlace(p.records[1]));
    }
    SUBCASE("a disabled filter and an identity cost nothing") {
        auto off = Filter::Make(Filter::kColorInvert);
        off->flags &= ~Filter::kEnabled;
        const FilterList list {off, Multiply(1, 1, 1, 1)};
        const PreparedFilters p = PrepareFilters(list, kOne, false);
        CHECK(p.records.empty());
        CHECK(p.colour == kOne);
    }
    SUBCASE("a diagonal colorMatrix at the head is folded premultiplied; one with an offset is a record") {
        auto d = Filter::Make(Filter::kColorMatrix);
        d->values.set_numbers("inputColorMatrix", {0.5, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0.5, 0});
        const FilterList folded {d};
        const PreparedFilters p = PrepareFilters(folded, kOne, false);
        CHECK(p.records.empty());
        CHECK(p.colour == 0x3800380038003400ull);   // r 0.25, g 0.5, b 0.5, a 0.5 (r first)
        CHECK(p.translucentFold);
        auto o = Filter::Make(Filter::kColorMatrix);
        o->values.set_numbers("inputColorMatrix", {1, 0, 0, 0, 0.25, 0, 1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 1, 0});
        const FilterList kept {o};
        const PreparedFilters q = PrepareFilters(kept, kOne, false);
        REQUIRE(q.records.size() == 1);
        CHECK(q.records[0].unpremultiplied);
        CHECK(q.records[0].matrix[4] == 0.25f);
        CHECK(q.requirement == 0);
    }
    SUBCASE("the glass filters ask nothing of the source") {
        const FilterList list {Filter::Make(Filter::kGlassBackground)};
        const PreparedFilters p = PrepareFilters(list, kOne, true);
        REQUIRE(p.records.size() == 1);
        CHECK(p.requirement == 0);
        CHECK_FALSE(CanFilterInPlace(p.records[0]));
    }
}

TEST_CASE("Render::Filter: test_source_requirement") {
    F::Transform t;
    t.m[0] = t.m[5] = t.m[10] = t.m[15] = 1.0;
    CHECK(TestSourceRequirement(4, t));
    CHECK(TestSourceRequirement(8, t));
    t.m[12] = 3.0;
    CHECK_FALSE(TestSourceRequirement(8, t));
    CHECK(TestSourceRequirement(7, t));
    // A quarter of a turn by a full matrix: rectilinear.
    t.flags = F::Transform::kMatrix;
    t.m[0] = 0, t.m[1] = 1, t.m[4] = -1, t.m[5] = 0;
    CHECK(TestSourceRequirement(4, t));
    // Thirty degrees: not rectilinear, but a rotation.
    const double c = std::cos(0.5235987755982988), s = std::sin(0.5235987755982988);
    t.m[0] = c, t.m[1] = s, t.m[4] = -s, t.m[5] = c;
    CHECK_FALSE(TestSourceRequirement(4, t));
    CHECK(TestSourceRequirement(5, t));
    t.m[5] = 2 * c, t.m[4] = -2 * s;
    CHECK_FALSE(TestSourceRequirement(5, t));
    CHECK_FALSE(TestSourceRequirement(6, t));
}

namespace {

constexpr int kSide = 64;
constexpr Bounds kAll {0, 0, kSide, kSide};

// A context, a transparent persistent destination, the tree's context and a renderer over them.
struct FilterRig {
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    LayerContext layers;

    bool Open() {
        std::string error;
        const std::shared_ptr<Platform::GpuDevice> gpu = Platform::GpuDevice::Create(nullptr, &error);
        if (!gpu) {
            Unverified() << "NOT VERIFIED: no GPU device (" << error << ")\n";
            return false;
        }
        context = Context::Create(gpu, &error);
        REQUIRE_MESSAGE(context != nullptr, error);
        destination = Make(kAll);
        renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        return true;
    }
    Surface* Make(const Bounds& bounds, std::uint32_t flags = kExactSize | kPersistent | 0xF) {
        std::string error;
        SurfaceProperties properties;
        if ((flags & kGaussianBlurSurfaceFlags) == 0) properties.format = PixelFormat::Bgra8Unorm;
        Surface* s = context->CreateSurface(bounds, flags, properties, "test", &error);
        REQUIRE_MESSAGE(s != nullptr, error);
        Frame* frame = context->BeginFrame(&error);
        REQUIRE_MESSAGE(frame != nullptr, error);
        frame->PushSurface(s, true, 0);
        frame->PopSurface();
        REQUIRE_MESSAGE(context->EndFrame(FrameEnd::Wait, &error), error);
        return s;
    }
    void Draw() {
        layers.Commit();
        Update update(kAll, 1);
        update.AddContext(layers);
        update.AddedAllContexts();
        std::string error;
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
    }
    std::vector<float> Pixels(const Surface* s, const Bounds& b) {
        std::string error;
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(s, 0, b, got, &error), error);
        return got;
    }
};

} // namespace

TEST_CASE("Render::FilterNode: a gaussianBlur layer fades evenly to each side, spread by 2.8 radii") {
    FilterRig rig;
    if (!rig.Open()) return;
    Layer a;
    a.SetBounds({0, 0, 32, 32});
    a.SetPosition(32, 32);
    a.SetBackgroundColor(1, 0, 0, 1);
    a.SetFilters({Blur(4)});
    rig.layers.SetRoot(&a);
    rig.Draw();
    const std::vector<float> got = rig.Pixels(rig.destination, kAll);
    const auto at = [&](int x, int y, int c) { return got[4 * static_cast<std::size_t>(y * kSide + x) + static_cast<std::size_t>(c)]; };

    // The domain: the bounds (16, 16, 32, 32) grown by 4 * 2.8 = 11.2 and rounded out, (4, 4, 56, 56).
    CHECK(at(32, 32, 0) == doctest::Approx(1.0));
    CHECK(at(32, 32, 3) == doctest::Approx(1.0));
    CHECK(at(16, 32, 3) == doctest::Approx(0.5).epsilon(0.08));
    CHECK(at(9, 32, 3) > 0.0f);
    CHECK(at(3, 32, 3) == 0.0f);
    CHECK(at(60, 32, 3) == 0.0f);

    // It falls from the middle outwards, and the same to every side.
    int rising = 0, uneven = 0;
    for (int x = 32; x < kSide - 1; ++x) rising += at(x + 1, 32, 3) > at(x, 32, 3);
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x)
            uneven += std::fabs(at(x, y, 3) - at(kSide - 1 - x, y, 3)) > 1.5f / 255.0f || std::fabs(at(x, y, 3) - at(y, x, 3)) > 1.5f / 255.0f;
    CHECK(rising == 0);
    CHECK(uneven == 0);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::FilterNode: under inputHardEdges a layer of one colour stays it to its edge and nothing is past it") {
    FilterRig rig;
    if (!rig.Open()) return;
    Layer a;
    a.SetBounds({0, 0, 31, 29});   // not whole texels of a downsample
    a.SetPosition(31.5, 30.5);
    a.SetBackgroundColor(1, 0, 0, 1);
    const auto blur = std::const_pointer_cast<Filter>(Blur(8));
    blur->values.set_numbers("inputHardEdges", {1});
    a.SetFilters({blur});
    rig.layers.SetRoot(&a);
    rig.Draw();
    const std::vector<float> got = rig.Pixels(rig.destination, kAll);
    int wrong = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const float want = x >= 16 && x < 47 && y >= 16 && y < 45 ? 1.0f : 0.0f;
            const std::size_t i = 4 * static_cast<std::size_t>(y * kSide + x);
            wrong += std::fabs(got[i] - want) > 1.0f / 255.0f || std::fabs(got[i + 3] - want) > 1.0f / 255.0f;
        }
    CHECK(wrong == 0);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::FilterNode: a colour matrix after an inputLinear blur is a second node over the blur's surface") {
    FilterRig rig;
    if (!rig.Open()) return;
    Layer a;
    a.SetBounds({0, 0, 32, 32});
    a.SetPosition(32, 32);
    a.SetBackgroundColor(1, 0, 0, 1);
    auto blur = Filter::Make(Filter::kGaussianBlur);
    blur->values.set_numbers("inputRadius", {4});
    blur->values.set_numbers("inputLinear", {1});
    a.SetFilters({blur, Multiply(0.5f, 0.5f, 0.5f, 1)});
    rig.layers.SetRoot(&a);
    rig.Draw();
    const std::vector<float> got = rig.Pixels(rig.destination, kAll);
    int wrong = 0, spread = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const std::size_t i = 4 * static_cast<std::size_t>(y * kSide + x);
            const long r = std::lround(got[i] * 255.0f), alpha = std::lround(got[i + 3] * 255.0f);
            if (std::abs(2 * r - alpha) > 1 || got[i + 1] != 0.0f || got[i + 2] != 0.0f) ++wrong;
            if (alpha > 0 && (x < 16 || x >= 48)) ++spread;
        }
    CHECK(wrong == 0);
    CHECK(spread > 0);
    CHECK(std::lround(got[4 * static_cast<std::size_t>(32 * kSide + 32)] * 255.0f) == 128);
    CHECK(Platform::GetValidationCounts().errors == 0);
}
