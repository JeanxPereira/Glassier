#include "EffectLayers.h"

#include "HostedLeaf.h"

#include <Glassier/Render/Filter.h>

#include <algorithm>
#include <array>
#include <cmath>

namespace Glassier::Components {

namespace {

using Runtime::BlendMode;
using Runtime::ColorFilter;
using Runtime::DrawEffect;

//@re D SwiftUICore _RBBlendModeGetCompositingFilter
std::uint16_t FilterOf(BlendMode mode) {
    using F = Render::Filter;
    switch (mode) {
    case BlendMode::Normal: return 0;
    case BlendMode::Multiply: return F::kMultiplyBlendMode;
    case BlendMode::Screen: return F::kScreenBlendMode;
    case BlendMode::Overlay: return F::kOverlayBlendMode;
    case BlendMode::Darken: return F::kDarkenBlendMode;
    case BlendMode::Lighten: return F::kLightenBlendMode;
    case BlendMode::ColorDodge: return F::kColorDodgeBlendMode;
    case BlendMode::ColorBurn: return F::kColorBurnBlendMode;
    case BlendMode::SoftLight: return F::kSoftLightBlendMode;
    case BlendMode::HardLight: return F::kHardLightBlendMode;
    case BlendMode::Difference: return F::kDifferenceBlendMode;
    case BlendMode::Exclusion: return F::kExclusionBlendMode;
    case BlendMode::Hue: return F::kHueBlendMode;
    case BlendMode::Saturation: return F::kSaturationBlendMode;
    case BlendMode::Color: return F::kColorBlendMode;
    case BlendMode::Luminosity: return F::kLuminosityBlendMode;
    case BlendMode::SourceAtop: return F::kSourceAtop;
    case BlendMode::DestinationOver: return F::kDestOver;
    case BlendMode::DestinationOut: return F::kDestOut;
    case BlendMode::PlusDarker: return F::kPlusD;
    case BlendMode::PlusLighter: return F::kPlusL;
    }
    return 0;
}

//@re D SwiftUICore GraphicsFilter.makeCAFilter
std::shared_ptr<const Render::Filter> FilterOf(const ColorFilter& filter) {
    using F = Render::Filter;
    const auto amount = [&](std::uint16_t type, const char* key = "inputAmount") {
        auto made = F::Make(type);
        made->values.set_numbers(key, {filter.amount});
        return made;
    };
    switch (filter.kind) {
    case ColorFilter::Kind::Saturation: return amount(F::kColorSaturate);
    case ColorFilter::Kind::Grayscale: {
        auto made = amount(F::kColorMonochrome);
        made->values.set_numbers("inputColor", {1.0, 1.0, 1.0, 1.0});
        return made;
    }
    case ColorFilter::Kind::Brightness: return amount(F::kColorBrightness);
    case ColorFilter::Kind::Contrast: return amount(F::kColorContrast);
    case ColorFilter::Kind::HueRotation: return amount(F::kColorHueRotate, "inputAngle");
    case ColorFilter::Kind::Invert: return F::Make(F::kColorInvert);
    case ColorFilter::Kind::Multiply: {
        auto made = F::Make(F::kMultiplyColor);
        made->values.set_numbers("inputColor", {filter.color.r, filter.color.g, filter.color.b, filter.color.a});
        return made;
    }
    }
    return nullptr;
}

//@re D SwiftUICore CoreViewSetShadow
void SetShadow(Render::Layer& layer, const Runtime::ShadowEffect& shadow) {
    constexpr double kLeast = 0.05;   // the renderer has no shadow without a blur; this one is a sharp one's width
    const Render::LayerFields& f = layer.Fields();
    const float c[4] = {shadow.color.r * shadow.color.a, shadow.color.g * shadow.color.a, shadow.color.b * shadow.color.a, shadow.color.a};
    if (!std::equal(c, c + 4, f.shadowColor)) layer.SetShadowColor(c);
    const float opacity = shadow.color.a > 0.0f ? 1.0f : 0.0f;
    if (f.shadowOpacity != static_cast<std::uint8_t>(opacity * 255.0f)) layer.SetShadowOpacity(opacity);
    const auto x = static_cast<float>(shadow.x), y = static_cast<float>(shadow.y), radius = static_cast<float>(std::max(shadow.radius, kLeast));
    if (f.shadowOffset[0] != x || f.shadowOffset[1] != y) layer.SetShadowOffset(x, y);
    if (f.shadowRadius != radius) layer.SetShadowRadius(radius);
}

} // namespace

namespace {

// In perspective a layer is as large as the view, and the size of its blur or of its shadow is the one there, not that at the body's corner.
//@own: `inside`, whose points are the body's, in a layer with a frame of its own there
void Fill(Render::Layer& layer, std::unique_ptr<Render::Layer>& content, const Rect& at, const Rect& body, std::span<Render::Layer* const> inside) {
    SetLayerFrame(layer, at);
    if (at.x == 0.0 && at.y == 0.0) return ArrangeSublayers(layer, inside);
    if (!content) content = std::make_unique<Render::Layer>();
    ArrangeSublayers(*content, inside);
    SetLayerFrame(*content, {-at.x, -at.y, body.width, body.height});
    Render::Layer* const own[] = {content.get()};
    ArrangeSublayers(layer, own);
}

//@own: whether a space from here out is in perspective
bool Deep(const DrawEffect& effect) { return (effect.space.transform && effect.space.transform->Perspective()) || (effect.around && Deep(*effect.around)); }

} // namespace

//@re D SwiftUICore DisplayList.ViewUpdater.Model.merge
Render::Layer* SpaceLayers::Wrap(const LeafFrame& frame, const Runtime::DrawSpace& space, const Rect& at, std::span<Render::Layer* const> inside) {
    if (space.Plain() && inside.size() == 1) return inside.front();
    if (!transform_) transform_ = std::make_unique<Render::Layer>();
    const Rect body{0.0, 0.0, frame.body.width, frame.body.height};
    const Rect room = space.transform && space.transform->Perspective() ? Rect{frame.origin.x + at.x, frame.origin.y + at.y, at.width, at.height} : body;
    // A layer's transform is about its middle.
    const Runtime::DrawTransform t = space.transform.value_or(Runtime::DrawTransform{}).About({frame.origin.x - room.x - room.width * 0.5, frame.origin.y - room.y - room.height * 0.5});
    const std::array<double, 16> m{t.a, t.b, 0, t.g, t.c, t.d, 0, t.h, 0, 0, 1, 0, t.tx, t.ty, 0, t.i};
    Fill(*transform_, content_, room, body, inside);
    if (transform_->Fields().transform != m) transform_->SetTransform(m);
    SetLayerBlur(*transform_, space.blur);
    if (!space.clip) return transform_.get();
    if (!clip_) clip_ = std::make_unique<Render::Layer>(), clip_->SetMasksToBounds(true);
    const Rect& f = space.clip->frame;
    const Rect cut{frame.origin.x + f.x, frame.origin.y + f.y, f.width, f.height};
    Render::Layer* const turned[] = {transform_.get()};
    ArrangeSublayers(*clip_, turned);
    SetLayerFrame(*clip_, cut);
    SetLayerFrame(*transform_, {room.x - cut.x, room.y - cut.y, room.width, room.height});
    if (clip_->Fields().cornerRadius != space.clip->cornerRadius) clip_->SetCornerRadius(space.clip->cornerRadius);
    return clip_.get();
}

//@own: layers made as they are wanted
EffectLayers::EffectLayers() = default;
//@own: the layers go with their owner
EffectLayers::~EffectLayers() = default;

//@re D SwiftUICore DisplayList.ViewUpdater.updateState
Render::Layer* EffectLayers::Wrap(const LeafFrame& frame, const DrawEffect& effect, std::span<Render::Layer* const> inside) {
    using Kind = DrawEffect::Kind;
    if (effect.kind == Kind::Nest) return space_.Wrap(frame, effect.space, effect.frame, inside);
    if (effect.kind == Kind::Extend) {
        if (!extension_) extension_ = std::make_unique<ExtensionLayers>(frame.context);
        Render::Layer& root = extension_->Update(frame, effect, inside);
        if (const auto opacity = static_cast<std::uint8_t>(std::lround(std::clamp(effect.opacity, 0.0, 1.0) * 255.0)); root.Fields().opacity != opacity) root.SetOpacity(static_cast<float>(effect.opacity));
        Render::Layer* const own[] = {&root};
        return space_.Wrap(frame, effect.space, effect.frame, own);
    }
    const Rect body{0.0, 0.0, frame.body.width, frame.body.height};
    const Rect room = Deep(effect) ? Rect{frame.origin.x + effect.frame.x, frame.origin.y + effect.frame.y, effect.frame.width, effect.frame.height} : body;
    Fill(layer_, content_, room, body, inside);
    const Render::LayerFields& f = layer_.Fields();
    if (effect.kind == Kind::Shadow) SetShadow(layer_, effect.shadow);
    else if (f.shadowOpacity != 0) layer_.SetShadowOpacity(0.0f);
    if (effect.filters != filters_) {
        Render::FilterList filters;
        for (const ColorFilter& each : effect.filters) filters.push_back(FilterOf(each));
        layer_.SetFilters(std::move(filters)), filters_ = effect.filters;
    }
    if (effect.kind != Kind::Blend && f.createsCompositingGroup != effect.Shared()) layer_.SetCreatesCompositingGroup(effect.Shared());
    if (const auto opacity = static_cast<std::uint8_t>(std::lround(std::clamp(effect.opacity, 0.0, 1.0) * 255.0)); f.opacity != opacity) layer_.SetOpacity(static_cast<float>(effect.opacity));
    if (effect.kind == Kind::Mask && effect.mask) {
        if (!mask_) mask_ = std::make_unique<HostedLeaves>(), maskRoot_ = std::make_unique<Render::Layer>();
        SetLayerFrame(*maskRoot_, {-room.x, -room.y, body.width, body.height});
        ArrangeSublayers(*maskRoot_, mask_->Update(frame, *effect.mask, [](const Runtime::DrawItem&) { return nullptr; }));
        mask_->Reclaim();
        if (layer_.Mask() != maskRoot_.get()) layer_.SetMask(maskRoot_.get());
    } else if (layer_.Mask() != nullptr) {
        layer_.SetMask(nullptr);
    }
    Render::Layer* const own[] = {&layer_};
    Render::Layer* const out = space_.Wrap(frame, effect.space, effect.frame, own);
    // The whole meets what is behind it, its clip and its blur with it.
    const BlendMode blend = effect.kind == Kind::Blend ? effect.blend : BlendMode::Normal;
    if (blend_ != blend || blended_ != out) {
        // A layer that only holds another meets what is behind it as that one does, unless it is a group.
        const auto set = [&](Render::Layer& layer, BlendMode mode) {
            layer.SetCompositingFilter(mode == BlendMode::Normal ? nullptr : Render::Filter::Make(FilterOf(mode)));
            layer.SetCreatesCompositingGroup(mode != BlendMode::Normal || (&layer == &layer_ && effect.Shared()));
        };
        if (blended_ != nullptr && blended_ != out && blended_->Fields().compositingFilter) set(*blended_, BlendMode::Normal);
        if (blend != BlendMode::Normal || out->Fields().compositingFilter) set(*out, blend);
        blend_ = blend, blended_ = out;
    }
    return out;
}

//@own: a leaf of the mask moves
bool EffectLayers::Moving() const { return mask_ && mask_->Moving(); }

//@own: one layer in another, from the inside
Render::Layer* WrapEffects(const LeafFrame& frame, const DrawEffect*& around, std::vector<std::unique_ptr<EffectLayers>>& layers, std::span<Render::Layer* const> inside) {
    std::size_t used = 0;
    Render::Layer* out = inside.size() == 1 ? inside.front() : nullptr;
    for (; around != nullptr && !around->Shared(); around = around->around.get()) {
        if (used == layers.size()) layers.push_back(std::make_unique<EffectLayers>());
        out = layers[used++]->Wrap(frame, *around, out != nullptr ? std::span<Render::Layer* const>(&out, 1) : inside);
    }
    return out;
}

} // namespace Glassier::Components
