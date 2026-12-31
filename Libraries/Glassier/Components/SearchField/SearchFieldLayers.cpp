#include <Glassier/Components/SearchFieldLayers.h>

#include <Glassier/Symbol/Glyph.h>
#include <Glassier/Text/SystemFont.h>

#include <cmath>
#include <stdexcept>

namespace Glassier::Components {

//@own: the layers over a context, with fonts of their own
std::unique_ptr<SearchFieldLayers> SearchFieldLayers::Create(Render::Context& context, const std::filesystem::path& font, std::string* error, const std::filesystem::path& symbols) {
    std::shared_ptr<ControlFonts> fonts = ControlFonts::Load(font, symbols, error);
    return fonts ? Create(context, std::move(fonts)) : nullptr;
}

//@own: see the header
std::unique_ptr<SearchFieldLayers> SearchFieldLayers::Create(Render::Context& context, std::shared_ptr<ControlFonts> fonts) {
    std::unique_ptr<SearchFieldLayers> layers(new SearchFieldLayers(context));
    layers->fonts_ = std::move(fonts);
    return layers;
}

//@own: whether a field's glass is between its schemes
bool SearchFieldLayers::Adapting() const {
    for (std::size_t i = 0; i < shown_; ++i)
        if (glass_[i]->Adapting()) return true;
    return false;
}

//@own: the soonest settle timer of the fields' adapting glasses
std::optional<double> SearchFieldLayers::AdaptationDue() const {
    std::optional<double> due;
    for (std::size_t i = 0; i < shown_; ++i)
        if (const std::optional<double> one = glass_[i]->AdaptationDue(); one && (!due || *one < *due)) due = one;
    return due;
}

//@own: the fields' glasses, then the overlays in order, placed on whole pixels (LabelRaster, SearchSymbolPlacement, PixelSnapping)
void SearchFieldLayers::Update(Render::LayerContext& context, const SearchFieldScene& scene, Size size, double scale, std::optional<double> now) {
    SetLayerFrame(root_, {0.0, 0.0, size.width, size.height});
    std::vector<Render::Layer*> order;
    std::size_t glasses = 0, fills = 0, texts = 0;
    cuts_.Begin();
    for (const GlassShape& shape : scene.glass) {
        if (!gates_.Of(shape.configuration).drawn) continue;
        if (glasses == glass_.size()) glass_.push_back(std::make_unique<GlassGroupLayer>());
        glass_[glasses]->Update(context, {{shape}, std::nullopt, {}}, size, now);
        order.push_back(cuts_.Under(glass_[glasses++]->Root(), shape.container));
    }
    shown_ = glasses;
    for (const SearchFieldOverlay& o : scene.overlays) {
        if (o.kind == SearchFieldPart::Kind::Glass) continue;
        if (o.kind == SearchFieldPart::Kind::Fill) {
            if (fills == fills_.size()) fills_.push_back(std::make_unique<Render::Layer>());
            SetLayerFrame(*fills_[fills], o.frame);
            SetLayerFill(*fills_[fills], o.color, o.opacity, o.cornerRadius);
            order.push_back(cuts_.Under(*fills_[fills++], o.container));
            continue;
        }
        const Color color{o.color.r, o.color.g, o.color.b, o.color.a * static_cast<float>(o.opacity)};
        const bool text = o.kind == SearchFieldPart::Kind::Placeholder || o.kind == SearchFieldPart::Kind::Text;
        const bool medium = o.weight == SymbolWeight::Medium;
        const std::string key = std::string(text ? "t" : medium ? "m" : "r") + (o.mirrored ? "l" : "") + o.text + "|" + std::to_string(o.pointSize) + "|" + std::to_string(scale) + "|" + KeyOf(color);
        const Image* image = nullptr;
        int x = 0, y = 0;
        if (text) {
            const LabelTextRaster* raster = fonts_->rasters.Line(*fonts_->face, o.text, o.pointSize, color, scale);
            if (raster == nullptr) throw std::runtime_error("SearchFieldLayers: the font lacks an axis of the text's description");
            image = &raster->layer.image;
            x = static_cast<int>(std::lround((o.mirrored ? o.frame.x + o.frame.width - raster->width : o.frame.x) * scale)) - static_cast<int>(std::lround(raster->origin.x));
            y = static_cast<int>(std::lround((o.frame.y + raster->ascent) * scale)) - static_cast<int>(std::lround(raster->origin.y));
        } else {
            const LabelSymbolRaster* raster =
                fonts_->symbols.empty() ? nullptr
                                 : fonts_->rasters.Glyph(fonts_->symbols, o.text, medium ? Symbol::MediumMediumScalars : Symbol::MediumRegularScalars, o.pointSize, scale, color, Symbol::SymbolBundle::System, 1.0, 0.0, false, o.mirrored);
            if (raster == nullptr) continue;   // SymbolDraw
            image = &raster->layer.image;
            x = static_cast<int>(std::lround((o.frame.x + (o.frame.width - raster->content.width) / 2.0) * scale)) + raster->layer.x;
            y = static_cast<int>(std::lround((o.frame.y + (o.frame.height - raster->content.height) / 2.0) * scale)) + raster->layer.y;
        }
        if (image->width <= 0 || image->height <= 0) continue;
        if (texts == texts_.size()) texts_.push_back(std::make_unique<ContentsLayer>(context_));
        texts_[texts]->Show(key, *image, x, y, scale);
        order.push_back(cuts_.Under(texts_[texts++]->Root(), o.container));
    }
    ArrangeSublayers(root_, order);
}

//@own: accessors
int SearchFieldLayers::Uploads() const {
    int n = 0;
    for (const std::unique_ptr<ContentsLayer>& t : texts_) n += t->Uploads();
    return n;
}

} // namespace Glassier::Components
