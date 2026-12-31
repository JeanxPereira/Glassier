#include <Glassier/Icon/IconSegmentation.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <utility>
#include <vector>

namespace Glassier::Icon {
namespace {

struct Vec {
    float x{}, y{}, z{};
    bool operator==(const Vec&) const = default;
};
//@own: arithmetic of three floats
Vec operator+(Vec a, Vec b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
//@own: arithmetic of three floats
Vec operator-(Vec a, Vec b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
//@own: arithmetic of three floats
Vec operator*(Vec a, float k) { return {a.x * k, a.y * k, a.z * k}; }
//@own: arithmetic of three floats
float Dot(Vec a, Vec b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
//@own: arithmetic of three floats
Vec Cross(Vec a, Vec b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
//@own: arithmetic of three floats
float Length(Vec a) { return std::sqrt(Dot(a, a)); }
//@own: a quotient held to 0..1, 0 when there is nothing to divide by
float Ratio(float a, float b) { return b == 0.0f ? 0.0f : std::min(std::max(a / b, 0.0f), 1.0f); }

constexpr Vec kWhite{1.0f, 1.0f, 1.0f};
constexpr float kFar = std::numeric_limits<float>::max();
constexpr float kByte = 1.0f / 255.0f;

enum Flag : std::uint8_t { kFace = 0x01, kEven = 0x02, kMore = 0x04, kExtra = 0x08, kPlain = 0x10, kShade = 0x20, kFalling = 0x40, kOutside = 0x80 };

struct Picture {
    int w{}, h{};
    std::vector<Vec> colour;            // without its alpha
    std::vector<float> alpha;
    std::vector<std::uint8_t> solid;    // almost opaque
    std::size_t At(int x, int y) const { return static_cast<std::size_t>(y) * static_cast<std::size_t>(w) + static_cast<std::size_t>(x); }
    int Count() const { return w * h; }
};
using Flags = std::vector<std::uint8_t>;

//@re D IconServices ISSegmentationSamples_readAlmostOpaqueSample
Picture Read(const IconBitmap& icon) {
    Picture p{icon.width, icon.height, {}, {}, {}};
    const std::size_t n = static_cast<std::size_t>(icon.width) * static_cast<std::size_t>(icon.height);
    p.colour.resize(n), p.alpha.resize(n), p.solid.resize(n);
    for (std::size_t i = 0; i < n; ++i) {
        const std::uint8_t* const b = icon.rgba.data() + i * 4;
        const float a = static_cast<float>(b[3]);
        p.alpha[i] = a / 255.0f, p.solid[i] = b[3] >= 253;
        if (b[3] != 0) p.colour[i] = {static_cast<float>(b[0]) / a, static_cast<float>(b[1]) / a, static_cast<float>(b[2]) / a};
    }
    return p;
}

//@own: each pixel no farther than `reach` in x and y, within the picture
template <class Do>
void Around(const Picture& p, int x, int y, int reach, Do what) {
    for (int j = std::max(y - reach, 0); j <= std::min(y + reach, p.h - 1); ++j)
        for (int i = std::max(x - reach, 0); i <= std::min(x + reach, p.w - 1); ++i) what(i, j, p.At(i, j));
}

//@re D IconServices clampedProject
Vec Projected(Vec u, Vec a, Vec b) { return a + (b - a) * Ratio(Dot(u - a, b - a), Dot(b - a, b - a)); }

struct Random {
    std::uint32_t state;
};
//@re D IconServices rand_r
std::uint32_t Next(Random& r) {
    r.state = static_cast<std::uint32_t>(static_cast<std::uint64_t>(r.state) * 16807u % 2147483647u);
    return r.state;
}
//@re D IconServices 0x1975c386c
int NextIn(Random& r, int a, int b) { return a + static_cast<int>(static_cast<float>(Next(r)) / 2147483648.0f * static_cast<float>(b - a)); }
//@re D IconServices 0x1975c37b4
float NextNormal(Random& r) {
    const auto draw = [&r] { return static_cast<float>(static_cast<double>(static_cast<float>(Next(r))) * 2.0 / 2147483647.0 - 1.0); };
    for (;;) {
        const float u = draw(), v = draw(), s = v * v + u * u;
        if (s > 0.0f && s < 1.0f) return std::sqrt(std::log(s) * -2.0f / s) * u;
    }
}

struct Matrix {
    std::array<Vec, 3> c{Vec{1, 0, 0}, Vec{0, 1, 0}, Vec{0, 0, 1}};
    bool operator==(const Matrix&) const = default;
};
//@own: a matrix of three columns by a vector
Vec operator*(const Matrix& m, Vec v) { return m.c[0] * v.x + m.c[1] * v.y + m.c[2] * v.z; }
//@own: a determinant
float Determinant(const Matrix& m) { return Dot(m.c[0], Cross(m.c[1], m.c[2])); }
// Seam: the rounding of the system's own inverse is not read.
//@own: the inverse of a symmetric matrix
Matrix Inverse(const Matrix& m) {
    const float d = 1.0f / Determinant(m);
    return {{Cross(m.c[1], m.c[2]) * d, Cross(m.c[2], m.c[0]) * d, Cross(m.c[0], m.c[1]) * d}};
}

struct Cluster {
    Vec mean;
    Matrix covariance, inverse;
    float weight{};
    bool operator==(const Cluster&) const = default;
};

//@re D IconServices 0x1975c39c0
std::vector<Cluster> Mixture(const std::vector<Vec>& samples) {
    constexpr std::size_t kClusters = 10;
    Random random{10};
    std::vector<Cluster> clusters(kClusters);
    const auto unit = [&random] { return static_cast<float>(Next(random)) / 2147483648.0f; };
    for (Cluster& c : clusters) c.mean.x = unit(), c.mean.y = unit(), c.mean.z = unit(), c.weight = 1.0f / static_cast<float>(kClusters);
    std::vector<std::array<float, kClusters>> shares(samples.size());
    for (int step = 0; step < 50; ++step) {
        std::array<float, kClusters> norms{};
        for (std::size_t k = 0; k < kClusters; ++k) norms[k] = clusters[k].weight * (1.0f / std::sqrt(std::max(Determinant(clusters[k].covariance), 1e-20f) * 0.25801226f));
        for (std::size_t i = 0; i < samples.size(); ++i) {
            float sum = 0.0f;
            for (std::size_t k = 0; k < kClusters; ++k) {
                const Vec d = samples[i] - clusters[k].mean;
                shares[i][k] = norms[k] * std::exp(-0.5f * std::max(Dot(d, clusters[k].inverse * d), 0.0f));
                sum += shares[i][k];
            }
            if (sum != 0.0f)
                for (float& share : shares[i]) share /= sum;
        }
        bool still = true;
        for (std::size_t k = 0; k < kClusters; ++k) {
            Cluster next;
            float all = 0.0f;
            for (std::size_t i = 0; i < samples.size(); ++i) all += shares[i][k], next.mean = next.mean + samples[i] * shares[i][k];
            if (all == 0.0f) {
                clusters[k] = Cluster{};
                continue;
            }
            next.mean = next.mean * (1.0f / all);
            Matrix sum{{Vec{}, Vec{}, Vec{}}};
            for (std::size_t i = 0; i < samples.size(); ++i) {
                const Vec d = samples[i] - next.mean, e = d * shares[i][k];
                sum.c[0] = sum.c[0] + d * e.x, sum.c[1] = sum.c[1] + d * e.y, sum.c[2] = sum.c[2] + d * e.z;
            }
            for (Vec& column : sum.c) column = column * (1.0f / all);
            sum.c[0].x += 1.005e-6f, sum.c[1].y += 1.005e-6f, sum.c[2].z += 1.005e-6f;
            next.covariance = sum, next.inverse = Inverse(sum), next.weight = all / static_cast<float>(samples.size());
            still = still && next == clusters[k];
            clusters[k] = next;
        }
        if (still) break;
    }
    return clusters;
}

//@re D IconServices 0x1975c3548
double Bhattacharyya(const Cluster& a, const Cluster& b) {
    Matrix s;
    for (std::size_t k = 0; k < 3; ++k) s.c[k] = (a.covariance.c[k] + b.covariance.c[k]) * 0.5f;
    const Vec d = a.mean - b.mean;
    const float q = std::max(Dot(d, Inverse(s) * d), 0.0f);
    return std::max(0.0, static_cast<double>(std::log(Determinant(s) / std::sqrt(Determinant(a.covariance) * Determinant(b.covariance)))) * 0.5 + static_cast<double>(q) * 0.125);
}

// The original's table of 4001: each entry this rounded to six decimals, the last one 1.
//@re D IconServices 0x19760e770
const std::vector<float>& ChiSquareTable() {
    static const std::vector<float> table = [] {
        std::vector<float> t(4001, 1.0f);
        for (std::size_t i = 0; i < 4000; ++i) {
            const double x = static_cast<double>(i) / 200.0;
            t[i] = static_cast<float>(std::round((std::erf(std::sqrt(x / 2.0)) - std::sqrt(2.0 * x / std::numbers::pi) * std::exp(-x / 2.0)) * 1e6) / 1e6);
        }
        return t;
    }();
    return table;
}

// What is not the ground, 255 or 0: by the colour of the border when it is flat, else by the mixture of colours along it.
//@re D IconServices 0x1975ba35c
std::optional<Flags> MaskOf(const IconBitmap& icon, const Picture& p, bool strict) {
    const int w = p.w, h = p.h, wide = 2;
    if (w < 8 || h < 8) return std::nullopt;
    int r = 2, m = 0;
    {
        const std::array<std::pair<int, int>, 12> outer{{{w / 3, 1}, {w / 2, 1}, {4 * w / 6, 1}, {1, h / 3}, {1, h / 2}, {1, 4 * h / 6}, {w - 2, h / 3}, {w - 2, h / 2}, {w - 2, 4 * h / 6}, {w / 3, h - 2}, {w / 2, h - 2}, {4 * w / 6, h - 2}}};
        std::vector<std::pair<int, int>> inner;
        for (const int y : {h / 12, h / 10, h - 1 - h / 12, h - 1 - h / 10})
            for (const int x : {w / 3, 2 * w / 3}) inner.emplace_back(x, y);
        for (const int x : {w / 12, w / 10, w - 1 - w / 12, w - 1 - w / 10})
            for (const int y : {h / 3, 2 * h / 3}) inner.emplace_back(x, y);
        const int cx = static_cast<int>(w / 8.5), cy = static_cast<int>(h / 8.5), dx = static_cast<int>(w - 1 - w / 8.5), dy = static_cast<int>(h - 1 - h / 8.5);
        inner.insert(inner.end(), {{cx, cy}, {dx, cy}, {cx, dy}, {dx, dy}});
        bool all = true;
        const auto spread = [&](const auto& points, Vec& mean) {
            for (const auto& [x, y] : points) all = all && p.solid[p.At(x, y)] != 0, mean = mean + p.colour[p.At(x, y)];
            mean = mean * (1.0f / static_cast<float>(points.size()));
            float sum = 0.0f;
            for (const auto& [x, y] : points) sum += Dot(p.colour[p.At(x, y)] - mean, p.colour[p.At(x, y)] - mean);
            return sum / static_cast<float>(points.size());
        };
        Vec a, b;
        const float va = spread(outer, a), vb = spread(inner, b);
        if (all && Length(a - b) > 50.0f * kByte && va <= kByte && vb <= kByte) r = m = w / 12;
    }
    Flags mask(p.alpha.size());

    const auto bytes = [&](int x, int y) { return icon.At(x, y); };
    if (p.solid[p.At(r, r)] != 0) {
        const std::uint8_t* const ref = bytes(r, r);
        const auto flat = [&](int x0, int x1, int y0, int y1) {
            for (int y = y0; y < y1; ++y)
                for (int x = x0; x < x1; ++x)
                    if (p.solid[p.At(x, y)] != 0 && !std::equal(ref, ref + 3, bytes(x, y))) return false;
            return true;
        };
        if (flat(m, w - 1 - m, r, r + wide) && flat(w - 1 - r - wide, w - 1 - r, m, h - 1 - m) && flat(m, w - 1 - m, h - 1 - r - wide, h - 1 - r) && flat(r, r + wide, m, h - 1 - m)) {
            const Vec ground{static_cast<float>(ref[0]), static_cast<float>(ref[1]), static_cast<float>(ref[2])};
            const float light = (ground.x + ground.y + ground.z) / 255.0f / 3.0f;
            const float limit = strict ? 7.41f - 1.0999999f * light : 139.523f - 36.999992f * light;
            for (std::size_t i = 0; i < mask.size(); ++i) mask[i] = p.alpha[i] > 0.0f && p.alpha[i] * Length(p.colour[i] * 255.0f - ground) > limit ? 255 : 0;
            return mask;
        }
    }

    Random random{10};
    std::vector<Vec> samples;
    samples.reserve(1400);
    const float noise = (strict ? 4.0f : 45.0f) * kByte;
    const std::array<std::array<int, 4>, 4> sides{{{m, w - m, r, r + wide}, {w - r - wide, w - r, m, h - m}, {m, w - m, h - r - wide, h - r}, {r, r + wide, m, h - m}}};
    for (const auto& side : sides)
        for (int attempt = 0; attempt < 350; ++attempt) {
            const int x = NextIn(random, side[0], side[1]), y = NextIn(random, side[2], side[3]);
            const std::size_t at = p.At(x, y);
            if (p.solid[at] == 0) continue;
            const Vec c = p.colour[at];
            const float u = static_cast<float>(Next(random)) / 2147483648.0f;
            if (!(u <= 1.0f - 0.47619045f * Dot(c, {0.2126f, 0.7152f, 0.0722f}))) continue;
            int alike = 0;
            Around(p, x, y, 1, [&](int, int, std::size_t i) { alike += p.solid[i] != 0 && Length(c - p.colour[i]) <= 11.0f * kByte; });
            if (alike < 6) continue;
            Vec shake;
            shake.x = NextNormal(random), shake.y = NextNormal(random), shake.z = NextNormal(random);
            samples.push_back(c + shake * noise);
        }
    if (samples.empty()) return std::nullopt;
    const std::vector<Cluster> clusters = Mixture(samples);
    const Vec ground = std::ranges::max_element(clusters, {}, &Cluster::weight)->mean;
    std::vector<std::size_t> taken;
    std::vector<std::uint8_t> isTaken(clusters.size());
    for (std::size_t k = 0; k < clusters.size(); ++k) {
        const Vec u = clusters[k].mean;
        const auto along = [&](Vec end) {
            const Vec at = Projected(u, ground, end);
            return Length(u - at) < 5.0f * kByte && 0.19f * Length(ground - end) > Length(ground - at);
        };
        if (along(kWhite) || along({})) taken.push_back(k), isTaken[k] = 1;
    }
    for (std::vector<std::size_t> work = taken; !work.empty();) {
        const std::size_t i = work.back();
        work.pop_back();
        for (std::size_t j = 0; j < clusters.size(); ++j)
            if (isTaken[j] == 0 && Bhattacharyya(clusters[i], clusters[j]) <= 1.0) isTaken[j] = 1, taken.push_back(j), work.push_back(j);
    }
    const std::vector<float>& table = ChiSquareTable();
    const int threshold = strict ? 2 : 140;
    for (std::size_t i = 0; i < mask.size(); ++i) {
        float part = 1.0f;
        for (const std::size_t k : taken) {
            const Vec d = p.colour[i] - clusters[k].mean;
            part *= table[static_cast<std::size_t>(std::clamp(Dot(d, clusters[k].inverse * d) * 200.0f, 0.0f, 4000.0f))];
        }
        mask[i] = static_cast<int>(p.alpha[i] * (part * 255.0f)) > threshold ? 255 : 0;
    }
    int above = 0, below = 0;
    const auto count = [&](int x0, int x1, int y0, int y1) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) ++(mask[p.At(x, y)] != 0 ? above : below);
    };
    count(0, w, r, r + wide), count(0, w, h - r - wide, h - r), count(r, r + wide, 0, h), count(w - r - wide, w - r, 0, h);
    return above <= below ? std::optional(std::move(mask)) : std::nullopt;
}

//@re D IconServices 0x19759e154
Flags FlagsOf(const Picture& p, const Flags& mask) {
    Flags f(mask.size());
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const std::size_t at = p.At(x, y);
            int size = 0, set = 0, alike = 0;
            Around(p, x, y, 1, [&](int, int, std::size_t i) {
                ++size, set += mask[i] != 0;
                alike += p.solid[at] != 0 && p.solid[i] != 0 && Length(p.colour[i] - p.colour[at]) <= 10.0f * kByte;
            });
            const bool face = mask[at] != 0 || set >= size - 1;
            f[at] = static_cast<std::uint8_t>((face ? kFace : 0) | (!face || alike > 5 ? kPlain : 0));
        }
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const std::size_t at = p.At(x, y);
            bool even = true;
            Around(p, x, y, 1, [&](int, int, std::size_t i) { even = even && ((f[i] ^ f[at]) & kFace) == 0; });
            if (even) f[at] |= kEven;
        }
    return f;
}

//@re D IconServices 0x19759e7b0
bool IsStriped(const Picture& p, const Flags& f) {
    for (int n = 11; n <= 17; ++n)
        for (const bool rows : {true, false}) {
            int total = 0, plus = 0, minus = 0;
            for (int j = 0; j < n; ++j) {
                int set = 0;
                for (int i = 0; i < n; ++i) {
                    const int u = rows ? i : j, v = rows ? j : i;
                    set += (f[p.At(static_cast<int>((u + 0.5) * p.w / n), static_cast<int>((v + 0.5) * p.h / n))] & kFace) != 0;
                }
                const int sum = (j % 2 != 0 ? 1 : -1) * (2 * set - n);
                total += sum, plus += sum == n, minus += sum == -n;
            }
            const int most = n * n / 2, half = n / 2;
            if ((total >= most && plus >= half && minus == 0) || (total <= -most && minus >= half && plus == 0)) return true;
        }
    return false;
}

struct Spread {
    Vec mean;
    float trace{};
};
//@own: the mean of some colours and the sum of their variances
Spread SpreadOf(const std::vector<Vec>& samples) {
    Spread s;
    const float n = static_cast<float>(samples.size());
    for (const Vec& c : samples) s.mean = s.mean + c;
    s.mean = s.mean * (1.0f / n);
    for (const Vec& c : samples) s.trace += Dot(c - s.mean, c - s.mean);
    s.trace /= n;
    return s;
}
constexpr double kManyColours = 0.0004;

//@re D IconServices 0x19758f58c
void FlagMore(const Picture& p, Flags& f) {
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            bool all = true;
            Around(p, x, y, 1, [&](int, int, std::size_t i) { all = all && (f[i] & kEven) != 0; });
            if (all) f[p.At(x, y)] |= kMore;
        }
}
//@re D IconServices 0x19758f7f8
void FlagExtra(const Picture& p, Flags& f) {
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            bool all = true;
            Around(p, x, y, 2, [&](int i, int j, std::size_t at) { all = all && (std::abs(i - x) + std::abs(j - y) > 2 || (f[at] & kEven) != 0); });
            if (all) f[p.At(x, y)] |= kExtra;
        }
}
//@re D IconServices 0x1975a2fe4
Vec EdgeMean(const Picture& p, const Flags& f, bool face) {
    Vec sum;
    int n = 0;
    for (std::size_t i = 0; i < f.size(); ++i)
        if (p.solid[i] != 0 && (f[i] & (kEven | kMore)) == kEven && ((f[i] & kFace) != 0) == face) sum = sum + p.colour[i], ++n;
    return n > 0 ? sum * (1.0f / static_cast<float>(n)) : sum;
}
//@re D IconServices 0x19758ffb8
void FlagOutside(const Picture& p, Flags& f) {
    for (std::uint8_t& b : f) b &= static_cast<std::uint8_t>(~kOutside);
    const int w = p.w, h = p.h;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            if ((x == 0 || y == 0 || x == w - 1 || y == h - 1) && (f[p.At(x, y)] & kFace) == 0) f[p.At(x, y)] |= kOutside;
    const auto visit = [&](int x, int y) {
        if ((f[p.At(x, y)] & kFace) != 0) return;
        bool any = false;
        Around(p, x, y, 1, [&](int, int, std::size_t i) { any = any || (f[i] & kOutside) != 0; });
        if (any) f[p.At(x, y)] |= kOutside;
    };
    for (int lo = 1, hx = w - 2, hy = h - 2; lo < hx && lo < hy; ++lo, --hx, --hy) {
        for (int x = lo; x <= hx; ++x) visit(x, lo), visit(x, hy);
        for (int x = hx; x >= lo; --x) visit(x, lo), visit(x, hy);
        for (int y = lo; y <= hy; ++y) visit(lo, y), visit(hx, y);
        for (int y = hy; y >= lo; --y) visit(lo, y), visit(hx, y);
    }
}
// White within the symbol beside something dark and then a colour: an eye, whose white is no ground.
//@re D IconServices 0x1975a4eb8
bool IsEye(const Picture& p, const Flags& f, int x, int y) {
    const std::size_t at = p.At(x, y);
    if (p.solid[at] == 0 || !(Length(p.colour[at] - kWhite) < 70.0f * kByte)) return false;
    bool outside = false;
    Around(p, x, y, 3, [&](int, int, std::size_t i) { outside = outside || (f[i] & kOutside) != 0; });
    if (outside) return false;
    bool coloured = false;
    const auto walk = [&](int step, int end) {
        int dark = 0;
        for (int i = x; step > 0 ? i <= end : i >= end; i += step) {
            const std::size_t k = p.At(i, y);
            if (p.solid[k] == 0) continue;
            const Vec c = p.colour[k];
            if (Length(c) < 90.0f * kByte) {
                ++dark;
                continue;
            }
            const bool offGrey = Length(c - Projected(c, {}, kWhite)) > 50.0f * kByte;
            if (dark == 0) {
                if (offGrey) break;
                continue;
            }
            if (Length(c - kWhite) < 70.0f * kByte) break;
            if (offGrey) {
                coloured = true;
                break;
            }
        }
        return dark;
    };
    const int least = p.Count() / 100000, left = walk(-1, std::max(x - p.w / 20, 0)), right = walk(1, std::min(x + p.w / 20, p.w - 1));
    return coloured && left > least && right > least;
}

struct Mix {
    float t{}, alpha{};
};
// How `d` is made of `a` and `b`: alpha (a + t (b - a)).
//@re D IconServices 0x1975a5378
Mix MixOf(Vec d, Vec a, Vec b) {
    const float la = Length(a), lb = Length(b), ld = Length(d);
    if (ld < 1e-5f * la && ld < 1e-5f * lb) return {};
    const Vec e = b - a;
    const float ee = Dot(e, e);
    if (Dot(a, b) > 0.9992f * la * lb) return {ee > 0.0f ? Dot(d - a, e) / ee : 0.0f, 1.0f};
    const float aa = Dot(a, a), ae = Dot(a, e), whole = aa * ee - ae * ae;
    if (!(whole >= 1e-6f)) return {ee > 0.0f ? Dot(d - a, e) / ee : 0.0f, 1.0f};
    const float alpha = (Dot(d, a) * ee - Dot(d, e) * ae) / whole, beta = (Dot(d, e) * aa - Dot(d, a) * ae) / whole;
    return {alpha != 0.0f ? beta / alpha : 0.0f, alpha};
}

//@own: a colour at a coverage, in the bytes of the symbol
void Store(IconBitmap& out, std::size_t at, Vec colour, float t) {
    std::uint8_t* const q = out.rgba.data() + at * 4;
    q[0] = static_cast<std::uint8_t>(t * (255.0f * colour.x)), q[1] = static_cast<std::uint8_t>(t * (255.0f * colour.y)), q[2] = static_cast<std::uint8_t>(t * (255.0f * colour.z));
    q[3] = static_cast<std::uint8_t>(t * 255.0f);
}
//@own: a clear bitmap of the picture's size
IconBitmap Blank(const Picture& p) { return {p.w, p.h, std::vector<std::uint8_t>(p.alpha.size() * 4)}; }

//@re D IconServices 0x1975a14a0
std::optional<IconBitmap> SymbolOfColours(const Picture& p, Flags& f, const std::vector<Vec>& colours, Vec bg) {
    const std::size_t n = colours.size();
    const bool eyes = n >= 3 && Length(bg - kWhite) < 30.0f * kByte;
    if (eyes) FlagOutside(p, f);
    std::vector<Vec> away(n);
    std::vector<std::size_t> farthest(n);
    std::vector<std::uint8_t> shared(n);
    for (std::size_t i = 0; i < n; ++i) away[i] = colours[i] - bg;
    for (std::size_t i = 0; i < n; ++i) {
        float most = -1.0f;
        for (std::size_t j = 0; j < n; ++j)
            if (const float l = Length(away[j]); Dot(away[i], away[j]) > 0.9f * Length(away[i]) * l && l > most) most = l, farthest[i] = j;
    }
    bool anyShared = false;
    for (std::size_t i = 0; i < n; ++i)
        for (std::size_t j = 0; j < n; ++j)
            if (i != j && farthest[i] == farthest[j]) shared[i] = 1, anyShared = true;

    IconBitmap out = Blank(p);
    std::vector<int> near(n), wider(n);
    const auto histogram = [&](int x, int y, int reach, std::vector<int>& counts) {
        std::ranges::fill(counts, 0);
        Around(p, x, y, reach, [&](int, int, std::size_t i) {
            if (p.solid[i] == 0 || (f[i] & (kFace | kEven)) != (kFace | kEven)) return;
            float least = kFar;
            std::size_t which = 0;
            for (std::size_t k = 0; k < n; ++k)
                if (const float d = Length(p.colour[i] - colours[k]); d < least) least = d, which = k;
            if (least <= 10.0f * kByte) ++counts[which];
        });
    };
    const int margin = p.w / 60;
    int strays = 0;
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const std::size_t at = p.At(x, y);
            if (eyes && IsEye(p, f, x, y)) return std::nullopt;
            if (p.solid[at] == 0) continue;
            const Vec c = p.colour[at];
            const float d = Length(c - bg);
            if (d < 2.0f * kByte || (d < 5.5f * kByte && p.alpha[at] < 1.0f)) continue;
            Vec face = colours[0];
            float err = kFar;
            const auto lone = [&](std::size_t i) { return Length(c - Projected(c, bg, colours[i])); };
            if (n == 1) {
                err = lone(0);
            } else {
                if (d * d >= 0.27f && std::ranges::all_of(colours, [&](Vec k) { return Dot(c - k, c - k) >= 0.27f; })) {
                    int sure = 0, same = 0;
                    Around(p, x, y, 1, [&](int, int, std::size_t i) { sure += p.solid[i] != 0 && (f[i] & (kFace | kExtra)) == (kFace | kExtra), same += p.colour[i] == c; });
                    if (sure >= 8 && same == sure) return std::nullopt;
                }
                const bool sure = !anyShared || (f[at] & (kFace | kExtra)) == (kFace | kExtra);
                histogram(x, y, 2, near);
                struct Fit {
                    float opaque = kFar, mixed = kFar;
                    Vec opaqueFace, mixedFace;
                };
                const auto take = [](Fit& fit, float opaque, float mixed, Vec with) {
                    if (opaque < fit.opaque) fit.opaque = opaque, fit.opaqueFace = with;
                    if (mixed < fit.mixed) fit.mixed = mixed, fit.mixedFace = with;
                };
                const auto pairs = [&](bool all) {
                    Fit fit;
                    for (std::size_t i = 0; i < n; ++i)
                        for (std::size_t j = i + 1; j < n; ++j) {
                            if (!all && (near[i] == 0 || near[j] == 0)) continue;
                            const Mix mix = MixOf(c - bg, away[i], away[j]);
                            const Vec q = colours[i] + (colours[j] - colours[i]) * std::clamp(mix.t, 0.0f, 1.0f);
                            take(fit, Length(c - q), Length(c - (bg + (q - bg) * std::clamp(mix.alpha, 0.0f, 1.0f))), q);
                        }
                    return fit;
                };
                const auto choose = [&](const Fit& fit) {
                    if (fit.opaque == kFar || fit.mixed == kFar) return;
                    const bool opaque = fit.opaque <= 35.0f * kByte;
                    if (const float e = opaque ? fit.opaque : fit.mixed; e < err) err = e, face = opaque ? fit.opaqueFace : fit.mixedFace;
                };
                Fit fit = pairs(false);
                if (fit.opaque == kFar && fit.mixed == kFar)
                    for (std::size_t i = 0; i < n; ++i)
                        if (near[i] != 0) take(fit, Length(c - colours[i]), lone(i), colours[i]);
                choose(fit);
                if (!anyShared && err > 10.0f * kByte)
                    for (std::size_t i = 0; i < n; ++i)
                        if (const float e = lone(i); e < err) err = e, face = colours[i];
                if (err > 10.0f * kByte && sure) choose(pairs(true));
                if (err > 10.0f * kByte && !sure) {
                    std::size_t v = 0;
                    for (std::size_t i = 1; i < n; ++i)
                        if (lone(i) < lone(v)) v = i;
                    if (shared[v] != 0) {
                        histogram(x, y, 3, wider);
                        const std::size_t group = farthest[v];
                        for (std::size_t i = 0; i < n; ++i)
                            if (farthest[i] == group && wider[i] > wider[v]) v = i;
                    }
                    if (const float e = lone(v); e < err) err = e, face = colours[v];
                }
            }
            if (static_cast<double>(err) > 0.235 && x >= margin && x < p.w - margin && y >= margin && y < p.h - margin) ++strays;
            Store(out, at, face, Ratio(Dot(c - bg, face - bg), Dot(face - bg, face - bg)));
        }
    return strays > p.Count() / 2500 ? std::nullopt : std::optional(std::move(out));
}

//@re D IconServices 0x1975c4830
std::pair<float, float> SaturationAndValue(Vec c) {
    const float high = std::max({c.x, c.y, c.z}), low = std::min({c.x, c.y, c.z});
    return {(high - low) / (high + 1e-4f), high};
}
//@own: a colour of three floats as the public header has it
std::array<float, 3> Plain(Vec c) { return {c.x, c.y, c.z}; }
//@own: how sharply the colour bends at a pixel, along x and y
float Bend(const Picture& p, int x, int y) {
    const Vec c = p.colour[p.At(x, y)] * 2.0f, u = p.colour[p.At(x - 1, y)] + p.colour[p.At(x + 1, y)] - c, v = p.colour[p.At(x, y - 1)] + p.colour[p.At(x, y + 1)] - c;
    return (Dot(u, u) + Dot(v, v)) * 0.25f;
}
//@own: whether a pixel and the four beside it all hold
template <class Holds>
bool Crosswise(const Picture& p, int x, int y, Holds holds) {
    return holds(p.At(x, y)) && holds(p.At(x - 1, y)) && holds(p.At(x + 1, y)) && holds(p.At(x, y - 1)) && holds(p.At(x, y + 1));
}
constexpr float kBent = 0.002745098f;

// One colour on a ground that changes.
//@re D IconServices 0x19759ee54
std::optional<SegmentedIcon> OnGradient(const Picture& p, Flags& f, Vec fg, const std::vector<Vec>& grounds, Vec bg) {
    FlagExtra(p, f);
    const int w = p.w, h = p.h;
    const auto ground = [&](std::size_t i) { return p.solid[i] != 0 && (f[i] & (kFace | kExtra)) == kExtra; };
    std::array<Vec, 4> corners;   // TL, TR, BL, BR
    bool bilinear = true;
    for (std::size_t k = 0; k < 4 && bilinear; ++k) {
        const int y = k < 2 ? 0 : h - 1;
        std::size_t at = p.At(k % 2 == 0 ? 0 : w - 1, y);
        if (p.solid[at] == 0) at = p.At(w / 2, y);
        bilinear = p.solid[at] != 0 && (f[at] & (kFace | kEven)) == kEven;
        corners[k] = p.colour[at];
    }
    for (int y = 0, off = 0; y < h && bilinear; ++y) {
        const float v = static_cast<float>(y) / static_cast<float>(h - 1);
        for (int x = 0; x < w; ++x) {
            const std::size_t at = p.At(x, y);
            if (!ground(at)) continue;
            const float u = static_cast<float>(x) / static_cast<float>(w - 1);
            const Vec top = corners[0] + (corners[1] - corners[0]) * u, bottom = corners[2] + (corners[3] - corners[2]) * u;
            off += Length(p.colour[at] - (top + (bottom - top) * v)) > 0.20392157f;
        }
        bilinear = off <= 60;
    }
    if (const auto [s, v] = SaturationAndValue(fg); s >= 0.5f && v >= 0.5f) return std::nullopt;
    float tolerance = kFar;
    for (const Vec& c : grounds) tolerance = std::min(tolerance, Length(fg - c));
    if (tolerance < 0.14509805f) return std::nullopt;
    if (!bilinear)
        for (const int x : {2, w - 3}) {
            const Vec* before = nullptr;
            for (int y = w / 10; y < h - w / 10; ++y) {
                const std::size_t at = p.At(x, y);
                if (!ground(at)) continue;
                if (before != nullptr && Dot(p.colour[at] - *before, p.colour[at] - *before) > 0.0784f) return std::nullopt;
                before = &p.colour[at];
            }
        }
    int bent = 0;
    const int m = std::min(w, h) / 10;
    for (int y = 2; y < h - 2; ++y)
        for (int x = 2; x < w - 2; ++x) {
            if (!Crosswise(p, x, y, ground)) continue;
            bent += Bend(p, x, y) > kBent;
            if (x < m || x >= w - m || y < m || y >= h - m) continue;
            const Vec c = p.colour[p.At(x, y)];
            for (const std::size_t i : {p.At(x - 1, y), p.At(x + 1, y), p.At(x, y - 1), p.At(x, y + 1)})
                if (Dot(p.colour[i] - c, p.colour[i] - c) > 0.2025f) return std::nullopt;
        }
    if (bent > p.Count() / 2000) return std::nullopt;
    SegmentedIcon icon;
    icon.symbol = Blank(p);
    for (std::size_t i = 0; i < f.size(); ++i)
        if (p.solid[i] != 0) Store(icon.symbol, i, fg, 1.0f - Ratio(Length(p.colour[i] - fg), tolerance));
    FlagMore(p, f);
    icon.face.colour = icon.face.edge = Plain(fg);
    icon.ground.kind = bilinear ? SegmentedPaint::Kind::Bilinear : SegmentedPaint::Kind::Complex;
    icon.ground.colour = Plain(bilinear ? (corners[0] + corners[1] + corners[2] + corners[3]) * 0.25f : bg);
    icon.ground.edge = Plain(EdgeMean(p, f, false));
    if (bilinear) icon.ground.corners = {Plain(corners[0]), Plain(corners[1]), Plain(corners[3]), Plain(corners[2])};
    return icon;
}

//@re D IconServices 0x1975c4230
std::vector<int> Grouped(const std::vector<Vec>& samples, int& groups) {
    constexpr float kReach = 11.0f * kByte;
    std::vector<int> of(samples.size(), -2);   // -2 not seen, -1 alone
    std::vector<std::size_t> found;
    const auto near = [&](std::size_t i) {
        found.clear();
        for (std::size_t j = 0; j < samples.size(); ++j)
            if (Dot(samples[i] - samples[j], samples[i] - samples[j]) <= kReach * kReach) found.push_back(j);
        return found.size() >= 10;
    };
    groups = 0;
    std::vector<std::size_t> work;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        if (of[i] != -2) continue;
        if (!near(i)) {
            of[i] = -1;
            continue;
        }
        of[i] = groups, work = found;
        while (!work.empty()) {
            const std::size_t j = work.back();
            work.pop_back();
            if (of[j] >= 0) continue;
            const bool seen = of[j] == -1;
            of[j] = groups;
            if (!seen && near(j)) work.insert(work.end(), found.begin(), found.end());
        }
        ++groups;
    }
    return of;
}

//@re D IconServices 0x19758fad0
Flags GradientFlags(const Picture& p, const Flags& f, bool shaded) {
    enum : std::uint8_t { kStep = 1, kPure = 2, kDeep = 4, kDeeper = 8 };
    Flags e(f.size());
    const float limit = shaded ? 1.0f / 15.0f : 50.0f * kByte;
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const std::size_t at = p.At(x, y);
            bool step = false, pure = true;
            Around(p, x, y, 1, [&](int, int, std::size_t i) {
                step = step || (p.solid[i] != 0 && Length(p.colour[i] - p.colour[at]) > limit);
                pure = pure && (f[i] & (kShade | kFace)) == kFace;
            });
            if (step && p.solid[at] != 0 && (f[at] & kFace) != 0) e[at] |= kStep;
            if (shaded && pure) e[at] |= kPure;
        }
    for (int y = 0; y < p.h && shaded; ++y)
        for (int x = 0; x < p.w; ++x) {
            const std::size_t at = p.At(x, y);
            bool deep = true, deeper = true;
            Around(p, x, y, 2, [&](int i, int j, std::size_t k) {
                const bool pure = (e[k] & kPure) != 0;
                if (std::max(std::abs(i - x), std::abs(j - y)) <= 1) deep = deep && pure;
                if (std::abs(i - x) + std::abs(j - y) <= 2) deeper = deeper && pure;
            });
            if (deep) e[at] |= kDeep;
            if (deeper) e[at] |= kDeeper;
        }
    return e;
}

//@re D IconServices 0x1975a36b4
std::optional<IconBitmap> SymbolOfGradient(const Picture& p, Flags& f, const Flags& e, bool shaded, Vec bg, Vec dark) {
    const bool eyes = Length(bg - kWhite) < 30.0f * kByte;
    if (eyes) FlagOutside(p, f);
    const auto ground = [&](Vec c) { return shaded ? Projected(c, bg, dark) : bg; };
    const auto deep = [&](std::size_t i) { return p.solid[i] != 0 && (f[i] & kFace) != 0 && ((shaded ? e[i] : f[i]) & kMore) != 0; };
    const auto deeper = [&](std::size_t i) { return p.solid[i] != 0 && (f[i] & kFace) != 0 && ((shaded ? e[i] : f[i]) & kExtra) != 0; };
    IconBitmap out = Blank(p);
    const int reach = std::min(p.w, p.h) / 200 + 7;
    for (int y = 0; y < p.h; ++y)
        for (int x = 0; x < p.w; ++x) {
            const std::size_t at = p.At(x, y);
            if (eyes && IsEye(p, f, x, y)) return std::nullopt;
            if (p.solid[at] == 0) continue;
            const Vec c = p.colour[at];
            const float d = Length(c - ground(c));
            if (d < 2.0f * kByte || (d < 5.5f * kByte && p.alpha[at] < 1.0f)) continue;
            Vec face = c, ref = bg;
            if (!deep(at)) {
                int nearest = std::numeric_limits<int>::max(), count = 0;
                Vec sum;
                bool same = false;
                Around(p, x, y, reach, [&](int i, int j, std::size_t k) {
                    const int far = std::abs(i - x) + std::abs(j - y);
                    if (far > nearest || !deep(k)) return;
                    if (far < nearest) nearest = far, count = 0, sum = {}, same = false;
                    sum = sum + p.colour[k], ++count, same = same || Length(p.colour[k] - c) < 2.0f * kByte;
                });
                float err = kFar;
                face = {};
                const auto attempt = [&](Vec with) {
                    Vec under = bg, q;
                    if (shaded) {
                        const Mix mix = MixOf(c - with, bg - with, dark - with);
                        under = bg + (dark - bg) * std::clamp(mix.t, 0.0f, 1.0f);
                        q = under + (with - under) * std::clamp(1.0f - mix.alpha, 0.0f, 1.0f);
                    } else {
                        q = Projected(c, bg, with);
                    }
                    if (const float now = Length(c - q); now < err) err = now, face = with, ref = under;
                };
                if (count > 0) attempt(same ? c : sum * (1.0f / static_cast<float>(count)));
                Around(p, x, y, reach, [&](int, int, std::size_t k) {
                    if (deeper(k)) attempt(p.colour[k]);
                });
                if (err > 1.2f) return std::nullopt;
            }
            Store(out, at, face, Ratio(Dot(face - ref, c - ref), Dot(face - ref, face - ref)));
        }
    return out;
}

// Several colours, or one that changes, on one colour.
//@re D IconServices 0x19759ee60
std::optional<SegmentedIcon> OfManyColours(const Picture& p, Flags& f, const std::vector<Vec>& faces, Vec fg, Vec bg) {
    const int w = p.w, h = p.h, all = p.Count();
    const auto shade = [&](Vec c) { return Ratio(Dot(bg, c), Dot(bg, bg)); };
    int shades = 0, falling = 0;
    for (std::size_t i = 0; i < f.size(); ++i)
        if (p.solid[i] != 0 && (f[i] & kFace) != 0)
            if (const float t = shade(p.colour[i]); t >= 0.77f && Length(p.colour[i] - bg * t) < 3.0f * kByte) f[i] |= kShade, ++shades;
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x) {
            const std::size_t at = p.At(x, y), l = at - 1, r = at + 1, u = p.At(x, y - 1), d = p.At(x, y + 1);
            if ((f[at] & kShade) == 0) continue;
            if (std::ranges::any_of(std::array{l, r, u, d}, [&](std::size_t i) { return (f[i] & (kShade | kFace)) == kFace; })) continue;
            const Vec c = p.colour[at];
            const auto falls = [&](std::size_t a, std::size_t b) {
                const Vec s = p.colour[b] - c, t = c - p.colour[a];
                return std::min({s.x * t.x, s.y * t.y, s.z * t.z});
            };
            if (std::max(falls(l, r), falls(u, d)) > 0.0f) f[at] |= kFalling, ++falling;
        }
    if (static_cast<double>(falling) / all > 0.14) return std::nullopt;
    float k = 1.0f;
    if (falling > all / 1000 && shades > 0) {
        const double part = static_cast<double>(falling) / shades;
        if (part > 0.525 || (part > 0.32 && static_cast<double>(shades) / all < 0.038))
            for (std::size_t i = 0; i < f.size(); ++i)
                if (p.solid[i] != 0 && (f[i] & kShade) != 0) k = std::min(k, shade(p.colour[i]));
    }
    const auto [s, v] = SaturationAndValue(bg);
    const float apart = (v < 0.5f ? 27.0f : s >= 0.5f ? 37.0f : 25.0f) * kByte;
    const bool shaded = k < 0.92f;
    SegmentedIcon icon;
    icon.face.colour = Plain(fg);
    icon.ground.colour = icon.ground.edge = Plain(bg);
    if (!shaded) {
        int groups = 0;
        const std::vector<int> of = Grouped(faces, groups);
        std::vector<Vec> colours;
        bool clean = groups > 0 && static_cast<std::size_t>(std::ranges::count(of, -1)) < faces.size() / 10;
        for (int g = 0; g < groups && clean; ++g) {
            std::vector<Vec> own;
            for (std::size_t i = 0; i < faces.size(); ++i)
                if (of[i] == g) own.push_back(faces[i]);
            const Spread spread = SpreadOf(own);
            clean = Length(spread.mean - bg) >= apart && spread.trace <= kManyColours;
            colours.push_back(spread.mean);
        }
        if (clean) {
            if (groups > 1) FlagExtra(p, f);
            std::optional<IconBitmap> symbol = SymbolOfColours(p, f, colours, bg);
            if (!symbol) return std::nullopt;
            icon.symbol = std::move(*symbol);
            if (groups == 1) {
                icon.face.colour = icon.face.edge = Plain(colours[0]);
            } else {
                FlagMore(p, f);
                icon.face.kind = SegmentedPaint::Kind::Several, icon.face.edge = Plain(EdgeMean(p, f, true));
            }
            return icon;
        }
    }
    FlagMore(p, f), FlagExtra(p, f);
    const Flags e = GradientFlags(p, f, shaded);
    const Vec dark = bg * k;
    for (std::size_t i = 0; i < f.size(); ++i)
        if (p.solid[i] != 0 && (f[i] & kFace) != 0 && ((shaded ? e[i] : f[i]) & kMore) != 0 && Length(p.colour[i] - (shaded ? Projected(p.colour[i], bg, dark) : bg)) < apart) return std::nullopt;
    int bent = 0;
    for (int y = 1; y < h - 1; ++y)
        for (int x = 1; x < w - 1; ++x)
            bent += (e[p.At(x, y)] & 1) == 0 && Crosswise(p, x, y, [&](std::size_t i) { return p.solid[i] != 0 && (f[i] & (kFace | kEven)) == (kFace | kEven); }) && Bend(p, x, y) > kBent;
    if (bent > all / 2000) return std::nullopt;
    std::optional<IconBitmap> symbol = SymbolOfGradient(p, f, e, shaded, bg, dark);
    if (!symbol) return std::nullopt;
    icon.symbol = std::move(*symbol);
    icon.face.kind = SegmentedPaint::Kind::Complex, icon.face.edge = Plain(EdgeMean(p, f, true));
    return icon;
}

//@re D IconServices 0x19759e9a0
std::optional<SegmentedIcon> Attempt(const IconBitmap& icon, const Picture& p, bool strict) {
    const std::optional<Flags> mask = MaskOf(icon, p, strict);
    if (!mask) return std::nullopt;
    Flags f = FlagsOf(p, *mask);
    if (IsStriped(p, f)) return std::nullopt;
    Random random{10};
    std::vector<Vec> faces, grounds;
    for (int draw = 0; draw < 8000 && (faces.size() < 1100 || grounds.size() < 1100); ++draw) {
        const int x = NextIn(random, 0, p.w), y = NextIn(random, 0, p.h);
        const std::size_t at = p.At(x, y);
        if (p.solid[at] == 0 || (f[at] & (kPlain | kEven)) != (kPlain | kEven)) continue;
        std::vector<Vec>& list = (f[at] & kFace) != 0 ? faces : grounds;
        list.push_back(p.colour[at]);
    }
    if (faces.size() < 10 || grounds.size() < 10) return std::nullopt;
    const Spread face = SpreadOf(faces), ground = SpreadOf(grounds);
    const bool manyFaces = face.trace > kManyColours, manyGrounds = ground.trace > kManyColours;
    if (manyFaces) return manyGrounds || !strict ? std::nullopt : OfManyColours(p, f, faces, face.mean, ground.mean);
    if (manyGrounds) return OnGradient(p, f, face.mean, grounds, ground.mean);
    std::optional<IconBitmap> symbol = SymbolOfColours(p, f, {face.mean}, ground.mean);
    if (!symbol) return std::nullopt;
    SegmentedIcon out;
    out.symbol = std::move(*symbol);
    out.face.colour = out.face.edge = Plain(face.mean);
    out.ground.colour = out.ground.edge = Plain(ground.mean);
    return out;
}

} // namespace

//@re D IconServices 0x1975a441c
std::optional<SegmentedIcon> SegmentIcon(const IconBitmap& icon) {
    const Picture picture = Read(icon);
    std::optional<SegmentedIcon> out = Attempt(icon, picture, true);
    return out ? out : Attempt(icon, picture, false);
}

} // namespace Glassier::Icon
