#include <Glassier/Icon/IconStack.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>
#include <vector>

namespace Glassier::Icon {

// The outline's pixels and those inside or outside it by more than two; then rays over an 8 by 8 grid, each stopped at the first outline
// pixel, where a window a ninth of the icon wide counts the outline and what is filled.
//@re D IconServices -[ISSpecularClassification classifySpecularWithDebug:]
bool TakesSpecular(const IconBitmap& symbol) {
    const int w = symbol.width, h = symbol.height;
    if (w <= 0 || h <= 0) return false;
    const auto alpha = [&](int x, int y) { return symbol.At(x, y)[3]; };
    std::vector<std::uint8_t> edge(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    int soft = 0;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const bool in = alpha(x, y) >= 127;
            bool beside = false, mixed = false;
            for (int dy = std::max(-2, -y); dy <= std::min(2, h - 1 - y); ++dy)
                for (int dx = std::max(-2, -x); dx <= std::min(2, w - 1 - x); ++dx) {
                    const int far = std::abs(dx) + std::abs(dy);
                    if (far > 2) continue;
                    const bool there = alpha(x + dx, y + dy) >= 127;
                    mixed = mixed || there != in, beside = beside || (far == 1 && there);
                }
            edge[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] = !in && beside;
            if (!mixed && alpha(x, y) >= 64 && alpha(x, y) <= 126 && ++soft > 4) return false;
        }
    static constexpr int kX[8] = {0, 1, 1, 1, 0, -1, -1, -1}, kY[8] = {-1, -1, 0, 1, 1, 1, 0, -1};
    const int reach = std::min(w, h) / 18;
    int hits = 0, crowded = 0;
    float filled = 0.0f;
    for (int j = 0; j < 8; ++j)
        for (int i = 0; i < 8; ++i) {
            const int fromX = static_cast<int>(std::clamp((i + 0.5) * (w / 8), 0.0, w - 1.0)), fromY = static_cast<int>(std::clamp((j + 0.5) * (h / 8), 0.0, h - 1.0));
            for (int d = 0; d < 8; ++d)
                for (int x = fromX, y = fromY; x >= 0 && y >= 0 && x < w && y < h; x += kX[d], y += kY[d]) {
                    if (edge[static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x)] == 0) continue;
                    int edges = 0, inside = 0, all = 0;
                    for (int v = std::max(y - reach, 0); v <= std::min(y + reach, h - 1); ++v)
                        for (int u = std::max(x - reach, 0); u <= std::min(x + reach, w - 1); ++u)
                            ++all, inside += alpha(u, v) >= 127, edges += edge[static_cast<std::size_t>(v) * static_cast<std::size_t>(w) + static_cast<std::size_t>(u)];
                    if (edges > reach * 7.1) return false;
                    crowded += edges > reach * 5.4, ++hits;
                    filled += static_cast<float>(inside) / static_cast<float>(all);
                    break;
                }
        }
    return hits != 0 && hits * 0.055 > crowded && filled / static_cast<float>(hits) >= 0.38;
}

namespace {

// A gradient from top to bottom, when neither of its two rows changes across; one that does is no gradient here.
//@re D IconServices -[ISIconSegmentationFeedbackBilinearGradient gradientWithSize:]
bool RunsDown(const SegmentedPaint& ground) {
    const auto alike = [](const std::array<float, 3>& a, const std::array<float, 3>& b) {
        return std::ranges::equal(a, b, [](float x, float y) { return std::abs(x - y) <= 0.01f; });
    };
    return alike(ground.corners[0], ground.corners[1]) && alike(ground.corners[3], ground.corners[2]);
}

//@re D IconServices _ISSegmentationMathUtils_luma
float Luma(const std::array<float, 3>& c) { return 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2]; }

// A picture that keeps its own shape, smaller, in the plate: its ground is asked for clear, which IconRendering makes grey (fakeGlass).
//@re D IconServices sub_1975E596C
IconStack Inset(IconBitmap picture, std::optional<ShapeCategory> category, double radius) {
    IconStack stack;
    stack.plain = true, stack.radius = radius;
    stack.top.fill(0.88f), stack.bottom.fill(0.75f);
    stack.scale = !category ? 0.84 : *category == ShapeCategory::Circle ? 0.73 : 0.68;
    stack.picture = std::move(picture);
    return stack;
}

} // namespace

//@re D IconServices sub_1975E596C
IconStack StackOf(const IconBitmap& picture, bool opaque) {
    const std::optional<IconShape> shape = DetectShape(picture, opaque);
    if (!shape) {
        std::optional<IconBitmap> bare = WithoutShadow(picture);
        return Inset(bare ? std::move(*bare) : picture, std::nullopt, 0.0);
    }
    IconStack stack;
    stack.top = stack.bottom = {1.0f, 1.0f, 1.0f};
    if (opaque || (shape->radius == 0 && shape->width == picture.width && shape->height == picture.height)) {
        stack.picture = picture;
        return stack;
    }
    const ShapeCategory category = CategorizeShape(shape->width, shape->height, shape->radius);
    if (category != ShapeCategory::RoundAboveStandard && category != ShapeCategory::Standard && category != ShapeCategory::RoundBelowStandard)
        return Inset(Cropped(picture, shape->x, shape->y, shape->width, shape->height), category, shape->radius);
    const int side = std::min(shape->width, shape->height);
    stack.picture = Cropped(picture, shape->x + (shape->width - side) / 2, shape->y + (shape->height - side) / 2, side, side);
    if (category == ShapeCategory::RoundAboveStandard)
        stack.picture = Outpainted(stack.picture, shape->radius, static_cast<int>(std::ceil(StandardCornerRadius(side, side))));
    std::optional<SegmentedIcon> told = SegmentIcon(stack.picture);
    if (!told || !TakesSpecular(told->symbol)) return stack;
    const SegmentedPaint& ground = told->ground;
    IconLighting light;
    light.translucency = told->face.kind == SegmentedPaint::Kind::Flat ? 0.3 : 0.0;
    light.darklightsFirst = !(Luma(told->face.edge) < Luma(ground.edge));
    const bool down = ground.kind == SegmentedPaint::Kind::Bilinear && RunsDown(ground);
    if (ground.kind == SegmentedPaint::Kind::Flat || down) {
        stack.top = down ? ground.corners[0] : ground.colour, stack.bottom = down ? ground.corners[3] : ground.colour;
        light.chromaticShadow = !down && std::ranges::all_of(ground.colour, [](float c) { return c >= 0.99f; });
        stack.picture = std::move(told->symbol), stack.lighting = light;
        return stack;
    }
    stack.top = stack.bottom = ground.colour;
    stack.lighting = light, stack.glints = std::move(told->symbol);
    return stack;
}

} // namespace Glassier::Icon
