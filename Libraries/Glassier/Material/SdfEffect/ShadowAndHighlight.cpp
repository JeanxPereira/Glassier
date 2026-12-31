#include "Material/SdfEffect/KeyFillHighlightLayer.h"
#include "Material/SdfEffect/ShadowAndHighlight.h"
#include "Material/Tint/TintDraw.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace Glassier::Material::SdfEffect {

namespace {

//@own: a float into the record's effect bytes, by its offset in the render layer
void Put(Filter::SdfLayer& record, std::size_t offset, double value)
{
    Filter::set_effect_float(record, static_cast<unsigned>(offset), static_cast<float>(value));
}

//@own: a float of the record's effect bytes, by its offset in the render layer
float Get(const Filter::SdfLayer& record, std::size_t offset)
{
    float value;
    std::memcpy(&value, record.effect + (offset - Filter::SdfLayer::kEffectStart), sizeof value);
    return value;
}

//@own: a premultiplied colour and its headroom into the record
void PutColor(Filter::SdfLayer& record, std::size_t offset, const RenderColor& color)
{
    for (std::size_t i = 0; i < 4; ++i) Put(record, offset + 4 * i, color.rgba[i]);
    Put(record, offset + 16, color.headroom);
}

}  // namespace

// +0x18 the radius, +0x1C and +0x20 the offset, +0x24 the colour, +0x34 its headroom, +0x38 bit 0 the punchout and bit 1 the inversion.
//@re D QuartzCore -[CASDFShadowEffect configureLayer:transaction:]
Filter::SdfLayer SdfShadowRecord(const SdfShadowValues& v)
{
    Filter::SdfLayer record;
    record.effect_type = Filter::SdfLayer::kShadow;
    record.effect_offset = RenderEffectOffset(v.effectOffset);
    Put(record, 0x18, v.radius);
    Put(record, 0x1C, v.offset[0]);
    Put(record, 0x20, v.offset[1]);
    PutColor(record, 0x24, v.color);
    record.effect[0x38 - Filter::SdfLayer::kEffectStart] = static_cast<std::uint8_t>((v.invert ? 2 : 0) | (v.punchout ? 1 : 0));
    return record;
}

// +0x18 the height, +0x1C the curvature and +0x28 the amount held to 0..1, +0x20 the angle, +0x24 the spread, +0x2C the colour, +0x3C its
// headroom, +0x40 whether it turns with the display.
//@re D QuartzCore -[CASDFGlassHighlightEffect configureLayer:transaction:]
Filter::SdfLayer SdfGlassHighlightRecord(const SdfGlassHighlightValues& v)
{
    Filter::SdfLayer record;
    record.effect_type = Filter::SdfLayer::kGlassHighlight;
    record.effect_offset = RenderEffectOffset(v.effectOffset);
    Put(record, 0x18, v.height);
    Put(record, 0x1C, std::clamp(v.curvature, 0.0, 1.0));
    Put(record, 0x20, v.angle);
    Put(record, 0x24, v.spread);
    Put(record, 0x28, std::clamp(v.amount, 0.0, 1.0));
    PutColor(record, 0x2C, v.color);
    record.effect[0x40 - Filter::SdfLayer::kEffectStart] = v.global ? 1 : 0;
    return record;
}

// Effect 5: (-1 / radius, 0, the effect offset, 1 turned inside or -1), the colour times the node's.
//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
EffectDraw SdfShadowDraw(const Filter::SdfLayer& record, const std::array<std::uint16_t, 4>& modulation)
{
    if (Get(record, 0x1C) != 0.0f || Get(record, 0x20) != 0.0f) throw std::logic_error("NOT VERIFIED: an SDF shadow with an offset");
    const std::uint8_t flags = record.effect[0x38 - Filter::SdfLayer::kEffectStart];
    EffectDraw draw;
    draw.textureFunction = (flags & 1) != 0 ? kSdfShadowPunchoutTextureFunction : kSdfShadowTextureFunction;
    draw.arguments = Tint::SdfFillArguments(0.0f, {Get(record, 0x24), Get(record, 0x28), Get(record, 0x2C), Get(record, 0x30)}, modulation);
    draw.arguments[0] = -1.0f / Get(record, 0x18);
    draw.arguments[1] = 0.0f;
    draw.arguments[2] = record.effect_offset;
    draw.arguments[3] = (flags & 2) != 0 ? 1.0f : -1.0f;
    return draw;
}

// Effect 6: (height, the spread's cosine, the angle's direction), (1 / amount - 2, curvature, effect offset, 0), the colour. A lobe that is
// the whole turn at a full amount takes a cosine under -1, so that its weight never divides by what is left of it.
//@re D QuartzCore __ZN2CA3OGL7SDFNode5applyEfPPNS0_7SurfaceEPf
std::optional<EffectDraw> SdfGlassHighlightDraw(const Filter::SdfLayer& record, const std::array<std::uint16_t, 4>& modulation)
{
    if (record.effect[0x40 - Filter::SdfLayer::kEffectStart] == 1)
        throw std::logic_error("NOT VERIFIED: a glass highlight that turns with the display (the update's light)");
    const float amount = Get(record, 0x28), spread = Get(record, 0x24), angle = Get(record, 0x20);
    if (amount == 0.0f || spread == 0.0f) return std::nullopt;
    EffectDraw draw;
    draw.textureFunction = kSdfGlassHighlightTextureFunction;
    float cosine = std::cos(spread);
    if (cosine == -1.0f && amount == 1.0f) cosine = -1.01f;
    draw.arguments[0] = Get(record, 0x18);
    draw.arguments[1] = cosine;
    draw.arguments[2] = std::sin(angle);
    draw.arguments[3] = -std::cos(angle);
    draw.arguments[20] = AmountArgument(amount);
    draw.arguments[21] = Get(record, 0x1C);
    draw.arguments[22] = record.effect_offset;
    const std::array<float, 4> color = DrawnColour({Get(record, 0x2C), Get(record, 0x30), Get(record, 0x34), Get(record, 0x38)}, Get(record, 0x3C),
                                                   modulation, ColorMatchedLayerColor);
    for (std::size_t i = 0; i < 4; ++i) draw.arguments[40 + i] = color[i];
    return draw;
}

}  // namespace Glassier::Material::SdfEffect
