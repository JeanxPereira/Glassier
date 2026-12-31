// The whole glass of a lone capsule (the backdrop layer over its "sdf" field, the tint group, the highlight's layer, as Components::GlassLayers
// makes them) on one Render::Renderer: a frame that draws only what changed equals a full one.

#include "../WholeGlassHarness.h"

#include <Glassier/Components/GlassLayers.h>
#include <Glassier/Render/GpuDevice.h>

#include <cstdint>
#include <cmath>

using namespace Glassier;
using namespace Glassier::Render;
namespace F = Glassier::Material::Filter;
namespace R = Glassier::Material::Recipe;
using namespace WholeGlassHarness;

namespace {

// The glass of `list` (one shape is a lone capsule, two a container) made by GlassLayers under a root of a colour and three bars.
struct WholeGlass {
    Components::GlassScene scene;
    std::vector<WholeGlassHarness::Shape> shapes;
    R::ResolvedGlass glass;
    Layer root, bars[3];
    LayerContext layers;
    Components::GlassLayers glassLayers;
    double x, y, w, hh;
    bool tinted, added = false;

    WholeGlass(bool dark, bool withTint, std::vector<WholeGlassHarness::Shape> list) : shapes(std::move(list)), tinted(withTint) {
        x = shapes[0].x, y = shapes[0].y;
        double right = shapes[0].x + shapes[0].w, bottom = shapes[0].y + shapes[0].h;
        for (const WholeGlassHarness::Shape& e : shapes) {
            x = std::min(x, e.x), y = std::min(y, e.y);
            right = std::max(right, e.x + e.w), bottom = std::max(bottom, e.y + e.h);
            Components::GlassShape shape;
            shape.configuration.Width = e.w;
            shape.configuration.Height = e.h;
            shape.configuration.Appearance = dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
            if (withTint) {
                shape.configuration.Tint = R::ResolvedSRGB(0.0f, 0.478f, 1.0f, 1.0f);
                std::vector<std::uint64_t> tags;
                const std::vector<std::optional<R::ResolvedColor>> tints {shape.configuration.Tint};
                shape.configuration.Tints = R::ContainerTintTable(tints, tags);
                shape.tintTags = tags[0];
            }
            shape.x = e.x, shape.y = e.y;
            scene.shapes.push_back(shape);
        }
        w = right - x, hh = bottom - y;
        glass = R::ResolveGlass(scene.shapes[0].configuration);
        Place(root, 0, 0, kWidth, kHeight);
        root.SetBackgroundColor(0.9f, 0.85f, 0.7f, 1.0f);
        const float colours[3][3] {{0.8f, 0.1f, 0.1f}, {0.1f, 0.6f, 0.2f}, {0.1f, 0.2f, 0.9f}};
        for (int i = 0; i < 3; ++i) {
            Place(bars[i], 40 + 60 * i, 20 + 10 * i, 30, 120);
            bars[i].SetBackgroundColor(colours[i][0], colours[i][1], colours[i][2], 1.0f);
            root.AddSublayer(&bars[i]);
        }
        layers.SetRoot(&root);
    }
    Layer& g() { return glassLayers.Root(); }
    // Every layer of the glass moved by (dx, dy).
    void Move(double dx, double dy) {
        x += dx, y += dy;
        for (WholeGlassHarness::Shape& e : shapes) e.x += dx, e.y += dy;
        for (Components::GlassShape& shape : scene.shapes) shape.x += dx, shape.y += dy;
        if (added) glassLayers.Update(layers, root, scene);
    }
    void AddGlass() {
        added = true;
        glassLayers.Update(layers, root, scene);
    }
};

// A square that moves beneath (or away from) the glass, between the bars and the glass.
struct Mover {
    Layer layer;
    explicit Mover(double x, double y) {
        Place(layer, x, y, 24, 24);
        layer.SetBackgroundColor(0.95f, 0.75f, 0.1f, 1.0f);
    }
    void MoveTo(double x, double y) { Place(layer, x, y, 24, 24); }
};

// A full frame of the glass with the mover at (mx, my) and the glass moved by (dx, dy): a fresh renderer's first frame.
std::vector<float> FullFrame(double mx, double my, double dx = 0.0, double dy = 0.0) {
    Rig rig;
    REQUIRE(rig.Open());
    WholeGlass s(false, false, kLone);
    Mover mover(mx, my);
    s.root.AddSublayer(&mover.layer);
    s.Move(dx, dy);
    s.AddGlass();
    return rig.Draw(s.layers);
}

int CountDiffer(const std::vector<float>& a, const std::vector<float>& b) {
    int n = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        if (a[i] != b[i]) ++n;
    return n;
}

const BackdropBuffer& BufferOf(Rig& rig, WholeGlass& s) {
    const Handle* handle = s.layers.HandleOf(s.g());
    REQUIRE(handle != nullptr);
    REQUIRE(handle->node != nullptr);
    const BackdropBuffer* buffer = rig.renderer->Backdrops().Find(handle->node->backdrop.get());
    REQUIRE(buffer != nullptr);
    return *buffer;
}

// The draws that are not a plain layer's fill (texture function 0): the capture's copy, the pyramid's passes, the glass,
// the highlight.
int NotFills(const Rig& rig) {
    int n = 0;
    for (const DrawRecord& r : rig.draws)
        if (r.textureFunction != 0) ++n;
    return n;
}

} // namespace

TEST_CASE("Render::WholeGlass: a layer moving under the glass redraws the glass inside the damage and equals a full frame there") {
    Rig rig;
    if (!rig.Open()) return;
    WholeGlass s(false, false, kLone);
    Mover mover(8, 8);
    s.root.AddSublayer(&mover.layer);
    s.AddGlass();
    rig.Draw(s.layers);
    const std::uint32_t first = BufferOf(rig, s).seed;
    mover.MoveTo(100, 70);
    const std::vector<float> damaged = rig.Draw(s.layers);
    const BackdropBuffer& buffer = BufferOf(rig, s);
    const std::vector<float> full = FullFrame(100, 70);
    // The damage the glass took: the moved layer's bounds through the glass filter's DOD, met with the backdrop's rectangle
    // (add_backdrop_invalidations, BackdropCapture26B131.md R12); the glass's draws are scissored to its rectangles.
    Region damage;
    for (const DrawRecord& r : rig.draws)
        if (r.textureFunction == 84 && r.scissored) damage.Unite(r.scissor);
    const Bounds reach = damage.GetBounds();
    CHECK(reach.w > 24);   // grown past the moved layer's 24 x 24
    // Inside the damage the frame is a full frame's, bit for bit. Outside it the glass keeps the previous frame's pixels,
    // as the binary does: the pyramid is built again whole and its coarse levels carry the change a little past the
    // filter's DOD. Measured: 159 channels, at most 2/255, in the 14 pixels past the damage's right edge.
    int inside = 0, outside = 0;
    float worstOutside = 0.0f;
    for (int py = 0; py < kHeight; ++py)
        for (int px = 0; px < kWidth; ++px)
            for (int c = 0; c < 4; ++c) {
                const std::size_t i = (std::size_t(py) * kWidth + px) * 4 + c;
                if (damaged[i] == full[i]) continue;
                if (damage.Contains({px, py, 1, 1})) ++inside;
                else ++outside, worstOutside = std::max(worstOutside, std::fabs(damaged[i] - full[i]));
            }
    std::cout << "glass over a moved layer: " << rig.draws.size() << " draws, damage " << reach.x << "," << reach.y << " " << reach.w << "x"
              << reach.h << ", capture seed " << first << " -> " << buffer.seed << ", " << inside << " channels differ from a full frame inside it, "
              << outside << " outside (worst " << worstOutside * 255.0f << "/255)\n";
    CHECK(buffer.seed != first);
    CHECK(inside == 0);
    CHECK(worstOutside <= 2.0f / 255.0f + 1e-6f);
}

TEST_CASE("Render::WholeGlass: at a fractional scale the glass never takes itself from what the damage leaves") {
    const auto drawn = [](const std::vector<double>& places) {
        Rig rig;
        REQUIRE(rig.Open());
        rig.renderer->SetDeviceScale(0.75);
        WholeGlass s(false, false, kLone);
        Mover mover(places.front(), 70);
        s.root.AddSublayer(&mover.layer);
        s.AddGlass();
        std::vector<float> last = rig.Draw(s.layers);
        for (const double x : places) mover.MoveTo(x, 70), last = rig.Draw(s.layers);
        return last;
    };
    Rig device;
    if (!device.Open()) return;
    const std::vector<float> moved = drawn({100, 101, 102, 103, 104, 103, 102, 101, 100}), full = drawn({100});
    float worst = 0.0f;
    for (std::size_t i = 0; i < full.size(); ++i) worst = std::max(worst, std::fabs(moved[i] - full[i]));
    CHECK(worst <= 2.0f / 255.0f + 1e-6f);
}

TEST_CASE("Render::WholeGlass: a picture under the glass that changes in a part redraws that part's reach and equals a full frame there") {
    const Bounds part {100, 70, 24, 24};
    const auto pictureOf = [&](bool changed) {
        std::vector<std::uint8_t> texels(std::size_t(kWidth) * kHeight * 4);
        for (int py = 0; py < kHeight; ++py)
            for (int px = 0; px < kWidth; ++px) {
                std::uint8_t* const t = &texels[(std::size_t(py) * kWidth + px) * 4];
                const bool in = changed && px >= part.x && px < part.x + part.w && py >= part.y && py < part.y + part.h;
                t[0] = in ? 20 : static_cast<std::uint8_t>(px), t[1] = in ? 190 : static_cast<std::uint8_t>(py), t[2] = in ? 240 : (px / 16 + py / 16) % 2 * 200, t[3] = 255;
            }
        return texels;
    };
    // The glass over the picture: as it is, or drawn once and then changed in the part alone.
    Region damage;
    const auto draw = [&](bool inPart) {
        Rig rig;
        REQUIRE(rig.Open());
        WholeGlass s(false, false, kLone);
        std::string error;
        TextureDescription description;
        description.width = kWidth, description.height = kHeight;
        Texture* const texture = rig.context->CreateTexture(description, &error);
        REQUIRE(texture != nullptr);
        const std::vector<std::uint8_t> before = pictureOf(!inPart), after = pictureOf(true);
        REQUIRE(rig.context->UpdateTexture(texture, std::as_bytes(std::span(before)), 1, &error));
        Layer picture;
        Place(picture, 0, 0, kWidth, kHeight);
        picture.SetContents(texture, kWidth, kHeight);
        picture.SetContentsOpaque(true);
        s.root.AddSublayer(&picture);
        s.AddGlass();
        std::vector<float> pixels = rig.Draw(s.layers);
        if (inPart) {
            REQUIRE(rig.context->UpdateTexture(texture, std::as_bytes(std::span(after)), 2, &error));
            picture.SetContents(texture, kWidth, kHeight, std::span(&part, 1));
            pixels = rig.Draw(s.layers);
            for (const DrawRecord& r : rig.draws)
                if (r.textureFunction == 84 && r.scissored) damage.Unite(r.scissor);
        }
        rig.context->Wait(&error);
        rig.context->ReleaseTexture(texture);
        return pixels;
    };
    const std::vector<float> damaged = draw(true), full = draw(false);
    const Bounds reach = damage.GetBounds();
    CHECK(reach.w > part.w);
    CHECK(reach.w * reach.h < kWidth * kHeight);
    int inside = 0;
    float worstOutside = 0.0f;
    for (int py = 0; py < kHeight; ++py)
        for (int px = 0; px < kWidth; ++px)
            for (int c = 0; c < 4; ++c) {
                const std::size_t i = (std::size_t(py) * kWidth + px) * 4 + c;
                if (damage.Contains({px, py, 1, 1})) inside += damaged[i] != full[i];
                else worstOutside = std::max(worstOutside, std::fabs(damaged[i] - full[i]));
            }
    CAPTURE(worstOutside * 255.0f);
    CHECK(inside == 0);
    CHECK(worstOutside <= 2.0f / 255.0f + 1e-6f);   // the pyramid's coarse levels, as with a moved layer
}

TEST_CASE("Render::WholeGlass: a layer moving away from the glass leaves the capture and the pyramid kept") {
    Rig rig;
    if (!rig.Open()) return;
    WholeGlass s(false, false, kLone);
    Mover mover(8, 8);
    s.root.AddSublayer(&mover.layer);
    s.AddGlass();
    rig.Draw(s.layers);
    const std::uint32_t first = BufferOf(rig, s).seed;
    const Surface* pyramid = BufferOf(rig, s).pyramid;
    mover.MoveTo(8, 130);
    const std::vector<float> damaged = rig.Draw(s.layers);
    const BackdropBuffer& buffer = BufferOf(rig, s);
    const int differ = CountDiffer(damaged, FullFrame(8, 130));
    std::cout << "a layer moved away from the glass: " << rig.draws.size() << " draws, " << NotFills(rig) << " not plain fills, "
              << differ << " channels differ from a full frame\n";
    CHECK(buffer.seed == first);
    CHECK(buffer.pyramid == pyramid);
    CHECK(NotFills(rig) == 0);
    CHECK(differ == 0);
}

TEST_CASE("Render::WholeGlass: the glass itself moving recaptures whole and equals a full frame") {
    Rig rig;
    if (!rig.Open()) return;
    WholeGlass s(false, false, kLone);
    Mover mover(8, 8);
    s.root.AddSublayer(&mover.layer);
    s.AddGlass();
    rig.Draw(s.layers);
    const std::uint32_t first = BufferOf(rig, s).seed;
    s.Move(-20, 6);
    const std::vector<float> damaged = rig.Draw(s.layers);
    // Looked up again: the buffer may be another after the frame.
    const BackdropBuffer& buffer = BufferOf(rig, s);
    const int differ = CountDiffer(damaged, FullFrame(8, 8, -20, 6));
    std::cout << "the glass moved: " << rig.draws.size() << " draws, capture seed " << first << " -> " << buffer.seed << ", " << differ
              << " channels differ from a full frame\n";
    CHECK(buffer.seed == rig.seed);
    CHECK(buffer.seed != first);
    CHECK(differ == 0);
}

TEST_CASE("Render::WholeGlass: a glass between plain layers leaves them as without it") {
    Rig rig;
    if (!rig.Open()) return;
    // Without the glass: the bars, the mover, and a plain layer above where the glass goes.
    WholeGlass s(false, false, kLone);
    Mover mover(8, 8);
    Layer above;
    Place(above, 150, 20, 60, 30);
    above.SetBackgroundColor(0.2f, 0.1f, 0.4f, 0.8f);
    s.root.AddSublayer(&mover.layer);
    s.root.AddSublayer(&above);
    const std::vector<float> without = rig.Draw(s.layers);
    above.RemoveFromSuperlayer();
    s.AddGlass();
    s.root.AddSublayer(&above);
    const std::vector<float> with = rig.Draw(s.layers);
    // Outside what the glass's nodes reach (the backdrop layer's rectangle grown by its margin, the highlight's and the
    // field's padding inside it) the two frames are equal, and inside the layer above, which covers the glass with 0.8.
    const double margin = R::BackgroundFilterSdfBackdropMargin(s.glass.Background);
    int outside = 0, under = 0;
    for (int py = 0; py < kHeight; ++py)
        for (int px = 0; px < kWidth; ++px) {
            const bool reach = px >= s.x - margin && px < s.x + s.w + margin && py >= s.y - margin && py < s.y + s.hh + margin;
            for (int c = 0; c < 4; ++c) {
                const std::size_t i = (std::size_t(py) * kWidth + px) * 4 + c;
                if (!reach && with[i] != without[i]) ++outside;
            }
            if (!reach && px >= 150 && px < 210 && py >= 20 && py < 50)
                for (int c = 0; c < 4; ++c)
                    if (with[(std::size_t(py) * kWidth + px) * 4 + c] != without[(std::size_t(py) * kWidth + px) * 4 + c]) ++under;
        }
    std::cout << "a glass between plain layers: " << outside << " channels differ outside its reach\n";
    CHECK(outside == 0);
    CHECK(under == 0);
}
