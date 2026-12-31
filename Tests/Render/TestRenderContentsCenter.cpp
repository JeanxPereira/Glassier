#include "../RenderHarness.h"

using namespace Harness;

namespace {

constexpr int kImage = 32;

// A smooth image, so that the sampler's 8-bit weights show less than a tenth of a level.
std::vector<std::uint8_t> Gradient() {
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(kImage) * kImage * 4);
    for (int y = 0; y < kImage; ++y)
        for (int x = 0; x < kImage; ++x) {
            std::uint8_t* p = &bytes[(static_cast<std::size_t>(y) * kImage + x) * 4];
            p[2] = static_cast<std::uint8_t>(x * 8), p[1] = static_cast<std::uint8_t>(y * 8), p[0] = static_cast<std::uint8_t>((x + y) * 4);
            p[3] = 255;
        }
    return bytes;
}

// The image sampled linearly at the texel-space point (u, v), the edges clamped.
Ref::Rgba Linear(const std::vector<std::uint8_t>& image, double u, double v) {
    u -= 0.5, v -= 0.5;
    const double fu = std::floor(u), fv = std::floor(v);
    const double wx = u - fu, wy = v - fv;
    const auto at = [&](int x, int y) { return Texel(image, kImage, std::clamp(x, 0, kImage - 1), std::clamp(y, 0, kImage - 1)); };
    Ref::Rgba out {};
    for (int k = 0; k < 4; ++k) {
        const double a = at(int(fu), int(fv))[k] * (1 - wx) + at(int(fu) + 1, int(fv))[k] * wx;
        const double b = at(int(fu), int(fv) + 1)[k] * (1 - wx) + at(int(fu) + 1, int(fv) + 1)[k] * wx;
        out[k] = static_cast<float>(a * (1 - wy) + b * wy);
    }
    return out;
}

// The texel-space coordinate along one axis of a pixel centre, through the parts' lines on the target and their coordinates.
double Along(const double lines[4], const double coords[4], double p) {
    for (int i = 0; i < 3; ++i)
        if (p < lines[i + 1] || i == 2) {
            const double span = lines[i + 1] - lines[i];
            return (span == 0.0 ? coords[i] : coords[i] + (coords[i + 1] - coords[i]) * (p - lines[i]) / span) * kImage;
        }
    return 0.0;
}

struct Setup {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context;
    std::vector<std::uint8_t> dest = Pattern(kSide, 3, 1), image = Gradient();
    Texture* texture = nullptr;
    F::Transform identity = Identity();
    ContentsPaint contents;
    LayerPaint layer;

    bool Open() {
        context = MakeContext(gpu);
        if (!context) return false;
        std::string error;
        texture = context->CreateTexture({kImage, kImage, PixelFormat::Bgra8Unorm, 1}, &error);
        REQUIRE_MESSAGE(texture != nullptr, error);
        REQUIRE_MESSAGE(context->UpdateTexture(texture, std::as_bytes(std::span(image)), 1, &error), error);
        contents.texture = texture;
        contents.width = contents.height = kImage;
        contents.imageFlag800 = true;
        contents.contentsOpaque = true;
        layer.bounds = {4, 6, 50, 40};
        layer.transform = &identity;
        return true;
    }
};

} // namespace

TEST_CASE("Render::ContentsCenter: the corners keep their size and the centre stretches") {
    Setup s;
    if (!s.Open()) return;
    s.contents.hasContentsCenter = true;
    s.contents.contentsCenter[0] = 0.25, s.contents.contentsCenter[1] = 0.25, s.contents.contentsCenter[2] = 0.75, s.contents.contentsCenter[3] = 0.75;
    Surface* target = Holding(*s.context, s.dest);
    const std::vector<float> got = DrawOn(*s.context, target, [&](Frame& f) { RenderContents(f, s.layer, s.contents); });
    // The source's size over the scale (50/32, 40/32), times the centre: the corners are 8 texels wide on the target too.
    const double xl[4] = {4, 4 + 8, 4 + 50 - 8, 54}, yl[4] = {6, 6 + 8, 6 + 40 - 8, 46};
    const double c[4] = {0, 0.25, 0.75, 1};
    int wx = 0, wy = 0;
    const int worst = Worst(got, [&](int x, int y) {
        if (x < 4 || x >= 54 || y < 6 || y >= 46) return Texel(s.dest, kSide, x, y);
        return Linear(s.image, Along(xl, c, x + 0.5), Along(yl, c, y + 0.5));
    }, wx, wy);
    INFO("worst at (" << wx << ", " << wy << ")");
    CHECK(worst <= 2);
    CHECK(Platform::GetValidationCounts().errors == 0);
}

TEST_CASE("Render::ContentsCenter: contents on whole pixels are sampled nearest") {
    std::shared_ptr<Platform::GpuDevice> gpu;
    std::unique_ptr<Context> context = MakeContext(gpu);
    if (!context) return;
    const std::vector<std::uint8_t> dest = Pattern(kSide, 3, 1);
    const std::vector<std::uint8_t> image = Pattern(kImage, 7, 13);
    std::string error;
    Texture* texture = context->CreateTexture({kImage, kImage, PixelFormat::Bgra8Unorm, 1}, &error);
    REQUIRE_MESSAGE(texture != nullptr, error);
    REQUIRE_MESSAGE(context->UpdateTexture(texture, std::as_bytes(std::span(image)), 1, &error), error);
    const F::Transform identity = Identity();
    ContentsPaint contents;
    contents.texture = texture;
    contents.width = contents.height = kImage;
    contents.imageFlag800 = true;
    LayerPaint layer;
    layer.transform = &identity;
    SUBCASE("an integer origin at scale 1: the texels themselves") {
        layer.bounds = {8, 12, 32, 32};
        Surface* target = Holding(*context, dest);
        const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderContents(f, layer, contents); });
        int wx = 0, wy = 0;
        const int worst = Worst(got, [&](int x, int y) {
            const bool in = x >= 8 && x < 40 && y >= 12 && y < 44;
            return in ? Texel(image, kImage, x - 8, y - 12) : Texel(dest, kSide, x, y);
        }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
    SUBCASE("the origin and a half: the linear mix of four texels") {
        layer.bounds = {8.5, 12.5, 32, 32};
        Surface* target = Holding(*context, dest);
        const std::vector<float> got = DrawOn(*context, target, [&](Frame& f) { RenderContents(f, layer, contents); });
        int wx = 0, wy = 0;
        const int worst = Worst(got, [&](int x, int y) {
            if (x < 10 || x >= 38 || y < 14 || y >= 42) return Got(got, x, y);   // the rim, where the rectangle's edge falls on a centre
            Ref::Rgba out {};
            for (int k = 0; k < 4; ++k)
                out[k] = (Texel(image, kImage, x - 9, y - 13)[k] + Texel(image, kImage, x - 8, y - 13)[k] +
                          Texel(image, kImage, x - 9, y - 12)[k] + Texel(image, kImage, x - 8, y - 12)[k]) * 0.25f;
            return out;
        }, wx, wy);
        INFO("worst at (" << wx << ", " << wy << ")");
        CHECK(worst <= 1);
    }
}
