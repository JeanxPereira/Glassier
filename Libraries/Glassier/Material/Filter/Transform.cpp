#include <Glassier/Material/Transform.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

// Every fused multiply-add of Matrix26B131.md is a std::fma; a product written `a * b` is a rounded multiply of its own, so the
// compiler may not fuse them.
#pragma clang fp contract(off)

namespace Glassier::Material::Filter {

namespace {

constexpr double kDoubleMax = std::numeric_limits<double>::max();

//@re D QuartzCore __ZN2CA8Mat4Impl20mat4_apply_to_point2EPKdPd
void mat4_apply_to_point2(const double* m, double* p) {
    const double x = p[0];
    const double y = p[1];
    const double d3 = std::fma(m[7], y, std::fma(m[3], x, m[15]));
    const double d0 = std::fabs(d3 + -1.0);
    const double d4 = 0.000001;
    const double inverse = 1.0 / d3;
    const double d5 = !(d3 > 0.0) ? std::numeric_limits<double>::infinity() : inverse;
    const double w = (d0 < d4) ? d3 : d5;
    const double r0 = std::fma(m[4], y, std::fma(m[0], x, m[12]));
    const double r1 = std::fma(m[5], y, std::fma(m[1], x, m[13]));
    p[0] = r0 * w;
    p[1] = r1 * w;
}

//@re D QuartzCore __ZN2CA8Mat4Impl18mat4_apply_to_rectEPKdPd
void mat4_apply_to_rect(const double* m, double* r) {
    const double w = r[2];
    const double h = r[3];
    const double widest = (w > h) ? w : h;
    if (!(widest < kDoubleMax)) {
        return;
    }

    double p[4][2];
    const double x = r[0];
    const double y = r[1];
    p[0][0] = x;
    p[0][1] = y;
    p[1][0] = w + x;
    p[1][1] = y;
    p[2][0] = w + x;
    p[2][1] = h + y;
    p[3][0] = x;
    p[3][1] = h + y;
    for (int i = 0; i < 4; ++i) {
        mat4_apply_to_point2(m, p[i]);
    }

    // Per lane (x, then y): the select form of each min and max, `a > b ? b : a`, keeping the operand order the
    // vector compares use.
    double min_[2];
    double max_[2];
    for (int k = 0; k < 2; ++k) {
        const double min01 = (p[1][k] > p[0][k]) ? p[0][k] : p[1][k];
        const double min23 = (p[3][k] > p[2][k]) ? p[2][k] : p[3][k];
        min_[k] = (min23 > min01) ? min01 : min23;
        const double max01 = (p[0][k] > p[1][k]) ? p[0][k] : p[1][k];
        const double max23 = (p[2][k] > p[3][k]) ? p[2][k] : p[3][k];
        max_[k] = (max01 > max23) ? max01 : max23;
    }
    double size[2] = {max_[0] - min_[0], max_[1] - min_[1]};

    // |size.x + size.y| below infinity (an integer compare of the bit patterns).
    const double sum = size[0] + size[1];
    const bool finite = std::fabs(sum) < std::numeric_limits<double>::infinity();
    if (!finite) {
        size[0] = size[1] = kDoubleMax;
        min_[0] = min_[1] = -(kDoubleMax / 2.0);
    }
    r[0] = min_[0];
    r[1] = min_[1];
    r[2] = size[0];
    r[3] = size[1];
}

} // namespace

namespace Mat4Impl {

// All three compare exactly: FCMP D, #0.0 or 1.0 then B.NE (0x18dd0bae4..0x18dd0bb60).
//@re D QuartzCore __ZN2CA8Mat4Impl14mat4_is_affineEPKd
bool mat4_is_affine(const double* m) {
    return m[2] == 0.0 && m[3] == 0.0 && m[6] == 0.0 && m[7] == 0.0 && m[8] == 0.0 && m[9] == 0.0 && m[10] == 1.0 && m[11] == 0.0 &&
           m[14] == 0.0 && m[15] == 1.0;
}

// m[14] is free (0x18de89224..0x18de89290).
//@re D QuartzCore __ZN2CA8Mat4Impl31mat4_is_affine_with_z_translateEPKd
bool mat4_is_affine_with_z_translate(const double* m) {
    return m[2] == 0.0 && m[3] == 0.0 && m[6] == 0.0 && m[7] == 0.0 && m[8] == 0.0 && m[9] == 0.0 && m[10] == 1.0 && m[11] == 0.0 &&
           m[15] == 1.0;
}

// m[8], m[9], m[11] and m[14] are free (0x18de8930c..0x18de89354).
//@re D QuartzCore __ZN2CA8Mat4Impl32mat4_is_fixed_z_with_z_translateEPKd
bool mat4_is_fixed_z_with_z_translate(const double* m) {
    return m[2] == 0.0 && m[3] == 0.0 && m[6] == 0.0 && m[7] == 0.0 && m[10] == 1.0 && m[15] == 1.0;
}

// The affine path (0x18dd0b840..0x18dd0b8b8, 0x18dd0bac4) and the cofactor expansion the compiler vectorised (0x18dd0b8bc..0x18dd0bac0),
// every fused operation as Matrix26B131.md section 2 reads it, lane by lane (a, b are a lane pair's lanes).
//@re D QuartzCore __ZN2CA8Mat4Impl11mat4_invertEPdPKd
unsigned mat4_invert(double* out, const double* in) {
    const double m0 = in[0], m1 = in[1], m2 = in[2], m3 = in[3], m4 = in[4], m5 = in[5], m6 = in[6], m7 = in[7], m8 = in[8], m9 = in[9],
                 m10 = in[10], m11 = in[11], m12 = in[12], m13 = in[13], m14 = in[14], m15 = in[15];
    if (mat4_is_affine(in)) {
        const double det = std::fma(m5, m0, -(m4 * m1));
        if (det == 0.0) return 0;
        const double inv = 1.0 / det;
        for (int i = 0; i < 16; ++i) out[i] = in[i];
        const double o0 = inv * m5;
        const double o5 = inv * m0;
        out[0] = o0;
        out[1] = -(inv * m1);
        out[4] = -(inv * m4);
        out[5] = o5;
        out[12] = std::fma(inv * m4, m13, -(m12 * o0));
        out[13] = std::fma(inv * m1, m12, -(m13 * o5));
        return 1;
    }

    const double v17a = std::fma(m10, m15, -(m11 * m14)), v17b = std::fma(m6, m15, -(m7 * m14));
    double d11 = v17a * m5 - v17b * m9;
    const double v16a = std::fma(m9, m15, -(m11 * m13)), v16b = std::fma(m5, m15, -(m7 * m13));
    const double d20 = v16a * m4 - v16b * m8;
    const double d21 = std::fma(m11, m5, -(m9 * m7));
    const double d22 = std::fma(d21, m12, d20);
    const double v7a = std::fma(m9, m14, -(m10 * m13)), v7b = std::fma(m5, m14, -(m6 * m13));
    double d23 = d22 * m2;
    const double v20a = std::fma(m5, m10, -(m9 * m6)), v20b = std::fma(m6, m11, -(m10 * m7));
    d11 = std::fma(m13, v20b, d11);
    double v27a = std::fma(v7a, m4, -(v7b * m8)), v27b = std::fma(v17a, m4, -(v17b * m8));
    v27a = std::fma(v20a, m12, v27a), v27b = std::fma(v20b, m12, v27b);
    const double d24 = (v27a * m3) + (v27b * m1);
    d23 = std::fma(d11, m0, d23);
    const double det = d23 - d24;
    if (det == 0.0) return 0;
    const double inv = 1.0 / det;
    const double ninv = -inv;

    const double d24p = std::fma(m14, m1, -(m13 * m2)), d28 = std::fma(m15, m1, -(m13 * m3)), d9 = std::fma(m15, m2, -(m14 * m3));
    const double v10a = std::fma(m11, m2, -(m10 * m3)), v10b = std::fma(m7, m2, -(m6 * m3));
    double d30 = v10b * m8;
    d30 = std::fma(v20b, m0, d30);
    d30 = std::fma(-v10a, m4, d30);
    double d31 = m9 * v10b;
    d31 = std::fma(v20b, m1, d31);
    const double d29 = (m5 * v10a) - d31;
    double v31a = v10a * m13, v31b = v10b * m13;
    v31a = std::fma(v17a, m1, v31a), v31b = std::fma(v17b, m1, v31b);
    v31a = std::fma(-m9, d9, v31a), v31b = std::fma(-m5, d9, v31b);
    double wa = v10a * m12, wb = v10b * m12;
    wa = std::fma(v17a, m0, wa), wb = std::fma(v17b, m0, wb);
    wa = std::fma(-m8, d9, wa), wb = std::fma(-m4, d9, wb);
    double v6a = -(m9 * m3), v6b = -(m5 * m3);
    v6a = std::fma(m11, m1, v6a), v6b = std::fma(m7, m1, v6b);
    double d17 = v6b * m8;
    d17 = std::fma(d21, m0, d17);
    d17 = std::fma(m4, v6a, -d17);
    double xa = v6a * m12, xb = v6b * m12;
    xa = std::fma(v16a, m0, xa), xb = std::fma(v16b, m0, xb);
    xa = std::fma(-m8, d28, xa), xb = std::fma(-m4, d28, xb);
    double ua = -(m9 * m2), ub = -(m5 * m2);
    ua = std::fma(m10, m1, ua), ub = std::fma(m6, m1, ub);
    double d1 = m8 * ub;
    d1 = std::fma(v20a, m0, d1);
    d1 = std::fma(-ua, m4, d1);
    double ya = ua * m12, yb = ub * m12;
    ya = std::fma(v7a, m0, ya), yb = std::fma(v7b, m0, yb);
    ya = std::fma(-m8, d24p, ya), yb = std::fma(-m4, d24p, yb);

    out[0] = inv * d11;
    out[1] = v31a * ninv;
    out[2] = v31b * inv;
    out[3] = d29 * inv;
    out[4] = ninv * v27b;
    out[5] = wa * inv;
    out[6] = wb * ninv;
    out[7] = inv * d30;
    out[8] = inv * d22;
    out[9] = xa * ninv;
    out[10] = xb * inv;
    out[11] = d17 * inv;
    out[12] = ninv * v27a;
    out[13] = ya * inv;
    out[14] = yb * ninv;
    out[15] = inv * d1;
    return 1;
}

// Despite the name it applies `m` forward, at the z that makes the transformed z zero, then divides by w (0x18dd0bcb8..0x18dd0bd38).
//@re D QuartzCore __ZN2CA8Mat4Impl30mat4_unapply_inverse_to_point2EPKdPd
void mat4_unapply_inverse_to_point2(const double* m, double* p) {
    const double x = p[0];
    const double y = p[1];
    const double t = std::fma(m[2], x, m[14]);
    const double z = -(std::fma(m[6], y, t)) / m[10];
    const double w = std::fma(m[11], z, std::fma(m[7], y, std::fma(m[3], x, m[15])));
    const double d = std::fabs(w + -1.0);
    double s = !(w > 0.0) ? std::numeric_limits<double>::infinity() : 1.0 / w;
    if (d < 0.000001) s = w;
    const double r0 = std::fma(m[8], z, std::fma(m[4], y, std::fma(m[0], x, m[12])));
    const double r1 = std::fma(m[9], z, std::fma(m[5], y, std::fma(m[1], x, m[13])));
    p[0] = r0 * s;
    p[1] = r1 * s;
}

// The four corners through the point function, their bounds by the selects the code makes (0x18dd0bb7c..0x18dd0bc80).
//@re D QuartzCore __ZN2CA8Mat4Impl28mat4_unapply_inverse_to_rectEPKdPd
void mat4_unapply_inverse_to_rect(const double* m, double* rect) {
    const double w = rect[2];
    const double h = rect[3];
    const double widest = (w > h) ? w : h;
    if (!(widest < kDoubleMax)) return;

    double p[4][2];
    const double x = rect[0];
    const double y = rect[1];
    p[0][0] = x;
    p[0][1] = y;
    p[1][0] = w + x;
    p[1][1] = y;
    p[2][0] = w + x;
    p[2][1] = h + y;
    p[3][0] = x;
    p[3][1] = h + y;
    for (int i = 0; i < 4; ++i) mat4_unapply_inverse_to_point2(m, p[i]);

    double min_[2];
    double max_[2];
    for (int k = 0; k < 2; ++k) {
        const double min01 = (p[1][k] > p[0][k]) ? p[0][k] : p[1][k];
        const double min23 = (p[3][k] > p[2][k]) ? p[2][k] : p[3][k];
        min_[k] = (min23 > min01) ? min01 : min23;
        const double max01 = (p[0][k] > p[1][k]) ? p[0][k] : p[1][k];
        const double max23 = (p[2][k] > p[3][k]) ? p[2][k] : p[3][k];
        max_[k] = (max01 > max23) ? max01 : max23;
    }
    double size[2] = {max_[0] - min_[0], max_[1] - min_[1]};
    const double sum = size[0] + size[1];
    if (!(std::fabs(sum) < std::numeric_limits<double>::infinity())) {   // an integer compare of the bit patterns: a NaN is not finite
        size[0] = size[1] = kDoubleMax;
        min_[0] = min_[1] = -(kDoubleMax / 2.0);
    }
    rect[0] = min_[0];
    rect[1] = min_[1];
    rect[2] = size[0];
    rect[3] = size[1];
}

} // namespace Mat4Impl

//@re D QuartzCore __ZN2CA4Rect15apply_transformERKNS_9TransformE
Rect& Rect::apply_transform(const Transform& t) {
    std::uint8_t flags = t.flags;
    if ((flags & Transform::kMatrix) != 0) {
        mat4_apply_to_rect(t.m, &x);
        return *this;
    }

    double w_ = w;   // the rectangle's width (D1)
    double h_ = h;   // the rectangle's height (D0)
    const double widest = (w_ > h_) ? w_ : h_;
    if (!(widest < kDoubleMax)) {
        return *this;
    }

    if ((flags & Transform::kScale) != 0) {
        x = x * t.scale;
        y = y * t.scale;
        w_ = t.scale * w_;
        w = w_;
        h_ = t.scale * h_;
        h = h_;
        flags = t.flags;
    }

    double new_w;   // the width the rotation leaves (D0 on the flip-x path)
    double new_h;   // the height the rotation leaves (D2 on the flip-y path)
    if ((flags & Transform::kRotate90) != 0) {
        const double old_x = x;
        const double old_y = y;
        x = -(h_ + old_y);
        y = old_x;
        w = h_;
        h = w_;
        flags = t.flags;
        new_h = w_;
        new_w = h_;
    } else {
        new_h = h_;
        new_w = w_;
    }

    if ((flags & Transform::kFlipX) != 0) {
        x = -(new_w + x);
        flags = t.flags;
    }

    double top = y;
    if ((flags & Transform::kFlipY) != 0) {
        top = -(new_h + top);
        y = top;
    }

    x = x + t.m[12];
    y = top + t.m[13];
    return *this;
}

// A side of DBL_MAX or more leaves the rectangle as it is: the larger side decides (0x18dd92508..0x18dd9251c). Under the matrix bit
// the inverse of the matrix takes the rectangle alone (0x18dd92574, 0x18dd92580): no translation, no kind bit, no scale. mat4_invert's
// result is not tested there; a singular matrix leaves the unapply to read an unwritten stack buffer (Matrix26B131 Open 1), a seam here.
//@re D QuartzCore __ZN2CA4Rect17unapply_transformERKNS_9TransformE
Rect& Rect::unapply_transform(const Transform& t) {
    if (!(std::max(w, h) < kDoubleMax)) return *this;
    if ((t.flags & Transform::kMatrix) != 0) {
        double inverse[16];
        if (Mat4Impl::mat4_invert(inverse, t.m) == 0)
            throw std::logic_error(
                "NOT VERIFIED: Rect::unapply_transform through a singular matrix (mat4_invert returns 0 and the unapply reads an unwritten buffer), "
                "Matrix26B131 Open 1");
        Mat4Impl::mat4_unapply_inverse_to_rect(inverse, &x);
        return *this;
    }
    double nx = x - t.m[12], ny = y - t.m[13], nw = w, nh = h;
    if ((t.flags & Transform::kFlipY) != 0) ny = -(ny + nh);
    if ((t.flags & Transform::kFlipX) != 0) nx = -(nx + nw);
    if ((t.flags & Transform::kRotate90) != 0) {
        const double ox = nx;
        nx = ny, ny = -(ox + nw);
        std::swap(nw, nh);
    }
    if ((t.flags & Transform::kScale) != 0) nx *= t.scale_recip, ny *= t.scale_recip, nw *= t.scale_recip, nh *= t.scale_recip;
    x = nx, y = ny, w = nw, h = nh;
    return *this;
}

} // namespace Glassier::Material::Filter
