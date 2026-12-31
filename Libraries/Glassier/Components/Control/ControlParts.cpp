#include <Glassier/Components/ControlParts.h>

#include <Glassier/Runtime/View.h>

#include <Glassier/Asset/Locations.h>
#include <Glassier/Components/ButtonBorderShape.h>
#include <Glassier/Components/HierarchicalColors.h>
#include <Glassier/Components/LayerParts.h>
#include <Glassier/Material/GlassMix.h>
#include <Glassier/Material/RoundedCorners.h>
#include <Glassier/Render/Downsample.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Text/SystemFont.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace Glassier::Components {

//@own: the words' face where none is given
Text::TextFace FaceOf(const ControlOverlay& part) {
    if (part.face) return *part.face;
    using Weight = Text::FontWeight;
    return {.weight = part.monospaced ? Weight::Regular : part.bold ? Weight::Bold : part.semibold ? Weight::Semibold : part.medium ? Weight::Medium : Weight::Regular, .design = part.monospaced ? Text::FontDesign::Monospaced : Text::FontDesign::Default, .digits = part.digits};
}

namespace {

//@own: a face in the name of what is drawn in it
std::string FaceKey(const Text::TextFace& face) {
    return "t" + std::to_string(static_cast<int>(face.weight)) + (face.italic ? "i" : "") + std::array{"", "S", "R", "M"}.at(static_cast<std::size_t>(face.design)) + std::to_string(face.digits) + (face.kerning != 0.0 ? "k" + std::to_string(face.kerning) + "|" : "") + (face.custom != Text::CustomFont::None ? "f" + std::to_string(static_cast<unsigned>(face.custom)) + "|" : "");
}

//@own: IEC 61966-2-1 sRGB decode, public curve
float Linear(float v) {
    return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

//@own: IEC 61966-2-1 sRGB encode, public curve
float Encoded(float v) {
    return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

//@own: a layer that draws one drop shadow of a capsule alone, each field set only where it differs
void SetShadow(Render::Layer& layer, const ControlOverlay& part, const DropShadow& shadow, double scale) {
    SetLayerFrame(layer, part.frame);
    SetLayerFill(layer, {0.0f, 0.0f, 0.0f, 0.0f}, 0.0, part.cornerRadius);
    const Render::LayerFields& f = layer.Fields();
    const float a = shadow.color.a * static_cast<float>(part.opacity);
    const float c[4] = {shadow.color.r * a, shadow.color.g * a, shadow.color.b * a, a};
    if (!std::equal(c, c + 4, f.shadowColor)) layer.SetShadowColor(c);
    if (f.shadowOpacity != 255) layer.SetShadowOpacity(1.0f);
    if (!f.shadowPathIsBounds) layer.SetShadowPathIsBounds(true);
    const auto x = static_cast<float>(shadow.x), y = static_cast<float>(shadow.y), radius = static_cast<float>(shadow.radius);
    if (f.shadowOffset[0] != x || f.shadowOffset[1] != y) layer.SetShadowOffset(x, y);
    if (f.shadowRadius != radius) layer.SetShadowRadius(radius);
    if (f.contentsScale != scale) layer.SetContentsScale(scale);
}

//@own: how a part's layer meets what is behind it: over it, by its compositing filter, or through its backdrop matrix
void SetBlend(Render::Layer& layer, const ControlOverlay& part) {
    const std::uint16_t blend = part.plusLighter ? Render::Filter::kPlusL : part.plusDarker ? Render::Filter::kPlusD : 0;
    const auto& compositing = layer.Fields().compositingFilter;
    if ((compositing ? compositing->type : 0) != blend) layer.SetCompositingFilter(blend != 0 ? Render::Filter::Make(blend) : nullptr);
    const Render::FilterList& filters = layer.Fields().filters;
    if (!part.backdropMatrix) {
        if (!filters.empty()) layer.SetFilters({});
        return;
    }
    float held[20];
    if (filters.size() == 1 && filters[0]->values.get_floats_key("inputColorMatrix", 20, held) && std::equal(held, held + 20, part.backdropMatrix->begin())) return;
    auto filter = Render::Filter::Make(Render::Filter::kVibrantColorMatrix);
    filter->values.set_numbers("inputColorMatrix", std::vector<double>(part.backdropMatrix->begin(), part.backdropMatrix->end()));
    filter->values.set_numbers("inputBackdropAware", {1.0});
    filter->values.set_numbers("inputClamp", {1.0});
    filter->values.set_numbers("inputClampPreserveHue", {0.0});
    layer.SetFilters({filter});
}

// The layer turns about its centre, so a scale about the left edge moves it left by half of what it loses.
//@own: a horizontal scale about the layer's left edge and a vertical one about its centre, as a transform about its centre
void SetScaleX(Render::Layer& layer, double scaleX, double width, double scaleY = 1.0, bool fromRight = false) {
    const double tx = (fromRight ? 1.0 : -1.0) * (1.0 - scaleX) * width * 0.5;
    const std::array<double, 16> m{scaleX, 0, 0, 0, 0, scaleY, 0, 0, 0, 0, 1, 0, scaleX == 1.0 ? 0.0 : tx, 0, 0, 1};
    if (layer.Fields().transform != m) layer.SetTransform(m);
}

} // namespace

//@re D DesignLibrary sub_195E4F7D4
const std::vector<DropShadow>& KnobShadows() {
    static const std::vector<DropShadow> shadows{{{0.0f, 0.0f, 0.0f, 0.1f}, 2.0, 0.0, 1.0}, {{0.0f, 0.0f, 0.0f, 0.1f}, 12.0, 0.0, 3.0}};
    return shadows;
}

// Kind 3: .quaternary; .quinary at opacity 1 when filled (the field at +11), else 0; .quaternary when pressed, .tertiary when deeply
// pressed, at opacity 1, else .quinary at 0; Color.clear. Kind 1: TintShapeStyle (the accent, no tint set); .quaternary at the filled
// opacity; TintShapeStyle at 0.75 (0x3F400000); then the pressed layer of kind 3. MacControlFill.body (0x195e45994) fills them in
// order and puts the whole at 0.5 when disabled. Kind 0: .quaternary filled, else .quinary; SeximalShapeStyle; the pressed layer;
// clear. Kind 2: the tint at 0.05, at 0.1 when filled (twice that disabled), at 0.1 when pressed; clear.
//@re D DesignLibrary sub_195E4541C
std::array<ControlFillLayer, 4> ControlFillLayers(ControlFillKind kind, InteractionState state, bool filled, Appearance appearance) {
    const double view = state == InteractionState::Disabled ? 0.5 : 1.0;
    const double filledOpacity = (filled ? 1.0 : 0.0) * view;
    ControlFillLayer pressed{HierarchicalColor(HierarchicalLevel::Quinary, appearance), 0.0};
    if (state == InteractionState::Pressed) pressed = {HierarchicalColor(HierarchicalLevel::Quaternary, appearance), view};
    if (state == InteractionState::DeeplyPressed) pressed = {HierarchicalColor(HierarchicalLevel::Tertiary, appearance), view};
    const Color tint = AccentColor(appearance);
    if (kind == ControlFillKind::Plain) {
        // SeximalShapeStyle: the primary colour at 0.03 (its _adaptive variant under a material is not read, seam SeximalAdaptive).
        Color seximal = HierarchicalColor(HierarchicalLevel::Primary, appearance);
        seximal.a *= 0.03f;
        return {{{HierarchicalColor(filled ? HierarchicalLevel::Quaternary : HierarchicalLevel::Quinary, appearance), view},
                 {seximal, view},
                 pressed,
                 {Color{0.0f, 0.0f, 0.0f, 0.0f}, view}}};
    }
    if (kind == ControlFillKind::FaintTint) {
        const bool down = state == InteractionState::Pressed || state == InteractionState::DeeplyPressed;
        return {{{tint, 0.05 * view},
                 {tint, (filled ? 0.1 : 0.0) * (state == InteractionState::Disabled ? 2.0 : 1.0) * view},
                 {tint, (down ? 0.1 : 0.0) * view},
                 {Color{0.0f, 0.0f, 0.0f, 0.0f}, view}}};
    }
    if (kind == ControlFillKind::Tint) {
        return {{{tint, view}, {HierarchicalColor(HierarchicalLevel::Quaternary, appearance), filledOpacity}, {tint, 0.75 * view}, pressed}};
    }
    return {{{HierarchicalColor(HierarchicalLevel::Quaternary, appearance), view},
             {HierarchicalColor(HierarchicalLevel::Quinary, appearance), filledOpacity},
             pressed,
             {Color{0.0f, 0.0f, 0.0f, 0.0f}, view}}};
}

//@re D DesignLibrary DesignLibrary.<anon>.PushButtonFill.body_getter
ControlFillKind PushButtonFillKind(TintProminence prominence, bool appearsActive) {
    if (!appearsActive || prominence == TintProminence::None) return ControlFillKind::Plain;
    return prominence == TintProminence::Standard ? ControlFillKind::FaintTint : ControlFillKind::Tint;
}

//@own: MacControlFill's fills as parts, the clear ones left out
void AppendControlFill(std::vector<ControlOverlay>& parts, const Rect& frame, double cornerRadius, ControlFillKind kind, InteractionState state,
                       bool filled, Appearance appearance) {
    for (const ControlFillLayer& layer : ControlFillLayers(kind, state, filled, appearance))
        if (layer.opacity > 0.0 && layer.color.a > 0.0f) parts.push_back({frame, cornerRadius, layer.color, layer.opacity, {}});
}

//@re D DesignLibrary DesignLibrary.MacButtonBaseForegroundStyle.resolve
Color PushButtonLabelColor(TintProminence prominence, InteractionState state, bool appearsActive, Appearance appearance) {
    const bool disabled = state == InteractionState::Disabled;
    if (appearsActive && prominence == TintProminence::Standard) {
        Color tint = AccentColor(appearance);
        tint.a *= disabled ? 0.3f : 1.0f;
        return tint;
    }
    if (appearsActive && prominence == TintProminence::Increased) {
        Color label = AutomaticContrast(AccentColor(appearance));
        label.a = disabled ? 0.5f : 1.0f;
        return label;
    }
    return HierarchicalColor(disabled ? HierarchicalLevel::Tertiary : HierarchicalLevel::Primary, appearance);
}

// sub_195DFD8C4 has the red's opacities, sub_195DFD94C the shade's.
//@re D DesignLibrary sub_195DDDF60
Color DestructiveFillColor(const Color& red, InteractionState state, Appearance appearance) {
    const float under = state == InteractionState::Disabled ? 0.25f : 0.5f;
    const float share = state == InteractionState::Rollover ? 0.04f : state == InteractionState::Pressed ? 0.08f : state == InteractionState::DeeplyPressed ? 0.12f : 0.0f;
    const Color shade = HierarchicalColor(HierarchicalLevel::Primary, appearance);
    const float over = shade.a * share, rest = red.a * under * (1.0f - over), all = over + rest;
    const auto mix = [&](float a, float b) { return all > 0.0f ? (a * over + b * rest) / all : 0.0f; };
    return {mix(shade.r, red.r), mix(shade.g, red.g), mix(shade.b, red.b), all * 0.5f};
}

// The perceptual space of ColorSpaceConvertIn, the animatable components'.
constexpr std::uint8_t kPerceptual = 2;

//@re D SwiftUICore Color.Resolved.animatableData.getter
std::vector<double> AnimatableColor(const Color& c) {
    const Material::Recipe::ResolvedColor in = Material::Recipe::ColorSpaceConvertIn(kPerceptual, {Linear(c.r), Linear(c.g), Linear(c.b), c.a});
    return {in.Red, in.Green, in.Blue, in.Opacity};
}

//@re D SwiftUICore Color.Resolved.animatableData.setter
Color ColorOfAnimatable(std::span<const double> v) {
    const Material::Recipe::ResolvedColor c = Material::Recipe::ColorSpaceConvertOut(
        kPerceptual, {static_cast<float>(v[0]), static_cast<float>(v[1]), static_cast<float>(v[2]), static_cast<float>(v[3])});
    const auto channel = [](float x) { return Encoded(std::clamp(x, 0.0f, 1.0f)); };
    return {channel(c.Red), channel(c.Green), channel(c.Blue), std::clamp(c.Opacity, 0.0f, 1.0f)};
}

//@own: a colour between two, as an animation has it
Color AnimatedColor(const Color& a, const Color& b, double t) {
    if (t == 0.0) return a;
    if (t == 1.0) return b;
    std::vector<double> v = AnimatableColor(a);
    const std::vector<double> to = AnimatableColor(b);
    for (std::size_t i = 0; i < v.size(); ++i) v[i] += (to[i] - v[i]) * t;
    return ColorOfAnimatable(v);
}

//@own: the glass shape of a capsule
GlassShape CapsuleGlass(const Rect& frame, ControlSize controlSize, Appearance appearance, double scale, Material::Recipe::GlassVariant variant) {
    namespace R = Material::Recipe;
    GlassShape shape;
    shape.configuration.Variant = variant;
    shape.configuration.Appearance = appearance == Appearance::Dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
    shape.configuration.Width = frame.width;
    shape.configuration.Height = frame.height;
    const Material::SdfEffect::RenderLayerCorners corners = Material::SdfEffect::CopyRenderLayerCorners(Material::SdfEffect::SetRoundedCorners(
        BorderShapeRoundedRect(BorderShape::Capsule, controlSize, Rect{0.0, 0.0, frame.width, frame.height})));
    shape.configuration.CornerRadius = corners.cornerRadius;
    shape.configuration.CornerCurve = corners.cornerCurve;
    shape.x = frame.x * scale;
    shape.y = frame.y * scale;
    shape.scale = scale;
    return shape;
}

// NSGlassEffectView with the window's corner and the subvariant "window".
//@re D AppKit sub_18B216C6C
GlassShape WindowGlass(Size size, double cornerRadius, Appearance appearance, double scale) {
    namespace R = Material::Recipe;
    GlassShape shape;
    shape.configuration.Variant = R::GlassVariant::Window;
    shape.configuration.Appearance = appearance == Appearance::Dark ? R::GlassAppearance::Dark : R::GlassAppearance::Light;
    shape.configuration.Width = size.width, shape.configuration.Height = size.height;
    Material::SdfEffect::FixedRoundedRect rounded;
    rounded.width = size.width, rounded.height = size.height;
    rounded.cornerWidth = cornerRadius, rounded.cornerHeight = 0.0;
    rounded.kind = 0, rounded.style = 1;
    const Material::SdfEffect::RenderLayerCorners corners = Material::SdfEffect::CopyRenderLayerCorners(Material::SdfEffect::SetRoundedCorners(rounded));
    shape.configuration.CornerRadius = corners.cornerRadius, shape.configuration.CornerCurve = corners.cornerCurve;
    shape.scale = scale;
    return shape;
}

//@own: the textures and glass layers given back while their context lives
void ControlLayers::Release() {
    ArrangeSublayers(root_, {});
    clipped_.Clear(), contents_.Clear(), glass_.clear(), parts_.clear(), last_.reset(), shown_ = 0;
    context_ = nullptr;
}

//@own: the face at the body description, as the glass button's labels take it
std::shared_ptr<ControlFonts> ControlFonts::Load(const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error) {
    auto fonts = std::make_shared<ControlFonts>();
    fonts->symbols = symbols, fonts->face = Text::FontFace::Load(font);
    if (fonts->face && Text::ApplyDescription(Text::MakeBodyDescription(), *fonts->face)) return fonts;
    if (error != nullptr) *error = "NOT VERIFIED: the font " + font.string() + " cannot be read";
    return nullptr;
}

//@own: fonts of its own
bool ControlLayers::SetFonts(Render::Context& context, const std::filesystem::path& font, const std::filesystem::path& symbols, std::string* error) {
    SetFonts(context, ControlFonts::Load(font, symbols, error));
    return fonts_ != nullptr;
}

//@own: see the header
void ControlLayers::SetFonts(Render::Context& context, std::shared_ptr<ControlFonts> fonts) { context_ = &context, fonts_ = std::move(fonts), last_.reset(); }

// A layer that turns from a shadow into a fill, or back, is told both ways.
//@own: the parts' layers in the painter's order (a part's shadows before its fill), then each glass
void ControlLayers::Update(Render::LayerContext& context, std::span<const ControlOverlay> parts, std::span<const ControlGlass> glasses, Size size,
                           double scale) {
    SetLayerFrame(root_, {0.0, 0.0, size.width, size.height});
    if (last_ && glasses.empty() && last_->size == size && last_->scale == scale && std::ranges::equal(last_->parts, parts)) return;
    last_.reset();
    std::vector<Render::Layer*> order;
    std::size_t used = 0;
    const auto next = [&]() -> Render::Layer& {
        if (used == parts_.size()) parts_.push_back(std::make_unique<Render::Layer>());
        Render::Layer& layer = *parts_[used++];
        order.push_back(&layer);
        return layer;
    };
    contents_.Begin(), clipped_.Begin(), cuts_.Begin();
    const auto contents = [&](std::string key) -> ContentsLayer& { return contents_.Take(std::move(key), [&] { return std::make_unique<ContentsLayer>(*context_); }); };
    // A clipped part's layers: the clip, and the fill or the contents under it in its own coordinates.
    const auto under = [&](std::string key, const Rect& clip, double radius = 0.0, std::uint8_t corners = 15) -> Clipped& {
        Clipped& made = clipped_.Take(std::move(key), [] { return std::make_unique<Clipped>(); });
        SetLayerFrame(made.clip, clip);
        if (!made.clip.Fields().masksToBounds) made.clip.SetMasksToBounds(true);
        if (made.clip.Fields().cornerRadius != radius) made.clip.SetCornerRadius(radius);
        if (made.clip.Fields().maskedCorners != corners) made.clip.SetMaskedCorners(corners);
        order.push_back(&made.clip);
        return made;
    };
    const auto draw = [&](const ControlOverlay& part) {
        if (part.picture || part.texture != nullptr) {
            if (part.opacity <= 0.0 || (part.picture && (part.picture->width <= 0 || part.picture->height <= 0))) return;
            // A picture with a clip goes under its own clipping layer, placed in it.
            const std::string key = "p" + part.pictureKey;
            Clipped* const cut = part.clip ? &under(key, *part.clip, part.clipRadius, part.clipCorners) : nullptr;
            if (cut != nullptr && !cut->contents) cut->contents = std::make_unique<ContentsLayer>(*context_);
            ContentsLayer& layer = cut != nullptr ? *cut->contents : contents(key);
            Rect at = part.frame;
            if (cut != nullptr) at.x -= part.clip->x, at.y -= part.clip->y;
            if (part.texture != nullptr) layer.Stretch(key, part.texture, part.textureWidth, part.textureHeight, at, scale);
            else layer.Stretch(key, *part.picture, at, scale);
            // A picture with corners is cut by them (clipShape of a rounded rectangle): its layer masks to its rounded bounds.
            Render::Layer& root = layer.Root();
            root.SetMinificationFilter(part.lanczos ? Render::kImageFilterLanczos : 1);
            SetScaleX(root, part.scaleX, part.frame.width, part.scaleY, part.scaleFromRight);
            const double radius = part.cornerRadius;
            if (root.Fields().cornerRadius != radius) root.SetCornerRadius(radius);
            if (root.Fields().cornerCurve != (part.continuous ? 1u : 0u)) root.SetCornerCurve(part.continuous ? 1u : 0u);
            if (root.Fields().masksToBounds != (radius > 0.0)) root.SetMasksToBounds(radius > 0.0);
            // A picture with a ring shows through a mask of that border only (a stroke filled with the picture).
            Render::Layer& mask = layer.Mask();
            if (part.ring > 0.0) {
                SetLayerFrame(mask, {0.0, 0.0, part.frame.width, part.frame.height});
                if (mask.Fields().cornerRadius != radius) mask.SetCornerRadius(radius);
                if (mask.Fields().cornerCurve != root.Fields().cornerCurve) mask.SetCornerCurve(root.Fields().cornerCurve);
                const auto width = static_cast<float>(part.ring);
                if (mask.Fields().borderWidth != width) mask.SetBorderWidth(width);
                const float white[4] = {1.0f, 1.0f, 1.0f, 1.0f};
                if (!std::equal(white, white + 4, mask.Fields().borderColor)) mask.SetBorderColor(white);
                if (root.Mask() != &mask) root.SetMask(&mask);
            } else if (root.Mask() != nullptr) {
                root.SetMask(nullptr);
            }
            if (layer.Root().Fields().opacity != static_cast<std::uint8_t>(std::lround(std::clamp(part.opacity, 0.0, 1.0) * 255.0)))
                layer.Root().SetOpacity(static_cast<float>(part.opacity));
            // A silhouette shadow: the layer's own shadow with no path (a ShadowNode under the picture); none clears the opacity.
            const Render::LayerFields& rf = root.Fields();
            if (part.silhouette) {
                const DropShadow& s = *part.silhouette;
                const float c[4] = {s.color.r, s.color.g, s.color.b, 1.0f};
                if (!std::equal(c, c + 4, rf.shadowColor)) root.SetShadowColor(c);
                if (rf.shadowOpacity != static_cast<std::uint8_t>(std::lround(std::clamp(s.color.a, 0.0f, 1.0f) * 255.0f))) root.SetShadowOpacity(s.color.a);
                if (rf.shadowPathIsBounds) root.SetShadowPathIsBounds(false);
                const auto x = static_cast<float>(s.x), y = static_cast<float>(s.y), radius = static_cast<float>(s.radius);
                if (rf.shadowOffset[0] != x || rf.shadowOffset[1] != y) root.SetShadowOffset(x, y);
                if (rf.shadowRadius != radius) root.SetShadowRadius(radius);
            } else if (rf.shadowOpacity != 0) {
                root.SetShadowOpacity(0.0f);
            }
            Render::Layer& shown = root;
            const float* const now = shown.Fields().contentsMultiplyColor;
            if (now[0] != part.multiply.r || now[1] != part.multiply.g || now[2] != part.multiply.b || now[3] != part.multiply.a)
                shown.SetContentsMultiplyColor(part.multiply.r, part.multiply.g, part.multiply.b, part.multiply.a);
            const std::uint16_t blend = part.plusLighter ? Render::Filter::kPlusL : part.plusDarker ? Render::Filter::kPlusD : part.compositing;
            const auto& filter = root.Fields().compositingFilter;
            if ((filter ? filter->type : 0) != blend) root.SetCompositingFilter(blend != 0 ? Render::Filter::Make(blend) : nullptr);
            // A nine-slice's stretch cell, and a shape cut out of the contents by a destOut sublayer.
            if (part.center) {
                const Material::Filter::Rect unit{part.center->x, part.center->y, part.center->width, part.center->height};
                const double* c = root.Fields().contentsCenter;
                if (!root.Fields().hasContentsCenter || c[0] != unit.x || c[1] != unit.y || c[2] != unit.x + unit.w || c[3] != unit.y + unit.h)
                    root.SetContentsCenter(unit);
            }
            if (part.cut) {
                // A plain CALayer's allowsGroupBlending is YES (bool_bits entry 42, MaterialFilters26B131.md) and nothing changes it on
                // NSTabViewBezel (DisclosureTabs26B131.md section 13): the picture is a group and the destOut child erases only it;
                // Glassier's layers start at NO, SwiftUI's.
                if (!root.Fields().allowsGroupBlending) root.SetAllowsGroupBlending(true);
                Render::Layer& erase = layer.Cut();
                SetLayerFrame(erase, part.cut->frame);
                SetLayerFill(erase, {1.0f, 1.0f, 1.0f, 1.0f}, 1.0, part.cut->radius);
                if (erase.Fields().cornerCurve != (part.cut->continuous ? 1u : 0u)) erase.SetCornerCurve(part.cut->continuous ? 1u : 0u);
                const auto& f = erase.Fields().compositingFilter;
                if (!f || f->type != Render::Filter::kDestOut) erase.SetCompositingFilter(Render::Filter::Make(Render::Filter::kDestOut));
                Render::Layer* const below[] = {&erase};
                ArrangeSublayers(root, below);
            } else {
                ArrangeSublayers(root, {});
            }
            if (cut != nullptr) {
                Render::Layer* const child[] = {&layer.Root()};
                ArrangeSublayers(cut->clip, child);
            } else {
                order.push_back(&layer.Root());
            }
            return;
        }
        if (!part.text.empty() || !part.symbol.empty()) {
            if (!fonts_ || part.opacity <= 0.0) return;
            const bool text = !part.text.empty();
            const std::string& name = text ? part.text : part.symbol;
            const Image* image = nullptr;
            int x = 0, y = 0;
            const LabelChangeRaster* const change = text || part.changes.empty() || fonts_->symbols.empty() ? nullptr
                                                        : fonts_->rasters.Changing(fonts_->symbols, name, part.changes, part.weight, part.pointSize, scale, part.color, part.frame, part.bundle, part.hierarchical, part.mirrored);
            if (change != nullptr) {
                image = &change->layer.image, x = change->layer.x, y = change->layer.y;
            } else if (text) {
                Text::TextFace face = FaceOf(part);
                Text::FontFace& file = fonts_->files.Of(*fonts_->face, fonts_->symbols, face);
                const LabelTextRaster* raster = fonts_->rasters.Line(file, name, part.pointSize, part.color, scale, face, part.stroke, part.squeeze);
                if (raster == nullptr) return;
                image = &raster->layer.image;
                x = static_cast<int>(std::lround((part.mirrored ? part.frame.x + part.frame.width - raster->width : part.frame.x) * scale)) - static_cast<int>(std::lround(raster->origin.x));
                y = static_cast<int>(std::lround((part.frame.y + raster->ascent) * scale)) - static_cast<int>(std::lround(raster->origin.y));
            } else {
                const LabelSymbolRaster* raster =
                    fonts_->symbols.empty() ? nullptr
                                     : fonts_->rasters.Glyph(fonts_->symbols, name, part.weight,
                                                      part.pointSize, scale, part.color, part.bundle, part.variableValue, part.unlit, part.hierarchical, part.mirrored);
                if (raster == nullptr) return;
                image = &raster->layer.image;
                x = static_cast<int>(std::lround((part.frame.x + (part.frame.width - raster->content.width) * (part.trailing ? (part.mirrored ? 0.0 : 1.0) : 0.5)) * scale)) + raster->layer.x;
                y = static_cast<int>(std::lround((part.frame.y + (part.frame.height - raster->content.height) / 2.0) * scale)) + raster->layer.y;
            }
            if (image->width <= 0 || image->height <= 0) return;
            const std::string key = change != nullptr ? "r" + std::to_string(change->serial) : (text ? FaceKey(FaceOf(part)) + (part.stroke > 0.0 ? "o" + std::to_string(part.stroke) + "|" : std::string()) +
                            (part.squeeze.condensed ? "c" : "") + (part.squeeze.squished ? "q" : "") + (part.squeeze.width ? "w" + std::to_string(*part.squeeze.width) + "|" : std::string()) : "s" + std::to_string(part.weight.size) + "," + std::to_string(part.weight.ultralight) + "," + std::to_string(part.weight.black) + "," + std::to_string(part.variableValue) + "," + std::to_string(part.unlit) + (part.hierarchical ? "h" : "") + (part.mirrored ? "l|" : "|")) + name + "|" + std::to_string(part.pointSize) + "|" + std::to_string(scale) + "|" + KeyOf(part.color);
            Clipped* clip = part.clip ? &under(key, *part.clip, part.clipRadius, part.clipCorners) : nullptr;
            if (clip != nullptr) {
                if (!clip->contents) clip->contents = std::make_unique<ContentsLayer>(*context_);
                Render::Layer* const child[] = {&clip->contents->Root()};
                ArrangeSublayers(clip->clip, child);
                x -= static_cast<int>(std::lround(part.clip->x * scale)), y -= static_cast<int>(std::lround(part.clip->y * scale));
            }
            ContentsLayer& layer = clip != nullptr ? *clip->contents : contents(key);
            layer.Show(key, *image, x, y, scale);
            const auto opacity = static_cast<std::uint8_t>(std::lround(std::clamp(part.opacity, 0.0, 1.0) * 255.0));
            if (layer.Root().Fields().opacity != opacity) layer.Root().SetOpacity(static_cast<float>(part.opacity));
            SetBlend(layer.Root(), part);
            SetLayerBlur(layer.Root(), part.blur);
            // A turned symbol: the layer turns about its centre (its anchor), moved so that the turn is about the pivot.
            if (!text || part.zoom != 1.0 || layer.Root().Fields().transform[0] != 1.0) {
                const double c = part.zoom * std::cos(part.rotation), s = part.zoom * std::sin(part.rotation);
                const double ax = x / scale + image->width / scale * 0.5, ay = y / scale + image->height / scale * 0.5;
                const Point about = part.rotation != 0.0 ? part.pivot : Point{part.frame.x + part.frame.width * 0.5, part.frame.y + part.frame.height * 0.5};
                const double px = about.x - (clip != nullptr ? part.clip->x : 0.0) - ax, py = about.y - (clip != nullptr ? part.clip->y : 0.0) - ay;
                const bool still = part.rotation == 0.0 && part.zoom == 1.0;
                const double tx = still ? 0.0 : px - (c * px - s * py), ty = still ? 0.0 : py - (s * px + c * py);
                const std::array<double, 16> turned{c, s, 0, 0, -s, c, 0, 0, 0, 0, 1, 0, tx, ty, 0, 1};
                if (layer.Root().Fields().transform != turned) layer.Root().SetTransform(turned);
            }
            if (clip == nullptr) order.push_back(&layer.Root());
            return;
        }
        if (part.clip) {
            for (const DropShadow& shadow : part.shadows) {
                Render::Layer& cast = next();
                SetShadow(cast, part, shadow, scale);
                order.back() = cuts_.Under(cast, ContainerBounds{*part.clip, part.clipRadius});
            }
            Clipped& clip = under("fill", *part.clip, part.clipRadius, part.clipCorners);
            Render::Layer* const child[] = {&clip.fill};
            ArrangeSublayers(clip.clip, child);
            SetLayerFrame(clip.fill, {part.frame.x - part.clip->x, part.frame.y - part.clip->y, part.frame.width, part.frame.height});
            // A clipped fill keeps its own shape: its corner curve and, with a ring, only its border.
            SetLayerFill(clip.fill, part.color, part.ring > 0.0 ? 0.0 : part.opacity, part.cornerRadius);
            if (clip.fill.Fields().cornerCurve != (part.continuous ? 1u : 0u)) clip.fill.SetCornerCurve(part.continuous ? 1u : 0u);
            SetScaleX(clip.fill, part.scaleX, part.frame.width, part.scaleY, part.scaleFromRight);
            const auto ring = static_cast<float>(part.ring);
            if (clip.fill.Fields().borderWidth != ring) clip.fill.SetBorderWidth(ring);
            if (ring > 0.0f) {
                const float a = part.color.a * static_cast<float>(part.opacity);
                const float border[4] = {part.color.r * a, part.color.g * a, part.color.b * a, a};
                if (!std::equal(border, border + 4, clip.fill.Fields().borderColor)) clip.fill.SetBorderColor(border);
            }
            return;
        }
        for (const DropShadow& shadow : part.shadows) SetShadow(next(), part, shadow, scale);
        Render::Layer& fill = next();
        if (fill.Fields().shadowOpacity != 0) fill.SetShadowOpacity(0.0f);
        SetLayerFrame(fill, part.frame);
        SetLayerFill(fill, part.color, part.ring > 0.0 ? 0.0 : part.opacity, part.cornerRadius);
        if (fill.Fields().cornerCurve != (part.continuous ? 1u : 0u)) fill.SetCornerCurve(part.continuous ? 1u : 0u);
        SetScaleX(fill, part.scaleX, part.frame.width, part.scaleY, part.scaleFromRight);
        SetBlend(fill, part);
        const auto ring = static_cast<float>(part.ring);
        if (fill.Fields().borderWidth != ring) fill.SetBorderWidth(ring);
        if (part.ring > 0.0) {
            const float a = part.color.a * static_cast<float>(part.opacity);
            const float color[4] = {part.color.r * a, part.color.g * a, part.color.b * a, a};
            if (!std::equal(color, color + 4, fill.Fields().borderColor)) fill.SetBorderColor(color);
        }
    };
    for (const ControlOverlay& part : parts) draw(part);
    for (std::size_t i = 0; i < glasses.size(); ++i) {
        if (i == glass_.size()) glass_.push_back(std::make_unique<GlassGroupLayer>());
        GlassScene scene{{glasses[i].shape}, glasses[i].spacing, {}};
        scene.opacity = glasses[i].opacity;
        scene.shapes.insert(scene.shapes.end(), glasses[i].more.begin(), glasses[i].more.end());
        glass_[i]->Update(context, scene, size, now_);
        order.push_back(cuts_.Under(glass_[i]->Root(), glasses[i].shape.container));
        if (glasses[i].over) draw(*glasses[i].over);
        for (const ControlOverlay& part : glasses[i].above) draw(part);
    }
    contents_.End(), clipped_.End();
    shown_ = glasses.size();
    ArrangeSublayers(root_, order);
    if (glasses.empty()) last_ = Shown{{parts.begin(), parts.end()}, size, scale};
}

//@own: the adapted appearance of a glass, for its content
std::optional<Appearance> ControlLayers::Adapted(std::size_t index) const {
    return index < shown_ ? glass_[index]->Adapted() : std::nullopt;
}

//@own: the luminance an adapting glass goes by
std::optional<float> ControlLayers::AdaptedLuminance(std::size_t index) const {
    return index < shown_ ? glass_[index]->AdaptedLuminance() : std::nullopt;
}

//@own: whether a glass is between its schemes
bool ControlLayers::Adapting() const {
    for (std::size_t i = 0; i < shown_; ++i)
        if (glass_[i]->Adapting()) return true;
    return false;
}

//@own: the soonest settle timer of the adapting glasses
std::optional<double> ControlLayers::AdaptationDue() const {
    std::optional<double> due;
    for (std::size_t i = 0; i < shown_; ++i)
        if (const std::optional<double> one = glass_[i]->AdaptationDue(); one && (!due || *one < *due)) due = one;
    return due;
}

//@own: the item's clip in the body's points
std::optional<ContainerBounds> ContainerBoundsOf(const Runtime::DrawItem& item, Point origin) {
    if (!item.clip) return std::nullopt;
    const Rect& f = item.clip->frame;
    return ContainerBounds{{origin.x + f.x, origin.y + f.y, f.width, f.height}, item.clip->cornerRadius};
}

//@own: one with a clip of its own keeps what of it the container shows
void CutPart(ControlOverlay& part, const ContainerBounds& container) {
    const Rect& b = container.frame;
    const Rect shown = part.clip.value_or(part.frame);
    if (shown.x >= b.x && shown.y >= b.y && shown.x + shown.width <= b.x + b.width && shown.y + shown.height <= b.y + b.height) return;
    if (!part.clip) {
        part.clip = b, part.clipRadius = container.cornerRadius;
        return;
    }
    const double x = std::max(shown.x, b.x), y = std::max(shown.y, b.y);
    part.clip = Rect{x, y, std::max(0.0, std::min(shown.x + shown.width, b.x + b.width) - x), std::max(0.0, std::min(shown.y + shown.height, b.y + b.height) - y)};
}

namespace {

//@re D SwiftUICore CGRect.finalizeLayoutDirection(_:parentSize:)
void MirrorRect(Rect& r, double twice) { r.x = twice - r.x - r.width; }

} // namespace

//@own: see the header
void MirrorPart(ControlOverlay& part, double twice) {
    MirrorRect(part.frame, twice);
    if (part.clip) MirrorRect(*part.clip, twice);
    // maskedCorners: the corners at the left are its bits 0 and 2, those at the right 1 and 3.
    part.clipCorners = static_cast<std::uint8_t>(((part.clipCorners & 5) << 1) | ((part.clipCorners & 10) >> 1));
    if (part.cut) MirrorRect(part.cut->frame, part.frame.width);
    part.scaleFromRight = !part.scaleFromRight;
    part.rotation = -part.rotation, part.pivot.x = twice - part.pivot.x;
    for (DropShadow& shadow : part.shadows) shadow.x = -shadow.x;
    if (part.silhouette) part.silhouette->x = -part.silhouette->x;
    part.mirrored = !part.mirrored;
}

// Seam GlassFieldMirror: a glass whose shape is a path keeps its picture.
//@own: see the header
void MirrorGlass(GlassShape& shape, double twice) {
    shape.x = twice * shape.scale - shape.x - shape.configuration.Width * shape.scale, shape.rotation = -shape.rotation;
    if (shape.container) MirrorRect(shape.container->frame, twice);
}

//@own: see the header
void MirrorGlass(ControlGlass& glass, double twice) {
    MirrorGlass(glass.shape, twice);
    for (GlassShape& shape : glass.more) MirrorGlass(shape, twice);
    if (glass.over) MirrorPart(*glass.over, twice);
    for (ControlOverlay& part : glass.above) MirrorPart(part, twice);
}

//@own: where the control's parts and glasses begin
ContainerCut::ContainerCut(const Runtime::DrawItem& item, Point origin, std::vector<ControlOverlay>& parts, std::vector<ControlGlass>* glasses)
    : parts_(parts), glasses_(glasses), first_(parts.size()), firstGlass_(glasses != nullptr ? glasses->size() : 0), bounds_(ContainerBoundsOf(item, origin)) {}

//@own: the glasses take the container whole, with what is drawn on them
ContainerCut::~ContainerCut() {
    if (!bounds_) return;
    for (std::size_t i = first_; i < parts_.size(); ++i) CutPart(parts_[i], *bounds_);
    if (glasses_ == nullptr) return;
    for (std::size_t i = firstGlass_; i < glasses_->size(); ++i) {
        ControlGlass& glass = (*glasses_)[i];
        glass.shape.container = bounds_;
        if (glass.over) CutPart(*glass.over, *bounds_);
        for (ControlOverlay& part : glass.above) CutPart(part, *bounds_);
    }
}

} // namespace Glassier::Components
