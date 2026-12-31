#include <Glassier/Material/GlassRecipe.h>
#include <Glassier/Components/GlassPreference.h>

#include <cmath>

namespace Glassier::Components {

//@re D SwiftUICore SwiftUI._Glass.Diffusion.automatic.getter
GlassDiffusion GlassDiffusion::Automatic() {
    return {Kind::Automatic, 0.0f};
}

//@re D SwiftUICore SwiftUI._Glass.Diffusion.increased.getter
GlassDiffusion GlassDiffusion::Increased() {
    return {Kind::Increased, 1.0f};
}

//@re D SwiftUICore SwiftUI._Glass.Diffusion.amount(Swift.Float)
GlassDiffusion GlassDiffusion::Amount(float amount) {
    return {Kind::Amount, amount};
}

//@re D AppKit NSGlassEffectView.Legibility.apply(to:)
GlassDiffusionKey::Value GlassDiffusionKey::DefaultValue() {
    // The system legibility (the flag set in __DATA, dword_1EB431E38) gives amount(NSGlassTintAmount ?? 0.5): the process's, which
    // its host keeps in step with the default (Material::Recipe::SystemGlassDiffusion).
    // Without a host's, the absent default's amount(0.5).
    const std::optional<Material::Recipe::GlassDiffusionValue> system = Material::Recipe::SystemGlassDiffusion();
    if (!system) return GlassDiffusion::Amount(GlassTintAmountDefault);
    if (!system->IsCase) return GlassDiffusion::Amount(system->Amount);
    return system->Amount != 0.0f ? GlassDiffusion::Increased() : GlassDiffusion::Automatic();
}

//@re D DesignLibrary DesignLibrary.GlassMaterialProvider.resolveLayers
ResolvedDiffusion ResolveGlassDiffusion(GlassDiffusion diffusion) {
    switch (diffusion.kind) {
    case GlassDiffusion::Kind::Increased: return {1.0f, true};
    case GlassDiffusion::Kind::Automatic: return {0.0f, true};
    case GlassDiffusion::Kind::Amount: break;
    }
    return {diffusion.amount, false};
}

//@re D DesignLibrary sub_195F3F8E0
bool GlassDiffusionRaisesIncreasedFlag(ResolvedDiffusion diffusion) {
    return diffusion.isCase && diffusion.amount != 0.0f;
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_RegularDiffusionAmount_Schema_method5
bool GlassDiffusionIsNeutral(ResolvedDiffusion diffusion) {
    return diffusion.isCase || std::fabs(diffusion.amount - 0.5f) < 0.000345267f;
}

//@re D DesignLibrary DesignLibrary_GlassRecipes_DiffusionBlur_Schema_method5
double DiffusionBlurFraction(ResolvedDiffusion diffusion) {
    if (diffusion.isCase || diffusion.amount > 0.5f) return 1.0;
    if (diffusion.amount <= 0.0f) return 0.0;
    return 2.0 * static_cast<double>(diffusion.amount);
}

} // namespace Glassier::Components
