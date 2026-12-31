#include <GlassierApp/WallpaperGradient.h>
#include <Glassier/Material/ColorMap.h>

#include <bit>
#include <cmath>
#include <cstdint>

namespace Glassier::Components {

namespace {

//@own: a binary16's bits as a float
float HalfBits(std::uint16_t h) {
    const std::uint32_t sign = (h & 0x8000u) << 16, exponent = (h >> 10) & 0x1Fu, mantissa = h & 0x3FFu;
    if (exponent == 0) return std::bit_cast<float>(sign) + (sign != 0 ? -1.0f : 1.0f) * std::ldexp(static_cast<float>(mantissa), -24);
    if (exponent == 31) return std::bit_cast<float>(sign | 0x7F800000u | (mantissa << 13));
    return std::bit_cast<float>(sign | ((exponent + 112u) << 23) | (mantissa << 13));
}

}   // namespace

// sub_100007760: the base matched to sRGB, its luma by Rec. 709's weights on the encoded values, each channel pushed 0.2 away from the luma,
// then lightened toward white by 0.2, 0.25 or 0.3 (luma up to 0.25, 0.5, 0.75) or, past 0.75, darkened to 0.9; the base first, except past
// 0.75 where the derived one leads. No clamp. sub_1000020D0 passes [base, base] when the switch is off.
//@re D WallpaperGradientExtension sub_100007760
std::array<Color, 2> WallpaperGradientColors(Color base, bool gradient) {
    if (!gradient) return {base, base};
    const double r = base.r, g = base.g, b = base.b;
    const double luma = r * 0.2126 + g * 0.7152 + b * 0.0722;
    const bool light = luma > 0.75;
    const double t = luma <= 0.25 ? 0.2 : luma <= 0.5 ? 0.25 : luma <= 0.75 ? 0.3 : -0.1;
    const auto channel = [&](double x) {
        const double a = x - (luma - x) * 0.2;
        return static_cast<float>(t < 0.0 ? a + t * a : a + t * (1.0 - a));
    };
    const Color derived{channel(r), channel(g), channel(b), base.a};
    return light ? std::array<Color, 2>{derived, base} : std::array<Color, 2>{base, derived};
}

// The colours go through CA::Render::Gradient's 256-texel map (create_color_map, two stops, even spread) laid along the layer's default
// axis, startPoint (0.5, 0) to endPoint (0.5, 1): colors[0] at y 0, the bottom of a layer that is not flipped (no flip in the agent or the
// extension; the host in WallpaperGradientCore is unread: seam GradientDirection).
//@own: CAGradientLayer's own drawing is unread; its two colours as CA's colour map along the layer's axis
Image WallpaperGradientImage(Color base, bool gradient) {
    const std::array<Color, 2> colors = WallpaperGradientColors(base, gradient);
    std::vector<Material::Tint::GradientStop> stops;
    for (const Color& c : colors) stops.push_back({c.r * c.a, c.g * c.a, c.b * c.a, c.a, 1.0f});
    const std::optional<Material::Tint::ColorMap> map = Material::Tint::CreateColorMap(Material::Tint::SdfGradientOf(stops, std::nullopt, std::nullopt, false));
    constexpr int kTexels = 256;
    Image image = Image::Make(1, kTexels);
    for (std::size_t i = 0; i < image.rgba.size(); ++i) {
        const Color& c = colors[0];
        const float premultiplied[] = {c.r * c.a, c.g * c.a, c.b * c.a, c.a};
        const std::size_t row = i / 4, from = (static_cast<std::size_t>(kTexels) - 1 - row) * 4 + i % 4;   // top row first: the map reversed
        image.rgba[i] = map ? HalfBits(map->texels[from]) : premultiplied[i % 4];
    }
    return image;
}

}   // namespace Glassier::Components
