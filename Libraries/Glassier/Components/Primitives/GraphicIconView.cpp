#include <Glassier/Components/GraphicIconView.h>

#include <Glassier/Components/Primitives.h>

#include <Glassier/Symbol/SymbolCatalog.h>

#include <algorithm>
#include <stdexcept>
#include <utility>

namespace Glassier::Components {

namespace {

//@own: a picture called by its symbol
void Describe(const Runtime::DrawItem& item, Runtime::AccessibilityNode& node) {
    node.role = Runtime::AccessibilityRole::Image, node.label = SymbolWords(static_cast<const GraphicIconDrawing*>(item.payload.get())->symbol);
}

} // namespace

//@own: the icon as a leaf of its side
Runtime::Element GraphicIcon(std::string symbol, const Color& enclosure, double side) {
    Runtime::LeafOptions leaf;
    leaf.kind = GraphicIconKind;
    leaf.sizing = [side](const Runtime::ProposedSize&) { return Size{side, side}; };
    leaf.payload = std::make_shared<const GraphicIconDrawing>(GraphicIconDrawing{std::move(symbol), enclosure});
    leaf.describe = Describe;
    return Runtime::Leaf(std::move(leaf));
}

//@own: a symbol at the size-adjusted copy's continuous size, kept at one address
const Symbol::MixedGlyph* GraphicIconLayers::Glyph(const std::filesystem::path& symbols, const std::string& name, bool rightToLeft) {
    const std::pair<std::string, bool> key{name, rightToLeft};
    const auto found = glyphs_.find(key);
    if (found != glyphs_.end()) return found->second.get();
    Symbol::SymbolOutline outline;
    auto glyph = std::make_unique<Symbol::MixedGlyph>();
    std::string reason;
    if (!Symbol::LoadSymbol(symbols, name, &outline, &reason, Symbol::SymbolBundle::System, rightToLeft ? Symbol::LayoutDirection::RightToLeft : Symbol::LayoutDirection::LeftToRight) || !Symbol::MixGlyph(outline, Symbol::SmallRegularScalars, glyph.get(), &reason)) glyph.reset();
    return glyphs_.emplace(key, std::move(glyph)).first->second.get();
}

//@own: see the header
Render::Layer* GraphicIconLayers::Show(Render::Context& context, const std::filesystem::path& symbols, const Runtime::DrawItem& item, Point origin, double scale) {
    if (item.payload == nullptr) return nullptr;
    const auto& drawing = *static_cast<const GraphicIconDrawing*>(item.payload.get());
    Kept& kept = icons_[item.node];
    if (!kept.layer) kept.layer = std::make_unique<Icon::GraphicIconLayer>();
    kept.shown = true;
    std::string error;
    const Rect frame{origin.x + item.frame.x, origin.y + item.frame.y, item.frame.width, item.frame.height};
    if (!kept.layer->Update(context, {drawing.enclosure, Glyph(symbols, drawing.symbol, item.mirrored)}, frame, std::min(frame.width, frame.height), scale, &error))
        throw std::runtime_error("GraphicIcon: " + error);
    const auto opacity = static_cast<float>(Runtime::ShownOpacity(item));
    if (kept.layer->Root().Fields().opacity != static_cast<std::uint8_t>(opacity * 255.0f + 0.5f)) kept.layer->Root().SetOpacity(opacity);
    return &kept.layer->Root();
}

} // namespace Glassier::Components
