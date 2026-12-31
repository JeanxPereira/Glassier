#pragma once

#include <Glassier/Material/GlassLook.h>
#include <Glassier/Material/RegularRecipe.h>
#include <Glassier/Material/TextRecipe.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

// The glass recipe's entry point: for one glass configuration, the Parameters DesignLibrary's
// recipe resolves (26B131), the layer stack its composer builds from them, the inputs of the
// glassBackground and glassForeground filters keyed by Apple's names, and the SDF layer's shape.
//
// Only what the configuration below reaches is ported; every other branch is a seam, recorded in
// `ResolvedGlass::Seams` by name. A result with seams recorded is incomplete where they say.
namespace Glassier::Material::Recipe {

// Control and Slider are the glasses of a switch's and a slider's knob (ControlRecipe.h), Menu a menu's and Window a window's (MenuRecipe.h),
// ControlCenter a tile's of Control Center (ClearRecipe.h, with the clear one), Siri the Siri glass (SiriRecipe.h) of the subvariant below,
// Sidebar and Inspector a split view's columns (SidebarRecipe.h), Dock the Dock's platter (DockRecipe.h), CartouchePopover the Dock's label (CartouchePopoverRecipe.h),
// AppIcons the glass behind a Dock tile's icon (AppIconsRecipe.h), Text a text's own shape as glass (TextRecipe.h), FocusBorder the rim of what
// has the focus on Apple TV (FocusBorderRecipe.h).
enum class GlassVariant { Regular, Clear, Control, Slider, Menu, ControlCenter, Window, Siri, NotificationCenter, Sidebar, Tab, Dock, CartouchePopover, AppIcons, Text, FocusBorder, Inspector };
enum class GlassAppearance { Light, Dark };

// A shape of the given size, not interactive, at rest, in an active window at standard contrast.
// Tint is `.tint(Color)` (the color as Color.Resolved: linear components); a tinted glass's table
// (Tints) raises flag 0x40000 and adds the tint group to the layers (GlassTint.h).
// The shape is the caller's, as its SDF element's render layer holds it (SdfEffect/RoundedCorners.h):
// CornerRadius the radius (ext +0x100), none for a capsule (half the shorter side), and CornerCurve
// the curve's bits (+0x2C, 1 continuous). The recipe's own steps read the size only.
// DesignLibrary's Environment field 24, the ResolvedDiffusion resolveLayers makes of _Glass.Diffusion (the clear / tinted
// preference, Components/GlassPreference.h): the amount and whether it is one of the cases (tag 1). automatic is (0,
// case), increased (1, case), amount(x) (x, amount).
struct GlassDiffusionValue {
    float Amount = 0.0f;
    bool IsCase = true;
};

// AppKit's process legibility (NSGlassEffectView.Legibility, the process state at dword_1EB431E38): the glassDiffusion AppKit's
// environment builder hands every glass of the process, amount(NSGlassTintAmount ?? 0.5), as resolveLayers resolves it (amount,
// not a case). None until a host applies it (GlassierApp's GlassPreference follows the default): a glass with no AppKit host keeps
// SwiftUI's own automatic, as the judged recipe cases ran. A configuration starts from it; a view that sets its own replaces it.
std::optional<GlassDiffusionValue> SystemGlassDiffusion();
void SetSystemGlassDiffusion(GlassDiffusionValue diffusion);

// SwiftUI's Material.ShapeMetrics, what a glass's elements measure (26B131): the smallest short side (minimumDistance, +0),
// the short side of the element of largest area (minimumDistanceOfLargestArea, +8) and the largest long side (+16). One
// GlassEffectContainer's glasses of one DisplayMaterial.ID are one material, resolved once over all their elements.
struct GlassShapeMetrics {
    double MinimumDistance = 0.0;
    double MinimumDistanceOfLargestArea = 0.0;
    double MaximumDistance = 0.0;
};

// An element's size (its path's bounding rectangle), as the metrics read it.
struct GlassShapeSize {
    double Width = 0.0;
    double Height = 0.0;
};

// GlassSizeShapeMetrics.value folds the elements' sizes (short = min(|w|, |h|), long = max): the smallest short, the
// largest long, and the short side of the largest short * long; GlassEffectContextState's closure makes the ShapeMetrics,
// none when the smallest short is above the largest long (no element).
std::optional<GlassShapeMetrics> GlassShapeMetricsOf(std::span<const GlassShapeSize> sizes);

// What a glass of _Glass.SurfaceSize.large measures, whatever its shape (dbl_195FB2068, small 48, medium 166, large 201.3).
inline constexpr GlassShapeMetrics GlassSizeLarge{201.3, 201.3, 201.3};
inline constexpr GlassShapeMetrics GlassSizeSmall{48.0, 48.0, 48.0};
inline constexpr GlassShapeMetrics GlassSizeMedium{166.0, 166.0, 166.0};

// One element of a container's tint table (GlassEffectContainerTintConfiguration.Element, 32 bytes): the _ShapeSet tags
// (+0) and the Color.ResolvedHDR (+8: linear RGBA, the headroom at +24, NaN for none).
struct GlassTintElement {
    std::uint64_t Tags = 0;
    ResolvedColor Color{};
    float Headroom = std::numeric_limits<float>::quiet_NaN();
};

struct GlassConfiguration {
    GlassVariant Variant = GlassVariant::Regular;
    // The Siri glass's _Glass.Subvariant.Kind (SiriRecipe.h), named.
    std::uint16_t Subvariant = 0;
    GlassAppearance Appearance = GlassAppearance::Light;
    double Width = 0.0;
    double Height = 0.0;
    // The Environment's idiom: the Mac's, or Apple TV's (GlassIdiomTV); the focus border is always the latter.
    std::uint8_t Idiom = 1;
    // What the pointer or the focus does to it; only the focus border and Apple TV's Control Center look different for it.
    GlassInteraction Interaction = GlassInteraction::Idle;
    // The shape's own `.tint(Color)`.
    std::optional<ResolvedColor> Tint;
    // The tint table of the container the shape is in (the Resolved's tints, ContainerTintTable): the material's, the same
    // for every shape of one Effect. Empty with a Tint: a lone glass, whose table holds its one tint with tags 1.
    std::vector<GlassTintElement> Tints;
    std::optional<double> CornerRadius;
    std::uint32_t CornerCurve = 0;
    GlassDiffusionValue Diffusion = SystemGlassDiffusion().value_or(GlassDiffusionValue{});
    // The metrics the recipe resolves at (the context's dimensions, 136 and 152); none for a lone shape's own.
    std::optional<GlassShapeMetrics> Metrics;
    // The font of a text's glass; none for the others, which do not read it.
    std::optional<GlassTextDimensions> TextDimensions;
    // The frost of a text's glass, `text(tint:frost:normalizedFactor:)`: 0 clear, 1 frosted, none the look of its own.
    std::optional<float> TextFrost;
    // A look of the caller's laid over what the recipe resolves to (GlassLook.h); none draws the recipe.
    std::optional<GlassLook> Look;
    // `focusOffset(_:)`: where the finger leans what has the focus, -1 to 1 on each axis; it turns the light of the highlights (LightAngleFocus).
    double FocusX = 0.0, FocusY = 0.0;
    // SwiftUICore's _Glass.VariantOptions added to the glass (GlassOption* below). The materialize's start glass is the
    // glass with identity and forceColorResolution.
    std::uint64_t Options = 0;
};

// _Glass.VariantOptions raw values (SwiftUICore getters 0x190e84790..0x190e848a0, 0x190e8413c).
inline constexpr std::uint64_t GlassOptionExcludeForegroundEffects = 4;
inline constexpr std::uint64_t GlassOptionExcludeShadow = 8;
inline constexpr std::uint64_t GlassOptionForceSubdued = 0x20;
// adaptive: the backdrop of the glass tracks its luma, for the scheme its owner keeps from it (Components::GlassAdaptation); the recipe
// itself does not read it.
inline constexpr std::uint64_t GlassOptionAdaptive = 0x400;
inline constexpr std::uint64_t GlassOptionBoostWhitePoint = 0x2000;
inline constexpr std::uint64_t GlassOptionIdentity = 0x20000;
inline constexpr std::uint64_t GlassOptionForceColorResolution = 0x2000000;

// The style flag 8 resolveLayers adds for the identity option unless forceColorResolution (the flag the foreground
// styles read): 8 or 0.
std::uint32_t GlassIdentityStyleFlag(const GlassConfiguration& configuration);

// One input of a CAFilter, as -[DLCAFilter setInput:forInput:] names it. Values: Float, Double and
// Bool in Value[0]; Size (width, height) in Value[0..1]; Color (red, green, blue, alpha) in
// Value[0..3]; NilColor none. SublayerIndex is CAFilterContext.sdfSublayerName(at:) of the index in
// Value[0]: the name's string is not read.
struct FilterInput {
    enum class Kind { Float, Double, Bool, Size, Color, NilColor, SublayerIndex };
    const char* Key = nullptr;
    Kind Type = Kind::Double;
    double Value[4] = {};
};

// BackgroundFilter, the 600-byte value glassBackground is resolved from: the layer index (0), the
// shadow (8), blur (152), refraction (192), face (244), edge bleed (328), blur fill (436), ring
// shadow (456), dark specular (496), SDR adjustment (552), the context's flags (584) and the
// features object (592).
struct BackgroundFilterValue {
    alignas(8) std::uint8_t Bytes[600];
};

// The value from the Parameters (the background layer's construction, sub_195E9C6AC).
void BackgroundFilterFromParameters(const Parameters& parameters, std::uint64_t flags, const void* features,
                                    BackgroundFilterValue& result, Seams& seams);
// The inputs BackgroundFilter.resolve sets (sub_195E9B5C4), in its order.
std::vector<FilterInput> BackgroundFilterInputs(const BackgroundFilterValue& value);
// inputClamp: false when the value has none.
bool ClampLimit(const BackgroundFilterValue& value, float& limit);
// BackgroundFilter's CAFilterProvider.sdfBackdropMargin (sub_195E9AA24), in points: what SwiftUI's SDFStyle.Group.margin
// takes of the glass background's GraphicsFilter (case 22, cafilter) and sets as the backdrop layer's marginWidth.
double BackgroundFilterSdfBackdropMargin(const BackgroundFilterValue& value);

// The range the background's output SDF covers (sub_195ED1078).
void GlassLayerExtent(const Parameters& parameters, double& lower, double& upper);

// The ResolvedRecipe a composite resolves to (26B131, its metadata's field offsets): the Parameters
// (0), the layers (u64 at 2192), the flags (u64 at 2200), the color scheme (2208, light 0, dark 1),
// the optimization level (2209) and the content effect (2210).
inline constexpr std::size_t ResolvedRecipeSize = 2211;
inline constexpr std::size_t ResolvedRecipeLayers = 2192;
inline constexpr std::size_t ResolvedRecipeFlags = 2200;
inline constexpr std::size_t ResolvedRecipeColorScheme = 2208;
inline constexpr std::size_t ResolvedRecipeOptimizationLevel = 2209;
inline constexpr std::size_t ResolvedRecipeContentEffect = 2210;

struct ResolvedRecipe {
    alignas(8) std::uint8_t Bytes[2216];
};

// What GlassCompositeParameters reads of a ResolvedComposite.Key: its ResolvedConfiguration's flags
// (+72), layers (+96), platter opacity (+84), content effect (+88), optimization level (+81) and
// subvariant tag (+44), and the key's color scheme (+160).
struct CompositeKey {
    std::uint64_t Flags = 0;
    std::uint64_t Layers = 0;
    float PlatterOpacity = 1.0f;
    std::uint8_t ContentEffect = 0;
    std::uint8_t OptimizationLevel = 0;
    std::uint8_t SubvariantTag = 1;
    std::uint8_t ColorScheme = 0;
};

// The refraction of a composite's Parameters: an inner amount above zero is clamped to zero, and a
// refraction that is then all zero is nil (in line in sub_195F571E0).
void NormalizeGlassCompositeRefraction(Parameters& parameters);

// GlassCompositeParameters (sub_195F571E0) for a composite of one key of weight one, the composite of
// a lone glass: `recipe` is the Parameters the key's recipe resolved, `features` the environment's
// features object (48 bytes, null for none). Other composites (several keys, a weight other than
// one) mix the Parameters' animatable data: a seam.
void GlassCompositeParameters(const Parameters& recipe, const CompositeKey& key, const std::uint8_t* features,
                              ResolvedRecipe& result, Seams& seams);

// The key's Parameters as the composite takes them from the key's recipe: for a key with flag 0x200 the IdentityRecipe
// modifier (keep 1) in the key's context (IdentityRecipe.h).
void GlassCompositeKeyParameters(Parameters& recipe, const CompositeKey& key, const ParametersContext& context, Seams& seams);

// One key of weight one whose Parameters come from its recipe in `context` (GlassCompositeKeyParameters, then the above).
void GlassCompositeParameters(const Parameters& recipe, const CompositeKey& key, const ParametersContext& context,
                              const std::uint8_t* features, ResolvedRecipe& result, Seams& seams);

// A SwiftUI _ColorMatrix: four rows of five floats, a row per output channel (R, G, B, A), the
// fifth column the bias.
struct RecipeColorMatrix {
    float M[20] = {};
};

// The color matrix of a Parameters.YCC (72 bytes: black, white, saturation, then the normal, dodge
// and burn fills as Color.Resolved? at 12, 32 and 52), sub_195ED180C.
RecipeColorMatrix YCCColorMatrix(const std::uint8_t* ycc);

// The light angle of the highlights moved by the glass's focus offset (sub_195EAB2B8).
double LightAngleFocus(double angle, double focusX, double focusY);

// One property of a layer as the composer sets it, by its SwiftUI name: a number, a flag (0 or 1),
// or several numbers (a ResolvedHDR color: red, green, blue, opacity, headroom; a color matrix: its
// twenty floats). A blend is "blend.mode" (the GraphicsContext.BlendMode's raw value) or
// "blend.colorMatrix".
struct LayerProperty {
    std::string Name;
    std::vector<double> Values;
};

// One layer of the stack, depth-first; Depth is the nesting.
struct GlassLayer {
    std::string Kind;
    int Depth = 0;
    std::string Detail;
    std::vector<LayerProperty> Properties;
};

struct SDFShape {
    double Width = 0.0;
    double Height = 0.0;
    double CornerRadius = 0.0;
    std::uint32_t CornerCurve = 0;   // the render layer's +0x2C: bits 0..1 non-zero, continuous corners
    float Ovalization = 0.0f;
    double ExtentLower = 0.0;
    double ExtentUpper = 0.0;
};

// Parameters are the composite's (the ResolvedRecipe's first 2189 bytes); Recipe the whole
// ResolvedRecipe, with the layers, flags and color scheme the composer reads.
struct ResolvedGlass {
    Parameters Parameters{};
    ResolvedRecipe Recipe{};
    std::vector<GlassLayer> Layers;
    std::vector<FilterInput> GlassBackground;
    std::vector<FilterInput> GlassForeground;
    // The BackgroundFilter value GlassBackground was resolved from (its features pointer the environment's).
    BackgroundFilterValue Background{};
    SDFShape Shape;
    Seams Seams;
};

// The ParametersContext of the configuration (see the .cpp for where its values come from).
void GlassContext(const GlassConfiguration& configuration, ParametersContext& context);

ResolvedGlass ResolveGlass(const GlassConfiguration& configuration);

} // namespace Glassier::Material::Recipe
