#include <Glassier/Icon/BitmapIcon.h>

#include <Glassier/Icon/IconRendering.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <mutex>
#include <numbers>
#include <span>
#include <vector>

namespace Glassier::Icon {

namespace {

// A premultiplied pixel.
struct Pixel {
    float r{}, g{}, b{}, a{};
};
//@own: every channel by a number
Pixel operator*(Pixel p, float k) { return {p.r * k, p.g * k, p.b * k, p.a * k}; }
//@own: channel by channel
Pixel operator+(Pixel p, Pixel q) { return {p.r + q.r, p.g + q.g, p.b + q.b, p.a + q.a}; }
//@own: source over
Pixel Over(Pixel s, Pixel d) { return s + d * (1.0f - s.a); }
//@own: the Multiply blend of two premultiplied pixels
Pixel Multiplied(Pixel s, Pixel d) {
    const auto c = [&](float x, float y) { return x * (1.0f - d.a) + y * (1.0f - s.a) + x * y; };
    return {c(s.r, d.r), c(s.g, d.g), c(s.b, d.b), s.a + d.a * (1.0f - s.a)};
}
//@own: 0 to 1
float Unit(float v) { return std::clamp(v, 0.0f, 1.0f); }

// Where a shape's edge is from every pixel of a picture `side` across: the signed distance, positive inside, and the way out.
struct Edges {
    int side{};
    std::vector<float> depth, outX, outY;
};

// The shape's edge pixels each seeded with the vector to the edge (the Sobel gradient of the 8-bit coverage, the offset by the coverage and
// the gradient's aspect), then two sweeps carry the nearest one to every pixel, with the edge's tangent.
//@re D RenderBox apply_distance_filter
Edges EdgesOf(const std::vector<std::uint8_t>& coverage, int side) {
    struct Seed {
        float x = std::numeric_limits<float>::infinity(), y = std::numeric_limits<float>::infinity(), tx{}, ty{};
    };
    const int stride = side + 2;
    std::vector<Seed> field(static_cast<std::size_t>(stride) * static_cast<std::size_t>(stride));
    const auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= side || y >= side ? 0.0f : static_cast<float>(coverage[static_cast<std::size_t>(y * side + x)]) * 0.003921569f; };
    const std::span<const float, 256> table = DistanceTable();
    for (int y = -1; y <= side; ++y)
        for (int x = -1; x <= side; ++x) {
            const float a = at(x, y);
            const float gx = at(x + 1, y - 1) + at(x + 1, y + 1) - at(x - 1, y - 1) - at(x - 1, y + 1) + 2.0f * (at(x + 1, y) - at(x - 1, y));
            const float gy = at(x - 1, y + 1) + at(x + 1, y + 1) - at(x - 1, y - 1) - at(x + 1, y - 1) + 2.0f * (at(x, y + 1) - at(x, y - 1));
            const float m = gx * gx + gy * gy;
            if (!(m > 15.0f || (m > 0.5f && a > 0.0026041667f && a < 0.9973958f))) continue;
            const float k = 1.0f / std::sqrt(m), nx = gx * k, ny = gy * k, ax = std::abs(nx), ay = std::abs(ny);
            const float fa = a * 16.0f - 0.5f, fb = std::min(ax, ay) * 16.0f / std::max(ax, ay) - 0.5f;
            const int i0 = std::clamp(static_cast<int>(fa), 0, 15), i1 = std::clamp(static_cast<int>(fa) + 1, 0, 15);
            const int j0 = std::clamp(static_cast<int>(fb), 0, 15), j1 = std::clamp(static_cast<int>(fb) + 1, 0, 15);
            const auto value = [&](int i, int j) { return table[static_cast<std::size_t>(i + 16 * j)]; };
            const float ta = fa - std::floor(fa), tb = fb - std::floor(fb);
            const float near = std::lerp(value(i0, j0), value(i1, j0), ta), far = std::lerp(value(i0, j1), value(i1, j1), ta), to = std::lerp(near, far, tb);
            field[static_cast<std::size_t>((y + 1) * stride + x + 1)] = {nx * to, ny * to, -ny, nx};
        }
    const auto take = [&](int x, int y, int dx, int dy) {
        Seed& own = field[static_cast<std::size_t>(y * stride + x)];
        const Seed& q = field[static_cast<std::size_t>((y + dy) * stride + x + dx)];
        const float cx = q.x + static_cast<float>(dx), cy = q.y + static_cast<float>(dy);
        if (cx * cx + cy * cy < own.x * own.x + own.y * own.y) own = {cx, cy, q.tx, q.ty};
    };
    for (int y = 1; y <= side; ++y) {
        for (int x = 1; x <= side; ++x) take(x, y, -1, 0), take(x, y, -1, -1), take(x, y, 0, -1), take(x, y, 1, -1);
        for (int x = side; x >= 1; --x) take(x, y, 1, 0);
    }
    for (int y = side; y >= 1; --y) {
        for (int x = side; x >= 1; --x) take(x, y, 1, 0), take(x, y, -1, 1), take(x, y, 0, 1), take(x, y, 1, 1);
        for (int x = 1; x <= side; ++x) take(x, y, -1, 0);
    }
    Edges out{side, std::vector<float>(coverage.size()), std::vector<float>(coverage.size()), std::vector<float>(coverage.size())};
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            const Seed& f = field[static_cast<std::size_t>((y + 1) * stride + x + 1)];
            float vx = f.x, vy = f.y;
            const float e = -(f.tx * vx + f.ty * vy);
            if (std::abs(e) < 0.8f) vx += f.tx * e, vy += f.ty * e;
            const std::size_t i = static_cast<std::size_t>(y * side + x);
            const float d = std::hypot(vx, vy);
            out.depth[i] = coverage[i] < 128 ? -d : d, out.outX[i] = -f.ty, out.outY[i] = f.tx;
        }
    return out;
}

//@own: an outline's coverage at a pixel's middle, from its signed distance (non-zero winding)
float Covered(const Outline& outline, double x, double y) {
    double nearest = std::numeric_limits<double>::max();
    int winding = 0;
    for (std::size_t i = 0; i < outline.size(); ++i) {
        const Point a = outline[i], b = outline[(i + 1) % outline.size()];
        const double ex = b.x - a.x, ey = b.y - a.y, px = x - a.x, py = y - a.y;
        const double t = std::clamp((px * ex + py * ey) / std::max(ex * ex + ey * ey, 1e-12), 0.0, 1.0);
        nearest = std::min(nearest, (px - ex * t) * (px - ex * t) + (py - ey * t) * (py - ey * t));
        if (a.y <= y && b.y > y && ex * py - ey * px > 0.0) ++winding;
        if (a.y > y && b.y <= y && ex * py - ey * px < 0.0) --winding;
    }
    return static_cast<float>(std::clamp(0.5 + (winding != 0 ? 1.0 : -1.0) * std::sqrt(nearest), 0.0, 1.0));
}

// What every icon of a size shares: the plate's coverage and edge, and its drop shadow.
struct Plate {
    double side{}, scale{};
    int pixels{};
    std::vector<std::uint8_t> coverage;
    std::vector<float> shadow;
    Edges edges;
};

// The drop shadow: the plate filled black under a gaussian of the class's radius, moved down by its offset.
//@re D IconRendering sub_1CFD6D250
std::vector<float> PlateShadow(const std::vector<std::uint8_t>& coverage, int side, const ChicletShadow& shadow, double canvas) {
    const double sigma = shadow.radius * canvas, down = shadow.offsetY * canvas;
    const int reach = static_cast<int>(std::ceil(3.0 * sigma)) + static_cast<int>(std::ceil(down)) + 1;
    const auto weights = [&](double offset) {
        std::vector<float> w(static_cast<std::size_t>(2 * reach + 1));
        double sum = 0.0;
        for (int i = -reach; i <= reach; ++i) sum += std::exp(-(i + offset) * (i + offset) / (2.0 * sigma * sigma));
        for (int i = -reach; i <= reach; ++i) w[static_cast<std::size_t>(i + reach)] = static_cast<float>(std::exp(-(i + offset) * (i + offset) / (2.0 * sigma * sigma)) / sum);
        return w;
    };
    const std::vector<float> across = weights(0.0), along = weights(down);
    std::vector<float> rows(coverage.size()), out(coverage.size());
    for (int y = 0; y < side; ++y)
        for (int x = 0; x < side; ++x) {
            float sum = 0.0f;
            for (int i = std::max(-reach, -x); i <= std::min(reach, side - 1 - x); ++i)
                sum += across[static_cast<std::size_t>(i + reach)] * static_cast<float>(coverage[static_cast<std::size_t>(y * side + x + i)]) / 255.0f;
            rows[static_cast<std::size_t>(y * side + x)] = sum;
        }
    for (int y = 0; y < side; ++y)
        for (int i = std::max(-reach, -y); i <= std::min(reach, side - 1 - y); ++i)
            for (int x = 0; x < side; ++x)
                out[static_cast<std::size_t>(y * side + x)] += along[static_cast<std::size_t>(i + reach)] * rows[static_cast<std::size_t>((y + i) * side + x)] * static_cast<float>(shadow.opacity);
    return out;
}

//@own: the last size's plate kept, as every icon of a bar asks for the same one
const Plate& PlateFor(double side, double scale, const IconGeometry& geometry) {
    static thread_local Plate plate;
    if (plate.side == side && plate.scale == scale) return plate;
    const int pixels = static_cast<int>(std::lround(side * scale));
    Outline outline = ContinuousOutline(geometry.chiclet, geometry.cornerRadius);
    for (Point& p : outline) p.x *= scale, p.y *= scale;
    std::vector<std::uint8_t> coverage(static_cast<std::size_t>(pixels) * static_cast<std::size_t>(pixels));
    for (int y = 0; y < pixels; ++y)
        for (int x = 0; x < pixels; ++x)
            coverage[static_cast<std::size_t>(y * pixels + x)] = static_cast<std::uint8_t>(std::lround(Covered(outline, x + 0.5, y + 0.5) * 255.0f));
    std::vector<float> shadow = PlateShadow(coverage, pixels, ChicletShadowAt(geometry.sizeClass), geometry.canvasScale * scale);
    Edges edges = EdgesOf(coverage, pixels);
    plate = {side, scale, pixels, std::move(coverage), std::move(shadow), std::move(edges)};
    return plate;
}

// A picture placed in the plate, its longer side `share` of the plate's. Apple samples it with the GPU's own bicubic, whose weights are in no
// binary: Catmull-Rom's are taken for them.
//@own: the picture's pixels at the icon's
std::vector<Pixel> Placed(const IconBitmap& picture, const Rect& plate, double share, double radius, int side) {
    std::vector<Pixel> out(static_cast<std::size_t>(side) * static_cast<std::size_t>(side));
    if (picture.width <= 0 || picture.height <= 0) return out;
    const double unit = share * plate.width / std::max(picture.width, picture.height);
    const Rect frame{plate.x + (plate.width - unit * picture.width) / 2.0, plate.y + (plate.height - unit * picture.height) / 2.0, unit * picture.width, unit * picture.height};
    const Outline cut = radius > 0.0 ? ContinuousOutline(frame, radius * unit) : Outline{};
    const auto weights = [](double t) {
        return std::array<float, 4>{static_cast<float>(((-0.5 * t + 1.0) * t - 0.5) * t), static_cast<float>((1.5 * t - 2.5) * t * t + 1.0), static_cast<float>(((-1.5 * t + 2.0) * t + 0.5) * t),
                                    static_cast<float>((0.5 * t - 0.5) * t * t)};
    };
    for (int y = std::max(0, static_cast<int>(frame.y) - 1); y < std::min(side, static_cast<int>(frame.y + frame.height) + 2); ++y)
        for (int x = std::max(0, static_cast<int>(frame.x) - 1); x < std::min(side, static_cast<int>(frame.x + frame.width) + 2); ++x) {
            const double u = (x + 0.5 - frame.x) / unit - 0.5, v = (y + 0.5 - frame.y) / unit - 0.5;
            const int left = static_cast<int>(std::floor(u)), top = static_cast<int>(std::floor(v));
            const std::array<float, 4> wx = weights(u - left), wy = weights(v - top);
            Pixel sum;
            for (int j = 0; j < 4; ++j)
                for (int i = 0; i < 4; ++i) {
                    const int px = left - 1 + i, py = top - 1 + j;
                    if (px < 0 || py < 0 || px >= picture.width || py >= picture.height) continue;
                    const std::uint8_t* const p = picture.At(px, py);
                    const float w = wx[static_cast<std::size_t>(i)] * wy[static_cast<std::size_t>(j)] / 255.0f;
                    sum = sum + Pixel{static_cast<float>(p[0]), static_cast<float>(p[1]), static_cast<float>(p[2]), static_cast<float>(p[3])} * w;
                }
            sum.a = Unit(sum.a), sum.r = std::clamp(sum.r, 0.0f, sum.a), sum.g = std::clamp(sum.g, 0.0f, sum.a), sum.b = std::clamp(sum.b, 0.0f, sum.a);
            out[static_cast<std::size_t>(y * side + x)] = cut.empty() ? sum : sum * Covered(cut, x + 0.5, y + 0.5);
        }
    return out;
}

// One of a picture's own highlights at the icon's size class.
struct LayerHighlight {
    bool dark{};
    double opacity{}, outside{}, distance{}, least{}, spread{}, bias{}, gain{}, angle{};
};

// The set the picture's layer is lit with, whatever the appearance (sub_1CFD8EEFC). Values stored from the largest class down.
//@re D IconRendering sub_1CFD8EEFC
std::array<LayerHighlight, 5> LayerHighlights(int sizeClass) {
    constexpr double kDegree = std::numbers::pi / 180.0, kPi = std::numbers::pi;
    const std::size_t at = static_cast<std::size_t>(3 - std::clamp(sizeClass, 0, 3));
    static constexpr std::array<double, 4> kSharp{1, 1, 1, 0.3}, kNear{4, 6, 6, 6}, kWide{16, 24, 24, 24}, kDark{1, 1, 0.2, 0.2}, kOutside{0.9, 0.9, 0.2, 0.2}, kDarkSpread{90, 90, 180, 180};
    return {{{false, kSharp[at], 0.0, kNear[at], 1.0, 90 * kDegree, 0.5, 0.75, 0.0},
             {false, kSharp[at], 0.0, kNear[at], 1.0, 60 * kDegree, 0.5, 0.75, kPi},
             {false, 1.0, 0.0, kWide[at], 4.0, 60 * kDegree, 0.08, 1.0, 0.0},
             {true, kDark[at], kOutside[at], kNear[at], 0.0, kDarkSpread[at] * kDegree, 0.2, 0.75, kPi / 2},
             {true, kDark[at], kOutside[at], kNear[at], 0.0, kDarkSpread[at] * kDegree, 0.2, 0.75, -kPi / 2}}};
}

// The glassHighlight shader: a band along the shape's edge, as deep as the entry's distance, where the edge faces the light. `outside` puts the
// band past the edge, flat, for a darklight that goes under everything.
//@re D IconRendering _glassHighlight
float LayerHighlightAt(const LayerHighlight& entry, const Edges& edges, std::size_t i, double canvas, bool outside) {
    const float height = static_cast<float>(std::max(entry.distance * canvas, entry.least));
    const float d = edges.depth[i] + (outside ? height : 0.0f);
    constexpr float w = 0.83349f;   // the distance's change over a pixel, which is one, by the shader's own width
    const float band = Unit(d / w + 0.5f) * Unit((height - d) / w + 0.5f);
    if (band <= 0.0f) return 0.0f;
    const float k = Unit((height - 1.0f) * 0.5f), curve = outside ? 0.0f : k * k * (3.0f - 2.0f * k) * static_cast<float>(entry.gain);
    const float shade = 1.0f - curve * Unit(d / height);
    // The light is above; an entry's angle turns it. The way out is y down.
    const float toX = static_cast<float>(-std::sin(entry.angle)), toY = static_cast<float>(-std::cos(entry.angle)), spread = static_cast<float>(std::cos(entry.spread));
    const float lit = Unit((toX * edges.outX[i] + toY * edges.outY[i] - spread) / std::max(1.0f - spread, 0.0009765625f));
    const float a = lit * shade;
    return static_cast<float>(outside ? entry.outside : entry.opacity) * band * a / std::max(1.0f + (1.0f - a) * static_cast<float>(1.0 / entry.bias - 2.0), 0.0009765625f);
}

// What is there with its luma moved and its colour deepened (Rec. 709 YCbCr), as much as the highlight covers.
//@re D IconRendering sub_1CFD6AC24
Pixel Recoloured(Pixel d, float scale, float bias, float share) {
    if (d.a <= 0.0f || share <= 0.0f) return d;
    const float r = d.r / d.a, g = d.g / d.a, b = d.b / d.a, y = 0.2126f * r + 0.7152f * g + 0.0722f * b, to = scale * y + bias;
    const auto c = [&](float v) { return std::lerp(v, Unit(to + 1.25f * (v - y)), share) * d.a; };
    return {c(r), c(g), c(b), d.a};
}

// A light or dark entry laid over premultiplied `d` with PlusLighter or PlusDarker, its colour of three channels.
//@re D IconRendering sub_1CFD7603C
Pixel Lit(Pixel d, std::array<float, 3> colour, float a, bool lighter) {
    if (d.a <= 0.0f) return d;
    const auto c = [&](float v, float s) {
        const float straight = v / d.a;
        return std::lerp(straight, lighter ? std::min(1.0f, straight + s) : std::max(0.0f, straight + s - 1.0f), a) * d.a;
    };
    return {c(d.r, colour[0]), c(d.g, colour[1]), c(d.b, colour[2]), d.a};
}

// The plate's own highlights in an appearance: the default set's in colour, the clear set's and the tinted dark one's. Values from the largest
// class down.
//@re D IconRendering sub_1CFD8C894
std::vector<HighlightEntry> PlateHighlights(IconLook look, int sizeClass) {
    if (look != IconLook::Clear && look != IconLook::TintedDark) {
        const std::span<const HighlightEntry> all = ChicletHighlights();
        return {all.begin(), all.end()};
    }
    constexpr double kDegree = std::numbers::pi / 180.0, kPi = std::numbers::pi;
    const std::size_t at = static_cast<std::size_t>(3 - std::clamp(sizeClass, 0, 3));
    const bool clear = look == IconLook::Clear;
    static constexpr std::array<double, 4> kSharp{0.6, 0.7, 0.7, 0.7}, kDiffuse{0.25, 0.3, 0.3, 0.3}, kDark{0.25, 0, 0, 0}, kDarkDistance{9, 8, 8, 9};
    const double sharp = clear ? 1.25 : kSharp[at], diffuse = clear ? 0.5 : kDiffuse[at];
    std::vector<HighlightEntry> out = {{1.0, sharp, 10, 0, 0.75, 100 * kDegree, 0.5, 0.0}, {1.0, diffuse, 44, 0, 1.0, 45 * kDegree, 0.5, 0.0},
                                       {1.0, sharp, 10, 0, 0.75, 100 * kDegree, 0.5, kPi}, {1.0, diffuse, 44, 0, 1.0, 45 * kDegree, 0.5, kPi}};
    if (!clear)   // the clear set's dark ones are not drawn
        for (const double angle : {kPi / 2, -kPi / 2}) out.push_back({0.0, kDark[at], kDarkDistance[at], 0, 0.75, 65 * kDegree, 0.5, angle});
    return out;
}

// An entry of the plate's in the icon's pixels: its lobe's way (y up) and the cosine of its spread.
struct PlateHighlight {
    float grey{}, opacity{}, distance{}, gain{}, toX{}, toY{}, spread{}, bias{};
};
// The outline's white over what is dark under it: 0.15 at no luminance down to none at 0.1. Its black over what is bright is left out while
// the plate's shadow is drawn, which is always here. The ramp's interpolation and the luminance's weights are the grayscale's, not read there.
//@re D IconRendering sub_1CFD76BC0
Pixel Outlined(Pixel d, float share) {
    const float luminance = 0.2126f * d.r + 0.7152f * d.g + 0.0722f * d.b, a = 0.15f * Unit(1.0f - luminance / 0.1f) * share;
    return Over({a, a, a, a}, d);
}

//@own: the entry worked out once for every pixel; one that shows nothing left out by its opacity
PlateHighlight PlacedHighlight(const HighlightEntry& e, double canvas) {
    const double way = std::numbers::pi / 2 + e.angle;
    return {static_cast<float>(e.brightness), static_cast<float>(e.opacity), static_cast<float>(std::max(e.distance * canvas, e.minDistancePixels)), static_cast<float>(e.gain),
            static_cast<float>(std::cos(way)), static_cast<float>(std::sin(way)), static_cast<float>(std::cos(e.spread)), static_cast<float>(1.0 / e.bias - 2.0)};
}

// One of the plate's highlights: its contour stroked twice the distance wide and clipped inside, filled with a lobe about its centre, under a
// mask that falls from the edge inwards.
//@re D IconRendering sub_1CFD34FB0
float PlateHighlightAt(const PlateHighlight& e, float x, float y, float depth) {
    const float stroke = Unit(e.distance - depth + 0.5f);
    if (stroke <= 0.0f) return 0.0f;
    const float length = std::sqrt(x * x + y * y), cosine = length > 0.0f ? (x * e.toX - y * e.toY) / length : 1.0f;
    if (cosine <= e.spread) return 0.0f;
    const float t = (cosine - e.spread) / std::max(1.0f - e.spread, 1e-6f) * (1.0f - e.gain * Unit(depth / e.distance));
    return e.opacity * stroke * t / std::max(1e-6f, e.bias * (1.0f - t) + 1.0f);
}

// The picture fades down the plate by its translucency.
//@re D IconRendering sub_1CFD348B0
float Through(double share, double translucency) {
    const double t = std::clamp(share, 0.0, 1.0) * 16.0, i = std::min(std::floor(t), 15.0);
    const auto stop = [&](double n) {
        const double u = 1.0 - translucency * n / 16.0;
        return u * u * (3.0 - 2.0 * u);
    };
    return static_cast<float>(std::lerp(stop(i), stop(i + 1.0), t - i));
}

} // namespace

// The steps of a finished icon, in their order: the plate's shadow, its ground, then the picture's own shadow, the picture, its shadow over
// it, its highlights, and the plate's highlights.
//@re D IconRendering sub_1CFD6CE14
Image DrawBitmapIcon(const IconStack& stack, IconLook look, double side, double scale, Color tint) {
    const IconGeometry geometry = IconGeometryFor(side);
    const Plate& plate = PlateFor(side, scale, geometry);
    const int pixels = plate.pixels;
    const bool clear = look == IconLook::Clear, grey = clear || look == IconLook::TintedDark;
    const double canvas = geometry.canvasScale * scale;
    const Rect chiclet{geometry.chiclet.x * scale, geometry.chiclet.y * scale, geometry.chiclet.width * scale, geometry.chiclet.height * scale};
    std::array<float, 3> top = stack.top, bottom = stack.bottom;
    // The dark ground is the system's whatever the icon's own; the clear one is a weight.
    if (look == IconLook::Dark) top.fill(31.0f / 255.0f), bottom.fill(15.0f / 255.0f);
    if (look == IconLook::TintedDark) top.fill(0.15f), bottom.fill(0.0f);
    if (clear) top = bottom = {0.0f, 1.0f, 0.0f};
    std::vector<Pixel> picture = Placed(stack.picture, chiclet, stack.scale, stack.radius, pixels);
    const auto greyed = [](std::vector<Pixel>& p) {
        for (Pixel& q : p) q.r = q.g = q.b = 0.2126f * q.r + 0.7152f * q.g + 0.0722f * q.b;
    };
    if (grey) greyed(picture);
    const std::vector<Pixel> glints = stack.glints ? Placed(*stack.glints, chiclet, 1.0, 0.0, pixels) : std::vector<Pixel>{};
    Edges edges;
    if (stack.lighting) {
        const std::vector<Pixel>& lit = stack.glints ? glints : picture;
        std::vector<std::uint8_t> alpha(lit.size());
        std::ranges::transform(lit, alpha.begin(), [](const Pixel& p) { return static_cast<std::uint8_t>(std::lround(p.a * 255.0f)); });
        edges = EdgesOf(alpha, pixels);
    }
    const std::array<LayerHighlight, 5> own = LayerHighlights(geometry.sizeClass);
    std::vector<PlateHighlight> plates;
    float reach = 0.0f;   // how deep the plate's light goes
    for (const HighlightEntry& e : PlateHighlights(look, geometry.sizeClass))
        if (e.opacity > 0.0) plates.push_back(PlacedHighlight(e, canvas)), reach = std::max(reach, plates.back().distance + 0.5f);
    constexpr std::array<double, 4> kOutlines = {0.6667, 0.6667, 1.0, 1.3333};
    const float outline = static_cast<float>(kOutlines[static_cast<std::size_t>(std::clamp(geometry.sizeClass, 0, 3))] * canvas);
    const bool shades = stack.lighting && !stack.glints, chromatic = shades && stack.lighting->chromaticShadow && !grey;
    const double translucency = shades ? stack.lighting->translucency : 0.0;
    const float under = 0.5f * (chromatic ? 0.75f : 0.375f), over = static_cast<float>(std::clamp(translucency / 0.3, 0.0, 1.0)) * (chromatic ? 0.5f : 0.2f);
    const auto light = [&](Pixel d, const LayerHighlight& e, std::size_t i, bool outside) {
        const float share = LayerHighlightAt(e, edges, i, canvas, outside);
        if (share <= 0.0f) return d;
        if (clear) return Lit(d, e.dark ? std::array<float, 3>{} : std::array<float, 3>{1.0f, 1.0f, 1.0f}, share, !e.dark);
        return e.dark ? Recoloured(d, 0.85f, -0.15f, share) : Recoloured(d, 1.0f, 0.2f, share);
    };
    Image out;
    out.width = out.height = pixels;
    out.rgba.resize(plate.coverage.size() * 4);
    for (std::size_t i = 0; i < plate.coverage.size(); ++i) {
        const double x = static_cast<double>(i % static_cast<std::size_t>(pixels)) + 0.5, y = static_cast<double>(i / static_cast<std::size_t>(pixels)) + 0.5;
        const float inside = static_cast<float>(plate.coverage[i]) / 255.0f;
        Pixel d;
        if (inside > 0.0f) {
            const float t = Unit(static_cast<float>((y - chiclet.y - 0.1 * chiclet.height) / (0.8 * chiclet.height)));
            d = {std::lerp(top[0], bottom[0], t), std::lerp(top[1], bottom[1], t), std::lerp(top[2], bottom[2], t), 1.0f};
            const bool first = stack.lighting && stack.lighting->darklightsFirst;
            if (first)
                for (const LayerHighlight& e : own)
                    if (e.dark) d = light(d, e, i, true);
            const Pixel p = picture[i];
            if (p.a > 0.0f) {
                const Pixel shadow = chromatic ? p : Pixel{0.0f, 0.0f, 0.0f, p.a};
                if (shades) d = chromatic && look == IconLook::Dark ? Over(shadow * under, d) : Multiplied(shadow * under, d);
                const Pixel shown = p * Through((y - chiclet.y) / chiclet.height, translucency);
                d = Over(clear ? Pixel{0.85f * shown.r, shown.a, 0.0f, shown.a} : shown, d);
                if (shades && over > 0.0f) d = Multiplied(shadow * (under * over * p.a), d);
            }
            if (stack.lighting)
                for (const LayerHighlight& e : own)
                    if (!e.dark || !first) d = light(d, e, i, false);
            if (const float depth = std::max(plate.edges.depth[i], 0.0f); depth < reach)
                for (const PlateHighlight& e : plates) {
                    const float a = PlateHighlightAt(e, static_cast<float>(x - chiclet.x - chiclet.width / 2.0), static_cast<float>(y - chiclet.y - chiclet.height / 2.0), depth);
                    if (a > 0.0f) d = Lit(d, clear ? std::array<float, 3>{0.0f, 0.0f, 1.0f} : std::array<float, 3>{e.grey, e.grey, e.grey}, a, e.grey >= 0.5f);
                }
            if (!grey)
                if (const float share = Unit(outline - plate.edges.depth[i] + 0.5f); share > 0.0f) d = Outlined(d, share);
            if (clear) d.g = 0.3f * (d.a - d.g);
            if (look == IconLook::TintedDark) {
                const float luma = 0.2126f * d.r + 0.7152f * d.g + 0.0722f * d.b;
                d.r = std::lerp(luma, d.r, tint.a) * tint.r, d.g = std::lerp(luma, d.g, tint.a) * tint.g, d.b = std::lerp(luma, d.b, tint.a) * tint.b;
            }
            d = d * inside;
        }
        if (!grey && d.a < 1.0f) d = Over(d, {0.0f, 0.0f, 0.0f, plate.shadow[i]});
        std::ranges::copy(std::array<float, 4>{d.r, d.g, d.b, d.a}, out.rgba.begin() + static_cast<std::ptrdiff_t>(i * 4));
    }
    return out;
}

} // namespace Glassier::Icon
