#pragma once

#include <cstdint>

// The Liquid Glass clear / tinted preference (26B131), as a Runtime environment key (M3 Stage 8).
//
// The preference is the global default NSGlassTintAmount, a Float, 0.5 when absent. AppKit's
// NSGlassEffectView.Legibility.apply(to:) (0x18b328f44) writes it into SwiftUI's EnvironmentValues.glassDiffusion as
// _Glass.Diffusion.amount(x) (or .increased / .automatic for a preview); DesignLibrary's GlassMaterialProvider.resolveLayers
// (0x195f44c20) resolves that into its Environment's ResolvedDiffusion, and five GlassRecipes steps read the amount
// (RegularDiffusionAmount, ClearDiffusionAmount, DiffusionBlur, SidebarDiffusionAmount, KeyboardDiffusionAmount) while the
// increased case raises ParametersContext flag 0x1000000 (RegularBase.IncreasedDiffusion). It is not TintedCondition (flag
// 0x40000, the container's tinted elements). Notes: DesignLibrary\GlassPreference.md.
//
// The glass button reads the key and hands its ResolvedDiffusion to the recipe (GlassConfiguration::Diffusion), whose
// context carries it and the increased flag: the regular recipe's RegularDiffusionAmount and RegularBase.IncreasedDiffusion
// act on it. ClearDiffusionAmount and DiffusionBlur belong to recipes Glassier does not port (seam ClearRecipe).
namespace Glassier::Components {

// SwiftUICore's _Glass.Diffusion: {u32, u8 tag}; automatic (0, 1), increased (1, 1), amount(x) (x, 0).
struct GlassDiffusion {
    enum class Kind : std::uint8_t { Automatic, Increased, Amount };
    Kind kind = Kind::Amount;
    float amount = 0.5f;

    static GlassDiffusion Automatic();
    static GlassDiffusion Increased();
    static GlassDiffusion Amount(float amount);
    bool operator==(const GlassDiffusion&) const = default;
};

// NSGlassTintAmount's value when the default is absent.
//@re D AppKit NSGlassEffectView.Legibility.apply(to:)
inline constexpr float GlassTintAmountDefault = 0.5f;

// EnvironmentValues.glassDiffusion as AppKit writes it with the system legibility: amount(NSGlassTintAmount ?? 0.5).
struct GlassDiffusionKey {
    using Value = GlassDiffusion;
    static Value DefaultValue();
};

// DesignLibrary's ResolvedDiffusion (Environment field 24): the amount and whether it is one of the cases (the tag 1).
struct ResolvedDiffusion {
    float amount = 0.0f;
    bool isCase = false;
};

// ParametersContext's flag the increased case raises (shared with Reduce Transparency and Increase Contrast).
//@re D DesignLibrary sub_195F3F8E0
inline constexpr std::uint32_t IncreasedDiffusionFlag = 0x1000000u;

// resolveLayers' mapping outside idiom 8: increased (1, case), automatic (0, case), amount(x) (x, amount). Idiom 8's fixed
// 0.8 dark, 0.6 light is not taken (seam GlassDiffusionIdiom8).
ResolvedDiffusion ResolveGlassDiffusion(GlassDiffusion diffusion);

// Whether the flags builder raises IncreasedDiffusionFlag: a case with a non-zero payload.
bool GlassDiffusionRaisesIncreasedFlag(ResolvedDiffusion diffusion);

// Whether the amount steps leave the recipe as it is: a case, or an amount within 0.000345267 of 0.5.
bool GlassDiffusionIsNeutral(ResolvedDiffusion diffusion);

// DiffusionBlur's fraction from its lower blur to its upper one: 0 at or below 0, 2a up to 0.5, 1 above or for a case.
double DiffusionBlurFraction(ResolvedDiffusion diffusion);

} // namespace Glassier::Components
