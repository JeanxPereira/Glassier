// The Parameters schema of RegularRecipe: ApplyPostProcessing and DisableUncessaryLayers, with the
// setters of the Parameters' optionals they write through, 26B131.
#include "RegularRecipeInternal.h"

#include <bit>
#include <cmath>

namespace Glassier::Material::Recipe {
namespace {

constexpr std::size_t ShadowAt = 24, BlurAt = 172, RefractionAt = 216, EdgeBleedAt = 360, HighlightsAt = 488;

// The shadow (144 bytes, nil at +144): the nil one reads as zero with the three nil fills of its YCC.
//@own: the read of the Parameters' optional shadow the steps make before an edit
void ReadShadow(const std::uint8_t* p, std::uint8_t* image) {
    std::memcpy(image, p + ShadowAt, 145);
    if (OptionalShadowCase(image) == 1) {
        std::memset(image, 0, 144);
        image[84] = image[104] = image[124] = 1;
    }
}

//@own: the read of the Parameters' optional blur (nil at +40) the steps make before an edit
void ReadBlur(const std::uint8_t* p, std::uint8_t* image) {
    if (p[BlurAt + 40] == 1) {
        std::memset(image, 0, 40);
    } else {
        std::memcpy(image, p + BlurAt, 40);
    }
}

//@own: the read of the Parameters' optional edge bleed (nil when the high byte of +104 is 2)
void ReadEdgeBleed(const std::uint8_t* p, std::uint8_t* image) {
    if ((Load<std::uint16_t>(p, EdgeBleedAt + 104) & 0xFF00) == 0x200) {
        std::memset(image, 0, 106);
        image[64] = image[84] = image[104] = 1;
    } else {
        std::memcpy(image, p + EdgeBleedAt, 106);
    }
}

//@own: the read of a Parameters' optional lensing (48 bytes, nil at +48)
void ReadLensing(const std::uint8_t* p, std::size_t at, std::uint8_t* image) {
    if (p[at + 48] == 1) {
        std::memset(image, 0, 48);
    } else {
        std::memcpy(image, p + at, 48);
    }
}

} // namespace

//@re D DesignLibrary sub_195ED0D6C
void SetShadow(std::uint8_t* p, const std::uint8_t* image) {
    const auto d = [&](std::size_t i) { return Load<double>(image, 8 * i); };
    alignas(8) std::uint8_t value[145] = {};
    if (d(0) == 0.0 && d(1) == 0.0 && d(2) == 0.0 && d(3) == 0.0 && d(4) == 0.0 && d(5) == 0.0 && d(6) == 0.0 &&
        Load<float>(image, 56) == 0.0f && Load<float>(image, 60) == 0.0f && Load<float>(image, 64) == 0.0f &&
        image[84] == 1 && image[104] == 1 && image[124] == 1 && Load<float>(image, 128) == 0.0f && d(17) == 0.0) {
        ShadowNil(value);
    } else {
        std::memcpy(value, image, 144);
        ShadowPresent(value);
    }
    std::memcpy(p + ShadowAt, value, 145);
}

//@re D DesignLibrary sub_195ED0CE8
void SetBlur(std::uint8_t* p, const std::uint8_t* image) {
    std::uint64_t w[5];
    std::memcpy(w, image, sizeof w);
    std::uint8_t nil = 0;
    if ((w[0] & 0x7FFFFFFF7FFFFFFFull) == 0 && (w[1] & 0x7FFFFFFF7FFFFFFFull) == 0 &&
        (w[2] & 0x7FFFFFFF7FFFFFFFull) == 0 && (w[3] & 0x7FFFFFFF7FFFFFFFull) == 0 &&
        (w[4] & 0x7FFFFFFF7FFFFFFFull) == 0) {
        std::memset(w, 0, sizeof w);
        nil = 1;
    }
    std::memcpy(p + BlurAt, w, sizeof w);
    p[BlurAt + 40] = nil;
}

//@re D DesignLibrary sub_195ED0C24
void SetEdgeBleed(std::uint8_t* p, const std::uint8_t* image) {
    std::uint64_t w[6];
    std::memcpy(w, image, sizeof w);
    std::uint16_t last = Load<std::uint16_t>(image, 104);
    std::uint8_t tail[64];
    std::memcpy(tail, image + 40, 64);
    if ((w[0] & 0x7FFFFFFFFFFFFFFFull) == 0 && (w[1] & 0x7FFFFFFFFFFFFFFFull) == 0 &&
        (w[2] & 0x7FFFFFFFFFFFFFFFull) == 0 && (w[3] & 0x7FFFFFFF) == 0 &&
        ((w[3] & 0x7FFFFFFF00000000ull) | (w[4] & 0x7FFFFFFF7FFFFFFFull)) == 0 &&
        (w[5] & 0x7FFFFFFF7FFFFFFFull) == 0 && image[64] == 1 &&
        (Load<std::uint64_t>(image, 80) & 0xFF00000000ull) == 0x100000000ull && (last & 0x1FF) == 1) {
        std::memset(w, 0, sizeof w);
        std::memset(tail, 0, sizeof tail);
        last = 512;
    }
    std::memcpy(p + EdgeBleedAt, w, 40);
    std::memcpy(p + EdgeBleedAt + 40, tail, 64);
    Store<std::uint16_t>(p, EdgeBleedAt + 104, last);
}

// The lensing setters (the same body for the content lensing sub_195ED0EF0, the backdrop lensing
// sub_195ED0FB4 and the background aberration lensing sub_195ED19BC): nil where its numbers are zero.
//@re D DesignLibrary sub_195ED0EF0
void SetLensing(std::uint8_t* p, std::size_t at, const std::uint8_t* image) {
    constexpr std::uint64_t Magnitude = 0x7FFFFFFF7FFFFFFFull;
    std::uint64_t w[6];
    std::memcpy(w, image, sizeof w);
    std::uint8_t nil = 0;
    if ((w[0] & Magnitude) == 0 && (w[1] & Magnitude) == 0 && (w[2] & Magnitude) == 0 &&
        AngleEqual(std::bit_cast<double>(w[3]), 0.0) && (w[4] & Magnitude) == 0 && (w[5] & Magnitude) == 0) {
        std::memset(w, 0, sizeof w);
        nil = 1;
    }
    std::memcpy(p + at, w, sizeof w);
    p[at + 48] = nil;
}

// The dark specular, nil where it is the neutral one: no angles, a spread of 1, no amount.
//@re D DesignLibrary sub_195ED1A80
void SetDarkSpecular(std::uint8_t* p, const std::uint64_t* w) {
    constexpr std::uint64_t Magnitude = 0x7FFFFFFFFFFFFFFFull;
    std::uint64_t out[7] = {w[0], w[1], w[2], w[3], w[4], w[5], w[6]};
    std::uint8_t nil = 0;
    if (std::bit_cast<double>(w[0]) == 0.0 && AngleEqual(std::bit_cast<double>(w[1]), 0.0) &&
        AngleEqual(std::bit_cast<double>(w[2]), 0.0) && AngleEqual(std::bit_cast<double>(w[3]), 0.0) &&
        std::bit_cast<double>(w[4]) == 1.0 && (w[5] & Magnitude) == 0 && (w[6] & Magnitude) == 0) {
        std::memset(out, 0, sizeof out);
        nil = 1;
    }
    std::memcpy(p + 832, out, sizeof out);
    p[888] = nil;
}

// The blur's distances held between the refraction's.
//@re D DesignLibrary sub_195ECFC00
void BlurLimitByRefraction(float* result, const std::uint8_t* refraction) {
    const double v2 = Load<double>(refraction, 24);
    float v3;
    if (v2 == 0.0 || Load<double>(refraction, 16) == 0.0 || Load<float>(refraction, 48) == 0.0f) {
        v3 = 0.0f;
    } else {
        v3 = static_cast<float>(v2);
    }
    const float epsilon = std::bit_cast<float>(0x39B504F3u);
    float v4 = result[4];
    if (v3 < v4) {
        float v5 = result[3];
        if (v3 >= v5) {
            const float v12 = v4 - v5;
            const float v13 = std::fabs(v4 - v5);
            float v14;
            if (v4 < v3) {
                v14 = result[8];
            } else {
                v4 = result[3];
                v14 = result[7];
            }
            float v15 = result[7] + (v3 - v5) * ((result[8] - result[7]) / v12);
            if (!(v13 > epsilon)) {
                v3 = v4;
                v15 = v14;
            }
            result[4] = v3;
            result[8] = v15;
        } else {
            const float v6 = result[2];
            const float v7 = v5 - v6;
            const float v8 = std::fabs(v5 - v6);
            float v9;
            if (v5 < v3) {
                v9 = result[7];
            } else {
                v5 = result[2];
                v9 = result[6];
            }
            const float v10 = result[6] + (v3 - v6) * ((result[7] - result[6]) / v7);
            float v11;
            if (v8 > epsilon) {
                v11 = v10;
            } else {
                v3 = v5;
                v11 = v9;
            }
            result[7] = v11;
            result[3] = v3;
            result[4] = v3;
        }
    }
}

// What the layers the parameters still ask for scale: the shadow by its opacity, the edge bleed by
// its amount, the blur by its radius and opacity, and the blur's distances by the refraction.
//@re D DesignLibrary sub_195EBE520
void LayerOpacityFactors(std::uint8_t* p) {
    alignas(8) std::uint8_t shadow[152];
    std::memcpy(shadow, p + ShadowAt, 145);
    const std::uint32_t shadowCase = OptionalShadowCase(shadow);
    const double shadowFactor = (Load<float>(p, 152) == 0.0f || shadowCase == 1) ? 0.0 : 1.0;
    double bleedFactor = 0.0;
    if ((Load<std::uint16_t>(p, 464) & 0xFF00) != 512) {
        bleedFactor = (Load<double>(p, 368) != 0.0 && Load<double>(p, 360) != 0.0) ? 1.0 : 0.0;
        if (Load<float>(p, 384) == 0.0f) bleedFactor = 0.0;
    }
    double blurFactor = 0.0;
    if (p[212] != 1) {
        blurFactor = ((Load<std::uint64_t>(p, 172) & 0x7FFFFFFF) == 0 || (Load<std::uint32_t>(p, 208) & 0x7FFFFFFF) == 0)
                         ? 0.0
                         : 1.0;
    }

    alignas(8) std::uint8_t image[152];
    ReadShadow(p, image);
    Store<double>(image, 40, Load<double>(image, 40) * shadowFactor);
    SetShadow(p, image);
    ReadShadow(p, image);
    Store<double>(image, 48, Load<double>(image, 48) * shadowFactor);
    SetShadow(p, image);
    ReadShadow(p, image);
    Store<float>(image, 128, static_cast<float>(shadowFactor * static_cast<double>(Load<float>(image, 128))));
    SetShadow(p, image);
    ReadShadow(p, image);
    Store<double>(image, 136, Load<double>(image, 136) * bleedFactor);
    SetShadow(p, image);
    std::memcpy(shadow, p + ShadowAt, 145);
    if (OptionalShadowCase(shadow) == 1 || Load<double>(p, 160) == 0.0) {
        ReadShadow(p, image);
        Store<std::uint64_t>(image, 40, 0);
        SetShadow(p, image);
    }
    alignas(8) std::uint8_t edge[112];
    ReadEdgeBleed(p, edge);
    Store<double>(edge, 16, Load<double>(edge, 16) * bleedFactor);
    SetEdgeBleed(p, edge);
    ReadEdgeBleed(p, edge);
    Store<float>(edge, 24, static_cast<float>(bleedFactor * static_cast<double>(Load<float>(edge, 24))));
    SetEdgeBleed(p, edge);
    alignas(8) std::uint8_t blur[48];
    ReadBlur(p, blur);
    Store<float>(blur, 0, static_cast<float>(blurFactor * static_cast<double>(Load<float>(blur, 0))));
    SetBlur(p, blur);
    ReadBlur(p, blur);
    Store<float>(blur, 36, static_cast<float>(blurFactor * static_cast<double>(Load<float>(blur, 36))));
    SetBlur(p, blur);
    alignas(8) std::uint8_t refraction[56] = {};
    if (p[268] != 1) std::memcpy(refraction, p + RefractionAt, 52);
    ReadBlur(p, blur);
    float distances[10];
    std::memcpy(distances, blur, 40);
    BlurLimitByRefraction(distances, refraction);
    std::memcpy(blur, distances, 40);
    SetBlur(p, blur);
}

// The SDR adjustment: the highlights' HDR gain becomes 1 (nil where the highlights hold nothing
// else), and the SDR adjustment's first float 10000.
//@re D DesignLibrary sub_195E7CB60
void SDRAdjustment(std::uint8_t* p) {
    alignas(8) std::uint8_t image[272] = {};
    std::memcpy(image, p + HighlightsAt, 269);
    if (OptionalHighlightsCase(image) == 1) {
        std::memset(image, 0, 269);
        for (const std::size_t flag : {84, 104, 124, 204, 224, 244}) image[flag] = 1;
    }
    Store<float>(image, 0, 1.0f);
    alignas(8) std::uint8_t zero[272] = {};
    for (const std::size_t flag : {84, 104, 124, 204, 224, 244}) zero[flag] = 1;
    if (HighlightsEqual(image, zero)) {
        HighlightsNil(image);
    }
    std::memcpy(p + HighlightsAt, image, 269);

    std::uint64_t first = 0x461C3C00, second = 0;
    std::uint8_t third[16] = {};
    if (p[1024] != 1) {
        std::memcpy(third, p + 1008, 16);
        second = Load<std::uint32_t>(p, 1000);
        first = (static_cast<std::uint64_t>(Load<std::uint32_t>(p, 996)) << 32) | 0x461C3C00;
    }
    Store<std::uint64_t>(p, 992, first);
    Store<std::uint64_t>(p, 1000, second);
    std::memcpy(p + 1008, third, 16);
    p[1024] = 0;
}

// PostProcessing (sub_195EF3DAC) with the factor 1.0 returns at once (FCMP D8, #1.0; B.EQ); then
// the SDR adjustment where the flags' byte 1 has bit 0x80.
//@re D DesignLibrary DesignLibrary_GlassRecipes_ApplyPostProcessing_Schema_method5
void ApplyPostProcessing(Parameters& parameters, const ParametersContext& context, Seams&) {
    if ((context.Bytes[ContextFlags + 1] & 0x80) != 0) SDRAdjustment(parameters.Bytes);
}

// One side of the refraction (52 bytes at 216, nil at +52), its two numbers at `side`, cleared; nil where nothing else is left of it.
//@own: the two branches of sub_195EBD0F0 that differ only in the side they clear
void DisableRefraction(std::uint8_t* p, std::size_t side) {
    std::uint8_t* const refraction = p + RefractionAt;
    const bool nil = refraction[52] == 1;
    if (!nil) std::memset(refraction + side, 0, 16);
    bool empty = nil || Load<float>(refraction, 48) == 0.0f;
    for (std::size_t at = 0; at < 48; at += 8) empty = empty && (nil || Load<double>(refraction, at) == 0.0);
    if (empty) std::memset(refraction, 0, 52);
    refraction[52] = empty ? 1 : 0;
}

// The layers the recipe does not ask for lose what they would draw. This port has the branches of
// the layers the glasses here leave out; a bit outside them that is clear is a seam.
//@re D DesignLibrary sub_195EBD0F0
void DisableUncessaryLayersOf(std::uint8_t* p, std::uint64_t layers, Seams& seams) {
    struct Unported {
        std::uint64_t Bits;
        const char* Name;
    };
    static constexpr Unported unported[] = {
        {0x200, "DisableUncessaryLayers: the highlights (layer 0x200 clear)"},
        {0x40000, "DisableUncessaryLayers: the SDR adjustment (layer 0x40000 clear)"},
    };
    for (const Unported& entry : unported) {
        if ((layers & entry.Bits) == 0) seams.Hit(entry.Name);
    }

    if ((layers & 0x2001) == 0) {
        // The shadow (145 bytes at 24) without its opacity: nil where nothing else is left of it (sub_195ED0D6C).
        std::uint8_t* const shadow = p + 24;
        const bool nil = OptionalShadowCase(shadow) == 1;
        if (!nil) Store<float>(shadow, 128, 0.0f);
        bool empty = nil || (shadow[84] == 1 && shadow[104] == 1 && shadow[124] == 1 && Load<double>(shadow, 136) == 0.0);
        for (std::size_t at = 0; at < 56; at += 8) empty = empty && (nil || Load<double>(shadow, at) == 0.0);
        for (std::size_t at = 56; at < 68; at += 4) empty = empty && (nil || Load<float>(shadow, at) == 0.0f);
        if (empty) ShadowNil(shadow);
        else ShadowPresent(shadow);
    }

    alignas(8) std::uint8_t image[64];
    if ((layers & 0x2) == 0) {
        // The blur without its radius.
        ReadBlur(p, image);
        Store<std::uint32_t>(image, 0, 0);
        SetBlur(p, image);
    }
    if ((layers & 0x4) == 0) {
        // The face effects whole: no opacity, a matrix that changes nothing, its three fills absent; the two scales kept. (The nil it would
        // take when they are the default's is never reached: the default's white is 0, sub_195ED3888.)
        const std::uint8_t* const from = p[356] == 1 ? DefaultFaceEffects() : p + ParametersFace;
        const std::uint32_t first = Load<std::uint32_t>(from, 76), second = Load<std::uint32_t>(from, 80);
        std::memset(p + ParametersFace, 0, 85);
        Store<std::uint64_t>(p, ParametersFace + 8, 0x3F8000003F800000ull);
        for (const std::size_t nil : {32, 52, 72}) p[ParametersFace + nil] = 1;
        Store<std::uint32_t>(p, ParametersFace + 76, first);
        Store<std::uint32_t>(p, ParametersFace + 80, second);
    }
    if ((layers & 0x8) == 0) DisableRefraction(p, 0);
    if ((layers & 0x10) == 0) DisableRefraction(p, 16);
    if ((layers & 0x20) == 0) {
        ReadLensing(p, 1032, image);
        Store<std::uint32_t>(image, 4, 0);
        Store<std::uint32_t>(image, 16, 0);
        SetLensing(p, 1032, image);
    }
    if ((layers & 0x8100000) == 0) {
        ReadLensing(p, 1088, image);
        Store<std::uint32_t>(image, 4, 0);
        Store<std::uint32_t>(image, 16, 0);
        SetLensing(p, 1088, image);
    }
    if ((layers & 0x100020) != 0x100000) {
        // The control content lensing: nil.
        Store<std::uint64_t>(p, 1160, 0);
        std::memset(p + 1144, 0, 16);
        p[1168] = 1;
    }
    if ((layers & 0x40) == 0) {
        // The edge bleed without its first two lengths, and the shadow without the one that follows it.
        alignas(8) std::uint8_t wide[152] = {};
        ReadEdgeBleed(p, wide);
        std::memset(wide, 0, 16);
        SetEdgeBleed(p, wide);
        ReadShadow(p, wide);
        Store<double>(wide, 136, 0.0);
        SetShadow(p, wide);
    }
    if ((layers & 0x4000) == 0) {
        float f = Load<float>(p, 1232);
        double d = Load<double>(p, 1240);
        if (p[1248] == 1) {
            f = 0.0f;
            d = 0.0;
        }
        const bool zero = f == 0.0f && d == 0.0;
        Store<std::uint64_t>(p, 1232, zero ? 0 : std::bit_cast<std::uint32_t>(f));
        Store<double>(p, 1240, zero ? 0.0 : d);
        p[1248] = zero ? 1 : 0;
    }
    if ((layers & 0x8000) == 0) {
        float f = Load<float>(p, 1208);
        double d = Load<double>(p, 1216);
        if (p[1224] == 1) {
            f = 0.0f;
            d = 0.0;
        }
        const bool zero = f == 0.0f && d == 0.0;
        Store<std::uint64_t>(p, 1208, zero ? 0 : std::bit_cast<std::uint32_t>(f));
        Store<double>(p, 1216, zero ? 0.0 : d);
        p[1224] = zero ? 1 : 0;
    }
    if ((layers & 0x10000) == 0) {
        double a = Load<double>(p, 1272), b = Load<double>(p, 1280);
        if (p[1288] == 1) a = b = 0.0;
        const bool zero = a == 0.0 && b == 0.0;
        std::memset(p + 1256, 0, 16);
        Store<double>(p, 1272, zero ? 0.0 : a);
        Store<double>(p, 1280, zero ? 0.0 : b);
        p[1288] = zero ? 1 : 0;
    }
    if ((layers & 0x1000000) == 0) {
        // The intelligence: nil where it holds nothing.
        double last = 0.0;
        float first = 0.0f;
        std::uint64_t middle[2] = {0, 0};
        if (p[928] != 1) {
            last = Load<double>(p, 920);
            middle[0] = Load<std::uint64_t>(p, 904);
            middle[1] = Load<std::uint64_t>(p, 912);
            first = Load<float>(p, 896);
        }
        std::uint64_t head = 0, kept[2] = {0, 0};
        std::uint8_t nil;
        if (first == 0.0f && std::bit_cast<double>(middle[0]) == 0.0 && std::bit_cast<double>(middle[1]) == 0.0 &&
            last == 0.0) {
            nil = 1;
            last = 0.0;
        } else {
            nil = 0;
            head = std::bit_cast<std::uint32_t>(first);
            kept[0] = middle[0];
            kept[1] = middle[1];
        }
        Store<std::uint64_t>(p, 896, head);
        Store<std::uint64_t>(p, 904, kept[0]);
        Store<std::uint64_t>(p, 912, kept[1]);
        Store<double>(p, 920, last);
        p[928] = nil;
    }
    if ((layers & 0x4000000) == 0) {
        ReadLensing(p, 936, image);
        Store<std::uint32_t>(image, 4, 0);
        Store<std::uint32_t>(image, 16, 0);
        SetLensing(p, 936, image);
    }
    if ((layers & 0x8000000) == 0) {
        // The Siri wave (348 bytes at 1296): copied, its copy destroyed, and the field set to the nil
        // one (sub_195ECF8F4) before the copy moves in.
        SiriWaveNil(p + 1296);
    }
    if ((layers & 0x10000000) == 0) {
        // The blur fill: nil.
        std::memset(p + ParametersBlurFill, 0, 16);
        p[ParametersBlurFill + 16] = 1;
    }
    if ((layers & 0x20000) == 0) {
        // The tinting without its opacity, nil where its three distances are zero.
        float distances[3] = {};
        if (p[ParametersTinting + 16] != 1) std::memcpy(distances, p + ParametersTinting + 4, sizeof distances);
        const bool zero = distances[0] == 0.0f && distances[1] == 0.0f && distances[2] == 0.0f;
        if (zero) std::memset(distances, 0, sizeof distances);
        Store<float>(p, ParametersTinting, 0.0f);
        std::memcpy(p + ParametersTinting + 4, distances, sizeof distances);
        p[ParametersTinting + 16] = zero ? 1 : 0;
    }
    if ((layers & 0x20000000) == 0) {
        // The ring shadow (40 bytes at 784) without its fourth number, nil where the others are zero.
        double ring[5] = {};
        if (p[824] != 1) std::memcpy(ring, p + 784, sizeof ring);
        ring[3] = 0.0;
        const bool empty = ring[0] == 0.0 && ring[1] == 0.0 && ring[2] == 0.0 && ring[4] == 0.0;
        if (empty) std::memset(ring, 0, sizeof ring);
        std::memcpy(p + 784, ring, sizeof ring);
        p[824] = empty ? 1 : 0;
    }
    if ((layers & 0x40000000) == 0) {
        // The dark specular without its first and sixth numbers; a nil one is the neutral one (xmmword_195F94AB0: 0, 1).
        std::uint64_t specular[7] = {0, 0, 0, 0, std::bit_cast<std::uint64_t>(1.0), 0, 0};
        if (p[ParametersDarkSpecular + 56] != 1) std::memcpy(specular, p + ParametersDarkSpecular, sizeof specular);
        specular[0] = specular[5] = 0;
        SetDarkSpecular(p, specular);
    }
    if ((layers & 0x100000000ull) == 0) {
        DimensionalityNil(p + 1648);
    }
    if ((layers & 0x8000000) == 0) {
        // The contour gradient (48 bytes at 2136): the default (sub_195ED69D8 over sub_195ED687C: a
        // zero word, two opaque blacks, zeros) where it is nil, present.
        if (p[2188] == 1) {
            alignas(8) std::uint8_t contour[48] = {};
            const ResolvedColor black = ResolvedSRGB(0.0f, 0.0f, 0.0f, 1.0f);
            Store<ResolvedColor>(contour, 4, black);
            Store<ResolvedColor>(contour, 20, black);
            std::memcpy(p + 2136, contour, 48);
        }
        Store<std::uint32_t>(p, 2184, 0);
        p[2188] = 0;
    }
    LayerOpacityFactors(p);
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_DisableUncessaryLayers_Schema_method5
void DisableUncessaryLayers(Parameters& parameters, const ParametersContext& context, Seams& seams) {
    DisableUncessaryLayersOf(parameters.Bytes, Load<std::uint64_t>(context.Bytes, ContextLayers), seams);
}

} // namespace Glassier::Material::Recipe
