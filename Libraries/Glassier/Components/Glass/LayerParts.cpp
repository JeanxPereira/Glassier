#include <Glassier/Components/LayerParts.h>

#include <Glassier/Render/Context.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <stdexcept>

namespace Glassier::Components {

using Render::Layer;

//@own: a layer's frame in its parent's points, each field set only where it differs
void SetLayerFrame(Layer& layer, const Rect& r) {
    const Render::LayerFields& f = layer.Fields();
    if (f.bounds.x != 0.0 || f.bounds.y != 0.0 || f.bounds.w != r.width || f.bounds.h != r.height) layer.SetBounds({0.0, 0.0, r.width, r.height});
    const double x = r.x + r.width * 0.5, y = r.y + r.height * 0.5;
    if (f.position[0] != x || f.position[1] != y) layer.SetPosition(x, y);
}

//@own: a colour as a layer's background, its opacity folded in, each field set only where it differs
void SetLayerFill(Layer& layer, const Color& color, double opacity, double radius) {
    const float a = color.a * static_cast<float>(opacity);
    const float c[4] = {color.r * a, color.g * a, color.b * a, a};
    const Render::LayerFields& f = layer.Fields();
    if (!std::equal(c, c + 4, f.backgroundColor)) layer.SetBackgroundColor(c[0], c[1], c[2], c[3]);
    const double corner = std::min(radius, std::min(f.bounds.w, f.bounds.h) * 0.5);
    if (f.cornerRadius != corner) layer.SetCornerRadius(corner);
}

//@own: the sublayers brought to an order, taken off and put back only when it differs
void ArrangeSublayers(Layer& parent, std::span<Layer* const> wanted) {
    if (std::ranges::equal(parent.Sublayers(), wanted)) return;
    while (!parent.Sublayers().empty()) parent.Sublayers().back()->RemoveFromSuperlayer();
    for (Layer* layer : wanted) parent.AddSublayer(layer);
}

//@own: an empty contents layer over the context its texture lives in
ContentsLayer::ContentsLayer(Render::Context& context) : contents_(Render::Contents::Create(context)) {}

//@own: the image uploaded when the key changed, the layer over its pixels at (x, y)
void ContentsLayer::Show(const std::string& key, const Image& image, int x, int y, double scale) {
    if (layer_.Fields().contents == nullptr || key != key_) {
        std::string error;
        Render::Texture* texture = contents_->Set(image, &error);
        if (texture == nullptr) throw std::runtime_error("ContentsLayer: " + error);
        if (layer_.Fields().contentsScale != scale) layer_.SetContentsScale(scale);
        layer_.SetContents(texture, image.width, image.height);
        key_ = key;
        ++uploads_;
    }
    SetLayerFrame(layer_, {x / scale, y / scale, image.width / scale, image.height / scale});
}

//@own: the image uploaded once per key and stretched over the frame
void ContentsLayer::Stretch(const std::string& key, const Image& image, const Rect& frame, double scale) {
    if (layer_.Fields().contents == nullptr || key != key_) {
        std::string error;
        Render::Texture* texture = contents_->Set(image, &error);
        if (texture == nullptr) throw std::runtime_error("ContentsLayer: " + error);
        if (layer_.Fields().contentsScale != scale) layer_.SetContentsScale(scale);
        layer_.SetContents(texture, image.width, image.height);
        key_ = key;
        ++uploads_;
    }
    SetLayerFrame(layer_, frame);
}

//@own: the same without an upload
void ContentsLayer::Stretch(const std::string& key, Render::Texture* texture, int width, int height, const Rect& frame, double scale) {
    if (layer_.Fields().contents != texture || key != key_) {
        if (layer_.Fields().contentsScale != scale) layer_.SetContentsScale(scale);
        layer_.SetContents(texture, width, height);
        key_ = key;
    }
    SetLayerFrame(layer_, frame);
}

//@own: the glass laid out under a layer of the parent's size
void GlassGroupLayer::Update(Render::LayerContext& context, const GlassScene& scene, Size parent, std::optional<double> now) {
    SetLayerFrame(layer_, {0.0, 0.0, parent.width, parent.height});
    layer_.SetOpacity(static_cast<float>(std::clamp(scene.opacity, 0.0, 1.0)));
    if (scene.shapes.empty() || (scene.shapes[0].configuration.Options & Material::Recipe::GlassOptionAdaptive) == 0) {
        adaptation_.reset();
        glass_.Update(context, layer_, scene);
        return;
    }
    if (!now) {
        adaptation_.reset();
        GlassScene fixed = scene;
        for (GlassShape& one : fixed.shapes) one.configuration.Options &= ~Material::Recipe::GlassOptionAdaptive;
        glass_.Update(context, layer_, fixed);
        return;
    }
    if (!adaptation_) adaptation_ = std::make_unique<GlassAdaptation>();
    const GlassShape& shape = scene.shapes[0];
    if (glass_.Drawn())
        adaptation_->Step(context, glass_.Root(), {shape.x / shape.scale, shape.y / shape.scale, shape.configuration.Width, shape.configuration.Height},
                          shape.configuration.Appearance, *now);
    else
        adaptation_->Step(context, layer_, {}, shape.configuration.Appearance, *now);
    GlassScene adapted = scene;
    for (GlassShape& one : adapted.shapes) one.configuration.Appearance = adaptation_->Appearance();
    if (adapted.shapes.size() == 1 && !adapted.progress) adapted.adapting = adaptation_->Weight();
    glass_.Update(context, layer_, adapted);
}

//@own: the adapted appearance, for the glass's content
std::optional<Appearance> GlassGroupLayer::Adapted() const {
    if (!adaptation_) return std::nullopt;
    return adaptation_->Appearance() == Material::Recipe::GlassAppearance::Dark ? Appearance::Dark : Appearance::Light;
}

//@own: the masking layer's bounds are the container's in the body's points, its origin with them
Layer* CutLayers::Under(Layer& layer, const std::optional<ContainerBounds>& container) {
    if (!container) return &layer;
    if (used_ == cuts_.size()) cuts_.push_back(std::make_unique<Layer>()), cuts_.back()->SetMasksToBounds(true);
    Layer& cut = *cuts_[used_++];
    const Rect& r = container->frame;
    cut.SetBounds({r.x, r.y, r.width, r.height});
    cut.SetPosition(r.x + r.width * 0.5, r.y + r.height * 0.5);
    cut.SetCornerRadius(container->cornerRadius);
    Layer* const inside[] = {&layer};
    ArrangeSublayers(cut, inside);
    return &cut;
}

//@own: a layer's gaussianBlur of the whole, made again when its radius is another; none at 0
void SetLayerBlur(Render::Layer& layer, double radius) {
    const Render::FilterList& now = layer.Fields().filters;
    if (radius <= 0.0) {
        if (!now.empty()) layer.SetFilters({});
        return;
    }
    if (now.size() == 1 && now[0]->values.get_float_key("inputRadius", -1.0) == radius) return;
    auto filter = Render::Filter::Make(Render::Filter::kGaussianBlur);
    filter->values.set_numbers("inputRadius", {radius});
    layer.SetFilters({filter});
}

//@own: the four floats' bits
std::string KeyOf(const Color& c) {
    std::string key;
    for (const float v : {c.r, c.g, c.b, c.a}) key += std::to_string(std::bit_cast<std::uint32_t>(v)) + ",";
    return key;
}

} // namespace Glassier::Components
