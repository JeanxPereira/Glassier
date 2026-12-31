// QuartzCore's emit_sdf_bounds family as 26B131 has it (Glassier-Evidence Notes/QuartzCore/EmitSdfBounds26B131.md): the
// pieces on hand-checked inputs, a capsule end to end, the two rules 26B131 changed, and generate_sdf_vertex_grid
// against the vertices Apple's function wrote under re judge (Glassier-Evidence Tools/Glass/SdfVertexGridCases.py writes
// them to GlassierReferences/QuartzCore/SdfVertexGrid/cases.txt; without the cases that test prints NOT VERIFIED and fails).
#include "Material/Filter/ClippedArray.h"
#include <Glassier/Material/GlassDrawContext.h>
#include "Material/Filter/SdfBounds.h"
#include <Glassier/Material/SdfPadding.h>

#include <doctest/doctest.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "../AppleResources.h"
#include "../Unverified.h"
#include "../Support.h"

using namespace Glassier::Material::Filter;

namespace {

// One batch of the clipped-array walk: what the context held when it started.
struct Walk {
    std::uint16_t flags = 0;
    bool limited = false;
    Bounds limit;
    const Shape* clip = nullptr;
    SdfFragmentUniforms uniforms;
    std::uint8_t vertex_shader = 0;
    std::size_t index_count = 0;
};

// A GlassDrawContext that draws nothing: it keeps the indices in its own storage, walks `clipRects` rectangles of
// the clip, and records the walks, the flushes and the graphics states pushed.
class FieldContext final : public GlassDrawContext {
public:
    std::vector<Vertex> storage = std::vector<Vertex>(64);
    std::array<std::uint16_t, 1024> indices {};
    std::vector<Walk> walks;
    std::vector<Gstate> pushed;
    std::vector<const Gstate*> pushedAt;
    int flushes = 0;
    int clipRects = 1;
    int walked = 0;
    Gstate state {};
    Transform current {};

    FieldContext() {
        array.vertices = storage.data();
        array.vertex_capacity = storage.size();
        array.index_storage = indices.data();
        array.index_cursor = indices.data();
        array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
        current.m[0] = current.m[5] = current.m[10] = current.m[15] = 1.0;
        state.transform = &current;
        state.clip = shape_from_rect(-1000, -1000, 4000, 4000);
        state.flags = 0xFFFFu;
        gstate = &state;
    }

    Buffer* create_buffer(unsigned, unsigned) override { return nullptr; }
    void finalize_buffer(Buffer*) override {}
    void set_data_buffer(Buffer*) override {}
    void bind_surface(Surface*, int, unsigned, TextureFilter, float) override {}
    void unbind_surface(Surface*, int) override {}
    void array_flush() override { ++flushes; }
    void array_rect(float, float, float, float) override {}
    void clipped_array_start(ClippedArray& a) override {
        walked = 0;
        Walk w;
        w.flags = a.flags;
        w.limited = a.limit != nullptr;
        if (a.limit != nullptr) w.limit = *a.limit;
        w.clip = a.clip;
        w.uniforms = sdf_fragment_uniforms;
        w.vertex_shader = draw_state.vertex_shader;
        w.index_count = array.index_count;
        walks.push_back(w);
    }
    bool clipped_array_next_rect(ClippedArray&, Bounds& rect) override {
        rect = Bounds {0, 0, 1, 1};
        return walked++ < clipRects;
    }
    Gstate* set_gstate(Gstate* s) override {
        pushed.push_back(*s);
        pushedAt.push_back(s);
        Gstate* old = gstate;
        gstate = s;
        return old;
    }

    std::vector<std::uint16_t> Indices() const {
        return std::vector<std::uint16_t>(indices.begin(), indices.begin() + static_cast<std::ptrdiff_t>(array.index_count));
    }
};

Transform Identity() {
    Transform t;
    t.m[0] = t.m[5] = t.m[10] = t.m[15] = 1.0;
    return t;
}

// A shape record (kind at +4) with the rectangle words emit_sdf_bounds' clip test reads: y0 +0x14, x0 +0x1C, x1 +0x20,
// y1 +0x24.
struct alignas(8) ShapeRecord {
    std::int32_t words[10] {};
};

ShapeRecord Record(std::int32_t kind, std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) {
    ShapeRecord r;
    r.words[1] = kind;
    r.words[5] = y0;
    r.words[7] = x0;
    r.words[8] = x1;
    r.words[9] = y1;
    return r;
}

const Shape* AsShape(const ShapeRecord& r) {
    return reinterpret_cast<const Shape*>(&r);
}

// The capsule of the end-to-end test: 200 x 60 at the origin, the corner radius the capsule's, no matrix.
struct Capsule {
    LayerExtension extension;
    Layer layer;
    Capsule() {
        extension.corner_radius = kCapsuleCornerRadius;
        extension.gradient_ovalization = 0.25f;
        layer.bounds = Rect {0.0, 0.0, 200.0, 60.0};
        layer.transform = Identity();
        layer.padding_x = 8.0f;
        layer.padding_y = 16.0f;
        layer.extension = &extension;
    }
};

std::vector<std::uint16_t> Slice(const std::uint16_t* table, std::size_t from, std::size_t count) {
    return std::vector<std::uint16_t>(table + from, table + from + count);
}

std::filesystem::path CasesFile() {
    return AppleResource("QuartzCore/SdfVertexGrid/cases.txt");
}

} // namespace

TEST_CASE("shape_intersects: the inline rectangle, the empty and rectangle records (CA::Shape::intersects, 0x18dd7b6c8)") {
    const Shape* box = shape_from_rect(0, 0, 100, 100);
    CHECK(shape_intersects(box, Bounds {50, 50, 10, 10}));
    CHECK_FALSE(shape_intersects(box, Bounds {100, 0, 10, 10}));   // touching the right edge: the overlap is 0
    CHECK_FALSE(shape_intersects(box, Bounds {50, 50, 0, 10}));     // an empty bounds
    CHECK_FALSE(shape_intersects(reinterpret_cast<const Shape*>(std::uintptr_t {1}), Bounds {0, 0, 5, 5}));
    // x and y are signed halves of the word.
    CHECK(shape_intersects(shape_from_rect(-20, -10, 30, 30), Bounds {5, 5, 5, 5}));
    CHECK_FALSE(shape_intersects(shape_from_rect(-20, -10, 30, 30), Bounds {10, 0, 5, 5}));

    const ShapeRecord rect = Record(12, 10, 20, 50, 60);
    CHECK(shape_intersects(AsShape(rect), Bounds {45, 55, 10, 10}));
    CHECK_FALSE(shape_intersects(AsShape(rect), Bounds {50, 20, 5, 5}));
    const ShapeRecord empty = Record(6, 0, 0, 100, 100);
    CHECK_FALSE(shape_intersects(AsShape(empty), Bounds {1, 1, 5, 5}));
    const ShapeRecord other = Record(3, 0, 0, 100, 100);
    CHECK_THROWS_AS(shape_intersects(AsShape(other), Bounds {1, 1, 5, 5}), std::runtime_error);
}

TEST_CASE("array_indices_vec: four indices, six as two triangles, or nothing (0x18dd912c4)") {
    FieldContext context;
    const std::uint16_t quad[4] = {3, 4, 9, 8};
    context.array.indexed = 0;
    context.array_indices_vec(quad);
    CHECK(context.Indices() == std::vector<std::uint16_t> {3, 4, 9, 8});
    context.array.indexed = 1;
    context.array_indices_vec(quad);
    CHECK(context.Indices() == std::vector<std::uint16_t> {3, 4, 9, 8, 3, 4, 9, 9, 8, 3});
    context.array.indexed = 2;
    context.array_indices_vec(quad);
    CHECK(context.array.index_count == 10);
}

TEST_CASE("emit_quad_indices: once per clip rectangle, the walk flagged 0x100, the limit the clip covers (0x18dd91104)") {
    FieldContext context;
    context.clipRects = 2;
    context.array.vertex_count = 7;
    const Rect clip {1.5, 2.5, 10.0, 3.0};
    emit_quad_indices(context, &clip, kNinePartIndices, 8, 16);
    REQUIRE(context.walks.size() == 1);
    CHECK(context.walks[0].flags == 0x100);
    CHECK(context.walks[0].clip == context.state.clip);
    REQUIRE(context.walks[0].limited);
    // floor(1.5) = 1, floor(2.5) = 2; ceil(11.5) - 1 = 11, ceil(5.5) - 2 = 4.
    CHECK(context.walks[0].limit.x == 1);
    CHECK(context.walks[0].limit.y == 2);
    CHECK(context.walks[0].limit.w == 11);
    CHECK(context.walks[0].limit.h == 4);
    CHECK(context.array.vertex_count == 16);
    CHECK(context.Indices() == std::vector<std::uint16_t> {0, 1, 5, 4, 3, 7, 6, 2, 0, 1, 5, 4, 3, 7, 6, 2});
    CHECK(context.flushes == 0);

    // No clip: no limit. A clip of zero size: a limit of zeros.
    FieldContext none;
    emit_quad_indices(none, nullptr, kOnePartIndices, 4, 4);
    CHECK_FALSE(none.walks[0].limited);
    FieldContext flat;
    const Rect zero {3.0, 4.0, 0.0, 5.0};
    emit_quad_indices(flat, &zero, kOnePartIndices, 4, 4);
    REQUIRE(flat.walks[0].limited);
    CHECK(flat.walks[0].limit.w == 0);
    CHECK(flat.walks[0].limit.x == 0);
}

TEST_CASE("emit_quad_indices: a quad that does not fit flushes, rewinds and sets the capacity to 0x200") {
    FieldContext context;
    context.array.index_capacity = 6;
    context.array.index_cursor = context.indices.data() + 100;   // anywhere but the storage
    emit_quad_indices(context, nullptr, kNinePartIndices, 8, 16);
    // The first quad fits (0 + 4 <= 6), the second does not (4 + 4 > 6): one flush, then the second quad from the start.
    CHECK(context.flushes == 1);
    CHECK((context.array.dirty & ArrayState::kFlushed) != 0);
    CHECK(context.array.index_cursor == context.array.index_storage);
    CHECK(context.array.index_capacity == 0x200);
    CHECK(context.array.vertex_count == 16);
    CHECK(context.Indices() == std::vector<std::uint16_t> {3, 7, 6, 2});
    CHECK(context.indices[100] == 0);
    CHECK(context.indices[103] == 4);
}

TEST_CASE("generate_sdf_vertex_grid writes the bytes Apple's function writes (judged, 26B131)") {
    const auto file = CasesFile();
    if (file.empty()) {
        Unverified() << "NOT VERIFIED: no GlassierReferences/QuartzCore/SdfVertexGrid/cases.txt\n";
        return;
    }
    std::ifstream stream(file);
    std::string line;
    int cases = 0;
    while (std::getline(stream, line)) {
        if (line.empty()) continue;
        std::istringstream words(line);
        int n = 0, hasSurface = 0;
        std::string scaleHex, transformHex, xsHex, ysHex, sHex, tHex, surfaceHex, outHex;
        words >> n >> scaleHex >> hasSurface >> transformHex >> xsHex >> ysHex >> sHex >> tHex >> surfaceHex >> outHex;
        INFO(line.substr(0, 60));
        const auto transformBytes = FromHex(transformHex);
        REQUIRE(transformBytes.size() == sizeof(Transform));
        Transform t;
        std::memcpy(&t, transformBytes.data(), sizeof t);
        const auto xs = FromHex(xsHex), ys = FromHex(ysHex), s = FromHex(sHex), tt = FromHex(tHex);
        const auto surfaceBytes = FromHex(surfaceHex);
        Surface surface;
        std::memcpy(&surface.width, surfaceBytes.data() + 0x30, 4);
        std::memcpy(&surface.height, surfaceBytes.data() + 0x34, 4);
        std::memcpy(&surface.origin_x, surfaceBytes.data() + 0x38, 4);
        std::memcpy(&surface.origin_y, surfaceBytes.data() + 0x3C, 4);
        std::vector<double> xd(static_cast<std::size_t>(n)), yd(static_cast<std::size_t>(n));
        std::vector<float> sf(static_cast<std::size_t>(n)), tf(static_cast<std::size_t>(n));
        std::memcpy(xd.data(), xs.data(), xs.size());
        std::memcpy(yd.data(), ys.data(), ys.size());
        std::memcpy(sf.data(), s.data(), s.size());
        std::memcpy(tf.data(), tt.data(), tt.size());
        const float scale = std::bit_cast<float>(static_cast<std::uint32_t>(std::stoul(scaleHex, nullptr, 16)));

        std::vector<Vertex> vertices(static_cast<std::size_t>(n * n));
        std::memset(vertices.data(), 0xA5, vertices.size() * sizeof(Vertex));
        generate_sdf_vertex_grid(vertices.data(), t, n, xd.data(), yd.data(), sf.data(), tf.data(),
                                 hasSurface != 0 ? &surface : nullptr, scale);
        const auto expected = FromHex(outHex);
        REQUIRE(expected.size() == vertices.size() * sizeof(Vertex));
        const auto* got = reinterpret_cast<const std::uint8_t*>(vertices.data());
        for (std::size_t i = 0; i < expected.size(); ++i) {
            INFO("byte " << i);
            CHECK(got[i] == expected[i]);
        }
        ++cases;
    }
    CHECK(cases == 40);
}

TEST_CASE("emit_sdf_bounds: a 200 x 60 capsule with the background filter's shadow, end to end") {
    FieldContext context;
    Capsule capsule;
    Surface target {512, 256, 8, 4, 512, 256};
    const Gstate* before = context.gstate;
    // The floats GlassBackgroundFilter::render passes in its field path with the shadow keys' defaults and no key-fill
    // offset or ring shadow (TestGlassFilters): -(scale * 0), the x scale 2, twice the radius 25, the negated offset
    // (0, 10), no ring.
    emit_sdf_bounds(context, &capsule.layer, &target, false, -0.0f, 2.0f, 50.0f, 0.0f, 10.0f, 0.0f, -0.0f, -0.0f);

    // Pushed under the layer's own transform and the same clip, and popped.
    REQUIRE(context.pushed.size() == 2);
    CHECK(context.pushed[0].transform == &capsule.layer.transform);
    CHECK(context.pushed[0].clip == context.state.clip);
    CHECK(context.pushed[0].flags == (context.state.flags & 0x5FFu));   // +0x50 masked with 0x5FF
    CHECK(context.pushedAt[1] == &context.state);   // the pop sets back the state the push returned
    CHECK(context.gstate == before);

    // The capsule's radius is 30 (half of 60); the reach 30 is below the half width 100, so the corners take nine parts,
    // and the shadow (offset 10, reach 50) the 6 x 6 grid around them.
    CHECK(context.array.vertex_count == 36);
    const double xs[6] = {-50.0, 0.0, 30.0, 170.0, 200.0, 250.0};
    const double ys[6] = {-40.0, 0.0, 30.0, 30.0, 60.0, 120.0};
    const float s[6] = {-150.0f, -100.0f, -70.0f, 70.0f, 100.0f, 150.0f};
    const float t[6] = {-70.0f, -30.0f, 0.0f, 0.0f, 30.0f, 90.0f};
    for (int row = 0; row < 6; ++row) {
        for (int col = 0; col < 6; ++col) {
            const Vertex& v = context.storage[static_cast<std::size_t>(row * 6 + col)];
            INFO("row " << row << " col " << col);
            CHECK(v.x == static_cast<float>(xs[col]));
            CHECK(v.y == static_cast<float>(ys[row]));
            CHECK(v.z == 0.0f);
            CHECK(v.w == 1.0f);
            CHECK(v.s0 == s[col]);
            CHECK(v.t0 == t[row]);
            // (position * 2 - origin) / size, exact for these.
            CHECK(v.s1 == static_cast<float>((xs[col] * 2.0 - 8.0) / 512.0));
            CHECK(v.t1 == static_cast<float>((ys[row] * 2.0 - 4.0) / 256.0));
        }
    }

    // Three walks: the element's inside (slice 20, mode 4), the shadow's ring of quads (slice 36, mode -4), the edges
    // (slice 0, mode 0); every quad four indices.
    REQUIRE(context.walks.size() == 3);
    CHECK(context.walks[0].uniforms.arg.z == 4.0f);
    CHECK(context.walks[1].uniforms.arg.z == -4.0f);
    CHECK(context.walks[2].uniforms.arg.z == 0.0f);
    CHECK(context.walks[0].index_count == 0);
    CHECK(context.walks[1].index_count == 16);
    CHECK(context.walks[2].index_count == 80);
    std::vector<std::uint16_t> expected = Slice(kNinePartWithShadowIndices, 20, 16);
    const auto middle = Slice(kNinePartWithShadowIndices, 36, 64);
    const auto edges = Slice(kNinePartWithShadowIndices, 0, 20);
    expected.insert(expected.end(), middle.begin(), middle.end());
    expected.insert(expected.end(), edges.begin(), edges.end());
    CHECK(context.Indices() == expected);
    CHECK(context.flushes == 0);

    // The field's uniforms: the half size (100, 30), the ovalization; no matrix, so the 2x2 is the identity; mode 4
    // with blends (1, 1) and the radius 30.
    const SdfFragmentUniforms& u = context.sdf_fragment_uniforms;
    CHECK(u.arg.x == 100.0f);
    CHECK(u.arg.y == 30.0f);
    CHECK(u.arg.w == 0.25f);
    CHECK(u.tr.x == 1.0f);
    CHECK(u.tr.y == 0.0f);
    CHECK(u.tr.z == 0.0f);
    CHECK(u.tr.w == 1.0f);
    CHECK(u.arg2.x == 1.0f);
    CHECK(u.arg2.y == 1.0f);
    CHECK(u.arg2.z == 30.0f);
    CHECK(u.arg2.w == 0.0f);
    CHECK(context.draw_state.state_60[0] == 1.0f);
    CHECK(context.draw_state.state_60[1] == 1.0f);
    CHECK(context.draw_state.state_60[2] == 0.0f);
    CHECK(context.draw_state.state_60[3] == 0.0f);
    CHECK(context.draw_state.vertex_shader == 0);
}

TEST_CASE("emit_sdf_bounds: the capsule without a shadow takes the 4 x 4 nine-part grid") {
    FieldContext context;
    Capsule capsule;
    Surface target {100, 50, 0, 0, 100, 50};
    emit_sdf_bounds(context, &capsule.layer, &target, false, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    CHECK(context.array.vertex_count == 16);
    const double xs[4] = {0.0, 30.0, 170.0, 200.0};
    const double ys[4] = {0.0, 30.0, 30.0, 60.0};
    for (int i = 0; i < 16; ++i) {
        const Vertex& v = context.storage[static_cast<std::size_t>(i)];
        CHECK(v.x == static_cast<float>(xs[i % 4]));
        CHECK(v.y == static_cast<float>(ys[i / 4]));
    }
    // The corners (16 indices) in mode 4, then, with the reach 30 at or above padding_y 16, the four edges alone (16).
    REQUIRE(context.walks.size() == 2);
    CHECK(context.walks[0].uniforms.arg.z == 4.0f);
    CHECK(context.walks[1].uniforms.arg.z == 0.0f);
    std::vector<std::uint16_t> expected = Slice(kNinePartIndices, 0, 16);
    const auto edges = Slice(kNinePartIndices, 16, 16);
    expected.insert(expected.end(), edges.begin(), edges.end());
    CHECK(context.Indices() == expected);

    // A reach below padding_y adds the centre: 20 indices.
    FieldContext wide;
    capsule.layer.padding_y = 31.0f;
    emit_sdf_bounds(wide, &capsule.layer, &target, false, 0.0f, 2.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    CHECK(wide.array.index_count == 36);
}

TEST_CASE("emit_sdf_bounds: asked for a vertex shader, the uniforms go to the draw record and the kernel is cleared after") {
    FieldContext context;
    Capsule capsule;
    Surface target {100, 50, 0, 0, 100, 50};
    emit_sdf_bounds(context, &capsule.layer, &target, true, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    REQUIRE(context.walks.size() == 2);
    CHECK(context.walks[0].vertex_shader == kVertexShaderSdf);
    CHECK(context.walks[1].vertex_shader == kVertexShaderSdfNinePart);
    CHECK(context.draw_state.sdf_uniforms.arg.x == 100.0f);
    CHECK(context.draw_state.sdf_uniforms.arg.z == 4.0f);
    CHECK(context.sdf_fragment_uniforms.arg.x == 0.0f);   // untouched
    CHECK(context.draw_state.vertex_shader == 0);
}

TEST_CASE("emit_sdf_bounds: nothing is drawn for a layer flagged without a field, or outside the clip") {
    FieldContext context;
    Capsule capsule;
    Surface target {100, 50, 0, 0, 100, 50};
    capsule.layer.flags = Layer::kNoSdf;
    emit_sdf_bounds(context, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    CHECK(context.walks.empty());
    CHECK(context.pushed.size() == 2);

    FieldContext outside;
    capsule.layer.flags = 0;
    outside.state.clip = shape_from_rect(500, 500, 10, 10);
    emit_sdf_bounds(outside, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    CHECK(outside.walks.empty());
}

TEST_CASE("emit_sdf_bounds_internal 26B131: a ring shadow alone, or a shadow offset alone, takes the shadow grid") {
    Capsule capsule;
    Surface target {100, 50, 0, 0, 100, 50};
    // 26A434 asked max(a7, a8, a9) > 0: a ring shadow alone (a12) and a negative offset were not a shadow.
    FieldContext ring;
    emit_sdf_bounds(ring, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 6.0f, 0.0f, 0.0f);
    CHECK(ring.array.vertex_count == 36);
    // The ring grows the element by 6 on every side.
    CHECK(ring.storage[0].x == -6.0f);
    CHECK(ring.storage[0].y == -6.0f);
    CHECK(ring.storage[35].x == 206.0f);
    CHECK(ring.storage[35].y == 66.0f);

    FieldContext left;
    emit_sdf_bounds(left, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, -5.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    CHECK(left.array.vertex_count == 36);
    CHECK(left.storage[0].x == -5.0f);

    FieldContext none;
    emit_sdf_bounds(none, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    CHECK(none.array.vertex_count == 16);
}

TEST_CASE("emit_sdf_bounds_internal 26B131: a mirrored matrix keeps a positive scale and flips the gradient's 2x2") {
    FieldContext context;
    Capsule capsule;
    Surface target {100, 50, 0, 0, 100, 50};
    // m[0] = -1: a mirror in x; the determinant is -1, the larger column norm 1.
    double matrix[16] = {-1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
    capsule.layer.matrix = matrix;
    emit_sdf_bounds(context, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
    // scale = |det| / 1 = 1 (26A434: -1, and a half size of -100): the half size stays (100, 30).
    const SdfFragmentUniforms& u = context.sdf_fragment_uniforms;
    CHECK(u.arg.x == 100.0f);
    CHECK(u.arg.y == 30.0f);
    CHECK(u.arg2.z == 30.0f);
    // k = -1: tr = (m5 k, -(m1 k), -(m4 k), m0 k) = (-1, 0, 0, 1).
    CHECK(u.tr.x == -1.0f);
    CHECK(u.tr.y == 0.0f);
    CHECK(u.tr.z == 0.0f);
    CHECK(u.tr.w == 1.0f);
    CHECK(context.array.vertex_count == 16);
    CHECK(context.storage[5].x == 30.0f);
}

TEST_CASE("emit_sdf_bounds_internal: the corner radii from the per-corner record, the uniform radius and the merged layer") {
    Surface target {100, 50, 0, 0, 100, 50};
    // Four different radii: mode 5, the radii themselves, the reach their largest.
    {
        FieldContext context;
        Capsule capsule;
        const double radii[4] = {4.0, 8.0, 12.0, 16.0};
        capsule.extension.corner_radii = radii;
        emit_sdf_bounds(context, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        const SdfFragmentUniforms& u = context.sdf_fragment_uniforms;
        CHECK(u.arg2.x == 4.0f);
        CHECK(u.arg2.y == 8.0f);
        CHECK(u.arg2.z == 12.0f);
        CHECK(u.arg2.w == 16.0f);
        CHECK(context.walks[0].uniforms.arg.z == 5.0f);
        // The reach 16 below the half width: nine parts, the grid inset by 16.
        CHECK(context.storage[5].x == 16.0f);
        CHECK(context.storage[5].y == 16.0f);
    }
    // The uniform radius, continuous corners: the reach is 1.528665 times it, the blends from the inset size.
    {
        FieldContext context;
        Capsule capsule;
        capsule.extension.corner_radius = 28.0f;
        capsule.layer.corner_curve = 1;
        emit_sdf_bounds(context, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        const SdfFragmentUniforms& u = context.sdf_fragment_uniforms;
        const double reach = 28.0 * 1.528665;
        const auto blend = [&](float inset) {
            // The two constants of the blend, read as bits (0x18dfc9678, 0x18dfc9698 on 26B131).
            double t = static_cast<double>(inset + inset) * std::bit_cast<double>(0xBFF721E8A7A4B61Bull);
            t = t / reach + std::bit_cast<double>(0x400721E8A7A4B61Bull);
            return static_cast<float>(t > 1.0 ? 1.0 : (t < 0.0 ? 0.0 : t));
        };
        CHECK(u.arg2.z == 28.0f);
        CHECK(u.arg2.x == 0.0f);   // the clamp at 0
        CHECK(u.arg2.y > 0.5f);
        CHECK(u.arg2.x == blend(100.0f));
        CHECK(u.arg2.y == blend(30.0f));
        CHECK(context.storage[5].x == static_cast<float>(static_cast<float>(reach)));
    }
    // A NaN radius other than the capsule's is 0, floored at 0.01.
    {
        FieldContext context;
        Capsule capsule;
        capsule.extension.corner_radius = std::bit_cast<float>(0x7FC00000u);
        emit_sdf_bounds(context, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        CHECK(context.sdf_fragment_uniforms.arg2.z == 0.01f);
    }
    // No extension radii record and no extension: every radius 0. A merged layer reads its own rectangle and radii.
    {
        FieldContext context;
        Capsule capsule;
        capsule.layer.flags = Layer::kMergedSdf;
        capsule.layer.merged_rect = Rect {10.0, 20.0, 100.0, 40.0};
        capsule.layer.merged_radii[0] = capsule.layer.merged_radii[1] = capsule.layer.merged_radii[2] =
            capsule.layer.merged_radii[3] = 5.0f;
        emit_sdf_bounds(context, &capsule.layer, &target, false, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f);
        CHECK(context.sdf_fragment_uniforms.arg.x == 50.0f);
        CHECK(context.sdf_fragment_uniforms.arg2.z == 5.0f);
        CHECK(context.storage[0].x == 10.0f);
        CHECK(context.storage[5].x == 15.0f);
    }
}

TEST_CASE("sdf_padding: the effect's reach on each side, grown by the smoothness and 2.8 gaussian radii, moved by the effect offset (0x18dfdfd70)") {
    const auto padding = [](const SdfLayer& layer) { return sdf_padding(layer); };
    const float base = std::fmaf(1.0f, 2.8f, 2.0f);   // smoothness 2, gaussian radius 1

    SdfLayer visualization;
    visualization.effect_type = SdfLayer::kVisualization;
    visualization.smoothness = 2.0f;
    visualization.gaussian_radius = 1.0f;
    CHECK(padding(visualization).inner == base + 200.0f);
    CHECK(padding(visualization).outer == base + 200.0f);

    // Output: inner +0x1C, outer -(+0x18); the effect offset moves the reach to the side it points to.
    SdfLayer output = visualization;
    output.effect_type = SdfLayer::kOutput;
    set_effect_float(output, 0x18, -10.0f);
    set_effect_float(output, 0x1C, 20.0f);
    CHECK(padding(output).inner == base + 20.0f);
    CHECK(padding(output).outer == base + 10.0f);
    output.effect_offset = 3.0f;
    CHECK(padding(output).inner == base + 20.0f);
    CHECK(padding(output).outer == base + 10.0f + 3.0f);
    output.effect_offset = -3.0f;
    CHECK(padding(output).inner == base + 20.0f - -3.0f);
    CHECK(padding(output).outer == base + 10.0f);

    const float infinity = std::numeric_limits<float>::infinity();
    SdfLayer plain;
    for (const std::uint8_t type : {SdfLayer::kFill, SdfLayer::kGradientContour}) {
        plain.effect_type = type;
        CHECK(padding(plain).inner == 1.0f);
        CHECK(padding(plain).outer == infinity);
    }

    // Shadow: 2.8 radii, plus the larger offset component when +0x38 bit 0 is set.
    SdfLayer shadow;
    shadow.effect_type = SdfLayer::kShadow;
    set_effect_float(shadow, 0x18, 4.0f);
    CHECK(padding(shadow).inner == 4.0f * 2.8f);
    set_effect_byte(shadow, 0x38, 1);
    set_effect_float(shadow, 0x1C, -6.0f);
    set_effect_float(shadow, 0x20, 2.0f);
    CHECK(padding(shadow).inner == 6.0f + 4.0f * 2.8f);
    CHECK(padding(shadow).outer == infinity);

    SdfLayer highlight;
    highlight.effect_type = SdfLayer::kGlassHighlight;
    set_effect_float(highlight, 0x18, 7.0f);
    CHECK(padding(highlight).inner == 1.0f);
    CHECK(padding(highlight).outer == 7.0f);

    SdfLayer displacement;
    displacement.effect_type = SdfLayer::kGlassDisplacement;
    set_effect_float(displacement, 0x24, -5.0f);
    CHECK(padding(displacement).inner == 5.0f);
    CHECK(padding(displacement).outer == infinity);

    // Key-fill highlight: the larger of the two products, times max(+0x80, 1).
    SdfLayer keyFill;
    keyFill.effect_type = SdfLayer::kKeyFillHighlight;
    set_effect_float(keyFill, 0x80, 2.0f);
    set_effect_byte(keyFill, 0x90, 1);
    set_effect_float(keyFill, 0x2C, 1.0f);
    set_effect_float(keyFill, 0x30, 2.0f);
    set_effect_float(keyFill, 0x50, 4.0f);
    set_effect_float(keyFill, 0x54, 5.0f);
    CHECK(padding(keyFill).inner == 1.0f);
    CHECK(padding(keyFill).outer == 18.0f);
    set_effect_byte(keyFill, 0x90, 0);
    set_effect_float(keyFill, 0x60, 20.0f);
    set_effect_float(keyFill, 0x70, 3.0f);
    CHECK(padding(keyFill).outer == 40.0f);

    // Gradient: the last stop (at least 1) inside; outside the negated first stop when the edge word is 0 and it is at or below -1.
    const float stops[3] = {-2.0f, 0.5f, 3.0f};
    const float edge[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const SdfGradient gradient {3, stops, edge};
    SdfLayer graded;
    graded.effect_type = SdfLayer::kGradient;
    set_effect_gradient(graded, &gradient);
    CHECK(padding(graded).inner == 3.0f);
    CHECK(padding(graded).outer == 2.0f);
    const float open[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    const SdfGradient unbounded {3, stops, open};
    set_effect_gradient(graded, &unbounded);
    CHECK(padding(graded).outer == infinity);
    set_effect_gradient(graded, nullptr);
    CHECK(padding(graded).inner == 1.0f);
    CHECK(padding(graded).outer == infinity);
}

namespace {

// A context whose clipped-array walk and set_gstate are QuartzCore's (ClippedArray.h); it counts its flushes.
class WalkContext final : public GlassDrawContext {
public:
    std::array<std::uint16_t, 64> indices {};
    int flushes = 0;
    Transform identity = Identity();

    WalkContext() {
        array.index_storage = indices.data();
        array.index_cursor = indices.data() + 6;
        array.index_count = 6;
        array.vertex_count = 4;
    }
    Buffer* create_buffer(unsigned, unsigned) override { return nullptr; }
    void finalize_buffer(Buffer*) override {}
    void set_data_buffer(Buffer*) override {}
    void bind_surface(Surface*, int, unsigned, TextureFilter, float) override {}
    void unbind_surface(Surface*, int) override {}
    void array_flush() override { ++flushes; }
    void array_rect(float, float, float, float) override {}
    void clipped_array_start(ClippedArray& a) override { context_clipped_array_start(*this, a); }
    bool clipped_array_next_rect(ClippedArray& a, Bounds& rect) override { return context_clipped_array_next_rect(*this, a, rect); }
    Gstate* set_gstate(Gstate* s) override { return context_set_gstate(*this, s); }
};

bool Same(const Bounds& a, const Bounds& b) {
    return a.x == b.x && a.y == b.y && a.w == b.w && a.h == b.h;
}

} // namespace

TEST_CASE("set_gstate: the blend byte into the draw record, a rectangle clip marks the scissor, the scissor switched off (0x18dd48708)") {
    WalkContext context;
    Gstate state;
    state.transform = &context.identity;
    state.flags = 0x401;
    state.clip = shape_from_rect(10, 20, 100, 50);
    CHECK(context.set_gstate(&state) == nullptr);
    CHECK(context.gstate == &state);
    CHECK(context.draw_state.blend == 1);
    CHECK((context.array.dirty & 0x18) == 0x18);
    CHECK(context.scissor_enabled == 0);

    // An empty record (kind 6) is not a rectangle: the marks are cleared.
    const ShapeRecord empty = Record(6, 0, 0, 0, 0);
    Gstate other = state;
    other.flags = 3;
    other.clip = AsShape(empty);
    context.scissor_enabled = 1;
    CHECK(context.set_gstate(&other) == &state);
    CHECK(context.draw_state.blend == 3);
    CHECK((context.array.dirty & 0x18) == 0);
    CHECK(context.scissor_enabled == 0);

    // The same state again changes nothing.
    context.scissor_enabled = 1;
    CHECK(context.set_gstate(&other) == &other);
    CHECK(context.scissor_enabled == 1);
}

TEST_CASE("ClippedArray: a rectangle clip the scissor carries is walked once, scissored to its bounds, flushed at the end (0x18dd5d424, 0x18dd5d5d0)") {
    WalkContext context;
    Gstate state;
    state.transform = &context.identity;
    state.flags = 1;
    state.clip = shape_from_rect(10, 20, 100, 50);
    context.set_gstate(&state);

    ClippedArray walk;
    walk.flags = 0x100;
    context.clipped_array_start(walk);
    CHECK(walk.clipping);
    CHECK(walk.no_scissor);
    CHECK_FALSE(walk.started);
    CHECK(context.scissor_enabled == 1);
    CHECK(Same(context.scissor, Bounds {10, 20, 100, 50}));
    CHECK((context.array.dirty & 0x10) == 0);
    CHECK((context.array.dirty & 0x40) == 0x40);
    CHECK(context.array.index_count == 0);   // flush per rectangle: the array rewound
    CHECK(context.array.vertex_count == 0);

    Bounds rect;
    REQUIRE(context.clipped_array_next_rect(walk, rect));
    CHECK(Same(rect, Bounds {10, 20, 100, 50}));
    CHECK(context.flushes == 0);
    CHECK_FALSE(context.clipped_array_next_rect(walk, rect));
    CHECK(context.flushes == 1);
    CHECK(context.scissor_enabled == 1);   // +0x631 bit 3 keeps it
}

TEST_CASE("ClippedArray: no clipping gives the infinite rectangle once; a limit inside the clip is no clipping") {
    WalkContext context;
    // A rectangle record as large as the format holds: no clipping, no scissor.
    const ShapeRecord huge = Record(12, -0x20000000, -0x20000000, 0x20000000, 0x20000000);
    Gstate state;
    state.transform = &context.identity;
    state.clip = AsShape(huge);
    context.set_gstate(&state);
    ClippedArray walk;
    walk.flags = 0x100;
    context.clipped_array_start(walk);
    CHECK_FALSE(walk.clipping);
    CHECK(walk.no_scissor);
    Bounds rect;
    REQUIRE(context.clipped_array_next_rect(walk, rect));
    CHECK(Same(rect, Bounds {-0x40000000, -0x40000000, 0x7FFFFFFF, 0x7FFFFFFF}));
    CHECK_FALSE(context.clipped_array_next_rect(walk, rect));
    CHECK(context.flushes == 1);

    const Bounds inside {20, 30, 10, 10};
    Gstate small = state;
    small.clip = shape_from_rect(10, 20, 100, 50);
    context.set_gstate(&small);
    ClippedArray limited;
    limited.limit = &inside;
    context.clipped_array_start(limited);
    CHECK_FALSE(limited.clipping);
    REQUIRE(context.clipped_array_next_rect(limited, rect));
    CHECK(rect.w == 0x7FFFFFFF);
}

TEST_CASE("ClippedArray: without the scissor mark each rectangle that meets the limit is the scissor, and a disjoint one is skipped") {
    WalkContext context;
    Gstate state;
    state.transform = &context.identity;
    state.clip = shape_from_rect(10, 20, 100, 50);
    context.set_gstate(&state);
    context.array.dirty = 0;   // the clip not carried by the scissor (+0x631 bit 3 clear)

    ClippedArray walk;
    walk.flags = 0x100;
    context.clipped_array_start(walk);
    CHECK(walk.clipping);
    CHECK_FALSE(walk.no_scissor);
    CHECK(context.scissor_enabled == 1);
    Bounds rect;
    REQUIRE(context.clipped_array_next_rect(walk, rect));
    CHECK(Same(rect, Bounds {10, 20, 100, 50}));
    CHECK(Same(context.scissor, rect));
    context.array.index_count = 6;
    CHECK_FALSE(context.clipped_array_next_rect(walk, rect));
    CHECK(context.flushes == 1);
    CHECK(context.scissor_enabled == 0);

    const Bounds far {500, 500, 10, 10};
    ClippedArray disjoint;
    disjoint.limit = &far;
    context.clipped_array_start(disjoint);
    CHECK(disjoint.clipping);
    CHECK_FALSE(context.clipped_array_next_rect(disjoint, rect));
}

TEST_CASE("emit_sdf_bounds_internal with no surface: corners that cover the element take one quad through emit_one_part_rect") {
    // The knob's highlight element: a 25 x 20 capsule (continuous corners) at (10, 5), drawn with no surface as SDFNode::apply
    // draws it (a5 4096, a6 the padding 1): the reach 10 x 1.528665 + 1 passes the larger half side 13.5.
    WalkContext context;
    std::array<Vertex, 8> vertices {};
    context.array.vertices = vertices.data();
    context.array.vertex_capacity = vertices.size();
    context.array.vertex_count = 0;
    context.array.index_cursor = context.indices.data();
    context.array.index_count = 0;
    context.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
    context.array.indexed = 1;
    Transform at = Identity();
    at.m[12] = 10.0;
    at.m[13] = 5.0;
    Gstate state;
    state.transform = &at;
    state.flags = 1;
    state.clip = shape_from_rect(0, 0, 240, 60);
    context.set_gstate(&state);
    LayerExtension extension;
    extension.corner_radius = kCapsuleCornerRadius;
    Layer element;
    element.bounds = Rect {0.0, 0.0, 25.0, 20.0};
    element.corner_curve = 1;
    element.extension = &extension;

    emit_sdf_bounds_internal(context, &element, nullptr, true, 4096.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                             Float2 {0.0f, 0.0f});

    // The element grown by the padding, (-1, -1, 27, 22), moved by the translation; the field's coordinates its corners.
    REQUIRE(context.array.vertex_count == 4);
    CHECK(vertices[0].x == 9.0f);
    CHECK(vertices[0].y == 4.0f);
    CHECK(vertices[1].x == 36.0f);
    CHECK(vertices[2].x == 36.0f);
    CHECK(vertices[2].y == 26.0f);
    CHECK(vertices[3].y == 26.0f);
    CHECK(vertices[0].s0 == -13.5f);
    CHECK(vertices[0].t0 == -11.0f);
    CHECK(vertices[2].s0 == 13.5f);
    CHECK(vertices[2].t0 == 11.0f);
    REQUIRE(context.array.index_count == 6);
    CHECK(context.indices[0] == 0);
    CHECK(context.indices[4] == 3);
    CHECK(context.draw_state.sdf_uniforms.arg.x == 12.5f);
    CHECK(context.draw_state.sdf_uniforms.arg.z == 4.0f);
    CHECK(context.draw_state.vertex_shader == 0);
    CHECK(context.flushes == 1);
}