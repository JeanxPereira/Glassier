#include <Glassier/Material/WindowShadow.h>

#include <Glassier/Window/Metrics.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <stdexcept>
#include <string>
#include <vector>

namespace Glassier::Material {

namespace {

// Entries 0, 4, 8, 12 of the table, in the table's field order.
struct TableEntry {
    double density, radius, verticalOffset;
    bool rimHard;
    double rimDensity, rimRadius;
    bool rimWhite;
    double innerDensity, innerRadius;
    bool innerWhite;
};

//@re D AppKit _NSWindowDefaultShadowSpec
constexpr std::array<TableEntry, 4> StandardEntries = {{
    {0.4, 20, 18, false, 0.6, 1, false, 0.1, 0.5, true},   // e = 0, light, active
    {0.7, 20, 18, true, 0.95, 0.5, false, 0.1, 1, true},   // e = 4, dark, active
    {0.22, 8, 7, false, 0.55, 1, false, 0.1, 0.5, true},   // e = 8, light, inactive
    {0.45, 8, 7, true, 0.85, 0.5, false, 0.08, 1, true},   // e = 12, dark, inactive
}};

// Entries 1, 5, 9, 13: type 2 (typeIndex 1), contrast 0.
//@re D AppKit _NSWindowDefaultShadowSpec
constexpr std::array<TableEntry, 4> PanelEntries = {{
    {0.25, 8, 4, false, 0.55, 1, false, 0.1, 0.5, true},   // e = 1, light, active
    {0.3, 8, 4, true, 0.85, 0.5, false, 0.1, 1, true},     // e = 5, dark, active
    {0.22, 8, 4, false, 0.55, 1, false, 0.1, 0.5, true},   // e = 9, light, inactive
    {0.3, 8, 4, true, 0.85, 0.5, false, 0.08, 1, true},    // e = 13, dark, inactive
}};

// Entries 3, 7, 11, 15: type 4 (typeIndex 3), contrast 0.
//@re D AppKit _NSWindowDefaultShadowSpec
constexpr std::array<TableEntry, 4> ToolTipEntries = {{
    {0.2, 4, 2, false, 0.35, 1, false, 0.1, 0.5, true},     // e = 3, light, active
    {0.25, 4, 2, true, 0.45, 0.5, false, 0.1, 0.5, true},   // e = 7, dark, active
    {0.2, 4, 2, false, 0.35, 1, false, 0.1, 0.5, true},     // e = 11, light, inactive
    {0.25, 4, 2, true, 0.45, 0.5, false, 0.08, 0.5, true},  // e = 15, dark, inactive
}};

// Entries 2, 6, 10, 14: type 8 (typeIndex 2), contrast 0.
//@re D AppKit _NSWindowDefaultShadowSpec
constexpr std::array<TableEntry, 4> SheetEntries = {{
    {0.25, 20, 18, false, 0.6, 1, false, 0.1, 0.5, true},   // e = 2, light, active
    {0.45, 20, 18, true, 0.95, 0.5, false, 0.1, 1, true},   // e = 6, dark, active
    {0.22, 8, 7, false, 0.55, 1, false, 0.1, 0.5, true},    // e = 10, light, inactive
    {0.42, 8, 7, true, 0.85, 0.5, false, 0.08, 1, true},    // e = 14, dark, inactive
}};

//@re D AppKit _NSWindowConstructShadowParameters
double RadiusSent(double entryRadius, double scale) {
    return entryRadius * scale + 0.00390625 > 2.0 ? 3.0 : 2.0;
}

//@re D QuartzCore CA::Render::Layer::set_property_value
std::uint8_t OpacityByte(double opacity) {
    const float value = static_cast<float>(opacity);
    const float clamped = std::min(std::max(value, 0.0f), 1.0f);
    return static_cast<std::uint8_t>(static_cast<int>(clamped * 255.0f + 0.5f));
}

//@re D QuartzCore UberShader::rr_gaussian_image
double GaussianCoverage(double u) {
    const double x = std::clamp(u, -2.0, 2.0);
    const double x2 = x * x;
    return 0.5 + x * (-0.560546 + x2 * (0.168213 + x2 * (-0.0344543 + x2 * 0.00295448)));
}

// QuartzCore 0x18e10e5c8, floats 55 to 109: five terms of c0 .. c10, continuous curve.
//@re D QuartzCore CA::OGL::emit_shadow_round_rect
constexpr std::array<std::array<double, 11>, 5> ContinuousTerms = {{
    {0.0163885802, 0.0180052202, -0.0133634377, 0.00573848281, -0.00146306725, 0.00023093757,
     -2.31952945e-05, 1.48453455e-06, -5.85985411e-08, 1.29969957e-09, -1.23881209e-11},
    {0.104948342, 0.0313302763, -0.0282563623, 0.0116329892, -0.00274081086, 0.000402273814,
     -3.79768207e-05, 2.30591786e-06, -8.7003329e-08, 1.85582105e-09, -1.70974294e-11},
    {0.111393496, 0.09920834, -0.0671689957, 0.0249930695, -0.00570083037, 0.000830473611,
     -7.86230012e-05, 4.81018787e-06, -1.83271382e-07, 3.95104216e-09, -3.67940539e-11},
    {0.127175644, 0.0936819091, -0.0605879091, 0.0207361672, -0.00440210337, 0.000607525348,
     -5.52640304e-05, 3.2814944e-06, -1.22200461e-07, 2.58775534e-09, -2.37570345e-11},
    {0.0163567029, 0.102813281, -0.0240274593, 0.000581409957, 0.000942885352, -0.000232663486,
     2.78497173e-05, -1.94506197e-06, 8.05791487e-08, -1.83862914e-09, 1.78286517e-11},
}};

//@re D QuartzCore CA::OGL::emit_shadow_round_rect
double Term(int k, double r) {
    const std::array<double, 11>& c = ContinuousTerms[static_cast<std::size_t>(k)];
    double value = c[10];
    for (int j = 9; j >= 0; --j) {
        value = value * r + c[static_cast<std::size_t>(j)];
    }
    return value;
}

struct ShaderConstants {
    double c0, c1, c2, c3, c4, c5, c6;
};

//@re D QuartzCore CA::OGL::emit_shadow_round_rect
ShaderConstants MakeConstants(double r, double sigma, double inset) {
    const double t0 = Term(0, r), t1 = Term(1, r), t2 = Term(2, r), t3 = Term(3, r), t4 = Term(4, r);
    ShaderConstants c{};
    c.c0 = 15.0 * (t0 + t2) - 5.0 * t3 - 20.0 * t1;
    c.c1 = 6.0 * t3 - 30.0 * t2 - 60.0 * t0 + 60.0 * t1;
    c.c2 = 15.0 * t2 + 90.0 * t0 - 60.0 * t1;
    c.c3 = 20.0 * t1 - 60.0 * t0;
    c.c4 = 15.0 * t0;
    c.c5 = inset / std::max(sigma * std::numbers::sqrt2, 0.5);
    c.c6 = t4 * c.c5;
    return c;
}

//@re D QuartzCore UberShader::rr_gaussian_image
double GaussianImage(const ShaderConstants& c, double px, double py) {
    const double a = std::fabs(px);
    const double b = std::fabs(py);
    const double r = std::sqrt(a * a + b * b);
    const double t = std::clamp(std::min(a, b) / std::max(a, b), 0.0, 1.0);
    const double p = (((c.c0 * t + c.c1) * t + c.c2) * t + c.c3) * t + c.c4;
    const double d = r - 1.0 - r * t * t * p;
    const double u = d * (c.c5 + (3.0 - 2.0 * t) * t * t * c.c6);
    return GaussianCoverage(u);
}

// Texture coordinate along one axis, or a negative value outside the shadow's extent.
// `v0` and `extent` are the offset rectangle's origin and length on this axis.
//@re D QuartzCore CA::OGL::emit_shadow_round_rect
double TextureCoordinate(double v, double v0, double extent, double outer, double inset) {
    if (v < v0 - outer || v > v0 + extent + outer) {
        return -1.0;
    }
    if (v < v0 + inset) {
        return (v0 + inset - v) / inset;
    }
    if (v > v0 + extent - inset) {
        return (v - (v0 + extent - inset)) / inset;
    }
    // The float minimum 0x00800000.
    return static_cast<double>(std::bit_cast<float>(0x00800000u));
}

} // namespace

//@re D AppKit _NSWindowConstructShadowParameters
ShadowRecord ShadowRecordFor(Appearance appearance, ActiveState state, double scale, ShadowType type) {
    const int entry = (appearance == Appearance::Dark ? 1 : 0) + (state == ActiveState::Inactive ? 2 : 0);
    const TableEntry& e = (type == ShadowType::Panel ? PanelEntries : type == ShadowType::ToolTip ? ToolTipEntries : type == ShadowType::Sheet ? SheetEntries : StandardEntries)[static_cast<std::size_t>(entry)];
    ShadowRecord record;
    record.density = e.density;
    record.sigma = e.radius;
    record.verticalOffset = e.verticalOffset;
    record.rimHard = e.rimHard;
    record.rimDensity = e.rimDensity;
    record.rimRadiusSent = RadiusSent(e.rimRadius, scale);
    record.rimWhite = e.rimWhite;
    record.innerDensity = e.innerDensity;
    record.innerRadiusSent = RadiusSent(e.innerRadius, scale);
    record.innerWhite = e.innerWhite;
    return record;
}

//@re D SkyLight WS::Updater::defenestrator3::ca_window_prep_ingestion_phase
ShadowLayerProperties ShadowProperties(const ShadowRecord& record, double scale) {
    ShadowLayerProperties p;
    p.shadowRadius = record.sigma;
    p.shadowOpacity = record.density;
    p.shadowOpacityByte = OpacityByte(record.density);
    p.shadowOffsetDown = {0.0, record.verticalOffset};
    p.rimOpacity = record.rimHard ? record.rimDensity : record.rimDensity * 0.5;
    p.rimWidth = std::max((record.rimRadiusSent - 1.0) / scale, 0.0);
    p.softRim = !record.rimHard;
    p.rimWhite = record.rimWhite;
    p.borderAlpha = record.innerDensity;
    p.borderWidth = std::max((record.innerRadiusSent - 1.0) / scale, 0.0);
    p.borderWhite = record.innerWhite;
    p.cornerRadius = Window::CornerRadius;
    return p;
}

namespace {

// The paint rectangle in target pixels and the shader constants.
struct ShadowSetup {
    double outer{}, inset{}, x0{}, y0{}, width{}, height{}, opacity{};
    ShaderConstants constants{};
    int xBegin{}, xEnd{}, yBegin{}, yEnd{};
};

//@own: the setup of emit_shadow_round_rect; the arithmetic is the function's
ShadowSetup MakeShadowSetup(const Image& target, Rect bodyPx, const ShadowLayerProperties& properties, double scale) {
    const double sigma = properties.shadowRadius * scale;
    const double ratio = properties.cornerRadius / properties.shadowRadius;
    if (!(ratio <= 20.0)) {
        throw std::runtime_error("NOT VERIFIED: shadow corner ratio above 20 needs the exponential terms, not built");
    }
    ShadowSetup s;
    s.outer = 2.8 * sigma;
    s.inset = s.outer + properties.cornerRadius * scale * Window::ContinuousCornerFactor;
    s.x0 = bodyPx.x;
    s.y0 = bodyPx.y + properties.shadowOffsetDown.y * scale;
    s.width = bodyPx.width;
    s.height = bodyPx.height;
    if (!(2.0 * s.inset < bodyPx.width && 2.0 * s.inset < bodyPx.height)) {
        throw std::runtime_error("NOT VERIFIED: shadow body below 2 E needs ShadowCache, unread");
    }
    s.constants = MakeConstants(ratio, sigma, s.inset);
    s.opacity = static_cast<double>(properties.shadowOpacityByte) / 255.0;
    s.xBegin = std::max(0, static_cast<int>(std::floor(s.x0 - s.outer)));
    s.xEnd = std::min(target.width, static_cast<int>(std::ceil(s.x0 + bodyPx.width + s.outer)));
    s.yBegin = std::max(0, static_cast<int>(std::floor(s.y0 - s.outer)));
    s.yEnd = std::min(target.height, static_cast<int>(std::ceil(s.y0 + bodyPx.height + s.outer)));
    return s;
}

//@own: the per-pixel coverage of emit_shadow_round_rect, split out so a pixel is computed in one place
float ShadowPixelAlpha(const ShadowSetup& s, double px, double py) {
    // Black, premultiplied: only alpha carries the shadow.
    // The polynomial dips to about -3e-4 near x = 1.9 (its fit of the tail); the target
    // stores coverage, so the store clamps to 0 (own: the render target format is unread).
    return static_cast<float>(std::max(0.0, s.opacity * GaussianImage(s.constants, px, py)));
}

//@own: the premultiplied source-over store of emit_shadow_round_rect, split out so a pixel is stored in one place
void BlendShadowPixel(float* d, float alpha) {
    const float inverse = 1.0f - alpha;
    d[0] *= inverse;
    d[1] *= inverse;
    d[2] *= inverse;
    d[3] = alpha + d[3] * inverse;
}

} // namespace

//@re D QuartzCore CA::OGL::emit_shadow_round_rect
void PaintShadow(Image& target, Rect bodyPx, const ShadowLayerProperties& properties,
                 double scale, bool fastPathOnly) {
    static_cast<void>(fastPathOnly);
    const ShadowSetup s = MakeShadowSetup(target, bodyPx, properties, scale);
    // The shader's value at a pixel is a function of (px, py) alone, and px depends on the column
    // only, py on the row only. Along the middle of a side one of the two is the constant
    // TextureCoordinate returns inside the inset, so every column of a row (or every row of a
    // column) of that part has the same inputs: the value is computed once per distinct input and
    // reused, never approximated.
    const int columns = std::max(0, s.xEnd - s.xBegin);
    std::vector<double> columnCoordinate(static_cast<std::size_t>(columns));
    for (int i = 0; i < columns; ++i) {
        columnCoordinate[static_cast<std::size_t>(i)] = TextureCoordinate(s.xBegin + i + 0.5, s.x0, s.width, s.outer, s.inset);
    }
    std::vector<float> rowAlpha(static_cast<std::size_t>(columns));
    bool haveRow = false;
    double rowCoordinate = 0.0;
    for (int y = s.yBegin; y < s.yEnd; ++y) {
        const double py = TextureCoordinate(y + 0.5, s.y0, s.height, s.outer, s.inset);
        if (py < 0.0) {
            continue;
        }
        if (!haveRow || py != rowCoordinate) {
            double previousPx = -1.0;
            float previousAlpha = 0.0f;
            for (int i = 0; i < columns; ++i) {
                const double px = columnCoordinate[static_cast<std::size_t>(i)];
                if (px < 0.0) {
                    continue;
                }
                if (px != previousPx) {
                    previousAlpha = ShadowPixelAlpha(s, px, py);
                    previousPx = px;
                }
                rowAlpha[static_cast<std::size_t>(i)] = previousAlpha;
            }
            rowCoordinate = py;
            haveRow = true;
        }
        for (int i = 0; i < columns; ++i) {
            if (columnCoordinate[static_cast<std::size_t>(i)] < 0.0) {
                continue;
            }
            BlendShadowPixel(target.Pixel(s.xBegin + i, y), rowAlpha[static_cast<std::size_t>(i)]);
        }
    }
}

} // namespace Glassier::Material
