#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/MaterialFill.h>
#include <Glassier/Render/Filter.h>

#include <cmath>
#include <cstddef>

namespace Glassier::Components {

// MaterialLayerCache.load's entries (0x19079cd20): the tone is black or white with the entry's colorBrightness added.
//@re D SwiftUICore sub_19079CD20
MaterialLook MaterialLookOf(FillMaterial material, Appearance appearance) {
    constexpr MaterialLook dark[] = {{0.1569, 0.40, 1.6, 60.0, 0.08}, {0.1569, 0.50, 1.8, 60.0, 0.095}, {0.1569, 0.60, 2.0, 60.0, 0.11}, {0.1569, 0.70, 2.2, 60.0, 0.125}, {0.1569, 0.80, 2.4, 60.0, 0.14}};
    constexpr MaterialLook light[] = {{0.9646, 0.36, 1.8, 60.0, 0.975}, {0.9646, 0.48, 1.9, 60.0, 0.96}, {0.9646, 0.60, 2.0, 60.0, 0.945}, {0.9646, 0.72, 2.1, 60.0, 0.93}, {0.9647, 0.84, 2.2, 60.0, 0.915}};
    if (material == FillMaterial::Bar) return {0.0, 0.0, 1.0, 60.0, appearance == Appearance::Dark ? 0.1176 : 1.0, 0.8, false};
    return (appearance == Appearance::Dark ? dark : light)[static_cast<std::size_t>(material)];
}

// The backdrop item's CABackdropLayer (updateItemView): its scale a quarter, the filters in the table's order; the clip's corners on each layer
// (updateClipShapes).
//@re D SwiftUICore sub_190D6FC58
void MaterialFill::Update(const Rect& frame, double cornerRadius, bool continuous, FillMaterial material, Appearance appearance, double opacity, bool active) {
    if (!made_ || active_ != active || material_ != material || appearance_ != appearance) {
        const MaterialLook look = MaterialLookOf(material, appearance);
        Render::BackdropRecord record;
        record.flags = Render::BackdropRecord::kEnabled | Render::BackdropRecord::kWindowServerAware, record.scale = 0.25f;
        backdrop_.SetBackdrop(record);
        const float a = static_cast<float>(look.greyOpacity), grey = static_cast<float>(look.grey) * a, tone = static_cast<float>(look.tone);
        backdrop_.SetBackgroundColor(grey, grey, grey, a);
        auto blur = Render::Filter::Make(Render::Filter::kGaussianBlur);
        blur->values.set_numbers("inputRadius", {look.blur}), blur->values.set_numbers("inputNormalizeEdges", {1.0}), blur->values.set_numbers("inputDither", {1.0});
        if (look.saturation != 1.0) {
            auto saturate = Render::Filter::Make(Render::Filter::kColorSaturate);
            saturate->values.set_numbers("inputAmount", {look.saturation});
            backdrop_.SetFilters({saturate, blur});
        } else {
            backdrop_.SetFilters({blur});
        }
        const float over = active ? static_cast<float>(look.toneOpacity) : 1.0f;
        tone_.SetBackgroundColor(tone * over, tone * over, tone * over, over);
        tone_.SetCompositingFilter(!look.blends ? nullptr : Render::Filter::Make(appearance == Appearance::Dark ? Render::Filter::kLightenBlendMode : Render::Filter::kDarkenBlendMode));
        made_ = true, active_ = active, material_ = material, appearance_ = appearance;
    }
    for (Render::Layer* const layer : {&backdrop_, &tone_}) {
        SetLayerFrame(*layer, frame);
        if (layer->Fields().cornerRadius != cornerRadius) layer->SetCornerRadius(cornerRadius);
        if (layer->Fields().cornerCurve != (continuous ? 1u : 0u)) layer->SetCornerCurve(continuous ? 1u : 0u);
        if (layer->Fields().opacity != static_cast<std::uint8_t>(std::lround(opacity * 255.0))) layer->SetOpacity(static_cast<float>(opacity));
    }
}

} // namespace Glassier::Components
