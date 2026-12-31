#include "RefUber.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace Glassier::Reference {

namespace {

float Saturate(float v) { return std::clamp(v, 0.0f, 1.0f); }
float Mix(float x, float y, float a) { return x + (y - x) * a; }

float ReachLength(float ax, float ay) {
    const float bx = std::max(0.0f, ax * 1.52866495f - 0.528665f), by = std::max(0.0f, ay * 1.52866495f - 0.528665f);
    return std::sqrt(bx * bx + by * by);
}

} // namespace

std::uint16_t ToHalf(float value) {
    std::uint32_t f;
    std::memcpy(&f, &value, 4);
    const std::uint32_t sign = (f >> 16) & 0x8000u, magnitude = f & 0x7FFFFFFFu;
    if (magnitude >= 0x477FF000u) return static_cast<std::uint16_t>(sign | 0x7C00u);
    if (magnitude < 0x38800000u) {
        if (magnitude < 0x33000000u) return static_cast<std::uint16_t>(sign);
        const std::uint32_t mantissa = (magnitude & 0x7FFFFFu) | 0x800000u;
        const int shift = 126 - static_cast<int>(magnitude >> 23);
        const std::uint32_t kept = mantissa >> shift, rest = mantissa & ((1u << shift) - 1u), half = 1u << (shift - 1);
        return static_cast<std::uint16_t>(sign | (kept + ((rest > half || (rest == half && (kept & 1u))) ? 1u : 0u)));
    }
    const std::uint32_t biased = magnitude - 0x38000000u, kept = biased >> 13, rest = biased & 0x1FFFu;
    return static_cast<std::uint16_t>(sign | (kept + ((rest > 0x1000u || (rest == 0x1000u && (kept & 1u))) ? 1u : 0u)));
}

float FromHalf(std::uint16_t h) {
    const std::uint32_t sign = (h & 0x8000u) << 16, exponent = (h >> 10) & 0x1Fu, mantissa = h & 0x3FFu;
    float value;
    if (exponent == 0) value = std::ldexp(static_cast<float>(mantissa), -24);
    else if (exponent == 31) value = mantissa != 0 ? NAN : INFINITY;
    else value = std::ldexp(static_cast<float>(mantissa | 0x400u), static_cast<int>(exponent) - 25);
    std::uint32_t bits;
    std::memcpy(&bits, &value, 4);
    bits |= sign;
    std::memcpy(&value, &bits, 4);
    return value;
}

float Fwidth(const Field& f, int x, int y) {
    const int x0 = x & ~1, y0 = y & ~1;
    return std::fabs(f(x0 + 1, y) - f(x0, y)) + std::fabs(f(x, y0 + 1) - f(x, y0));
}

float Coverage(std::uint8_t imageFunction, const Texcoord& t, std::array<float, 2> p, int x, int y) {
    switch (imageFunction) {
    case 9: {
        const Field cx = [&](int i, int j) { return t(i, j)[0]; };
        const Field cy = [&](int i, int j) { return t(i, j)[1]; };
        const auto c = t(x, y);
        const float sx = Saturate((1.0f - std::fabs(c[0])) / std::max(Fwidth(cx, x, y), 1.000170e-04f) + 0.5f);
        const float sy = Saturate((1.0f - std::fabs(c[1])) / std::max(Fwidth(cy, x, y), 1.000170e-04f) + 0.5f);
        return sx * sy;
    }
    case 10: {
        const Field r = [&](int i, int j) { const auto c = t(i, j); return std::sqrt(c[0] * c[0] + c[1] * c[1]); };
        return Saturate((1.0f - r(x, y)) / std::max(Fwidth(r, x, y), 1.0e-4f) + 0.5f);
    }
    case 11: {
        const Field v = [&](int i, int j) {
            const auto c = t(i, j);
            const float ax = std::fabs(c[0]), ay = std::fabs(c[1]);
            const float r = std::sqrt(ax * ax + ay * ay), hi = std::max(ax, ay);
            const float s = hi == 0.0f ? 0.0f : Saturate(std::min(ax, ay) / hi);
            const float q = (((3.156010f - s * 0.9260540f) * s - 3.641220f) * s + 1.268030f) * s + 0.2685310f;
            const float d1 = (r + 1.0f) + (-1.0f / (1.0f - s * s * q));
            const float d2 = ReachLength(ax, ay) * 0.654165566f + 0.345834434f;
            return Mix(d1, d2, ay > ax ? p[0] : p[1]) - 1.0f;
        };
        const Field v1 = [&](int i, int j) { return v(i, j) + 1.0f; };
        return Saturate(0.5f - v(x, y) / std::max(Fwidth(v1, x, y), 1.0e-4f));
    }
    case 12:
    case 13: {
        const bool id0 = imageFunction == 12;
        const Field v = [&](int i, int j) {
            const auto c = t(i, j);
            const float ax = std::fabs(c[0]), ay = std::fabs(c[1]);
            const float k = id0 ? 1.32927394f : 1.2738874f, o = id0 ? -0.329273939f : -0.273887396f;
            const float bx = std::max(0.0f, ax * k + o), by = std::max(0.0f, ay * k + o);
            const float r = std::sqrt(bx * bx + by * by);
            float d1;
            if (id0) {
                const float u = Saturate(1.0f - std::fabs(by - bx));
                const float q = ((((-1.5f - u * 1.13f) * u + 12.15f) * u - 17.4f) * u + 9.0f) * u - 0.12f;
                d1 = r - u * 0.0540278479f * q;
            } else {
                const float hi = std::max(bx, by);
                const float s = hi == 0.0f ? 0.0f : std::min(bx, by) / hi;
                const float q = (((16.0335f - s * 4.82147f) * s - 17.858f) * s + 4.90132f) * s + 2.74464f;
                d1 = r - s * s * 0.0690356f * q;
            }
            const float d2 = (ReachLength(ax, ay) - 1.0f) * (id0 ? 0.869565248f : 0.833333313f) + 1.0f;
            return Mix(d1, d2, ay > ax ? p[0] : p[1]);
        };
        const float value = v(x, y);
        if (value < 0.8f) return 1.0f;
        return Saturate((1.0f - value) / std::max(Fwidth(v, x, y), 1.0e-4f) + 0.5f);
    }
    default: throw std::logic_error("Coverage: image function not referenced");
    }
}

Rgba TextureFunction(std::uint8_t f, const Rgba& i0, const Rgba& i1, const Rgba& c, const Rgba& d) {
    Rgba r {};
    for (int k = 0; k < 4; ++k) {
        switch (f) {
        case 1: r[k] = i0[k]; break;
        case 3: r[k] = c[k] * i0[k]; break;
        case 5: r[k] = c[k] * i0[k] * i1[3]; break;
        case 6: r[k] = c[k] * i0[k] * (1.0f - i1[3]); break;
        case 7: r[k] = Mix(i1[k], i0[k], c[3]); break;
        case 10: r[k] = i1[k] + i0[k]; break;
        case 15: r[k] = Mix(i1[k], d[k], i0[3]); break;
        default: throw std::logic_error("TextureFunction: not referenced");
        }
    }
    return r;
}

Rgba Blend(std::uint8_t b, const Rgba& s, const Rgba& d) {
    const float sa = s[3], da = d[3];
    Rgba r {};
    for (int k = 0; k < 4; ++k) {
        const float S = s[k], D = d[k];
        switch (b) {
        case 63:
        case 1: r[k] = S; break;
        case 0: r[k] = 0; break;
        case 2: r[k] = D; break;
        case 3: r[k] = S + D * (1 - sa); break;
        case 4: r[k] = S * da; break;
        case 5: r[k] = S * (1 - da); break;
        case 6: r[k] = S * da + D * (1 - sa); break;
        case 7: r[k] = S * (1 - da) + D; break;
        case 8: r[k] = sa * D; break;
        case 9: r[k] = (1 - sa) * D; break;
        case 10: r[k] = S * (1 - da) + sa * D; break;
        case 11: r[k] = S * (1 - da) + (1 - sa) * D; break;
        case 12: r[k] = S + D; break;
        case 15: r[k] = S * D; break;
        case 26: {
            const float a = std::min(1.0f, sa + da);
            r[k] = k < 3 ? S + D + (a - (sa + da)) : a;
            break;
        }
        case 27: r[k] = k < 3 ? S + D - sa : da; break;
        case 28: r[k] = S * (1 - da) + ((1 - sa) + S) * D; break;
        default: throw std::logic_error("Blend: not referenced");
        }
    }
    r[3] = Saturate(r[3]);
    return r;
}

} // namespace Glassier::Reference
