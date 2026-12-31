#include <Glassier/Components/GlassButtonLayers.h>

#include <Glassier/Components/GlassContainerLayers.h>
#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Text/SystemFont.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace Glassier::Components {

//@own: the layers over a context, with fonts of their own
std::unique_ptr<GlassButtonLayers> GlassButtonLayers::Create(Render::Context& context, const std::filesystem::path& font, std::string* error, const std::filesystem::path& symbols) {
    std::shared_ptr<ControlFonts> fonts = ControlFonts::Load(font, symbols, error);
    return fonts ? Create(context, std::move(fonts)) : nullptr;
}

//@own: see the header
std::unique_ptr<GlassButtonLayers> GlassButtonLayers::Create(Render::Context& context, std::shared_ptr<ControlFonts> fonts) {
    std::unique_ptr<GlassButtonLayers> layers(new GlassButtonLayers(context));
    layers->fonts_ = std::move(fonts);
    return layers;
}

//@own: GlassContainerDiffers with its last answers kept by the shapes' configurations
bool GlassButtonLayers::Differs(const std::vector<GlassShape>& shapes) {
    for (const auto& [key, answer] : differs_) {
        if (key.size() != shapes.size()) continue;
        bool same = true;
        for (std::size_t i = 0; same && i < key.size(); ++i) same = SameGlassConfiguration(key[i], shapes[i].configuration);
        if (same) return answer;
    }
    std::vector<Material::Recipe::GlassConfiguration> key;
    for (const GlassShape& shape : shapes) key.push_back(shape.configuration);
    if (differs_.size() >= 8) differs_.erase(differs_.begin());
    differs_.emplace_back(std::move(key), GlassContainerDiffers(shapes));
    return differs_.back().second;
}

//@own: the groups' glasses with their buttons' glows, then the overlays, bottom first
void GlassButtonLayers::Update(Render::LayerContext& context, const GlassButtonScene& scene, Size size, double scale, std::optional<double> now) {
    SetLayerFrame(root_, {0.0, 0.0, size.width, size.height});
    adapted_.assign(scene.hits.size(), std::nullopt), adapting_ = false, due_.reset();
    cuts_.Begin();
    std::vector<Render::Layer*> order;
    std::size_t glasses = 0, glows = 0, fills = 0, texts = 0;
    for (std::size_t g = 0; g < scene.groups.size(); ++g) {
        const GlassButtonGroup& group = scene.groups[g];
        std::vector<GlassShape> shapes;
        std::vector<std::size_t> buttons;   // the button of each shape
        for (std::size_t i = 0; i < group.shapes.size(); ++i)
            if (gates_.Of(group.shapes[i].configuration).drawn) shapes.push_back(group.shapes[i]), buttons.push_back(i < group.buttons.size() ? group.buttons[i] : adapted_.size());
        if (shapes.empty()) continue;
        std::vector<std::vector<GlassShape>> passes;
        std::vector<std::vector<std::size_t>> owners;
        if (group.container && shapes.size() > 1 && Differs(shapes))
            for (std::size_t i = 0; i < shapes.size(); ++i) passes.push_back({shapes[i]}), owners.push_back({buttons[i]});
        else
            passes.push_back(std::move(shapes)), owners.push_back(std::move(buttons));
        for (std::size_t p = 0; p < passes.size(); ++p) {
            std::vector<GlassShape>& pass = passes[p];
            if (glasses == glass_.size()) glass_.push_back(std::make_unique<GlassGroupLayer>());
            const bool alone = pass.size() == 1;
            GlassGroupLayer& glass = *glass_[glasses++];
            const std::optional<ContainerBounds> container = pass[0].container;
            GlassScene drawn{std::move(pass), alone ? std::nullopt : group.spacing, {}};
            drawn.progress = group.progress;
            glass.Update(context, drawn, size, now);
            order.push_back(cuts_.Under(glass.Root(), container));
            for (const std::size_t button : owners[p])
                if (button < adapted_.size()) adapted_[button] = glass.Adapted();
            adapting_ = adapting_ || glass.Adapting();
            if (const std::optional<double> due = glass.AdaptationDue(); due && (!due_ || *due < *due_)) due_ = due;
        }
        for (const auto& [button, shape] : group.joined)
            if (button < adapted_.size() && shape < group.buttons.size() && group.buttons[shape] < adapted_.size()) adapted_[button] = adapted_[group.buttons[shape]];
        for (const GlassButtonGlow& lit : scene.glows) {
            if (lit.group != g || lit.shape >= group.shapes.size()) continue;
            const GlassShape& shape = group.shapes[lit.shape];
            if (!gates_.Of(shape.configuration).drawn) continue;
            if (glows == glows_.size()) glows_.push_back(std::make_unique<Material::Glow::GlowTreeLayers>());
            glows_[glows]->Update(lit.values, lit.dark, {shape.x / scale, shape.y / scale, lit.size.width, lit.size.height}, lit.cornerRadius, scale);
            order.push_back(cuts_.Under(glows_[glows++]->Root(), shape.container));
        }
    }
    for (const GlassButtonOverlay& o : scene.overlays) {
        if (o.kind == GlassButtonPart::Kind::Fill) {
            if (fills == fills_.size()) fills_.push_back(std::make_unique<Render::Layer>());
            const GlassContentEffect effect = o.effect.value_or(GlassContentEffect{});
            const Rect f = {effect.scaleX * (o.frame.x - o.centre.x) + o.centre.x + o.shift.x, effect.scaleY * (o.frame.y - o.centre.y) + o.centre.y + o.shift.y, o.frame.width * effect.scaleX,
                            o.frame.height * effect.scaleY};
            SetLayerFrame(*fills_[fills], effect.scaleX == 1.0 && effect.scaleY == 1.0 && o.shift.x == 0.0 && o.shift.y == 0.0 ? o.frame : f);
            SetLayerFill(*fills_[fills], o.color, effect.opacity, o.cornerRadius * std::min(effect.scaleX, effect.scaleY));
            order.push_back(cuts_.Under(*fills_[fills++], o.container));
            continue;
        }
        const bool text = o.kind == GlassButtonPart::Kind::Label;
        if (!text && o.kind != GlassButtonPart::Kind::Symbol) continue;
        const std::string name = text ? o.text : o.symbol.value_or("");
        std::string key = (text ? "t" : o.mirrored ? "r" : "s") + name + "|" + std::to_string(o.pointSize) + "|" + std::to_string(o.symbolScalars.size) + "|" +
                                std::to_string(scale) + "|" + KeyOf(o.color);
        const Image* image = nullptr;
        int x = static_cast<int>(std::lround(o.frame.x * scale)), y = 0;
        if (text) {
            const LabelTextRaster* raster = fonts_->rasters.Line(*fonts_->face, o.text, o.pointSize, o.color, scale);
            if (raster == nullptr) throw std::runtime_error("GlassButtonLayers: the font lacks an axis of the label's description");
            image = &raster->layer.image;
            if (o.mirrored) x = static_cast<int>(std::lround((o.frame.x + o.frame.width - raster->width) * scale));
            x -= static_cast<int>(std::lround(raster->origin.x));
            y = static_cast<int>(std::lround((o.frame.y + raster->ascent) * scale)) - static_cast<int>(std::lround(raster->origin.y));
        } else if (const LabelChangeRaster* const change = o.changes.empty() || fonts_->symbols.empty() ? nullptr
                                                                : fonts_->rasters.Changing(fonts_->symbols, name, o.changes, o.symbolScalars, o.pointSize, scale, o.color, o.frame, Symbol::SymbolBundle::System, false, o.mirrored)) {
            image = &change->layer.image, x = change->layer.x, y = change->layer.y, key = "c" + std::to_string(change->serial);
        } else {
            const LabelSymbolRaster* raster =
                fonts_->symbols.empty() || name.empty() ? nullptr : fonts_->rasters.Glyph(fonts_->symbols, name, o.symbolScalars, o.pointSize, scale, o.color, Symbol::SymbolBundle::System, 1.0, 0.0, false, o.mirrored);
            if (raster == nullptr) continue;   // SymbolDraw
            image = &raster->layer.image;
            x += raster->layer.x, y = static_cast<int>(std::lround(o.frame.y * scale)) + raster->layer.y;
        }
        if (image->width <= 0 || image->height <= 0) continue;
        if (texts == texts_.size()) texts_.push_back(std::make_unique<ContentsLayer>(context_));
        texts_[texts]->Show(key, *image, x, y, scale);
        // The flex first, then what a glass that comes or goes does to its content; a layer's transform is about its middle.
        GlassContentEffect effect = o.effect.value_or(GlassContentEffect{});
        const Point middle{(x + image->width * 0.5) / scale, (y + image->height * 0.5) / scale};
        const Point shift{effect.scaleX * (o.flex.a * middle.x + o.flex.tx - o.centre.x) + o.centre.x - middle.x + o.shift.x,
                          effect.scaleY * (o.flex.d * middle.y + o.flex.ty - o.centre.y) + o.centre.y - middle.y + o.shift.y};
        effect.scaleX *= o.flex.a, effect.scaleY *= o.flex.d;
        const bool still = effect.scaleX == 1.0 && effect.scaleY == 1.0;
        SetContentEffect(texts_[texts]->Root(), effect, still && o.flex.tx == 0.0 && o.flex.ty == 0.0 ? o.shift : shift);
        order.push_back(cuts_.Under(texts_[texts++]->Root(), o.container));
    }
    ArrangeSublayers(root_, order);
}

//@own: accessors
int GlassButtonLayers::Uploads() const {
    int n = 0;
    for (const std::unique_ptr<ContentsLayer>& t : texts_) n += t->Uploads();
    return n;
}

} // namespace Glassier::Components
