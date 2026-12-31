#include <Glassier/Icon/GraphicIcon.h>

#include <Glassier/Components/LayerParts.h>
#include <Glassier/Render/Contents.h>
#include <Glassier/Render/Context.h>
#include <Glassier/Render/Kernel.h>

#include <cmath>
#include <span>

namespace Glassier::Icon {

//@own: the layer and its contents' holder
GraphicIconLayer::GraphicIconLayer() = default;
//@own: the layer and its contents' holder
GraphicIconLayer::~GraphicIconLayer() = default;

// The icon stack's symbol refitted at the stack's height / 1.2 (sub_18F2F5D14, sizeAdjustment 2), the enclosure's automatic
// gradient, the chiclet's highlights, the glyph layer's translucency for the size.
//@re D IconFoundation _IF_ImageWithSize:
bool GraphicIconLayer::Update(Render::Context& context, const GraphicIcon& icon, Rect frame, double side, double scale, std::string* error) {
    const double x = frame.x + (frame.width - side) / 2.0, y = frame.y + (frame.height - side) / 2.0;
    Components::SetLayerFrame(layer_, {x, y, side, side});
    const Key key{{icon.enclosure.r, icon.enclosure.g, icon.enclosure.b, icon.enclosure.a},
                  {icon.symbolColor.r, icon.symbolColor.g, icon.symbolColor.b, icon.symbolColor.a}, side, scale, icon.symbol};
    // The same icon as the one drawn: nothing to work out again, only its place.
    if (key_ && *key_ == key && contents_ != nullptr && contents_->Current() != nullptr) return true;
    const int pixels = static_cast<int>(std::lround(side * scale));
    const std::optional<AutomaticGradientStops> fill = AutomaticGradient(DisplayP3FromSRGB(icon.enclosure));   // IconColor(CGColor): RBColorFromCGColor2(_, 3)
    if (pixels <= 0 || !fill) return true;
    std::vector<GlyphLayerOutlines> glyph;
    if (icon.symbol != nullptr) glyph = PlaceGraphicSymbol(*icon.symbol, side, side / 1.2);
    IconDrawing drawing;
    drawing.side = side, drawing.scale = scale, drawing.fill = *fill;
    drawing.highlights = ChicletHighlights();
    drawing.glyph = glyph;
    drawing.glyphColor = icon.symbolColor;
    drawing.glyphTranslucency = GlyphLayerTranslucency(side);
    std::vector<float> uniforms = IconUniforms(drawing);
    if (uniforms != drawn_ || contents_ == nullptr || contents_->Current() == nullptr) {
        if (!contents_) contents_ = Render::Contents::Create(context);
        const std::uint32_t constants[1] = {static_cast<std::uint32_t>(pixels)};
        const std::uint32_t groups = 1;   // one workgroup walks the icon (the distance filter's sweeps run in order)
        Render::Texture* texture = contents_->Compute(*Render::KernelRegistry::Find("iconRender"), std::as_bytes(std::span {uniforms}),
                                                      std::as_bytes(std::span {constants}), pixels, pixels, groups, groups, error);
        if (texture == nullptr) return false;
        layer_.SetContents(texture, pixels, pixels);
        drawn_ = std::move(uniforms);
    }
    key_ = key;
    return true;
}

//@own: the contents given back before the context goes
void GraphicIconLayer::Release() {
    layer_.SetContents(nullptr, 0, 0);
    contents_.reset();
    drawn_.clear();
    key_.reset();
}

} // namespace Glassier::Icon
