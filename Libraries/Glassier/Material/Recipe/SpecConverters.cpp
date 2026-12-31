// The sub-specs of a Spec converted at the shape's dimensions: the blur, the refraction, the edge
// bleed and the lensings; and the two context tests they share (a Spec length's unit, and whether
// the dark specular of an inactive window applies).
#include "RecipeInternal.h"

#include "Material/Recipe/Defaults.h"

#include <bit>
#include <cmath>

namespace Glassier::Material::Recipe {

namespace {

// The 48.0 a nil dimension stands for (MOV X8, #0x4048000000000000).
constexpr double NilDimension = 48.0;

//@own: the dimensions field of the context's Environment (an Optional<Dimensions>: minimum f64 +0 and its nil byte +8, largest f64 +16 and its nil byte +24, the optional's own nil byte +25)
const std::uint8_t* DimensionsOf(const ParametersContext& context) {
    return context.Bytes + EnvironmentDimensions;
}

} // namespace

// Equality of two Subvariant values (u16 payload, u8 tag at bit 16). A tag of 1 is a Subvariant.Kind:
// 52 named kinds, each equal to the same number of the other side's kind, and a last one (52) that
// every number above 0x33 matches; a payload above 0x34 stands for kind 0. Any other tag compares
// the payloads, against a right side whose tag is not 1.
//@re D DesignLibrary sub_195E5F470
bool SubvariantEqual(std::uint32_t lhs, std::uint32_t rhs) {
    const std::uint32_t lhsValue = lhs & 0xFFFF;
    const std::uint32_t rhsValue = rhs & 0xFFFF;
    const bool rhsIsKind = ((rhs >> 16) & 0xFF) == 1;
    if ((lhs & 0xFF0000) == 0x10000) {
        const std::uint32_t kind = lhsValue <= 0x34 ? lhsValue : 0;
        if (kind == 52) {
            return rhsIsKind && rhsValue > 0x33;
        }
        return rhsIsKind && rhsValue == kind;
    }
    if (rhsIsKind) {
        return false;
    }
    return lhsValue == rhsValue;
}

// Whether the dark specular of an inactive window applies. The base that always dims (tag -128,
// first word 4, the rest zero) asks the features (byte +16 not 2: true unless 0), then Defaults
// bit 0 of +157. Any other base: the features byte 0 says no; null or 2 asks the Defaults (+156 must
// be 1); then the subvariant must not be one of the kinds 22, 23, 24, 25. The Defaults' observer is
// null on a customer install, so their bytes are read plainly (the observed branch reads +52 and +53
// under the object's lock).
//@re D DesignLibrary sub_195ED53F0
bool InactiveDarkSpecularCondition(const ParametersContext& context) {
    const std::uint8_t* base = context.Bytes + ContextBase;
    const std::int8_t tag = static_cast<std::int8_t>(base[40]);
    const void* features = Load<const void*>(context.Bytes, EnvironmentFeatures);
    if (tag <= -97) {
        const std::uint64_t rest = Load<std::uint64_t>(base, 8) | Load<std::uint64_t>(base, 16) |
                                   Load<std::uint64_t>(base, 24) | Load<std::uint64_t>(base, 32);
        if (tag == -128 && Load<std::uint64_t>(base, 0) == 4 && rest == 0) {
            if (features != nullptr) {
                const std::uint8_t state = Load<std::uint8_t>(features, 16);
                if (state != 2) {
                    return state != 0;
                }
            }
            return (SharedDefaultsSettings().Byte13 & 1) != 0;
        }
    }
    bool askDefaults = features == nullptr;
    if (features != nullptr) {
        const std::uint8_t state = Load<std::uint8_t>(features, 16);
        if (state == 0) {
            return false;
        }
        askDefaults = state == 2;
    }
    if (askDefaults && SharedDefaultsSettings().Byte12 != 1) {
        return false;
    }
    const std::uint8_t* subvariant = context.Bytes + ContextSubvariant;
    const std::uint32_t value = Load<std::uint16_t>(subvariant, 0) | (std::uint32_t(subvariant[2]) << 16);
    if (SubvariantEqual(value, 65558) || SubvariantEqual(value, 65559) || SubvariantEqual(value, 65560)) {
        return false;
    }
    return !SubvariantEqual(value, 65561);
}

// A Spec length (a float, its unit in the fifth byte): unit 0 as it is, unit 1 negated and scaled by
// the minimum dimension, any other scaled by the largest (else the minimum). Both scales are taken
// in float.
//@re D DesignLibrary sub_195EEB5EC
float UnitValue(const ParametersContext& context, std::uint64_t value) {
    const float length = std::bit_cast<float>(static_cast<std::uint32_t>(value));
    const std::uint8_t unit = static_cast<std::uint8_t>(value >> 32);
    if (unit == 0) {
        return length;
    }
    const std::uint8_t* dimensions = DimensionsOf(context);
    if (unit == 1) {
        const bool nil = (Load<std::uint64_t>(dimensions, 8) & 0xFF) == 1 || dimensions[25] == 1;
        const float scale = nil ? 48.0f : static_cast<float>(Load<double>(dimensions, 0));
        return -(length * scale);
    }
    double scale = NilDimension;
    if (dimensions[25] != 1) {
        scale = dimensions[8] == 1 ? NilDimension : Load<double>(dimensions, 0);
        if (dimensions[24] != 1) {
            scale = Load<double>(dimensions, 16);
        }
    }
    return length * static_cast<float>(scale);
}

// The length at `index` of four; where the inactive dark specular applies and the length is not a
// plain one, it is held to the order of the plain lengths after it, then of those before it.
//@re D DesignLibrary sub_195EEC8EC
float OrderedUnitValue(std::uint64_t index, const std::uint64_t (&slots)[4], const ParametersContext& context) {
    if (index > 3) {
        __builtin_trap();
    }
    const float length = UnitValue(context, slots[index]);
    if (!InactiveDarkSpecularCondition(context)) {
        return length;
    }
    const auto unitOf = [&](std::uint64_t at) { return static_cast<std::uint8_t>(slots[at] >> 32); };
    const auto floatOf = [&](std::uint64_t at) { return std::bit_cast<float>(static_cast<std::uint32_t>(slots[at])); };
    if (unitOf(index) == 0) {
        return length;
    }
    if (index != 3) {
        for (std::uint64_t after = index + 1; after != 4; ++after) {
            if (unitOf(after) == 0 && floatOf(after) < length) {
                return floatOf(after);
            }
        }
        if (index == 0) {
            return length;
        }
    }
    std::uint64_t remaining = index;
    for (std::uint64_t before = 0;; ++before) {
        if (unitOf(before) == 0 && length < floatOf(before)) {
            return floatOf(before);
        }
        if (--remaining == 0) {
            return length;
        }
    }
}

// The Blur (40 bytes) of a Spec.Blur: its curve (at +56) doubled at the shape's dimension, the four
// lengths (at +20) in order, the four amounts (at +4) as they are, or, where the context's layers
// have bit 4 and the Spec's byte +104 is not 1, scaled by the curve and by twice the bound at +100
// and divided by the larger of the two, which then replaces the curve; and the float at +0.
//@re D DesignLibrary sub_195EE9290
void BlurFromSpec(const ParametersContext& context, const std::uint8_t* spec, std::uint8_t* result) {
    const std::uint8_t* dimensions = DimensionsOf(context);
    double scale = NilDimension;
    if (dimensions[25] != 1) {
        scale = dimensions[8] == 1 ? NilDimension : Load<double>(dimensions, 0);
        if (dimensions[24] != 1) {
            scale = Load<double>(dimensions, 16);
        }
    }
    alignas(8) std::uint8_t curve[48] = {};
    std::memcpy(curve, spec + 56, 42);
    float first = CurveEvaluate(curve, scale);
    first = first + first;
    float values[4];
    std::memcpy(values, spec + 4, 16);
    if ((context.Bytes[ContextLayers] & 0x10) != 0 && spec[104] != 1) {
        const float bound = Load<float>(spec, 100) + Load<float>(spec, 100);
        const float larger = first <= bound ? bound : first;
        values[0] = (first * values[0]) / larger;
        values[1] = (first * values[1]) / larger;
        values[2] = (bound * values[2]) / larger;
        values[3] = (bound * values[3]) / larger;
        first = larger;
    }
    std::uint64_t slots[4];
    for (std::size_t i = 0; i < 4; ++i) {
        slots[i] = std::uint64_t(Load<std::uint32_t>(spec, 20 + 8 * i)) | (std::uint64_t(spec[24 + 8 * i]) << 32);
    }
    const float r0 = OrderedUnitValue(0, slots, context);
    const float r1 = OrderedUnitValue(1, slots, context);
    const float r2 = OrderedUnitValue(2, slots, context);
    const float r3 = OrderedUnitValue(3, slots, context);
    Store<float>(result, 0, first);
    Store<float>(result, 4, r0);
    Store<float>(result, 8, r1);
    Store<float>(result, 12, r2);
    Store<float>(result, 16, r3);
    std::memcpy(result + 20, values, 16);
    Store<float>(result, 36, Load<float>(spec, 0));
}

// The Refraction (48 bytes and a float) of a Spec.Refraction: heights and amounts scaled by the
// minimum dimension (+0, +24) or the largest (+48, +72), each held between its bounds; -1.0; the
// depth (the pixel length less one, or 0 where the inactive dark specular applies); the float +96.
//@re D DesignLibrary sub_195EEC41C
void RefractionFromSpec(const ParametersContext& context, const std::uint8_t* spec, std::uint8_t* result) {
    const std::uint8_t* dimensions = DimensionsOf(context);
    double first = NilDimension;
    double second = NilDimension;
    if (dimensions[25] != 1) {
        const double minimum = Load<double>(dimensions, 0);
        const double largest = Load<double>(dimensions, 16);
        first = dimensions[8] == 1 ? NilDimension : minimum;
        second = dimensions[24] != 1 ? largest : first;
    }
    const double a = Load<double>(spec, 0) * first;
    const double c = Load<double>(spec, 24) * first;
    const double b = Load<double>(spec, 8);
    const double d = Load<double>(spec, 32);
    const double x0 = a >= b ? a : b;
    const double x1 = c >= d ? c : d;
    const double y0 = Load<double>(spec, 16);
    const double y1 = Load<double>(spec, 40);
    const double height = Load<double>(spec, 48) * second;
    const double heightFloor = Load<double>(spec, 56);
    const double heightLow = heightFloor <= height ? height : heightFloor;
    const double heightCeiling = Load<double>(spec, 64);
    const double amount = Load<double>(spec, 72) * second;
    const double amountFloor = Load<double>(spec, 80);
    const double amountCeiling = Load<double>(spec, 88);
    double depth = 0.0;
    if (!InactiveDarkSpecularCondition(context)) {
        depth = Load<double>(context.Bytes, EnvironmentPixelLength) + -1.0;
    }
    double amountHeld = amountFloor <= amount ? amount : amountFloor;
    if (amountCeiling < amountHeld) {
        amountHeld = amountCeiling;
    }
    const double heightHeld = heightCeiling < heightLow ? heightCeiling : heightLow;
    Store<double>(result, 0, x0 > y0 ? y0 : x0);
    Store<double>(result, 8, x1 > y1 ? y1 : x1);
    Store<double>(result, 16, heightHeld);
    Store<double>(result, 24, amountHeld);
    Store<double>(result, 32, -1.0);
    Store<double>(result, 40, depth);
    Store<float>(result, 48, Load<float>(spec, 96));
}

// The EdgeBleed (106 bytes) of a Spec.EdgeBleed: two lengths and a third held under the bound at +72,
// scaled by the largest dimension (else the minimum), the curve (at +0) at that dimension, 1.0, 0.0,
// and the 70 bytes from +80 (the YCC and the tail).
//@re D DesignLibrary sub_195EEC64C
void EdgeBleedFromSpec(const ParametersContext& context, const std::uint8_t* spec, std::uint8_t* result) {
    const std::uint8_t* dimensions = DimensionsOf(context);
    double scale = NilDimension;
    if (dimensions[25] != 1) {
        scale = Load<double>(dimensions, 16);
        if (dimensions[24] == 1) {
            scale = dimensions[8] == 1 ? NilDimension : Load<double>(dimensions, 0);
        }
    }
    const double first = Load<double>(spec, 56) * scale;
    const double second = Load<double>(spec, 48) * scale;
    const double third = Load<double>(spec, 64) * scale;
    const double bound = Load<double>(spec, 72);
    alignas(8) std::uint8_t curve[48] = {};
    std::memcpy(curve, spec, 42);
    const float curveValue = CurveEvaluate(curve, scale);
    Store<double>(result, 0, first);
    Store<double>(result, 8, second);
    Store<double>(result, 16, third < bound ? third : bound);
    Store<float>(result, 24, curveValue);
    Store<float>(result, 28, 1.0f);
    Store<float>(result, 32, 0.0f);
    std::memcpy(result + 36, spec + 80, 70);
}

// The Lensing (72 bytes) of a Spec.Lensing: its lengths scaled by the minimum dimension (48 where
// there is none), in the order Parameters keeps them.
//@re D DesignLibrary sub_195EEC7E0
void LensingFromSpec(const ParametersContext& context, const std::uint8_t* spec, std::uint8_t* result) {
    const std::uint8_t* dimensions = DimensionsOf(context);
    double scale = NilDimension;
    if (dimensions[25] != 1 && dimensions[8] != 1) {
        scale = Load<double>(dimensions, 0);
    }
    const double v1 = Load<double>(spec, 0) * scale;
    const double v2 = Load<double>(spec, 8) * scale;
    const float v3a = static_cast<float>(Load<double>(spec, 16) * scale);
    const float v3b = static_cast<float>(Load<double>(spec, 24) * scale);
    const float v4 = static_cast<float>(scale * Load<double>(spec, 32));
    const float v5 = static_cast<float>(scale * Load<double>(spec, 40));
    const float v0 = static_cast<float>(scale * Load<double>(spec, 48));
    Store<std::uint64_t>(result, 0, 0);
    Store<std::uint32_t>(result, 8, 0);
    Store<float>(result, 12, v3a);
    Store<float>(result, 16, v3b);
    Store<float>(result, 20, v4);
    Store<double>(result, 24, Load<double>(spec, 56));
    Store<float>(result, 32, v5);
    Store<float>(result, 36, v0);
    Store<double>(result, 40, Load<double>(spec, 64));
    Store<double>(result, 48, v1);
    Store<double>(result, 56, v2);
    Store<std::uint64_t>(result, 64, 0);
}

} // namespace Glassier::Material::Recipe
