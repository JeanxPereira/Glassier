// The optional sections of Parameters: their nil values, the cases of the two optionals whose nil is
// an extra inhabitant (the shadow's byte +144, the highlights' byte +268), the default face effects,
// and the equalities the conversion tests them with.
#include "RecipeInternal.h"

#include <initializer_list>

namespace Glassier::Material::Recipe {

// 144 zero bytes, the nil byte +144 set.
//@re D DesignLibrary sub_195ECF934
void ShadowNil(std::uint8_t* shadow) {
    std::memset(shadow, 0, 144);
    shadow[144] = 1;
}

//@re D DesignLibrary sub_195ECF958
void ShadowPresent(std::uint8_t* shadow) {
    shadow[144] = 0;
}

// 0 for a value; for nil (byte +144 set) the first word plus one.
//@re D DesignLibrary sub_195E7DA18
std::uint32_t OptionalShadowCase(const std::uint8_t* shadow) {
    if (shadow[144] != 0) {
        return Load<std::uint32_t>(shadow, 0) + 1;
    }
    return 0;
}

// Zeros through +267, and 2 in byte +268 (the value's own byte takes 0 or 1; 2 is nil).
//@re D DesignLibrary sub_195E7D8D4
void HighlightsNil(std::uint8_t* highlights) {
    std::memset(highlights, 0, 268);
    highlights[268] = 2;
}

// 0 for a value (byte +268 below 2), else the byte less one.
//@re D DesignLibrary sub_195E7D8C0
std::uint32_t OptionalHighlightsCase(const std::uint8_t* highlights) {
    const std::uint8_t tag = highlights[268];
    return tag < 2 ? 0 : static_cast<std::uint32_t>(tag) - 1;
}

// 320 zero bytes, then u64 0, u64 1, u64 0 and u32 0 (348 bytes).
//@re D DesignLibrary sub_195ECF8F4
void SiriWaveNil(std::uint8_t* siriWave) {
    std::memset(siriWave, 0, 320);
    Store<std::uint64_t>(siriWave, 320, 0);
    Store<std::uint64_t>(siriWave, 328, 1);
    Store<std::uint64_t>(siriWave, 336, 0);
    Store<std::uint32_t>(siriWave, 344, 0);
}

// 480 zero bytes and u32 2 (484 bytes).
//@re D DesignLibrary sub_195ECF8A8
void DimensionalityNil(std::uint8_t* dimensionality) {
    std::memset(dimensionality, 0, 480);
    Store<std::uint32_t>(dimensionality, 480, 2);
}

// The face effects (84 bytes) the Parameters fall back to: zeros, with the three fills of the YCC
// (+4) absent (bytes +32, +52, +72 set). The global (flt_1EDA46304) is built once under swift_once.
//@re D DesignLibrary sub_195ED3888
const std::uint8_t* DefaultFaceEffects() {
    static const auto face = [] {
        struct Face {
            alignas(8) std::uint8_t Bytes[88];
        } built{};
        built.Bytes[32] = 1;
        built.Bytes[52] = 1;
        built.Bytes[72] = 1;
        return built;
    }();
    return face.Bytes;
}

// The YCC (69 bytes): three floats, then three optional colors (16 bytes each, nil bytes +28, +48,
// +68): both absent, or both present and equal.
//@re D DesignLibrary sub_195ED7DB4
bool YCCEqual(const std::uint8_t* lhs, const std::uint8_t* rhs) {
    if (Load<float>(lhs, 0) != Load<float>(rhs, 0) || Load<float>(lhs, 4) != Load<float>(rhs, 4) ||
        Load<float>(lhs, 8) != Load<float>(rhs, 8)) {
        return false;
    }
    for (const std::size_t color : {std::size_t{12}, std::size_t{32}, std::size_t{52}}) {
        const std::uint8_t lhsNil = lhs[color + 16];
        const std::uint8_t rhsNil = rhs[color + 16];
        if (lhsNil == 1) {
            if (rhsNil != 1) {
                return false;
            }
            continue;
        }
        if (rhsNil == 1) {
            return false;
        }
        float a[4];
        float b[4];
        std::memcpy(a, lhs + color, 16);
        std::memcpy(b, rhs + color, 16);
        if (!ColorResolvedEqual(a, b)) {
            return false;
        }
    }
    return true;
}

// The Shadow (144 bytes): seven doubles, three floats, three optional colors (nil bytes +84, +104,
// +124), a float at +128 and a double at +136.
//@re D DesignLibrary sub_195ED8700
bool ShadowEqual(const std::uint8_t* lhs, const std::uint8_t* rhs) {
    for (std::size_t offset = 0; offset <= 48; offset += 8) {
        if (Load<double>(lhs, offset) != Load<double>(rhs, offset)) {
            return false;
        }
    }
    for (std::size_t offset = 56; offset <= 64; offset += 4) {
        if (Load<float>(lhs, offset) != Load<float>(rhs, offset)) {
            return false;
        }
    }
    for (const std::size_t color : {std::size_t{68}, std::size_t{88}, std::size_t{108}}) {
        const std::uint8_t lhsNil = lhs[color + 16];
        const std::uint8_t rhsNil = rhs[color + 16];
        if (lhsNil == 1) {
            if (rhsNil != 1) {
                return false;
            }
            continue;
        }
        if (rhsNil == 1) {
            return false;
        }
        float a[4];
        float b[4];
        std::memcpy(a, lhs + color, 16);
        std::memcpy(b, rhs + color, 16);
        if (!ColorResolvedEqual(a, b)) {
            return false;
        }
    }
    if (Load<float>(lhs, 128) != Load<float>(rhs, 128)) {
        return false;
    }
    return Load<double>(lhs, 136) == Load<double>(rhs, 136);
}

// The Blur (40 bytes): ten floats.
//@re D DesignLibrary sub_195ED869C
bool BlurEqual(const std::uint8_t* lhs, const std::uint8_t* rhs) {
    for (std::size_t offset = 0; offset < 40; offset += 4) {
        if (!(Load<float>(lhs, offset) == Load<float>(rhs, offset))) {
            return false;
        }
    }
    return true;
}

// The Highlights (269 bytes): two speculars, each with its angle, YCC and optional colors, the
// floats at +256..+264, and the two-valued byte +268.
//@re D DesignLibrary sub_195ED8068
bool HighlightsEqual(const std::uint8_t* lhs, const std::uint8_t* rhs) {
    if (Load<float>(lhs, 0) != Load<float>(rhs, 0) || Load<double>(lhs, 8) != Load<double>(rhs, 8)) {
        return false;
    }
    if (Load<double>(lhs, 16) != Load<double>(rhs, 16) || Load<float>(lhs, 24) != Load<float>(rhs, 24)) {
        return false;
    }
    if (!AngleEqual(Load<double>(lhs, 32), Load<double>(rhs, 32)) || Load<double>(lhs, 40) != Load<double>(rhs, 40) ||
        Load<double>(lhs, 48) != Load<double>(rhs, 48)) {
        return false;
    }
    if (!YCCEqual(lhs + 56, rhs + 56) || !AngleEqual(Load<double>(lhs, 128), Load<double>(rhs, 128))) {
        return false;
    }
    if (Load<double>(lhs, 136) != Load<double>(rhs, 136) || Load<float>(lhs, 144) != Load<float>(rhs, 144)) {
        return false;
    }
    if (!AngleEqual(Load<double>(lhs, 152), Load<double>(rhs, 152)) || Load<double>(lhs, 160) != Load<double>(rhs, 160) ||
        Load<double>(lhs, 168) != Load<double>(rhs, 168)) {
        return false;
    }
    if (!YCCEqual(lhs + 176, rhs + 176) || !AngleEqual(Load<double>(lhs, 248), Load<double>(rhs, 248)) ||
        Load<float>(lhs, 256) != Load<float>(rhs, 256)) {
        return false;
    }
    if (Load<float>(lhs, 260) != Load<float>(rhs, 260) || Load<float>(lhs, 264) != Load<float>(rhs, 264)) {
        return false;
    }
    return lhs[268] == rhs[268];
}

// The Lensing (48 bytes): six floats, an angle at +24, four floats.
//@re D DesignLibrary sub_195ED89CC
bool LensingEqual(const std::uint8_t* lhs, const std::uint8_t* rhs) {
    for (std::size_t offset = 0; offset < 24; offset += 4) {
        if (Load<float>(lhs, offset) != Load<float>(rhs, offset)) {
            return false;
        }
    }
    if (!AngleEqual(Load<double>(lhs, 24), Load<double>(rhs, 24))) {
        return false;
    }
    for (std::size_t offset = 32; offset < 48; offset += 4) {
        if (Load<float>(lhs, offset) != Load<float>(rhs, offset)) {
            return false;
        }
    }
    return true;
}

// The DarkSpecular (56 bytes): a double, three angles, three doubles.
//@re D DesignLibrary sub_195ED8294
bool DarkSpecularEqual(const std::uint8_t* lhs, const std::uint8_t* rhs) {
    if (Load<double>(lhs, 0) != Load<double>(rhs, 0)) {
        return false;
    }
    if (!AngleEqual(Load<double>(lhs, 8), Load<double>(rhs, 8)) || !AngleEqual(Load<double>(lhs, 16), Load<double>(rhs, 16)) ||
        !AngleEqual(Load<double>(lhs, 24), Load<double>(rhs, 24))) {
        return false;
    }
    return Load<double>(lhs, 32) == Load<double>(rhs, 32) && Load<double>(lhs, 40) == Load<double>(rhs, 40) &&
           Load<double>(lhs, 48) == Load<double>(rhs, 48);
}

} // namespace Glassier::Material::Recipe
