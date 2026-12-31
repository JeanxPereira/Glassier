#pragma once

// `CA::ColorMatrix`: twenty floats, four rows of five, a row per output channel (R, G, B, A); the first four columns
// are the input channels and the fifth the bias. Only the glass background's render uses it.

namespace Glassier::Material::Filter {

struct ColorMatrix {
    float m[20] {};

    // The matrix that takes a colour to YCbCr, applies `white - black` gain and `black` offset to Y and `saturation`
    // to the chroma, takes it back to RGB, and composites the premultiplied `fill` (r, g, b, a) under it.
    void set_ycc_composite(float white, float black, float saturation, const float* fill);
};

// `out` = `a` applied after `b`, the terms in the order and with the fused multiply-adds each element's expression
// has. `out` is not `a` or `b`.
void concat(ColorMatrix& out, const ColorMatrix& a, const ColorMatrix& b);

} // namespace Glassier::Material::Filter
