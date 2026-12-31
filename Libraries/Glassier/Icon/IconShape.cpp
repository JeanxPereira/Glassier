#include <Glassier/Icon/IconShape.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <limits>

namespace Glassier::Icon {
namespace {

using Rgb = std::array<float, 3>;

//@own: a pixel's colour without its alpha, 0 to 1
Rgb Straight(const std::uint8_t* p) {
    const float a = static_cast<float>(p[3]);
    return a <= 0.0f ? Rgb{} : Rgb{static_cast<float>(p[0]) / a, static_cast<float>(p[1]) / a, static_cast<float>(p[2]) / a};
}

//@own: the length of the difference of two colours
float Apart(const Rgb& a, const Rgb& b) {
    return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
}

//@re D IconServices 0x1975943bc
bool MarginIsClear(const IconBitmap& picture, const IconShape& s) {
    for (int y = 0; y < picture.height; ++y)
        for (int x = 0; x < picture.width; ++x) {
            if (x >= s.x - 1 && x < s.x + s.width + 1 && y >= s.y - 1 && y < s.y + s.height + 1) continue;
            if (picture.At(x, y)[3] >= 253) return false;
        }
    return true;
}

//@re D IconServices 0x1975945b4
bool CentreIsOpaque(const IconBitmap& picture, const IconShape& s) {
    const int left = s.x, top = s.y, right = s.x + s.width, bottom = s.y + s.height, r = s.radius;
    const auto filled = [&](int x0, int x1, int y0, int y1) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x)
                if (picture.At(x, y)[3] <= 235) return false;
        return true;
    };
    const int inLeft = std::max(left + 4, left + r), inRight = std::min(right - 4, right - r);
    const int inTop = std::max(top + 4, top + r), inBottom = std::min(bottom - 4, bottom - r);
    if (r >= 5 && !filled(inLeft, inRight, top + 4, inTop)) return false;
    return filled(left + 4, right - 4, inTop, inBottom) && filled(inLeft, inRight, std::max(inTop, inBottom), bottom - 4);
}

//@re D IconServices 0x197594768
bool CornersAreRound(const IconBitmap& picture, const IconShape& s, int spread) {
    const int r = s.radius;
    for (int j = 0; j < r; ++j)
        for (int i = 0; i < r; ++i) {
            const double d = std::hypot(r - (i + 0.5), r - (j + 0.5));
            const bool within = d < r - 5.25, without = d > r + spread + 1.75;
            if (!within && !without) continue;
            for (const auto& [x, y] : {std::pair{s.x + i, s.y + j}, {s.x + s.width - 1 - i, s.y + j}, {s.x + i, s.y + s.height - 1 - j}, {s.x + s.width - 1 - i, s.y + s.height - 1 - j}}) {
                const int alpha = picture.At(x, y)[3];
                if (within ? alpha <= 235 : alpha > 252) return false;
            }
        }
    return true;
}

} // namespace

//@re D IconServices 0x197593d78
std::optional<IconShape> DetectShape(const IconBitmap& picture, bool opaque) {
    const int n = picture.width;
    if (opaque) return IconShape{0, 0, picture.width, picture.height, 0};
    if (n <= 0 || n != picture.height) return std::nullopt;
    const auto solid = [&](int x, int y) { return picture.At(x, y)[3] >= 253; };
    const auto first = [](int count, auto holds) {
        int i = 0;
        while (i < count && !holds(i)) ++i;
        return i < count ? i : -1;
    };
    const int half = n / 2;
    const int left = first(half, [&](int i) { return solid(i, half); }), right = first(half, [&](int i) { return solid(n - 1 - i, half); });
    const int top = first(half, [&](int i) { return solid(half, i); }), bottom = first(half, [&](int i) { return solid(half, n - 1 - i); });
    if (left < 0 || right < 0 || top < 0 || bottom < 0) return std::nullopt;
    IconShape shape{left, top, n - left - right, n - top - bottom, 0};
    const int small = std::min(shape.width, shape.height), large = std::max(shape.width, shape.height);
    if (static_cast<double>(small) / large < 0.97 && large - small > 2) return std::nullopt;
    const int x1 = shape.x + shape.width - 1, y1 = shape.y + shape.height - 1, reach = small / 2;
    const std::array<int, 4> insets{first(reach, [&](int k) { return solid(shape.x + k, shape.y + k); }), first(reach, [&](int k) { return solid(x1 - k, shape.y + k); }),
                                    first(reach, [&](int k) { return solid(shape.x + k, y1 - k); }), first(reach, [&](int k) { return solid(x1 - k, y1 - k); })};
    const auto [low, high] = std::ranges::minmax(insets);
    if (low < 0) return std::nullopt;
    shape.radius = static_cast<int>(std::min(small / 2.0, high * 3.414213562373095));
    const int spread = static_cast<int>((high - low) * 1.414213562373095);
    if (spread > 7 || !MarginIsClear(picture, shape) || !CentreIsOpaque(picture, shape) || !CornersAreRound(picture, shape, spread)) return std::nullopt;
    return shape;
}

//@re D IconServices 0x1975948b8
double StandardCornerRadius(double width, double height) {
    return 0.26 * std::min(width, height);
}

//@re D IconServices 0x197594920
ShapeCategory CategorizeShape(double width, double height, double radius) {
    const double m = std::min(width, height), standard = StandardCornerRadius(width, height);
    if (m / std::max(width, height) < 0.97 && std::abs(width - height) > 2.0) return ShapeCategory::Oblong;
    if (radius >= 0.48 * m) return ShapeCategory::Circle;
    if (radius == 0.0) return ShapeCategory::Square;
    if (radius > 0.305 * m) return ShapeCategory::RoundLarge;
    if (radius < 0.115 * m) return ShapeCategory::RoundSmall;
    if (radius - standard > 0.002 * m) return ShapeCategory::RoundAboveStandard;
    return standard - radius <= 0.025 * m ? ShapeCategory::Standard : ShapeCategory::RoundBelowStandard;
}

//@own: a part of a picture
IconBitmap Cropped(const IconBitmap& picture, int x, int y, int width, int height) {
    IconBitmap out{width, height, {}};
    out.rgba.reserve(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4);
    for (int j = 0; j < height; ++j) out.rgba.insert(out.rgba.end(), picture.At(x, y + j), picture.At(x, y + j) + static_cast<std::ptrdiff_t>(width) * 4);
    return out;
}

//@re D IconServices 0x1975b6748
IconBitmap Outpainted(const IconBitmap& picture, int radius, int standard) {
    IconBitmap out = picture;
    const int r = std::min({radius, picture.width, picture.height});
    if (r <= 0) return out;
    std::vector<std::uint8_t> level(static_cast<std::size_t>(r) * static_cast<std::size_t>(r));
    for (int corner = 0; corner < 4; ++corner) {
        const bool atRight = (corner & 1) != 0, atBottom = (corner & 2) != 0;
        const int x0 = atRight ? picture.width - r : 0, y0 = atBottom ? picture.height - r : 0;
        const double cx = atRight ? 0.0 : r, cy = atBottom ? 0.0 : r;
        const auto of = [&](int x, int y) -> std::uint8_t& { return level[static_cast<std::size_t>(y) * static_cast<std::size_t>(r) + static_cast<std::size_t>(x)]; };
        for (int y = 0; y < r; ++y)
            for (int x = 0; x < r; ++x) of(x, y) = std::hypot(x + 0.5 - cx, y + 0.5 - cy) >= r - 2 ? 255 : 0;
        for (int now = 1; now <= std::min(r - standard + 3, 254); ++now)
            for (int y = 0; y < r; ++y)
                for (int x = 0; x < r; ++x) {
                    if (of(x, y) != 255) continue;
                    Rgb sum{};
                    float alpha = 0.0f;
                    int count = 0;
                    for (int j = std::max(y - 1, 0); j <= std::min(y + 1, r - 1); ++j)
                        for (int i = std::max(x - 1, 0); i <= std::min(x + 1, r - 1); ++i) {
                            const std::uint8_t* const p = out.At(x0 + i, y0 + j);
                            if (of(i, j) >= now || static_cast<float>(p[3]) / 255.0f < 0.99f) continue;
                            const Rgb c = Straight(p);
                            for (std::size_t k = 0; k < 3; ++k) sum[k] += c[k];
                            alpha += static_cast<float>(p[3]) / 255.0f, ++count;
                        }
                    if (count < 2) continue;
                    const float n = static_cast<float>(count), a = alpha / n;
                    std::uint8_t* const q = out.At(x0 + x, y0 + y);
                    for (std::size_t k = 0; k < 3; ++k) q[k] = static_cast<std::uint8_t>(std::min(sum[k] / n * a * 255.0f, 255.0f));
                    q[3] = static_cast<std::uint8_t>(std::min(a * 255.0f, 255.0f));
                    of(x, y) = static_cast<std::uint8_t>(now);
                }
    }
    return out;
}

//@re D IconServices 0x1975b6b08
std::optional<IconBitmap> WithoutShadow(const IconBitmap& picture) {
    const int w = picture.width, h = picture.height;
    const auto index = [w](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x); };
    // 1: opaque. 2: away from any edge between what is opaque and what is not.
    std::vector<std::uint8_t> flags(static_cast<std::size_t>(w) * static_cast<std::size_t>(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            bool some = false, all = true;
            for (int j = std::max(y - 2, 0); j <= std::min(y + 2, h - 1); ++j)
                for (int i = std::max(x - 2, 0); i <= std::min(x + 2, w - 1); ++i) {
                    if (std::abs(i - x) + std::abs(j - y) > 3) continue;
                    (picture.At(i, j)[3] >= 250 ? some : all) = picture.At(i, j)[3] >= 250;
                }
            flags[index(x, y)] = static_cast<std::uint8_t>((picture.At(x, y)[3] >= 250 ? 1 : 0) | (some && !all ? 0 : 2));
        }
    Rgb shadow{};
    float alphas = 0.0f, most = 0.0f;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            if (flags[index(x, y)] != 2) continue;
            const std::uint8_t* const p = picture.At(x, y);
            const Rgb c{static_cast<float>(p[0]) / 255.0f, static_cast<float>(p[1]) / 255.0f, static_cast<float>(p[2]) / 255.0f};
            const float a = static_cast<float>(p[3]) / 255.0f;
            const auto [low, high] = std::ranges::minmax(c);
            if (!(high < 0.15f) || !(high - low < 5.0f / 255.0f) || !(a < 0.71f)) return std::nullopt;
            for (std::size_t k = 0; k < 3; ++k) shadow[k] += c[k];
            alphas += a, most = std::max(most, a);
        }
    if (alphas <= 0.0f) return std::nullopt;
    for (float& c : shadow) c /= alphas;

    IconBitmap out{w, h, std::vector<std::uint8_t>(picture.rgba.size())};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const std::uint8_t flag = flags[index(x, y)];
            const std::uint8_t* const p = picture.At(x, y);
            std::uint8_t* const q = out.At(x, y);
            if ((flag & 1) != 0) {
                // Seam: the original takes the colour apart and puts it together again, which may lose one level of 255.
                std::copy_n(p, 4, q);
                continue;
            }
            if (flag == 2) continue;
            const Rgb own = Straight(p);
            const float alpha = static_cast<float>(p[3]) / 255.0f;
            int nearest = std::numeric_limits<int>::max(), nearestShadow = nearest, count = 0, shadows = 0;
            Rgb sum{};
            float shadowAlpha = 0.0f;
            bool same = false;
            for (int j = std::max(y - 7, 0); j <= std::min(y + 7, h - 1); ++j)
                for (int i = std::max(x - 7, 0); i <= std::min(x + 7, w - 1); ++i) {
                    const std::uint8_t other = flags[index(i, j)];
                    const int away = std::abs(i - x) + std::abs(j - y);
                    if ((other & 1) != 0 && away <= nearest) {
                        if (away < nearest) nearest = away, count = 0, sum = {}, same = false;
                        const Rgb c = Straight(picture.At(i, j));
                        for (std::size_t k = 0; k < 3; ++k) sum[k] += c[k];
                        ++count, same = same || Apart(c, own) < 2.0f / 255.0f;
                    } else if (other == 2 && away <= nearestShadow) {
                        if (away < nearestShadow) nearestShadow = away, shadows = 0, shadowAlpha = 0.0f;
                        shadowAlpha += static_cast<float>(picture.At(i, j)[3]) / 255.0f, ++shadows;
                    }
                }
            if (count == 0) return std::nullopt;
            Rgb face = own;
            if (!same)
                for (std::size_t k = 0; k < 3; ++k) face[k] = sum[k] / static_cast<float>(count);
            float under = 0.0f;
            if (Apart(face, shadow) < 1e-6f) {
                under = shadows > 0 ? shadowAlpha / static_cast<float>(shadows) : most;
            } else {
                float along = 0.0f, length = 0.0f;
                for (std::size_t k = 0; k < 3; ++k) {
                    const float c = own[k] * alpha, a = c - face[k] * alpha, b = c - face[k] + shadow[k] - shadow[k] * alpha;
                    along += a * b, length += b * b;
                }
                under = std::min(std::max(length > 0.0f ? along / length : 0.0f, 0.0f), std::min(most, alpha));
            }
            const float left = (alpha - under) / (1.0f - under);
            // As the store narrows it: the low byte of the whole number.
            for (std::size_t k = 0; k < 3; ++k) q[k] = static_cast<std::uint8_t>(static_cast<int>(255.0f * face[k] * left));
            q[3] = static_cast<std::uint8_t>(static_cast<int>(255.0f * left));
        }
    return out;
}

} // namespace Glassier::Icon
