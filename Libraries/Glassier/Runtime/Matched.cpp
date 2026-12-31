#include "Node.h"

#include <algorithm>
#include <map>
#include <set>
#include <utility>

// matchedGeometryEffect (Notes\SwiftUICore\MatchedGeometry26B131.md): once the tree is placed, the views of one id are put where their source is.
// SwiftUI moves the frame they share and lays each view out in it at every step; here each leaf goes from its place in the one frame to its place in
// the other (seam MatchedRelayout: a text that breaks elsewhere in between does not show it).
namespace Glassier::Runtime {

using Detail::MatchedModel;
using Detail::Node;

namespace {

struct Record {
    Node* node = nullptr;
    Point scrolled{};
    bool leaving = false;
    //@own: what its modifier says
    const MatchedModel& Said() const { return static_cast<const MatchedModel&>(*node->model); }
    //@own: its own place in the window
    Rect Own() const { return {node->target.x + scrolled.x, node->target.y + scrolled.y, node->target.width, node->target.height}; }
    //@own: where it is shown now in the window
    Rect Shown() const {
        if (node->frame.size() != 4) return Own();
        return {node->frame[0].Value() + scrolled.x, node->frame[1].Value() + scrolled.y, node->frame[2].Value(), node->frame[3].Value()};
    }
};

//@own: the views with an id below a node, those that leave too
void Collect(Node& node, Point scrolled, bool leaving, std::map<Detail::MatchedKey, std::vector<Record>>& out) {
    leaving = leaving || node.leaving;
    if (node.model->GetKind() == Detail::ElementModel::Kind::Matched) out[static_cast<const MatchedModel&>(*node.model).key].push_back({&node, scrolled, leaving});
    if (node.model->GetKind() == Detail::ElementModel::Kind::Layout && node.Spec().ScrolledBy() != nullptr) {
        const Point by = ScrolledBy(node);
        scrolled.x += by.x, scrolled.y += by.y;
    }
    for (auto& child : node.children)
        if (child->shown) Collect(*child, scrolled, leaving, out);
    for (auto& child : node.leavingChildren) Collect(*child, scrolled, leaving, out);
}

//@own: whether a set of properties has one
bool Has(MatchedGeometryProperties set, MatchedGeometryProperties one) { return (static_cast<int>(set) & static_cast<int>(one)) != 0; }

//@own: an anchor's x from the left
double FromLeft(const Record& record) {
    const double x = record.Said().options.anchor.x;
    return record.node->context.direction == LayoutDirection::RightToLeft ? 1.0 - x : x;
}

// The view's frame in its own space where another is the source, whose frame in the window is `source` and anchor point there `at`.
//@re D SwiftUICore MatchedFrame.value.getter
Rect Follow(const Record& record, const Rect& source, Point at) {
    const MatchedGeometryOptions& said = record.Said().options;
    const Rect own = record.node->target;
    const double ax = FromLeft(record), ay = said.anchor.y;
    Size size{own.width, own.height};
    if (Has(said.properties, MatchedGeometryProperties::Size)) {
        size = record.node->children.empty() ? Size{source.width, source.height} : record.node->children.front()->SizeThatFits({source.width, source.height});
        at.x += (source.width - size.width) * ax, at.y += (source.height - size.height) * ay;
    }
    if (!Has(said.properties, MatchedGeometryProperties::Position)) return {own.x, own.y, size.width, size.height};
    return {at.x - record.scrolled.x - size.width * ax, at.y - record.scrolled.y - size.height * ay, size.width, size.height};
}

//@own: every leaf below begins where it was placed last
void Begin(Node& node) {
    using Kind = Detail::ElementModel::Kind;
    const Kind kind = node.model->GetKind();
    if (kind == Kind::Leaf || kind == Kind::Effect || kind == Kind::Matched) {
        const Rect& at = node.matched ? *node.matched : node.target;
        node.frame.clear();
        for (const double v : {at.x, at.y, at.width, at.height}) node.frame.emplace_back(v);
    }
    for (auto& child : node.children) Begin(*child);
}

} // namespace

//@own: a view's child in a frame that is not its own
void Graph::Impl::PlaceMatched(Node& node, const Rect& frame) {
    node.matched = frame;
    for (auto& child : node.children) Place(*child, frame, {frame.width, frame.height});
}

// The newest view of an id that says it is a source, and does not leave, is the group's; the others take its frame. The change from one source to
// another is animated from where the one before is shown.
//@re D SwiftUICore SharedFrame.updateValue()
void Graph::Impl::Match() {
    if (!matches) return;
    std::map<Detail::MatchedKey, std::vector<Record>> found;
    Collect(*root, {}, false, found);
    std::erase_if(matched, [&](const auto& group) { return !found.contains(group.first); });
    follows = false;
    for (auto& [key, records] : found) {
        std::vector<std::uint64_t>& order = matched[key];
        const auto of = [&](std::uint64_t id) { return std::ranges::find(records, id, [](const Record& r) { return r.node->id; }); };
        std::erase_if(order, [&](std::uint64_t id) { return of(id) == records.end(); });
        const std::optional<std::uint64_t> before = order.empty() ? std::nullopt : std::optional(order.front());
        for (const Record& record : records)
            if (!std::ranges::contains(order, record.node->id)) order.insert(order.begin(), record.node->id);
        // Each at its own place first.
        for (const Record& record : records) record.node->matched.reset();
        if (std::ranges::none_of(records, [](const Record& r) { return r.Said().options.isSource; })) continue;
        if (order.size() > 1) {
            const auto next = std::ranges::find_if(order, [&](std::uint64_t id) { return of(id)->Said().options.isSource && !of(id)->leaving; });
            if (next != order.end()) std::rotate(order.begin(), next, next + 1);
        }
        const Record& source = *of(order.front());
        const Rect frame = source.Own();
        const Point at{frame.x + frame.width * FromLeft(source), frame.y + frame.height * source.Said().options.anchor.y};
        if (before && *before != order.front() && source.node->frame.empty() && layoutAnimation.Animates()) {
            const Rect from = of(*before)->Shown();
            PlaceMatched(*source.node, {from.x - source.scrolled.x, from.y - source.scrolled.y, from.width, from.height});
            Begin(*source.node);
            source.node->matched.reset();
            for (auto& child : source.node->children) Place(*child, source.node->target, source.node->answered);
        }
        for (const Record& record : records) {
            if (record.node == source.node) continue;
            follows = true;
            PlaceMatched(*record.node, Follow(record, frame, at));
            // What leaves is not moved with the tree.
            if (record.leaving) MoveToTargets(*record.node);
        }
    }
}

//@re D SwiftUI View.matchedGeometryEffect(id:in:properties:anchor:isSource:)
Element Element::MatchedGeometryEffect(std::string id, NamespaceID ns, MatchedGeometryOptions options) && {
    Element traits = TakeTraits();
    Element out(std::make_shared<MatchedModel>(std::move(*this), Detail::MatchedKey{ns.value, std::move(id)}, options));
    out.PutTraits(std::move(traits));
    return out;
}

} // namespace Glassier::Runtime
