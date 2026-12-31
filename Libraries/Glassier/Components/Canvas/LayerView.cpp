#include <Glassier/Components/LayerView.h>

namespace Glassier::Components {

//@own: see the header
Runtime::Element LayerViewOf(LayerViewDrawing drawing, LayerViewOptions options) {
    Runtime::LeafOptions leaf;
    leaf.kind = LayerViewKind, leaf.mirrors = false;
    leaf.sizing = options.sizing ? std::move(options.sizing) : [](const Runtime::ProposedSize& proposal) { return Size{proposal.width.value_or(10.0), proposal.height.value_or(10.0)}; };
    leaf.input = std::move(options.input);
    leaf.payload = std::make_shared<const LayerViewDrawing>(std::move(drawing));
    return Runtime::Leaf(std::move(leaf));
}

} // namespace Glassier::Components
