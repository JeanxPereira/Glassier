#include <Glassier/Components/Toolbar.h>

#include "Components/Glass/GlassPress.h"

#include <algorithm>
#include <memory>

namespace Glassier::Components {

namespace {

// One of a group's two markers: a leaf of no size that records the group and what its platter resolves from the environment.
struct ToolbarGroupMarker {
    bool begin = true;
    std::shared_ptr<const int> tag;
    std::shared_ptr<GlassButtonMotion> motion;
    Runtime::Element body() const;
    bool operator==(const ToolbarGroupMarker&) const = default;
};

//@own: the marker carries the group and the environment its platter needs; it takes no room
Runtime::Element ToolbarGroupMarker::body() const {
    auto drawing = std::make_shared<ToolbarGroupDrawing>();
    drawing->tag = tag, drawing->motion = motion;
    drawing->container = Runtime::Env<GlassContainerKey>();
    drawing->controlSize = Runtime::Env<ControlSizeKey>();
    drawing->appearance = Runtime::Env<AppearanceKey>();
    drawing->diffusion = Runtime::Env<GlassDiffusionKey>();
    std::shared_ptr<const ToolbarGroupDrawing> shared = drawing;
    return Runtime::Leaf({begin ? ToolbarGroupBeginKind : ToolbarGroupEndKind,
                          [](const Runtime::ProposedSize&) { return Size{0.0, 0.0}; }, {}, shared});
}

//@own: the smallest rectangle holding both
Rect Union(const Rect& a, const Rect& b) {
    const double x0 = std::min(a.x, b.x), y0 = std::min(a.y, b.y);
    const double x1 = std::max(a.x + a.width, b.x + b.width), y1 = std::max(a.y + a.height, b.y + b.height);
    return Rect{x0, y0, x1 - x0, y1 - y0};
}

} // namespace

//@re D SwiftUI ToolbarView.body.getter
Runtime::Element Toolbar(std::vector<Runtime::Element> groups) {
    // HStack(alignment: .center, spacing: 8) (partial apply 0x19a69f84c, X1 0x4020000000000000), in a GlassEffectContainer with
    // nil spacing (A1 0, A2 1 at 0x19a69d4ac), the bar and glass contexts, extraLarge and the capsule.
    Runtime::Element row = Runtime::HStack({Runtime::VerticalAlignment::Center, 8.0}, std::move(groups));
    return std::move(GlassEffectContainer(std::nullopt, std::move(row)))
        .Environment<ControlContextKey>(static_cast<std::uint8_t>(ControlContextBar | ControlContextGlass))
        .Environment<ControlSizeKey>(ControlSize::ExtraLarge)
        .Environment<ButtonBorderShapeKey>(ButtonBorderShape::Capsule());
}

namespace {

//@own: a group's platter is a capsule of the regular glass, interactive
std::shared_ptr<const GlassButtonDrawing> PlatterShape() {
    static const auto shape = std::make_shared<const GlassButtonDrawing>();   // a capsule by default
    return shape;
}

struct ToolbarPlatterView {
    std::vector<Runtime::Element> items;
    Runtime::State<GlassPress> press = GlassPress{};

    // HStack(alignment: .center, spacing: 0) (X1 0, W2 0 at 0x19a69dd3c) of the items, on one interactive glass.
    //@re D SwiftUI ToolbarPlatterView.body.getter
    Runtime::Element body() const {
        std::vector<Runtime::Element> children;
        children.push_back(Runtime::Element(ToolbarGroupMarker{true, press->mark, press->motion}));
        for (const Runtime::Element& item : items) children.push_back(item);
        children.push_back(Runtime::Element(ToolbarGroupMarker{false, press->mark, press->motion}));
        return Runtime::HStack({Runtime::VerticalAlignment::Center, 0.0}, std::move(children))
            .Environment<ToolbarGroupKey>(press->mark)
            .SimultaneousGesture(GlassPressGesture(press->motion, PlatterShape()));
    }
};

} // namespace

//@own: see the header
Runtime::Element ToolbarGroup(std::vector<Runtime::Element> items) { return ToolbarPlatterView{std::move(items)}; }

//@own: the platters of the list's groups as glass leaves appended to it (see Toolbar.h, seam PlatterFrame)
Runtime::DrawList ToolbarPlatters(const Runtime::DrawList& list) {
    Runtime::DrawList out = list;
    struct Open {
        const ToolbarGroupDrawing* group = nullptr;
        std::uint64_t node = 0;
        std::optional<Rect> frame;
    };
    std::optional<Open> open;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind == ToolbarGroupBeginKind && item.payload) {
            open = Open{static_cast<const ToolbarGroupDrawing*>(item.payload.get()), item.node, std::nullopt};
        } else if (item.kind == ToolbarGroupEndKind) {
            if (open && open->frame) {
                GlassButtonDrawing platter;
                platter.platter = true;
                platter.style = ButtonStyle::GlassStyle();
                platter.controlSize = open->group->controlSize;
                platter.sizeClass = MacSizeClassOf(platter.controlSize);
                platter.shape = BorderShape::Capsule;
                platter.appearance = open->group->appearance;
                platter.container = open->group->container;
                platter.diffusion = open->group->diffusion;
                platter.inBar = true;
                platter.toolbarGroup = open->group->tag, platter.motion = open->group->motion;
                platter.seams.emplace_back("PlatterFrame: the Runtime has no background modifier; the platter's frame is the union of "
                                           "the group's items' frames");
                Runtime::DrawItem leaf;
                leaf.node = open->node;
                leaf.kind = GlassButtonKind;
                leaf.frame = *open->frame;
                leaf.settled = {leaf.frame.width, leaf.frame.height}, leaf.settledAt = {leaf.frame.x, leaf.frame.y};
                leaf.payload = std::make_shared<const GlassButtonDrawing>(std::move(platter));
                out.push_back(std::move(leaf));
            }
            open.reset();
        } else if (open) {
            open->frame = open->frame ? Union(*open->frame, item.frame) : item.frame;
        }
    }
    return out;
}

} // namespace Glassier::Components
