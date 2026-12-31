// The range the background's output SDF covers: the union of the extents of the effects the
// Parameters have (DesignLibrary, 26B131, each the same on 26A434). A range whose lower bound passes its upper traps in Apple's code;
// here it is left as computed.
#include "RecipeInternal.h"

#include <Glassier/Material/GlassRecipe.h>

#include <cmath>

namespace Glassier::Material::Recipe {
namespace {

// The brightness curve of an opacity: the logarithm over a floor of 0.005, climbing linearly from
// 0.505; 0 under 0.005.
//@re D DesignLibrary sub_195EB6150
double OpacityCurve(float opacity) {
    const double value = opacity;
    if (opacity >= 0.505) return (std::fmin(value, 1.0) + -0.505) / 0.495 * 0.05 + 1.65;
    double result = 0.0;
    if (value > 0.005) {
        double above = value + -0.005;
        if (above < 0.0) above = 0.0;
        result = std::log(above + above) * 0.3 + 1.65;
        if (result < 0.0) return 0.0;
    }
    return result;
}

//@re D DesignLibrary sub_195ED2B84
void ShadowExtent(const std::uint8_t* shadow, double& lower, double& upper) {
    double high = -Load<double>(shadow, 32);
    double low = high - std::fabs(Load<double>(shadow, 24));
    const double radius = Load<double>(shadow, 48);
    if (radius > 0.0) {
        const double reach = radius * OpacityCurve(Load<float>(shadow, 128));
        if (low > 0.0) low = 0.0;
        if (reach >= high) high = reach + 0.0;
    }
    lower = low;
    upper = high;
}

//@re D DesignLibrary sub_195ED2C14
bool BlurExtent(const std::uint8_t* blur, double& lower, double& upper) {
    float first = Load<float>(blur, 4);
    float second = Load<float>(blur, 8);
    const float last = Load<float>(blur, 16);
    if (!(first < second && Load<float>(blur, 20) == Load<float>(blur, 24))) second = first;
    if (last > second) first = second;
    if (first >= last) return false;
    lower = double(first);
    upper = double(last + 1.0f);
    return true;
}

//@re D DesignLibrary sub_195ED2C78
void RefractionExtent(const std::uint8_t* refraction, float& lower, double& upper) {
    double height = std::fabs(Load<double>(refraction, 0));
    const double outer = std::fabs(Load<double>(refraction, 16));
    if (outer > height) height = outer;
    double low = -height;
    double result = 0.0;
    if (Load<float>(refraction, 48) != 0.0f) {
        const double from = Load<double>(refraction, 32);
        const double to = Load<double>(refraction, 40);
        if (from <= to) {
            result = to + 1.0;
            if (from < low) low = from;
            if (result < 0.0) result = 0.0;
        }
    }
    lower = float(low);
    upper = result;
}

//@re D DesignLibrary sub_195ED2CF4
void EdgeBleedExtent(const std::uint8_t* bleed, float& lower, double& upper) {
    double low = -std::fabs(Load<double>(bleed, 8));
    const float from = Load<float>(bleed, 28);
    const float to = Load<float>(bleed, 32);
    double result = 0.0;
    if (from < to) {
        const float end = to + 1.0f;
        if (double(from) < low) low = double(from);
        if (!(end < 0.0f)) result = double(end);
    }
    lower = float(low);
    upper = result;
}

//@re D DesignLibrary sub_195ED2D5C
void RingShadowExtent(const std::uint8_t* ring, float& lower, double& upper) {
    double result = 1.0;
    const double radius = Load<double>(ring, 16);
    if (radius > 0.0) {
        const double reach = OpacityCurve(Load<float>(ring, 24)) * (radius + Load<double>(ring, 8));
        result = std::fmax(reach + 0.0, 1.0);
    }
    lower = float(-1.0);
    upper = result;
}

} // namespace

//@re D DesignLibrary sub_195ED1078
void GlassLayerExtent(const Parameters& parameters, double& lowerResult, double& upperResult) {
    const std::uint8_t* p = parameters.Bytes;
    const std::uint8_t* shadow = p + 24;
    const std::uint8_t* blur = p + 172;
    const std::uint8_t* refraction = p + 216;
    const std::uint8_t* face = p + 272;
    const std::uint8_t* bleed = p + 360;
    const std::uint8_t* ring = p + 784;
    const std::uint8_t* dark = p + 832;
    double lower = 0.0, upper = 0.0;
    if (OptionalShadowCase(shadow) != 1 && Load<float>(shadow, 128) != 0.0f) {
        double a = 0.0, b = 0.0;
        ShadowExtent(shadow, a, b);
        lower = std::fmin(a, 0.0);
        upper = b < 0.0 ? 0.0 : b;
    }
    const std::uint64_t blurTail = Load<std::uint64_t>(blur, 32);
    const std::uint64_t blurHead = Load<std::uint64_t>(blur, 0);
    if (blur[40] != 1 && (blurTail & 0x7FFFFFFF00000000ull) != 0 && (blurHead & 0x7FFFFFFF) != 0) {
        double a = 0.0, b = 0.0;
        if (BlurExtent(blur, a, b)) {
            if (lower > a) lower = a;
            if (upper <= b) upper = b;
        }
    }
    if (refraction[52] != 1) {
        const std::uint64_t mask = 0x7FFFFFFFFFFFFFFFull;
        bool outerComplete = (Load<std::uint64_t>(refraction, 24) & mask) != 0;
        if ((Load<std::uint64_t>(refraction, 16) & mask) == 0) outerComplete = false;
        if ((Load<std::uint32_t>(refraction, 48) & 0x7FFFFFFF) == 0) outerComplete = false;
        const bool innerEmpty =
            (Load<std::uint64_t>(refraction, 0) & mask) == 0 || (Load<std::uint64_t>(refraction, 8) & mask) == 0;
        if (!innerEmpty || outerComplete) {
            float a = 0.0f;
            double b = 0.0;
            RefractionExtent(refraction, a, b);
            if (a < lower) lower = double(a);
            if (upper <= b) upper = b;
        }
    }
    if ((Load<std::uint16_t>(bleed, 104) & 0xFF00) != 0x200 && Load<float>(bleed, 24) != 0.0f &&
        Load<double>(bleed, 0) != 0.0 && Load<double>(bleed, 8) != 0.0) {
        float a = 0.0f;
        double b = 0.0;
        EdgeBleedExtent(bleed, a, b);
        if (a < lower) lower = double(a);
        if (upper <= b) upper = b;
    }
    const bool faceHasOpacity =
        face[84] == 1 ? Load<float>(DefaultFaceEffects(), 0) != 0.0f : Load<float>(face, 0) != 0.0f;
    if (faceHasOpacity) {
        if (lower > -1.0) lower = -1.0;
        if (upper <= 1.0) upper = 1.0;
    }
    if (ring[40] != 1 && (Load<std::uint32_t>(ring, 24) & 0x7FFFFFFF) != 0) {
        float a = 0.0f;
        double b = 0.0;
        RingShadowExtent(ring, a, b);
        if (lower > -1.0) lower = -1.0;
        if (upper <= b) upper = b;
    }
    const double darkHeight = Load<double>(dark, 0);
    const double darkOffset = Load<double>(dark, 40);
    if (dark[56] != 1 && darkHeight > 0.0) {
        const double low = -darkHeight - darkOffset + -1.0;
        if (low < lower) lower = low;
        if (upper <= 1.0 - darkOffset) upper = 1.0 - darkOffset;
    }
    lowerResult = lower;
    upperResult = upper;
}

} // namespace Glassier::Material::Recipe
