#include <Glassier/Render/Filter.h>
#include <Glassier/Render/Layer.h>

#include <Glassier/Material/ColorMatrix.h>

#include <algorithm>
#include <array>
#include <limits>
#include <atomic>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>

// prepare_filters, prepare_one_filter, add_primitive_filter, add_color_matrix, can_filter_in_place and
// test_source_requirement (FilterNodes26B131.md, Which filters become nodes, In place, The source requirement).

namespace Glassier::Render {

namespace M = Material::Filter;

namespace {

// next_cache_id()::cache_id (0x1eb5f2de0).
std::atomic<std::uint32_t> gCacheId {0};

//@own: a float from a half
float FloatOf(std::uint16_t h) {
    const int exponent = (h >> 10) & 0x1F, mantissa = h & 0x3FF;
    const float v = exponent == 0 ? std::ldexp(static_cast<float>(mantissa), -24)
                                  : std::ldexp(static_cast<float>(mantissa | 0x400), exponent - 25);
    return (h & 0x8000) != 0 ? -v : v;
}

//@own: a half from a float, rounded to nearest even (FCVT H, S), for the finite values a colour takes
std::uint16_t HalfOf(float value) {
    const std::uint32_t f = std::bit_cast<std::uint32_t>(value);
    const std::uint32_t sign = (f >> 16) & 0x8000u, magnitude = f & 0x7FFFFFFFu;
    if (magnitude >= 0x477FF000u) return static_cast<std::uint16_t>(sign | 0x7C00u);
    if (magnitude < 0x38800000u) {
        const auto sub = static_cast<std::uint32_t>(std::nearbyint(std::ldexp(std::bit_cast<float>(magnitude), 24)));
        return static_cast<std::uint16_t>(sign | sub);
    }
    const std::uint32_t biased = magnitude - 0x38000000u, kept = biased >> 13, rest = biased & 0x1FFFu;
    return static_cast<std::uint16_t>(sign | (kept + ((rest > 0x1000u || (rest == 0x1000u && (kept & 1u))) ? 1u : 0u)));
}

// The fold: the top node's colour, half by half, times another (FMUL on halves; the product of two halves is exact in a
// float, so one rounding).
//@re D QuartzCore __ZN2CA3OGLL18prepare_one_filterERPNS0_6FilterERNS0_8RendererERNS0_5LayerEPKNS_6Render6FilterEbbRNS0_17SourceRequirementE
std::uint64_t Times(std::uint64_t colour, const float by[4]) {
    std::uint64_t out = 0;
    for (int i = 0; i < 4; ++i) {
        const auto h = static_cast<std::uint16_t>(colour >> (16 * i));
        out |= std::uint64_t {HalfOf(FloatOf(h) * FloatOf(HalfOf(by[i])))} << (16 * i);
    }
    return out;
}

//@re D QuartzCore __ZN2CA3OGLL16add_color_matrixEPNS0_6FilterEPKNS_6Render6FilterERNS0_7ContextERKNS_11ColorMatrixERNS0_17SourceRequirementEb
bool IsIdentity(const float m[20]) {
    for (int row = 0; row < 4; ++row)
        for (int col = 0; col < 5; ++col)
            if (m[row * 5 + col] != (row == col ? 1.0f : 0.0f)) return false;
    return true;
}

// The value of a key no ported caller leaves out: its default is not read.
//@own: a key read with no default, refused when absent
double Required(const Filter& f, const char* key) {
    constexpr double kAbsent = -1.0e300;
    const double v = f.values.get_float_key(key, kAbsent);
    if (v == kAbsent) throw std::logic_error(std::string("NOT VERIFIED: the default of ") + key + " is not read");
    return v;
}

// CA::ColorMatrix::is_diagonal (0x18dd99b20): every entry off the diagonal 0, the offsets included.
//@re D QuartzCore __ZNK2CA11ColorMatrix11is_diagonalEv
bool IsDiagonal(const float m[20]) {
    for (int i = 0; i < 20; ++i)
        if (i != 0 && i != 6 && i != 12 && i != 18 && m[i] != 0.0f) return false;
    return true;
}

//@re D QuartzCore __ZN2CA3OGLL20add_primitive_filterEPNS0_6FilterEPKNS_6Render6FilterEb
void AddPrimitive(std::vector<FilterRecord>& records, const Filter& filter, bool extra) {
    FilterRecord r;
    r.filter = &filter;
    r.cacheId = filter.cacheId;
    r.extra = extra;
    records.push_back(r);
}

// A head holding a subclassed filter takes the matrix when its can_append_color_matrix (vtable +80) answers 1.
//@re D QuartzCore __ZN2CA3OGLL16add_color_matrixEPNS0_6FilterEPKNS_6Render6FilterERNS0_7ContextERKNS_11ColorMatrixERNS0_17SourceRequirementEb
void AddColorMatrix(std::vector<FilterRecord>& records, const Filter& filter, const float matrix[20], int& requirement, bool unpremultiplied) {
    if (IsIdentity(matrix)) return;
    if (matrix[19] != 0.0f || (!unpremultiplied && (matrix[4] != 0.0f || matrix[9] != 0.0f || matrix[14] != 0.0f)))
        requirement = std::max(requirement, 4);
    if (!records.empty()) {
        FilterRecord& head = records.back();
        if (head.hasMatrix && head.unpremultiplied == unpremultiplied) {
            M::ColorMatrix a, b, out;
            std::copy_n(matrix, 20, a.m);
            std::copy_n(head.matrix, 20, b.m);
            M::concat(out, a, b);
            std::copy_n(out.m, 20, head.matrix);
            if (head.cacheId == 0) head.cacheId = filter.cacheId;
            return;
        }
        if (head.filter != nullptr && !head.hasMatrix && unpremultiplied) {
            // GaussianBlurFilter::can_append_color_matrix (0x18deb8244): inputLinear (0x19F) 0. The matrix is kept in
            // the head (+48, +56) and reaches the blur's render as its colour matrix.
            if (head.filter->type == Filter::kGaussianBlur) {
                if (head.filter->values.get_int_key("inputLinear", 0) == 0) {
                    head.hasMatrix = true;
                    std::copy_n(matrix, 20, head.matrix);
                    head.unpremultiplied = true;
                    return;
                }
            } else if (head.filter->type == Filter::kGlassBackground || head.filter->type == Filter::kGlassForeground ||
                       head.filter->type == Filter::kVariableBlur) {
                throw std::logic_error("NOT VERIFIED: can_append_color_matrix of the glass filters and the variable blur is not read");
            }
        }
    }
    FilterRecord r;
    r.hasMatrix = true;
    std::copy_n(matrix, 20, r.matrix);
    r.unpremultiplied = unpremultiplied;
    r.cacheId = filter.cacheId;
    records.push_back(r);
}

//@re D QuartzCore __ZN2CA3OGLL18prepare_one_filterERPNS0_6FilterERNS0_8RendererERNS0_5LayerEPKNS_6Render6FilterEbbRNS0_17SourceRequirementE
void PrepareOne(PreparedFilters& out, const Filter& f, bool extra, bool background) {
    if ((f.flags & 0x40100u) != 0x100u) return;
    if ((f.flags & Filter::kCachesInput) != 0 && f.cacheId == 0) const_cast<Filter&>(f).cacheId = ++gCacheId;
    std::vector<FilterRecord>& records = out.records;
    const auto diagonal = [](float r, float g, float b, float a) {
        std::array<float, 20> m {};
        m[0] = r, m[6] = g, m[12] = b, m[18] = a;
        return m;
    };
    switch (f.type) {
    case Filter::kGaussianBlur:
        out.requirement = std::max(out.requirement, 4);   // GaussianBlurFilter::source_requirement, 0x18dd9224c
        return AddPrimitive(records, f, extra);
    case Filter::kVariableBlur:
        out.requirement = std::max(out.requirement, 5);   // VariableBlurFilter::source_requirement, 0x18debe758
        return AddPrimitive(records, f, extra);
    case Filter::kGlassBackground:
    case Filter::kGlassForeground:
        return AddPrimitive(records, f, extra);           // source_requirement 0 (0x18debbf6c, 0x18debdcfc)
    case Filter::kAlphaThreshold:
    case Filter::kVibrantColorMatrix:
        return AddPrimitive(records, f, extra);
    case Filter::kColorAdd:
    case Filter::kColorSubtract: {
        float c[4] = {1, 1, 1, 1};
        f.values.get_float_color_key("inputColor", c);
        if (c[0] == 0.0f && c[1] == 0.0f && c[2] == 0.0f) return;
        const float k = f.type == Filter::kColorAdd ? 1.0f : -1.0f;
        auto m = diagonal(1, 1, 1, 1);
        m[4] = c[0] * k, m[9] = c[1] * k, m[14] = c[2] * k;
        return AddColorMatrix(records, f, m.data(), out.requirement, true);
    }
    case Filter::kColorBrightness: {
        const auto amount = static_cast<float>(Required(f, "inputAmount"));
        if (amount == 0.0f) return;
        auto m = diagonal(1, 1, 1, 1);
        m[4] = m[9] = m[14] = amount;
        return AddColorMatrix(records, f, m.data(), out.requirement, true);
    }
    case Filter::kColorContrast: {
        const auto amount = static_cast<float>(Required(f, "inputAmount"));
        if (amount == 1.0f) return;
        auto m = diagonal(amount, amount, amount, 1);
        m[4] = m[9] = m[14] = 0.5f - amount * 0.5f;
        return AddColorMatrix(records, f, m.data(), out.requirement, true);
    }
    case Filter::kColorInvert: {
        auto m = diagonal(-1, -1, -1, 1);
        m[4] = m[9] = m[14] = 1.0f;
        return AddColorMatrix(records, f, m.data(), out.requirement, true);
    }
    case Filter::kColorSaturate: {
        const auto amount = static_cast<float>(Required(f, "inputAmount"));
        if (amount == 1.0f) return;
        // The saturation matrix over Rec.709's weights, each entry in the order and the fusing the instructions have
        // (0x18deb30f0..0x18deb316c, MaterialFilters26B131.md 1).
        const float s = std::fmax(amount, 0.0f), product = s * 0.2126f, green = s * 0.2848f;
        auto m = diagonal(std::fma(s, 0.7873f, 0.2126f), green + 0.7152f, std::fma(s, 0.9278f, 0.0722f), 1.0f);
        m[1] = m[11] = std::fma(-s, 0.7152f, 0.7152f);
        m[2] = m[7] = std::fma(-s, 0.0722f, 0.0722f);
        m[5] = m[10] = 0.2126f - product;
        return AddColorMatrix(records, f, m.data(), out.requirement, true);
    }
    case Filter::kLuminanceToAlpha:
        throw std::logic_error("NOT VERIFIED: inputPremultipliedValues' default (luminanceToAlpha) is not read");
    case Filter::kColorMatrix: {
        // get_filter_color_matrix (0x18deb2658): inputColorMatrix, 20 numbers row-major, else the identity.
        auto m = diagonal(1, 1, 1, 1);
        f.values.get_floats_key("inputColorMatrix", 20, m.data());
        const bool premultiplied = f.values.get_int_key("inputPremultipliedValues", 0) != 0;   // atom 424, default 0
        if (records.empty() && !background && !premultiplied && IsDiagonal(m.data())) {
            const float by[4] = {m[0] * m[18], m[6] * m[18], m[12] * m[18], m[18]};
            out.colour = Times(out.colour, by);
            if (HalfOf(m[18]) != 0x3C00) out.translucentFold = true;
            return;
        }
        return AddColorMatrix(records, f, m.data(), out.requirement, !premultiplied);
    }
    case Filter::kColorHueRotate: {
        const auto angle = static_cast<float>(f.values.get_float_key("inputAngle", 0.0));
        if (angle == 0.0f) return;
        if (f.values.get_int_key("inputHSVSpace", 0) != 0) throw std::logic_error("NOT VERIFIED: a hue turned in HSV space");
        const float c = std::cos(angle), s = std::sin(angle);
        auto m = diagonal(0.2126f + 0.7873f * c - 0.2126f * s, 0.7152f + 0.2848f * c + 0.140f * s, 0.0722f + 0.9278f * c + 0.0722f * s, 1.0f);
        m[1] = 0.7152f * (1.0f - c) - 0.7152f * s, m[2] = 0.0722f * (1.0f - c) + 0.9278f * s;
        m[5] = 0.2126f * (1.0f - c) + 0.143f * s, m[7] = 0.0722f * (1.0f - c) - 0.283f * s;
        m[10] = 0.2126f * (1.0f - c) - 0.7873f * s, m[11] = 0.7152f * (1.0f - c) + 0.7152f * s;
        return AddColorMatrix(records, f, m.data(), out.requirement, true);
    }
    case Filter::kColorMonochrome: {
        // set_color_monochrome (0x18dea7dec): what is taken of each channel is the luminance in the colour's.
        const auto amount = static_cast<float>(f.values.get_float_key("inputAmount", 1.0)), bias = static_cast<float>(f.values.get_float_key("inputBias", 0.0));
        if (amount == 0.0f) return;
        float c[4] = {1, 1, 1, 1};
        f.values.get_float_color_key("inputColor", c);
        constexpr float kWeights[3] = {0.2126f, 0.7152f, 0.0722f};
        std::array<float, 20> m {};
        for (std::size_t row = 0; row < 3; ++row) {
            for (std::size_t column = 0; column < 3; ++column) m[5 * row + column] = c[row] * amount * kWeights[column] + (row == column ? 1.0f - amount : 0.0f);
            m[5 * row + 4] = c[row] * amount * bias;
        }
        m[18] = 1.0f - amount + c[3] * amount;
        return AddColorMatrix(records, f, m.data(), out.requirement, true);
    }
    case Filter::kMultiplyColor: {
        float c[4] = {1, 1, 1, 1};
        f.values.get_float_color_key("inputColor", c);
        float h[4];
        for (int i = 0; i < 4; ++i) h[i] = FloatOf(HalfOf(c[i]));
        if (h[0] == 1.0f && h[1] == 1.0f && h[2] == 1.0f && h[3] == 1.0f) return;
        if (records.empty() && !background) {
            out.colour = Times(out.colour, h);
            if (h[3] != 1.0f) out.translucentFold = true;
            return;
        }
        auto m = diagonal(h[0], h[1], h[2], h[3]);
        return AddColorMatrix(records, f, m.data(), out.requirement, true);
    }
    default:
        return;
    }
}

} // namespace

// The constructor's test (CMP W12, #0x1CE; ORR W8, W8, #0x80000 at 0x18dd1f1fc..0x18dd1f224): 0x80000 when input 462 has
// a value.
//@re D QuartzCore __ZN2CA6Render6FilterC2EjPNS0_6StringEPNS0_13KeyValueArrayE
void Filter::SetSourceSublayerName(std::string name) {
    sourceSublayerName = std::move(name);
    if (sourceSublayerName.empty()) flags &= ~kSourceSublayer;
    else flags |= kSourceSublayer;
}

// is_blend_mode's set cut to the types whose compositing_dod (5 for destIn, 3 for destOut, 4 for the rest) and whose blend are read;
// the backdrop-aware matrix (61) is one too. Any other type is not verified.
//@re D QuartzCore __ZNK2CA6Render6Filter13is_blend_modeEv
bool Filter::IsBlendMode(std::uint32_t type) {
    switch (type) {
    case kDestIn: case kDestOut: case kPlusD: case kPlusL: case kPlusLIgnoreAlpha: case kDarkenBlendMode: case kLightenBlendMode: case kClearIconBlendMode:
    case kScreenBlendMode: case kBackdropAwareVibrantColorMatrix: case kColorBurnBlendMode: case kColorDodgeBlendMode: case kColorBlendMode: case kDestOver:
    case kDifferenceBlendMode: case kExclusionBlendMode: case kHardLightBlendMode: case kHueBlendMode: case kLuminosityBlendMode: case kMultiplyBlendMode:
    case kOverlayBlendMode: case kSaturationBlendMode: case kSoftLightBlendMode: case kSourceAtop: return true;
    default: return false;
    }
}

//@own: a CAFilter of `type`, enabled (initWithType: stores _flags 1)
std::shared_ptr<Filter> Filter::Make(std::uint16_t type) {
    auto f = std::make_shared<Filter>();
    f->type = type;
    return f;
}

// The records come back in the array's order.
//@re D QuartzCore __ZN2CA3OGL15prepare_filtersERNS0_8RendererERNS0_5LayerEPNS_6Render10TypedArrayINS5_6FilterEEEbRNS0_17SourceRequirementEbPS7_
PreparedFilters PrepareFilters(std::span<const std::shared_ptr<const Filter>> filters, std::uint64_t colour, bool background) {
    PreparedFilters out;
    out.colour = colour;
    for (const auto& f : filters)
        if (f) PrepareOne(out, *f, false, background);
    return out;
}

//@re D QuartzCore __ZN2CA3OGL19can_filter_in_placeEPNS0_6FilterE
bool CanFilterInPlace(const FilterRecord& record) {
    if (record.hasMatrix) return record.filter == nullptr;
    if (record.filter == nullptr) return false;
    if ((record.filter->flags & 0x40100u) != 0x100u) return true;
    static constexpr std::uint16_t kOneToOne[] = {68,  104, 106, 108, 111, 112, 113, 115, 116, 119, 122, 127, 179,
                                                  222, 223, 528, 529, 530, 532, 550, 560, 574, 662, 715, 779};
    return std::find(std::begin(kOneToOne), std::end(kOneToOne), record.filter->type) != std::end(kOneToOne);
}

//@re D QuartzCore __ZN2CA3OGL23test_source_requirementENS0_17SourceRequirementERKNS_9TransformE
bool TestSourceRequirement(int requirement, const M::Transform& t) {
    const bool matrix = (t.flags & M::Transform::kMatrix) != 0;
    const double* m = t.m;
    switch (requirement) {
    case 0: return true;
    case 1: return !matrix || (m[3] == 0.0 && m[7] == 0.0);
    case 2: return !matrix || M::Mat4Impl::mat4_is_affine_with_z_translate(m);
    case 3: return !matrix || M::Mat4Impl::mat4_is_affine(m);
    case 4: return !matrix || (m[3] == 0.0 && m[7] == 0.0 && ((m[1] == 0.0 && m[4] == 0.0) || (m[0] == 0.0 && m[5] == 0.0)));
    case 5:
        return !matrix || (std::fabs(m[3]) < 0.000001 && std::fabs(m[7]) < 0.000001 && std::fabs(m[15] - 1.0) < 0.000001 &&
                           std::fabs((m[0] * m[0] + m[1] * m[1]) - (m[4] * m[4] + m[5] * m[5])) < 0.000001);
    case 6: return (t.flags & 0x17) == 0;
    case 7: return (t.flags & 0x1F) == 0;
    case 8: return (t.flags & 0x1F) == 0 && t.m[12] == 0.0 && t.m[13] == 0.0;
    default: return requirement < 0;
    }
}

namespace {

//@own: whether a gaussianBlur has one of the keys that cut it to its layer's rectangle
bool HasEdgeKey(const Filter& f) {
    return f.values.get_int_key("inputNormalizeEdges", 0) != 0 || f.values.get_int_key("inputNormalizeEdgesTransparent", 0) != 0 ||
           f.values.get_int_key("inputHardEdges", 0) != 0;
}

//@own: two rectangles met, emptied when they do not
M::Rect Met(const M::Rect& a, const M::Rect& b) {
    const double x = std::max(a.x, b.x), y = std::max(a.y, b.y), w = std::min(a.x + a.w, b.x + b.w) - x, h = std::min(a.y + a.h, b.y + b.h) - y;
    return w > 0.0 && h > 0.0 ? M::Rect {x, y, w, h} : M::Rect {a.x, a.y, 0.0, 0.0};
}

//@own: a rectangle grown by `g` on each side, emptied when a side is no longer positive
M::Rect Grown(M::Rect r, double g) {
    r.x -= g, r.y -= g, r.w += g + g, r.h += g + g;
    if (r.w <= 0.0 || r.h <= 0.0) r.w = r.h = 0.0;
    return r;
}

} // namespace

// get_bounds: a variableBlur is cut to its layer's rectangle (a backdrop layer's is get_backdrop_bounds), 0x18deb8cb8; a gaussianBlur under
// one of the edge keys, else a soft blur is not cut, 0x18dd7bfc8.
//@re D QuartzCore __ZNK2CA3OGL18GaussianBlurFilter10get_boundsEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
std::optional<M::Rect> BlurBounds(const Filter& f, const LayerFields& layer) {
    if (f.type == Filter::kVariableBlur || (f.type == Filter::kGaussianBlur && HasEdgeKey(f))) return layer.subclass == kSubclassBackdrop ? BackdropBounds(layer) : layer.bounds;
    return std::nullopt;
}

// The matrix record's flags (6, 0x46 for an opaque identity), the subclass's, or by type; a record that also holds a
// matrix ORs 0x40 when it is an opaque identity and clears 0x10 when not.
//@re D QuartzCore __ZN2CA3OGL12filter_flagsERKNS0_6FilterERKNS0_5LayerE
std::uint32_t FilterFlags(const FilterRecord& record) {
    const auto opaqueIdentity = [&] {
        const float* m = record.matrix;
        return m[3] == 0.0f && m[8] == 0.0f && m[13] == 0.0f && m[15] == 0.0f && m[16] == 0.0f && m[17] == 0.0f &&
               m[18] + m[19] == 1.0f;   // is_opaque_identity (0x18dea7c88)
    };
    std::uint32_t flags = 0;
    if (record.filter == nullptr) return opaqueIdentity() ? 0x46u : 6u;
    const Filter& f = *record.filter;
    switch (f.type) {
    case Filter::kGaussianBlur:
        // GaussianBlurFilter::filter_flags (0x18deb8588): 6 (14 under needs_dither), | 1 with no edge key.
        if (f.values.get_int_key("inputDither", 0) != 0)
            throw std::logic_error("NOT VERIFIED: needs_dither reads the layer's scale, not ported");
        if (f.values.get_int_key("inputNormalizeEdges", 0) != 0)
            throw std::logic_error("NOT VERIFIED: inputNormalizeEdges's flag reads the layer's scale, not ported");
        flags = f.values.get_int_key("inputNormalizeEdgesTransparent", 0) != 0 || f.values.get_int_key("inputHardEdges", 0) != 0 ? 6u : 7u;
        break;
    case Filter::kVariableBlur:
        // VariableBlurFilter::filter_flags (0x18deb8e14): 6, | 0x10 under inputNormalizeEdges without inputFade, | 1 with no edge key.
        if (f.values.get_int_key("inputDither", 0) != 0)
            throw std::logic_error("NOT VERIFIED: needs_dither reads the layer's scale, not ported");
        if (f.values.get_int_key("inputNormalizeEdges", 0) != 0) flags = f.values.get_int_key("inputFade", 0) != 0 ? 6u : 0x16u;
        else flags = f.values.get_int_key("inputNormalizeEdgesTransparent", 0) != 0 ? 6u : 7u;
        break;
    case Filter::kGlassBackground:
    case Filter::kGlassForeground: flags = 6; break;   // 0x18debbf64, 0x18debdcf4
    case Filter::kAlphaThreshold:
    case Filter::kColorHueRotate: flags = 6; break;
    default: flags = 0; break;
    }
    if (record.hasMatrix) flags = opaqueIdentity() ? flags | 0x40u : flags & ~0x10u;
    return flags;
}

// max(inputRadius (atom 426), get_glass_filter_fill_radius): the fill radius is 0 unless one of the BlurFill opacities
// (0x16D, 0x16E, 0x16F) is above 0, then inputBlurFillBlurRadius (0x16C).
//@re D QuartzCore __ZNK2CA3OGL10BlurFilter8identityEPKNS_6Render6FilterE
double BlurRadius(const Filter& f) {
    double fill = 0.0;
    if (f.values.get_float_key("inputBlurFillDarkenOpacity", 0.0) > 0.0 || f.values.get_float_key("inputBlurFillLightenOpacity", 0.0) > 0.0 ||
        f.values.get_float_key("inputBlurFillNormalOpacity", 0.0) > 0.0)
        fill = f.values.get_float_key("inputBlurFillBlurRadius", 0.0);
    const double radius = f.values.get_float_key("inputRadius", 0.0);
    return radius > fill ? radius : fill;
}

// The radius times dirty_scale_factor: the float 2.8 (0x40333333 at 0x18e118aa0) widened, 5.6 for a variableBlur (0x18deb8cac).
//@re D QuartzCore __ZNK2CA3OGL10BlurFilter18dirty_scale_factorEv
double BlurReach(const Filter& f) {
    return BlurRadius(f) * static_cast<double>(f.type == Filter::kVariableBlur ? 5.6f : std::bit_cast<float>(0x40333333u));
}

// identity_DOD and identity_ROI are FilterSubclass's (0x18dd7bfc0, 0x18dd92b6c): 0, so a subclassed filter maps both.
//@re D QuartzCore __ZNK2CA6Render14FilterSubclass12identity_DODEPKNS0_6FilterEPKNS0_5LayerE
bool FilterMapsRegions(const FilterRecord& record) {
    if (record.filter == nullptr) return false;
    const std::uint16_t type = record.filter->type;
    return type == Filter::kGaussianBlur || type == Filter::kVariableBlur || type == Filter::kGlassBackground || type == Filter::kGlassForeground;
}

// Grown when it is finite and not empty, then cut to get_bounds.
//@re D QuartzCore __ZNK2CA3OGL10BlurFilter3DODEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
M::Rect FilterDod(const FilterRecord& record, const LayerFields& layer, M::Rect rect) {
    const Filter& f = *record.filter;
    if (f.type == Filter::kGlassBackground) return GlassBackgroundDod(f, layer, rect);
    if (f.type == Filter::kGlassForeground) return GlassForegroundDod(f, rect);
    if (std::max(rect.w, rect.h) < std::numeric_limits<double>::max() && std::min(rect.w, rect.h) > 0.0) rect = Grown(rect, BlurReach(f));
    if (const std::optional<M::Rect> bounds = BlurBounds(f, layer); bounds && rect.w > 0.0 && rect.h > 0.0) rect = Met(rect, *bounds);
    return rect;
}

// Cut to get_bounds, then grown by the same reach.
//@re D QuartzCore __ZNK2CA3OGL10BlurFilter3ROIEPKNS_6Render6FilterEPKNS2_5LayerERNS_4RectE
M::Rect FilterRoi(const FilterRecord& record, const LayerFields& layer, M::Rect rect) {
    const Filter& f = *record.filter;
    if (f.type == Filter::kGlassBackground) return GlassBackgroundRoi(f, rect);
    if (f.type == Filter::kGlassForeground) return GlassForegroundDod(f, rect);   // the same code (0x18debdc1c)
    if (const std::optional<M::Rect> bounds = BlurBounds(f, layer); bounds && rect.w > 0.0 && rect.h > 0.0) rect = Met(rect, *bounds);
    if (std::max(rect.w, rect.h) < std::numeric_limits<double>::max() && std::min(rect.w, rect.h) > 0.0) rect = Grown(rect, BlurReach(f));
    return rect;
}

} // namespace Glassier::Render
