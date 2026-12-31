// Task 6, R1: color_matrix_function (0x18e00dff4), the uber function's texture functions 18 to 22 and image function 42
// (FilterApply26B131.md sections 3 and 6), a FilterNode drawn in place (FilterNode::retain_surface, section 4) and the
// colour matrix of BlurParams (BlurState::in_place_color_matrix, section 6.3).

#include "../RenderHarness.h"

#include <Glassier/Render/Filter.h>
#include <Glassier/Render/GpuDevice.h>
#include <Glassier/Render/Layer.h>
#include "Render/Renderer.h"
#include "Render/Update.h"

using namespace Harness;

namespace {

float H(float v) { return Ref::FromHalf(Ref::ToHalf(v)); }

// A premultiplied source: alpha from 0.3 to 1, each colour below it.
std::vector<std::uint8_t> Premultiplied(int side) {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(side) * side * 4);
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            std::uint8_t* p = &bytes[(static_cast<std::size_t>(y) * side + x) * 4];
            const float a = 0.3f + 0.7f * float((x * 5 + y * 3) % 17) / 16.0f;
            const auto c = [&](int k) { return static_cast<std::uint8_t>(std::lround(255.0f * a * float((x * (k + 2) + y * (7 - k)) % 13) / 12.0f)); };
            p[2] = c(0), p[1] = c(1), p[0] = c(2);
            p[3] = static_cast<std::uint8_t>(std::lround(255.0f * a));
        }
    return bytes;
}

// The matrix as emit_color_matrix's callers hand it: rows R, G, B, A of five.
struct Matrix {
    float m[20] {};
    Matrix() { m[0] = m[6] = m[12] = m[18] = 1.0f; }
};

// The reference of texture functions 18 to 22 over the premultiplied pixel I and the colour C (UF R1 section 6.1).
Ref::Rgba MatrixFunction(int function, const float m[20], const Ref::Rgba& I, const Ref::Rgba& C) {
    float h[20];
    for (int i = 0; i < 20; ++i) h[i] = H(m[i]);
    const auto col = [&](int j, int i) { return h[i * 5 + j]; };   // column j's output i
    Ref::Rgba o {};
    if (function == 18 || function == 19 || function == 20) {
        for (int i = 0; i < 3; ++i) o[i] = col(0, i) * I[0] + col(1, i) * I[1] + col(2, i) * I[2];
        if (function != 18)
            for (int i = 0; i < 3; ++i) o[i] += col(4, i) * I[3];
        o[3] = I[3];
        if (function == 20)
            for (int i = 0; i < 4; ++i) o[i] *= C[3];
        return o;
    }
    if (function == 21) {
        const float a = std::max(I[3], 1.000170e-04f);
        const float u[3] = {I[0] / a, I[1] / a, I[2] / a};
        for (int i = 0; i < 4; ++i) o[i] = col(0, i) * u[0] + col(1, i) * u[1] + col(2, i) * u[2] + col(3, i) * I[3] + col(4, i);
        const float alpha = std::clamp(o[3], 0.0f, 1.0f);
        return {o[0] * alpha, o[1] * alpha, o[2] * alpha, alpha};
    }
    for (int i = 0; i < 4; ++i) o[i] = col(0, i) * I[0] + col(1, i) * I[1] + col(2, i) * I[2] + col(3, i) * I[3] + col(4, i);
    o[3] = std::clamp(o[3], 0.0f, 1.0f);
    return o;
}

struct Case {
    const char* name;
    int function;
    bool a4, unpremultiplied;
    Matrix matrix;
};

std::vector<Case> Cases() {
    std::vector<Case> cases;
    {
        Case c {"18: a 3 x 3 with the alpha row trivial", 18, false, true, {}};
        const float rgb[9] = {0.5f, 0.2f, 0.1f, 0.1f, 0.6f, 0.2f, 0.2f, 0.1f, 0.7f};
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j) c.matrix.m[i * 5 + j] = rgb[i * 3 + j];
        cases.push_back(c);
    }
    {
        // is_opaque_identity but not is_alpha_scale (m19 is not 0), with a4: the bias scaled by the input alpha.
        Case c {"19: offsets over an opaque identity alpha row", 19, true, true, {}};
        c.matrix.m[0] = 0.8f, c.matrix.m[1] = 0.1f, c.matrix.m[6] = 0.7f, c.matrix.m[7] = 0.2f, c.matrix.m[12] = 0.9f;
        c.matrix.m[4] = 0.05f, c.matrix.m[9] = 0.10f, c.matrix.m[14] = 0.15f;
        c.matrix.m[18] = 0.5f, c.matrix.m[19] = 0.5f;
        cases.push_back(c);
    }
    {
        Case c {"20: an alpha scale, the colour carries it", 20, false, true, {}};
        c.matrix.m[0] = 0.8f, c.matrix.m[1] = 0.1f, c.matrix.m[6] = 0.7f, c.matrix.m[7] = 0.2f, c.matrix.m[12] = 0.9f;
        c.matrix.m[4] = 0.05f, c.matrix.m[9] = 0.10f, c.matrix.m[14] = 0.15f;
        c.matrix.m[18] = 0.6f;
        cases.push_back(c);
    }
    {
        Case c {"21: the full matrix on unpremultiplied colour", 21, false, true, {}};
        c.matrix.m[0] = 0.9f, c.matrix.m[1] = 0.1f, c.matrix.m[3] = 0.1f, c.matrix.m[4] = 0.05f;
        c.matrix.m[5] = 0.1f, c.matrix.m[6] = 0.8f, c.matrix.m[9] = 0.05f;
        c.matrix.m[10] = 0.2f, c.matrix.m[12] = 0.7f, c.matrix.m[14] = 0.1f;
        c.matrix.m[15] = 0.2f, c.matrix.m[16] = 0.1f, c.matrix.m[18] = 0.8f, c.matrix.m[19] = 0.1f;
        cases.push_back(c);
    }
    {
        Case c {"22: the full matrix on premultiplied colour", 22, false, false, {}};
        c.matrix = cases.back().matrix;
        cases.push_back(c);
    }
    return cases;
}

// Texture function `function`'s draw over `source`: one quad over the target, the source's texel (x, y) under pixel (x, y).
std::vector<float> DrawMatrix(Context& context, Surface* source, Surface* target, const Case& c, std::uint8_t& chosen, std::uint64_t& colour) {
    return DrawOn(context, target, [&](Frame& f) {
        F::DrawState& d = f.State();
        d.blend = 1;
        d.blend_flags = static_cast<std::uint8_t>(d.blend_flags & ~1u);
        d.vertex_word = 0x3C003C003C003C00ull;
        ColorMatrixFunction(f, c.matrix.m, false, c.a4, c.unpremultiplied);
        chosen = d.fragment_shader;
        colour = d.vertex_word;
        f.bind_surface(source, 0, 0, F::TextureFilter {0}, 0.0f);
        f.ArrayStartChecked();
        f.array_rect(0, 0, kSide, kSide);
        F::Vertex* v = f.array.vertices + f.array.vertex_count - 4;
        const float xs[4] = {0, kSide, kSide, 0}, ys[4] = {0, 0, kSide, kSide};
        for (int k = 0; k < 4; ++k) {
            v[k].s0 = xs[k], v[k].t0 = ys[k];
            std::memcpy(v[k].tail, &colour, sizeof colour);
        }
        f.array_flush();
        f.unbind_surface(source, 0);
    });
}

} // namespace

TEST_CASE("Render::Uber: texture functions 18 to 22, one case each as R1 names them") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> bytes = Premultiplied(kSide);
    Surface* source = Holding(*context, bytes);
    for (const Case& c : Cases()) {
        CAPTURE(c.name);
        Surface* target = Holding(*context, Pattern(kSide, 3, 1));
        std::uint8_t chosen = 0;
        std::uint64_t colour = 0;
        const std::vector<float> got = DrawMatrix(*context, source, target, c, chosen, colour);
        CHECK(chosen == c.function);
        Ref::Rgba C {};
        for (int i = 0; i < 4; ++i) C[i] = H(Ref::FromHalf(static_cast<std::uint16_t>(colour >> (16 * i))));
        int wx = 0, wy = 0;
        const int worst = Worst(got, [&](int x, int y) { return MatrixFunction(c.function, c.matrix.m, Texel(bytes, kSide, x, y), C); }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
    CHECK(Platform::GetValidationCounts().errors == 0);
}

namespace {

constexpr Bounds kAll {0, 0, kSide, kSide};

std::shared_ptr<const Filter> Blur(double radius) {
    auto f = Filter::Make(Filter::kGaussianBlur);
    f->values.set_numbers("inputRadius", {radius});
    return f;
}

// A context, a persistent destination, the tree's context and a renderer over them.
struct Rig {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context;
    Surface* destination = nullptr;
    std::unique_ptr<Renderer> renderer;
    LayerContext layers;
    std::vector<DrawRecord> draws;   // the render's, taken before the read-back's own frame clears them

    bool Open() {
        context = MakeContext(gpu);
        if (!context) return false;
        std::string error;
        SurfaceProperties properties;
        properties.format = PixelFormat::Bgra8Unorm;
        destination = context->CreateSurface(kAll, kKept, properties, "destination", &error);
        REQUIRE_MESSAGE(destination != nullptr, error);
        renderer = Renderer::Create(*context);
        renderer->SetDestination(destination);
        return true;
    }
    std::vector<float> Draw() {
        layers.Commit();
        Update update(kAll, 1);
        update.AddContext(layers);
        update.AddedAllContexts();
        std::string error;
        context->ClearDraws();
        REQUIRE_MESSAGE(renderer->Render(update, &error), error);
        REQUIRE_MESSAGE(context->Wait(&error), error);
        draws = context->Draws();
        std::vector<float> got;
        REQUIRE_MESSAGE(context->ReadBack(destination, 0, kAll, got, &error), error);
        return got;
    }
};

} // namespace

TEST_CASE("Render::FilterNode: a filter in place has no surface of its own") {
    // Two records, both able to run in place (an unpremultiplied matrix, then a premultiplied one): the first is marked in
    // place (the last never is), so it draws over the layer's own surface with image function 42 and the second reads that
    // surface into the one it makes.
    Rig rig;
    if (!rig.Open()) return;
    Layer a;
    a.SetBounds({0, 0, 32, 32});
    a.SetPosition(32, 32);
    a.SetBackgroundColor(0.5f, 0.25f, 0.125f, 0.5f);   // premultiplied
    auto invert = Filter::Make(Filter::kColorInvert);
    auto second = Filter::Make(Filter::kColorMatrix);
    // Alpha enters the colour and colour the alpha: not an alpha scale, so function 22 (the premultiplied full matrix).
    const std::vector<double> mm = {1.0, 0.2, 0.0, 0.1, 0.0, 0.0, 0.8, 0.0, 0.0, 0.1, 0.0, 0.0, 0.9, 0.0, 0.0, 0.05, 0.0, 0.0, 0.7, 0.0};
    second->values.set_numbers("inputColorMatrix", mm);
    second->values.set_numbers("inputPremultipliedValues", {1});
    a.SetFilters({invert, second});
    rig.layers.SetRoot(&a);
    const std::vector<float> got = rig.Draw();

    // The draws: one over the layer's own surface reads the destination (image function 42), none samples it.
    const std::vector<DrawRecord>& draws = rig.draws;
    int image42 = 0;
    for (const DrawRecord& d : draws)
        if (d.imageFunction == 42) ++image42;
    CHECK(image42 == 1);
    // The pixels: the first matrix on the layer's unpremultiplied colour, then the second on the premultiplied result.
    const auto want = [&](int x, int y) -> Ref::Rgba {
        if (x < 16 || x >= 48 || y < 16 || y >= 48) return {0, 0, 0, 0};
        Ref::Rgba I {H(0.5f), H(0.25f), H(0.125f), H(0.5f)};
        // unpremultiplied matrix of colour invert: rgb' = 1 - rgb on the unpremultiplied colour, alpha kept
        const float al = I[3];
        const float u[3] = {I[0] / al, I[1] / al, I[2] / al};
        Ref::Rgba J {(1 - u[0]) * al, (1 - u[1]) * al, (1 - u[2]) * al, al};
        float m[20];
        for (int i = 0; i < 20; ++i) m[i] = float(mm[i]);
        return MatrixFunction(22, m, J, {1, 1, 1, 1});
    };
    int wx = 0, wy = 0, worst = 0;
    for (int y = 0; y < kSide; ++y)
        for (int x = 0; x < kSide; ++x) {
            const Ref::Rgba e = want(x, y);
            for (int k = 0; k < 4; ++k) {
                const int w = static_cast<int>(std::lround(std::clamp(e[k], 0.0f, 1.0f) * 255.0f));
                const int g = static_cast<int>(std::lround(got[(static_cast<std::size_t>(y) * kSide + x) * 4 + k] * 255.0f));
                if (std::abs(w - g) > worst) worst = std::abs(w - g), wx = x, wy = y;
            }
        }
    INFO("worst at (" << wx << ", " << wy << ")");
    CHECK(worst <= 2);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::FilterNode: a blur takes its colour matrix as a pass over its last surface (BlurParams+16)") {
    Rig plain, matrix;
    if (!plain.Open() || !matrix.Open()) return;
    Layer a, b;
    for (Layer* l : {&a, &b}) {
        l->SetBounds({0, 0, 24, 24});
        l->SetPosition(32, 32);
        l->SetBackgroundColor(0.5f, 0.0f, 0.0f, 0.5f);
    }
    auto invert = Filter::Make(Filter::kColorInvert);
    a.SetFilters({Blur(3)});
    b.SetFilters({Blur(3), invert});   // an inputLinear 0 blur takes the matrix: one record, the matrix in BlurParams
    plain.layers.SetRoot(&a);
    matrix.layers.SetRoot(&b);
    const std::vector<float> blurred = plain.Draw();
    const std::vector<float> got = matrix.Draw();
    // The matrix is function 20 here: the invert is an alpha identity with offsets, so is_alpha_scale answers 1 (m18 = 1).
    int wx = 0, wy = 0;
    const int worst = Worst(got, [&](int x, int y) {
        const Ref::Rgba I = Got(blurred, x, y);
        // The matrix of colour invert on unpremultiplied colour: rgb' = (1 - rgb / a) a = a - rgb.
        return Ref::Rgba {I[3] - I[0], I[3] - I[1], I[3] - I[2], I[3]};
    }, wx, wy);
    INFO("worst at (" << wx << ", " << wy << ")");
    CHECK(worst <= 2);
    // It is a pass, not a second node: the matrix draw read the blur's surface in place (image function 42).
    int image42 = 0;
    for (const DrawRecord& d : matrix.draws)
        if (d.imageFunction == 42) ++image42;
    CHECK(image42 == 1);
    CHECK(Platform::GetValidationCounts().errors == 0);
}
