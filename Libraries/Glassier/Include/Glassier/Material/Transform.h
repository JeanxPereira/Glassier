#pragma once

// `CA::Transform` and the rectangle it maps, as far as the glass filters' render reads them. The layout is
// read off Rect::apply_transform and the Mat4Impl functions it reaches.

#include <cstdint>

namespace Glassier::Material::Filter {

struct Transform {
    // A column-major 4x4: columns m[0..3], m[4..7], m[8..11], m[12..15]; the translation is m[12], m[13].
    double m[16] {};
    double scale = 1.0;      // the uniform factor kScale applies
    double scale_recip = 1.0; // +136: what Transform::get_scale_recip answers for both axes when there is no matrix
    std::uint8_t flags = 0;

    static constexpr std::uint8_t kFlipY = 0x01;     // y = -(height + y)
    static constexpr std::uint8_t kFlipX = 0x02;     // x = -(width + x)
    static constexpr std::uint8_t kRotate90 = 0x04;  // (x, y, w, h) -> (-(h + y), x, h, w)
    static constexpr std::uint8_t kScale = 0x08;     // every component times `scale`
    static constexpr std::uint8_t kMatrix = 0x10;    // the 4x4 `m` applies, not the flags
};

// CA::Mat4Impl, the functions of QuartzCore's Matrix reading (Matrix26B131.md) a matrix `m` of 16 doubles goes through: the flat index is
// the transform's `m[i]`, row vectors multiply on the left, the translation is m[12], m[13], m[14].
namespace Mat4Impl {

// The predicates compare exactly (no epsilon; a NaN fails; -0.0 equals 0.0). The first reads m[2], m[3], m[6], m[7], m[8], m[9],
// m[11] as 0, m[10], m[15] as 1 and m[14] as 0; the second leaves m[14] free; the third reads only m[2], m[3], m[6], m[7] as 0 and
// m[10], m[15] as 1.
bool mat4_is_affine(const double* m);
bool mat4_is_affine_with_z_translate(const double* m);
bool mat4_is_fixed_z_with_z_translate(const double* m);
// Writes the inverse of `in` into `out` (which must not alias it) and returns 1; a determinant of exactly 0 writes nothing and
// returns 0. A NaN determinant returns 1 with NaN in the result.
unsigned mat4_invert(double* out, const double* in);
// `m` is applied forward at the z that makes the transformed z zero, then divided by w (the inverse the caller made).
// p = (x, y) in and out.
void mat4_unapply_inverse_to_point2(const double* m, double* p);
// rect = (x, y, w, h) in and out: the bounds of the four corners through mat4_unapply_inverse_to_point2.
void mat4_unapply_inverse_to_rect(const double* m, double* rect);

} // namespace Mat4Impl

// CA::Rect: origin and size, four doubles.
struct Rect {
    double x = 0.0, y = 0.0, w = 0.0, h = 0.0;

    // The rectangle becomes the one the transform maps it to. Returns *this.
    Rect& apply_transform(const Transform& t);
    // The rectangle becomes the one the transform maps to it: the translation taken off, the flips, the quarter turn
    // and the scale undone. A matrix goes through mat4_invert and
    // mat4_unapply_inverse_to_rect alone (the translation, the kind bits and the scale are not taken); a singular one throws
    // NOT VERIFIED (Matrix26B131 Open 1). Returns *this.
    Rect& unapply_transform(const Transform& t);
};

} // namespace Glassier::Material::Filter
