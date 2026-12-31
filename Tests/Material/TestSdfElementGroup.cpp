// An SDF group of several elements, as SwiftUI's GlassEffectContainer gives QuartzCore one (Glassier-Evidence
// Notes/QuartzCore/SdfElementGroup26B131.md): the container's smoothness, the blends prepare_sublayers_sdf_blending leaves
// on the elements and the draw LayerNode::apply makes of each.
#include <Glassier/Material/SdfElementGroup.h>

#include <doctest/doctest.h>

#include <vector>

using namespace Glassier::Material::SdfEffect;
namespace F = Glassier::Material::Filter;

TEST_CASE("GlassEffectContainer's smoothness: the spacing given, else the smaller of Spacing.defaultValue's 8 and 8") {
    CHECK(GlassEffectContainerSmoothness(std::nullopt) == 8.0);
    CHECK(GlassEffectContainerSmoothness(20.0) == 20.0);
    CHECK(GlassEffectContainerSmoothness(0.0) == 0.0);
}

TEST_CASE("prepare_sublayers_sdf_blending: the first element copies, an overlapping one unions, a separate one goes over") {
    // Three elements: the first, one overlapping it once both are grown by their inner padding, one far away.
    std::vector<SdfElementLayer> elements(3);
    elements[0].bounds = {0, 0, 100, 40};
    elements[1].bounds = {110, 0, 100, 40};
    elements[2].bounds = {500, 0, 100, 40};
    for (SdfElementLayer& e : elements) e.inner = 6.0f;
    CHECK(elements[0].flags40 == 0x40);   // alloc_layer's bit 6
    PrepareSublayersSdfBlending(elements);
    CHECK(elements[0].flags40 == 0x80);   // the union was empty: bits 6 and 7 replaced by 0x80
    CHECK(elements[1].flags40 == 0x40);   // grown by 6, it meets the first: bit 6 kept
    CHECK(elements[2].flags40 == 0x00);   // it meets neither: bit 6 cleared
    // Grown by 4 they do not meet: (0..104) and (106..214).
    for (SdfElementLayer& e : elements) e.inner = 4.0f, e.flags40 = 0x40;
    PrepareSublayersSdfBlending(elements);
    CHECK(elements[1].flags40 == 0x00);
    // An element of no area leaves the union empty, so the next is the first.
    std::vector<SdfElementLayer> empty(2);
    empty[0].bounds = {0, 0, 0, 0};
    empty[1].bounds = {10, 10, 20, 20};
    PrepareSublayersSdfBlending(empty);
    CHECK(empty[0].flags40 == 0x00);      // no area: Shape::intersects is false, bit 6 cleared
    CHECK(empty[1].flags40 == 0x80);
}

TEST_CASE("LayerNode::apply's element draw: the blend of Layer+40, the smoothness splat, the reach and the inset") {
    constexpr std::uint64_t kMultiple = 0x100000000000ull;   // owner bit 44: two elements or more
    SdfElementDraw first = SdfElementDrawOf(0x80, false, true, 12.0f, kMultiple, 6.0f, 9.0f);
    CHECK(first.blend == 1);
    CHECK_FALSE(first.blendKept);           // +497 bit 0 cleared
    CHECK(first.smoothness == 12.0f);
    CHECK(first.a5 == 4096.0f);             // owner bits 0x180000000400: the reach is 4096
    CHECK(first.a6 == 6.0f);                // the inner padding, clamped to [1, 4096]
    const SdfElementDraw unionDraw = SdfElementDrawOf(0x40, false, true, 0.0f, kMultiple, 0.5f, 9.0f);
    CHECK(unionDraw.blend == 58);
    CHECK(unionDraw.blendKept);
    CHECK(unionDraw.smoothness == 0.0001f);  // at least 0.0001
    CHECK(unionDraw.a6 == 1.0f);
    const SdfElementDraw over = SdfElementDrawOf(0x00, false, true, 8.0f, 0, 6.0f, 9.0f);
    CHECK(over.blend == 3);
    CHECK(over.a5 == 9.0f);                 // without the owner bits, the outer padding
    const SdfElementDraw subtraction = SdfElementDrawOf(0x80, true, true, 8.0f, 0, 6.0f, 9.0f);
    CHECK(subtraction.blend == 59);         // the record's +17: the blend is 59 whatever Layer+40 holds
    CHECK(subtraction.blendKept);
    CHECK(subtraction.a5 == 6.0f);          // the paddings change places
    CHECK(subtraction.a6 == 9.0f);
    const SdfElementDraw orphan = SdfElementDrawOf(0x40, false, false, 8.0f, kMultiple, 6.0f, 9.0f);
    CHECK(orphan.smoothness == 0.0001f);    // no owner: smoothness 0
    CHECK(orphan.a5 == 4096.0f);
}

// The region of interest of an SDF layer's field (Glassier-Evidence Notes/QuartzCore/FieldRegion26B131.md).
namespace {
bool Same(const F::Bounds& a, F::Bounds b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}
}  // namespace

TEST_CASE("raster_round_rect: each edge floored after the context's bias, the y bias mirrored on a flipped destination") {
    CHECK(Same(RasterRoundRect({10.0, 20.0, 30.0, 40.0}, kMetalRasterBias, false), {10, 20, 30, 40}));
    CHECK(Same(RasterRoundRect({10.2, 20.6, 30.3, 40.1}, kMetalRasterBias, false), {10, 21, 30, 40}));
    // A half lands below the bias (0.498046875): it rounds down; mirrored (1 - bias) it rounds up.
    CHECK(Same(RasterRoundRect({10.5, 20.5, 30.0, 40.0}, kMetalRasterBias, false), {10, 20, 30, 40}));
    CHECK(Same(RasterRoundRect({10.5, 20.5, 30.0, 40.0}, kMetalRasterBias, true), {10, 21, 30, 40}));
    // A side of 1073741823 or more: the infinite bounds.
    CHECK(Same(RasterRoundRect({0.0, 0.0, 1073741823.0, 5.0}, kMetalRasterBias, false),
               {-536870911, -536870911, 0x3FFFFFFF, 0x3FFFFFFF}));
}

TEST_CASE("LayerNode::compute_dod of an SDF element: its bounds in the target outset by the owner's scale times Layer+0x68") {
    CHECK(Same(SdfElementDod({100.0, 58.0, 120.0, 44.0}, 2.0, 2.0, 9.0f, false, kMetalRasterBias), {82, 40, 156, 80}));
    CHECK(Same(SdfElementDod({100.0, 58.0, 120.0, 44.0}, 1.0, 3.0, 2.0f, false, kMetalRasterBias), {98, 52, 124, 56}));
    // Rounded by raster_round_rect; with edge antialiasing (Layer+41's nibble) rounded out first.
    CHECK(Same(SdfElementDod({10.25, 20.75, 30.0, 40.0}, 1.0, 1.0, 1.0f, false, kMetalRasterBias), {9, 20, 32, 42}));
    CHECK(Same(SdfElementDod({10.25, 20.75, 30.0, 40.0}, 1.0, 1.0, 1.0f, true, kMetalRasterBias), {9, 19, 33, 43}));
    // No width: no domain.
    CHECK(SdfElementDod({10.0, 20.0, 0.0, 40.0}, 1.0, 1.0, 9.0f, false, kMetalRasterBias).w == 0);
}
