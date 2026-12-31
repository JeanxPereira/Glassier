#pragma once

// A CPU reference of the uber function the layer graph draws (Glassier-Evidence Notes/QuartzCore/UberFragment26B131.md),
// in float: the coverage functions 9..13, the texture functions 1, 3, 5, 6, 7, 10, 15 and the fragment blends 0..28,
// with fwidth taken as the GPU's fine derivatives over each 2 x 2 quad of pixels.

#include <array>
#include <cstdint>
#include <functional>

namespace Glassier::Reference {

using Rgba = std::array<float, 4>;

// A scalar field over pixel centres; fwidth of it at (x, y) is |f(x1, y) - f(x0, y)| + |f(x, y1) - f(x, y0)| with x0, y0
// the quad's even corner.
using Field = std::function<float(int x, int y)>;
float Fwidth(const Field& f, int x, int y);

// The texcoord of an image at a pixel.
using Texcoord = std::function<std::array<float, 2>(int x, int y)>;

// Coverage of image function 9..13 at (x, y) for the texcoord t and the parameters p (11..13).
float Coverage(std::uint8_t imageFunction, const Texcoord& t, std::array<float, 2> p, int x, int y);

// IEEE binary16 from a float, rounded to nearest even, and back.
std::uint16_t ToHalf(float value);
float FromHalf(std::uint16_t half);

Rgba TextureFunction(std::uint8_t function, const Rgba& i0, const Rgba& i1, const Rgba& c, const Rgba& d);
Rgba Blend(std::uint8_t blend, const Rgba& s, const Rgba& d);

} // namespace Glassier::Reference
