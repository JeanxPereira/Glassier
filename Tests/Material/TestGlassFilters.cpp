#include <Glassier/Material/GlassDrawContext.h>
#include "Material/Filter/GlassFilters.h"
#include <Glassier/Material/KeyValueArray.h>
#include "Material/Filter/SdfBounds.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <ostream>
#include <string>
#include <vector>

#include <doctest/doctest.h>

using namespace Glassier::Material::Filter;

namespace {

// One call the filter made on the context, with what the test reads of it.
struct Call {
    std::string name;
    std::array<float, 11> args {};
    const void* object = nullptr;
    int unit = 0;
    unsigned what = 0;
    std::uint8_t kernel = 0;
};

// A GlassDrawContext that draws nothing: it records every call, keeps the side buffer's 28 bytes as they are when
// set_data_buffer binds them, and the constants as they are when the draw is made.
class RecordingContext final : public GlassDrawContext {
public:
    std::vector<Call> calls;
    alignas(16) std::array<std::uint8_t, 28> side {};
    std::array<std::uint8_t, 28> sideAtBind {};
    std::array<std::uint8_t, 320> background {};
    std::array<std::uint8_t, 80> foreground {};
    Buffer buffer {side.data()};
    std::vector<Vertex> storage = std::vector<Vertex>(64);
    std::array<std::uint16_t, 512> indices {};
    int clipRects = 1;
    int walked = 0;
    Gstate state {};
    bool failBuffer = false;

    RecordingContext() {
        array.vertices = storage.data();
        array.vertex_capacity = storage.size();
        array.index_storage = indices.data();
        array.index_cursor = indices.data();
        gstate = &state;
    }

    Buffer* create_buffer(unsigned size, unsigned alignment) override {
        calls.push_back({"create_buffer", {}, nullptr, 0, size * 100 + alignment, 0});
        return failBuffer ? nullptr : &buffer;
    }
    void finalize_buffer(Buffer* b) override { calls.push_back({"finalize_buffer", {}, b, 0, 0, 0}); }
    void set_data_buffer(Buffer* b) override {
        if (b != nullptr) std::memcpy(sideAtBind.data(), side.data(), side.size());
        calls.push_back({"set_data_buffer", {}, b, 0, 0, 0});
    }
    void bind_surface(Surface* s, int unit, unsigned a4, TextureFilter filter, float a6) override {
        calls.push_back({"bind_surface", {a6}, s, unit, a4 * 10 + filter, draw_state.fragment_shader});
    }
    void unbind_surface(Surface* s, int unit) override { calls.push_back({"unbind_surface", {}, s, unit, 0, 0}); }
    void array_flush() override { calls.push_back({"array_flush", {}, nullptr, 0, 0, 0}); }
    void array_rect(float x0, float y0, float x1, float y1) override {
        Snapshot();
        calls.push_back({"array_rect", {x0, y0, x1, y1}, nullptr, 0, 0, draw_state.fragment_shader});
        for (int i = 0; i < 4; ++i) array.vertices[array.vertex_count + static_cast<std::size_t>(i)] = Vertex {};
        array.vertex_count += 4;
    }
    void clipped_array_start(ClippedArray& a) override {
        walked = 0;
        Snapshot();
        calls.push_back({"clipped_array_start", {sdf_fragment_uniforms.arg.z}, a.clip, 0, 0, draw_state.fragment_shader});
    }
    bool clipped_array_next_rect(ClippedArray&, Bounds& rect) override {
        rect = Bounds {0, 0, 1, 1};
        return walked++ < clipRects;
    }
    Gstate* set_gstate(Gstate* s) override {
        calls.push_back({"set_gstate", {}, s->transform, 0, 0, 0});
        Gstate* old = gstate;
        gstate = s;
        return old;
    }

    std::vector<std::string> Names() const {
        std::vector<std::string> names;
        for (const Call& call : calls) names.push_back(call.name);
        return names;
    }
    const Call& Find(const std::string& name) const {
        for (const Call& call : calls)
            if (call.name == name) return call;
        FAIL("no call named " << name);
        return calls.front();
    }

private:
    void Snapshot() {
        std::memcpy(background.data(), &glass_background_uniforms, background.size());
        std::memcpy(foreground.data(), &glass_foreground_uniforms, foreground.size());
    }
};

template <class T, std::size_t N>
T At(const std::array<std::uint8_t, N>& bytes, std::size_t offset) {
    T value {};
    std::memcpy(&value, bytes.data() + offset, sizeof(T));
    return value;
}

Transform Identity() {
    Transform t;
    t.m[0] = 1.0;
    t.m[5] = 1.0;
    t.m[10] = 1.0;
    t.m[15] = 1.0;
    return t;
}

} // namespace

TEST_CASE("gaussian_expansion_factor: the values QuartzCore's own function gives under the judge") {
    CHECK(gaussian_expansion_factor(0.0) == 0.0);
    CHECK(gaussian_expansion_factor(0.25) == 1.4359950336367604);
    CHECK(gaussian_expansion_factor(0.5) == 1.6469848992439495);
    CHECK(gaussian_expansion_factor(1.0) == 1.7);
    // At and above 0.505 the line a * (10/99) + 1.598989...; at and below 0.005 zero.
    CHECK(gaussian_expansion_factor(2.0) == std::fma(2.0, 0.10101010101010102, 1.598989898989899));
    CHECK(gaussian_expansion_factor(0.005) == 0.0);
    CHECK(gaussian_expansion_factor(0.1) == std::fma(std::log(2.0 * (0.1 - 0.005)), 0.3, 1.65));
}

TEST_CASE("KeyValueArray: a key is found by Apple's name; an absent or short value answers the default") {
    KeyValueArray keys;
    keys.set_numbers("inputBlurRadius", {12.0});
    keys.set_numbers("inputShadowOffset", {1.0});
    keys.set_numbers("inputBleedDarkenBlend", {2.9});
    CHECK(keys.get_float_key("inputBlurRadius", 30.0) == 12.0);
    CHECK(keys.get_float_key("inputBlurradius", 30.0) == 30.0);
    const Vec2<double> offset = keys.get_vec2_key("inputShadowOffset", Vec2<double> {0.0, 10.0});
    CHECK(offset.x == 0.0);
    CHECK(offset.y == 10.0);
    CHECK(keys.get_int_key("inputBleedDarkenBlend", 0) == 2);
    float colour[4] = {9.0f, 9.0f, 9.0f, 9.0f};
    CHECK_FALSE(keys.get_float_color_key("inputShadowColorMatrixFillColor", colour));
    CHECK(colour[0] == 9.0f);
    keys.set_numbers("inputBlurRadius", {7.0});
    CHECK(keys.get_float_key("inputBlurRadius", 30.0) == 7.0);
}

TEST_CASE("get_glass_filter_*: the gated radii") {
    KeyValueArray keys;
    CHECK(get_glass_filter_bleed_blur_radius(keys) == 50.0);
    CHECK(get_glass_filter_shadow_vibrancy_contribution(keys) == 1.0);
    CHECK(get_glass_filter_shadow_blur_radius(keys) == 12.5);
    CHECK(get_glass_filter_fill_radius(keys) == 0.0);
    keys.set_numbers("inputBlurFillNormalOpacity", {0.5});
    keys.set_numbers("inputBlurFillBlurRadius", {8.0});
    CHECK(get_glass_filter_fill_radius(keys) == 8.0);
    keys.set_numbers("inputShadowOpacity", {0.0});
    CHECK(get_glass_filter_shadow_vibrancy_contribution(keys) == 0.0);
    CHECK(get_glass_filter_shadow_blur_radius(keys) == 0.0);
    keys.set_numbers("inputBleedOpacity", {0.0});
    CHECK(get_glass_filter_bleed_blur_radius(keys) == 0.0);
}

TEST_CASE("GlassBackgroundFilter::render, texture path with every default") {
    RecordingContext context;
    Transform transform;          // the compact form: no flags, scale 1, no translation
    context.state.transform = &transform;
    Surface target {100, 100, 0, 0, 100, 100};
    Surface source {100, 100, 0, 0, 100, 100};
    context.render_target = &target;
    Surface* surfaces[2] = {&target, &source};
    float scales[2] = {2.0f, 2.0f};
    Layer layer;
    layer.bounds = Rect {0.0, 0.0, 50.0, 40.0};
    Filter filter;                // no key array: every key answers its default

    GlassBackgroundFilter {}.render(&filter, &layer, context, 2.0f, surfaces, scales, nullptr, nullptr);

    CHECK(context.Names() == std::vector<std::string> {"create_buffer", "set_data_buffer", "bind_surface",
                                                       "clipped_array_start", "array_rect", "unbind_surface",
                                                       "set_data_buffer", "finalize_buffer"});
    CHECK(context.Find("create_buffer").what == 28 * 100 + 16);
    CHECK(context.Find("bind_surface").object == &source);
    CHECK(context.Find("bind_surface").unit == 1);
    // E (bleed opacity 0.2) and R (inner refraction -150) over the texture base 0x46.
    CHECK(context.Find("array_rect").kernel == 0x46 + 3);
    CHECK(context.draw_state.vertex_shader == 42);
    CHECK(context.draw_state.fragment_shader == 0);

    // The side buffer.
    CHECK(At<float>(context.sideAtBind, 0) == static_cast<float>(1.0 / 20.0));
    CHECK(At<float>(context.sideAtBind, 4) == 0.0f);
    CHECK(At<float>(context.sideAtBind, 8) == static_cast<float>(0.97));
    CHECK(At<float>(context.sideAtBind, 12) == 0.0f);
    CHECK(At<float>(context.sideAtBind, 16) == 0.0f);
    for (std::size_t i = 20; i < 25; ++i) CHECK(context.sideAtBind[i] == 0);

    // The constants.
    const auto& u = context.background;
    CHECK(At<float>(u, 16) == -150.0f);
    CHECK(At<float>(u, 20) == static_cast<float>(1.0 / 60.0));
    CHECK(At<float>(u, 24) == 100.0f);
    CHECK(At<float>(u, 28) == static_cast<float>(1.0 / 50.0));
    // v305 = (2 * 1.6f) * 1: the blur radius 30 and the bleed blur radius 100 * 0.5 scaled by it.
    CHECK(At<float>(u, 40) == 30.0f * (2.0f * 1.6f));
    CHECK(At<float>(u, 44) == 50.0f * (2.0f * 1.6f));
    CHECK(At<float>(u, 72) == (2.0f * 1.6f) * 12.5f);
    CHECK(At<float>(u, 76) == static_cast<float>(1.0 / 25.0));
    CHECK(At<float>(u, 160) == 1.0f);
    CHECK(At<float>(u, 164) == 1.0f - 0.1f);
    CHECK(At<float>(u, 200) == 0.2f);
    CHECK(At<float>(u, 204) == 1.0f);
    CHECK(At<float>(u, 208) == -1.0f);
    CHECK(At<float>(u, 212) == 1.0f);
    CHECK(At<float>(u, 312) == 1.0f);
    CHECK(At<float>(u, 316) == 0.0f);

    // The quad: the bounds grown by the shadow (25 * 1.7) and moved by (0, 10).
    const Call& rect = context.Find("array_rect");
    CHECK(rect.args[0] == -42.5f);
    CHECK(rect.args[1] == -32.5f);
    CHECK(rect.args[2] == 92.5f);
    CHECK(rect.args[3] == 92.5f);
    CHECK(context.array.vertices[0].s0 == -42.5f);
    CHECK(context.array.vertices[2].t0 == 92.5f);
    CHECK(context.array.vertices[1].s1 == 92.5f);
}

TEST_CASE("GlassBackgroundFilter::render, signed-distance-field path with hand-chosen keys") {
    RecordingContext context;
    Transform transform = Identity();
    context.state.transform = &transform;
    context.gamma = 2.0f;
    Surface target {100, 100, 0, 0, 100, 100};
    Surface other {100, 100, 0, 0, 100, 100};
    context.render_target = &other;
    Surface* surfaces[2] = {&target, nullptr};
    float scales[2] = {2.0f, 2.0f};
    Layer layer;
    layer.bounds = Rect {0.0, 0.0, 50.0, 40.0};
    // The field: a 200 x 60 capsule (emit_sdf_bounds draws it; TestSdfBounds checks it on its own).
    LayerExtension capsule;
    capsule.corner_radius = kCapsuleCornerRadius;
    Layer field;
    field.transform = Identity();
    field.bounds = Rect {0.0, 0.0, 200.0, 60.0};
    field.padding_x = 8.0f;
    field.padding_y = 16.0f;
    field.extension = &capsule;
    Layer holder;
    holder.sdf_layer = &field;
    context.state.clip = shape_from_rect(-1000, -1000, 4000, 4000);
    context.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;

    KeyValueArray keys;
    keys.set_numbers("inputInnerRefractionHeight", {40.0});
    keys.set_numbers("inputInnerRefractionAmount", {0.0});
    keys.set_numbers("inputOuterRefractionAmount", {0.0});
    keys.set_numbers("inputBlurRadius", {0.0});
    keys.set_numbers("inputBleedOpacity", {0.0});
    keys.set_numbers("inputShadowVibrancyContribution", {0.0});
    keys.set_numbers("inputRingShadowOpacity", {0.5});
    keys.set_numbers("inputRingShadowMask", {0.25});
    keys.set_numbers("inputRingShadowBlurRadius", {4.0});
    keys.set_numbers("inputRingShadowOffset", {3.0});
    keys.set_numbers("inputKeyFillHighlightHeight", {2.0});
    keys.set_numbers("inputKeyFillHighlightEffectOffset", {-2.0});
    keys.set_numbers("inputKeyFillHighlightColorBias", {0.5});
    keys.set_numbers("inputClamp", {0.5});
    keys.set_numbers("inputFaceColorMatrixFillColor", {0.25, 0.5, 0.75, 1.0});
    Filter filter {&keys};

    GlassBackgroundFilter {}.render(&filter, &layer, context, 2.0f, surfaces, scales, &holder, nullptr);

    // emit_sdf_bounds pushes the field's transform, walks the clip three times (the 6 x 6 grid of a field with a
    // shadow) and pops.
    CHECK(context.Names() == std::vector<std::string> {"bind_surface", "create_buffer", "set_data_buffer", "set_gstate",
                                                       "clipped_array_start", "clipped_array_start",
                                                       "clipped_array_start", "set_gstate", "set_data_buffer",
                                                       "finalize_buffer", "unbind_surface"});
    CHECK(context.calls[0].object == &target);
    CHECK(context.calls[0].unit == 0);
    CHECK(context.calls.back().object == &target);
    CHECK(context.Find("set_gstate").object == &field.transform);
    // C alone (the ring shadow's opacity) over the field base 0x4E.
    const Call& walk = context.Find("clipped_array_start");
    CHECK(walk.kernel == 0x4E + 4);
    CHECK(walk.args[0] == 4.0f);                   // the capsule's mode
    // The floats render passed, read back from the grid. a5 = -(1 * -2) = 2 grows the capsule by 2 (padding_x 8 lets
    // it): the element's corner is (-2, -2), vertex (1, 1). a6 = the x scale 2: its source coordinate is
    // (-2 * 2 - 0) / 100. a7 = twice the radius 25 and (a8, a9) = the negated offset (0, 10): the shadow's corner
    // (0 + 0 - 50, 0 + 10 - 50) is vertex (0, 0), its far corner (250, 120) vertex (5, 5).
    CHECK(context.array.vertex_count == 36);
    CHECK(context.storage[7].x == -2.0f);
    CHECK(context.storage[7].y == -2.0f);
    CHECK(context.storage[7].s1 == -4.0f * (1.0f / 100.0f));
    CHECK(context.storage[0].x == -50.0f);
    CHECK(context.storage[0].y == -40.0f);
    CHECK(context.storage[35].x == 250.0f);
    CHECK(context.storage[35].y == 120.0f);

    CHECK(At<float>(context.sideAtBind, 12) == std::pow(0.5f, 1.0f / 2.0f));
    CHECK(context.sideAtBind[20] == 0);            // preserve_hue
    CHECK(context.sideAtBind[21] == 0);            // blur_fill_enabled
    CHECK(context.sideAtBind[22] == 1);            // stroke_mode: |2 + -2| < 0.001 and the offset negative
    CHECK(context.sideAtBind[23] == 1);            // highlight_extension
    CHECK(context.sideAtBind[24] == 1);            // wants_highlight_bias_correction

    const auto& u = context.background;
    CHECK(At<float>(u, 20) == static_cast<float>(1.0 / 40.0));
    CHECK(At<float>(u, 40) == 0.0f);
    // The face matrix of a fill of alpha 1 is the fill alone: each row (0, 0, 0, fill), narrowed to half. A
    // coefficient is a zero of either sign (a negative one times 0 is -0).
    const std::uint16_t face[12] = {0, 0, 0, 0x3400, 0, 0, 0, 0x3800, 0, 0, 0, 0x3A00};
    for (std::size_t i = 0; i < 12; ++i) {
        const std::uint16_t bits = At<std::uint16_t>(u, 80 + 2 * i);
        CHECK((i % 4 == 3 ? bits : static_cast<std::uint16_t>(bits & 0x7FFFu)) == face[i]);
    }
    // The bleed matrix of the defaults (white 1, black 0, saturation 1, no fill) is near the identity.
    CHECK(At<std::uint16_t>(u, 104) >= 0x3BF0);
    CHECK(At<std::uint16_t>(u, 104) <= 0x3C08);
    CHECK(At<float>(u, 240) == 0.0f);
    CHECK(At<float>(u, 244) == -3.0f);
    CHECK(At<float>(u, 252) == 4.0f);
    CHECK(At<float>(u, 256) == 0.5f);
    CHECK(At<float>(u, 260) == 0.25f);
    CHECK(At<float>(u, 272) == 2.0f);
    CHECK(At<float>(u, 284) == -2.0f);
    CHECK(At<float>(u, 288) == 0.5f);
    CHECK(context.draw_state.fragment_shader == 0);

    // The ring shadow's floats: a10 = its expansion, (a11, a12) = the negated offset (0, -3). With a blur radius of 40
    // the ring reaches past the shadow, and its corner (0 + 0 - expansion, 0 + 3 - expansion) is vertex (0, 0).
    keys.set_numbers("inputRingShadowBlurRadius", {40.0});
    RecordingContext ring;
    ring.state.transform = &transform;
    ring.state.clip = context.state.clip;
    ring.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
    ring.render_target = &other;
    GlassBackgroundFilter {}.render(&filter, &layer, ring, 2.0f, surfaces, scales, &holder, nullptr);
    const float expansion = static_cast<float>((40.0 * 1.4142271248762552) * 1.6469848992439495);
    CHECK(ring.storage[0].x == -expansion);
    CHECK(ring.storage[0].y == static_cast<float>(3.0 + static_cast<double>(-expansion)));
}

TEST_CASE("GlassBackgroundFilter::render draws nothing without a side buffer") {
    RecordingContext context;
    context.failBuffer = true;
    Transform transform;
    context.state.transform = &transform;
    Surface target {10, 10, 0, 0, 10, 10};
    Surface source {10, 10, 0, 0, 10, 10};
    context.render_target = &target;
    Surface* surfaces[2] = {&target, &source};
    float scales[2] = {1.0f, 1.0f};
    Layer layer;
    Filter filter;
    GlassBackgroundFilter {}.render(&filter, &layer, context, 1.0f, surfaces, scales, nullptr, nullptr);
    CHECK(context.Names() == std::vector<std::string> {"create_buffer"});
}

TEST_CASE("GlassForegroundFilter::render, signed-distance-field path: the 80 bytes of constants") {
    RecordingContext context;
    Transform transform = Identity();
    context.state.transform = &transform;
    Surface target {100, 50, 0, 0, 100, 50};
    context.render_target = &target;
    Surface* surfaces[2] = {&target, nullptr};
    float scales[2] = {2.0f, 2.0f};
    LayerExtension capsule;
    capsule.corner_radius = kCapsuleCornerRadius;
    Layer field;
    field.transform = Identity();
    field.bounds = Rect {0.0, 0.0, 200.0, 60.0};
    field.padding_y = 16.0f;
    field.extension = &capsule;
    Layer holder;
    holder.sdf_layer = &field;
    context.state.clip = shape_from_rect(-1000, -1000, 4000, 4000);
    context.array.index_capacity = ArrayState::kIndexCapacityAfterFlush;
    KeyValueArray keys;
    keys.set_numbers("inputEdgeOpacityStart", {-1.0});
    keys.set_numbers("inputEdgeOpacityEnd", {3.0});
    Filter filter {&keys};

    GlassForegroundFilter {}.render(&filter, nullptr, context, 2.0f, surfaces, scales, &holder, nullptr);

    // No shadow: the capsule's 4 x 4 grid, two walks.
    CHECK(context.Names() == std::vector<std::string> {"set_gstate", "clipped_array_start", "clipped_array_start",
                                                       "set_gstate"});
    CHECK(context.Find("set_gstate").object == &field.transform);
    CHECK(context.Find("clipped_array_start").kernel == 87);
    CHECK(context.array.vertex_count == 16);
    // a6 = the scale 2: vertex (1, 1) at (30, 30) samples the target at (30 * 2 - 0) / 100.
    CHECK(context.storage[5].x == 30.0f);
    CHECK(context.storage[5].s1 == 60.0f * (1.0f / 100.0f));
    const auto& u = context.foreground;
    CHECK(At<float>(u, 0) == 2.0f / 100.0f);
    CHECK(At<float>(u, 4) == 0.0f);
    CHECK(At<float>(u, 8) == 0.0f);
    CHECK(At<float>(u, 12) == 2.0f / 50.0f);
    CHECK(At<float>(u, 16) == -150.0f);
    CHECK(At<float>(u, 20) == static_cast<float>(1.0 / 100.0));
    CHECK(At<float>(u, 24) == -10.0f);
    CHECK(At<float>(u, 28) == -15.0f);
    CHECK(At<float>(u, 32) == static_cast<float>(1.0 / 20.0));
    CHECK(At<float>(u, 36) == 0.0f);
    CHECK(At<float>(u, 40) == 1.0f);
    CHECK(At<float>(u, 44) == 0.0f);
    CHECK(At<float>(u, 48) == -4.5f);
    CHECK(At<float>(u, 52) == -3.0f);
    CHECK(At<float>(u, 56) == 0.0f);
    CHECK(At<float>(u, 60) == 1.0f);
    CHECK(At<float>(u, 64) == 1.0f);
    CHECK(At<float>(u, 68) == 0.0f);
    CHECK(context.draw_state.fragment_shader == 0);
}

TEST_CASE("GlassForegroundFilter::render, texture path: kernel 86 and one quad over the target's extent") {
    RecordingContext context;
    Transform transform = Identity();
    context.state.transform = &transform;
    Surface target {100, 50, 4, 6, 20, 10};
    Surface source {100, 50, 1, 2, 20, 10};
    context.render_target = &target;
    Surface* surfaces[2] = {&target, &source};
    float scales[2] = {2.0f, 2.0f};
    Filter filter;

    GlassForegroundFilter {}.render(&filter, nullptr, context, 4.0f, surfaces, scales, nullptr, nullptr);

    CHECK(context.Names() == std::vector<std::string> {"bind_surface", "clipped_array_start", "array_rect",
                                                       "unbind_surface"});
    const Call& rect = context.Find("array_rect");
    CHECK(rect.kernel == 86);
    CHECK(rect.args[0] == 8.0f);
    CHECK(rect.args[1] == 12.0f);
    CHECK(rect.args[2] == 48.0f);
    CHECK(rect.args[3] == 32.0f);
    CHECK(context.array.vertices[2].s0 == 20.0f);
    CHECK(context.array.vertices[2].t0 == 10.0f);
    CHECK(context.array.vertices[0].s1 == 3.0f);
    CHECK(context.array.vertices[0].t1 == 4.0f);
}
