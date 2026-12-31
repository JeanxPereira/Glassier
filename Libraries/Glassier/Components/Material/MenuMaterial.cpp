#include <Glassier/Components/LayerParts.h>
#include <Glassier/Components/MenuMaterial.h>
#include <Glassier/Render/Filter.h>

namespace Glassier::Components {

// Aqua.car 7770: gaussianBlur 30, colorSaturate 2.1, fill (0.9646, 0.9648, 0.9646) at 0.72, tone 0.93 darkenBlendMode. DarkAqua.car 7740:
// gaussianBlur 30, colorSaturate 2.2, fill 0.1569 at 0.7, tone 0.125 lightenBlendMode.
//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
MenuMaterialLook MenuMaterialLookOf(Appearance appearance) {
    if (appearance == Appearance::Dark) return {30.0, 2.2, {0.1569f, 0.1569f, 0.1569f, 0.7f}, 0.125};
    return {30.0, 2.1, {0.9646f, 0.9648f, 0.9646f, 0.72f}, 0.93, true};
}

// Aqua's fill is 0.36 in a layer at half opacity, its backdrop on 0.9647 at 0.3.
//@re D CoreUI CUICoreThemeRenderer::CreateOrUpdateVisualEffectLayer
MenuMaterialLook LoginControlMaterialLookOf(Appearance appearance) {
    if (appearance == Appearance::Dark) return {30.0, 1.6, {0.1569f, 0.1569f, 0.1569f, 0.4f}, 0.08, false, {}, true};
    return {30.0, 1.8, {0.9646f, 0.9648f, 0.9646f, 0.18f}, 0.975, true, {0.9647f, 0.9647f, 0.9647f, 0.3f}, true};
}

// The material layer framed to the view's bounds, each sublayer at the view's radius and curve; blending mode 0 makes the backdrop's scale
// 0.125, its group the behind-window capture group, and lets it substitute a colour. The group is the window server's capture of what lies
// behind the material's own window: drawn in its host's tree (a combo box's list here), the backdrop takes the layers under it instead, so
// it joins no group.
//@re D AppKit -[NSVisualEffectViewCoreUIImpl _updateMaterialLayerWithinLayer:withParameters:]
void MenuMaterial::Update(const Rect& frame, double cornerRadius, bool continuous, Appearance appearance, MenuMaterialLook (*lookOf)(Appearance)) {
    if (!made_ || appearance_ != appearance || look_ != lookOf) {
        const MenuMaterialLook look = lookOf(appearance);
        Render::BackdropRecord record;
        record.flags = Render::BackdropRecord::kEnabled | (look.withinWindow ? 0u : Render::BackdropRecord::kWindowServerAware | Render::BackdropRecord::kAllowsSubstituteColor);
        record.scale = 0.125f;
        backdrop_.SetBackdrop(record);
        auto blur = Render::Filter::Make(Render::Filter::kGaussianBlur);
        blur->values.set_numbers("inputRadius", {look.blurRadius}), blur->values.set_numbers("inputNormalizeEdges", {1.0});
        auto saturate = Render::Filter::Make(Render::Filter::kColorSaturate);
        saturate->values.set_numbers("inputAmount", {look.saturation});
        backdrop_.SetFilters({blur, saturate});
        const Color b = look.backing;
        backdrop_.SetBackgroundColor(b.r * b.a, b.g * b.a, b.b * b.a, b.a);
        const Color f = look.fill;
        fill_.SetBackgroundColor(f.r * f.a, f.g * f.a, f.b * f.a, f.a);
        const float tone = static_cast<float>(look.tone);
        tone_.SetBackgroundColor(tone, tone, tone, 1.0f);
        tone_.SetCompositingFilter(Render::Filter::Make(look.darkens ? Render::Filter::kDarkenBlendMode : Render::Filter::kLightenBlendMode));
        made_ = true, appearance_ = appearance, look_ = lookOf;
    }
    for (Render::Layer* const layer : {&backdrop_, &fill_, &tone_}) {
        SetLayerFrame(*layer, frame);
        if (layer->Fields().cornerRadius != cornerRadius) layer->SetCornerRadius(cornerRadius);
        if (layer->Fields().cornerCurve != (continuous ? 1u : 0u)) layer->SetCornerCurve(continuous ? 1u : 0u);
    }
}

} // namespace Glassier::Components
