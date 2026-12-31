#include "Node.h"

#include <cmath>

// ScrollViewReader (Notes\SwiftUICore\ScrollTo26B131.md): the view a proxy asked for, found below its reader, and its scroll view moved to it
// once the tree is laid out.
namespace Glassier::Runtime {

using Detail::Node;

namespace {

// Where a view with an id is: itself or a row of a lazy stack, and the scroll view around it.
struct Found {
    const Node* view = nullptr;
    std::optional<std::size_t> row;   // of a lazy stack, `view`
    const Node* scrolled = nullptr;
};

//@own: the first view below a node with an id that is in a scroll view, itself placed or a row its section names
std::optional<Found> Find(const Node& node, const std::string& id, const Node* scrolled) {
    if (scrolled != nullptr && node.explicitId == id) return Found{&node, std::nullopt, scrolled};
    if (node.model->GetKind() == Detail::ElementModel::Kind::Layout && node.Spec().ScrolledBy() != nullptr) scrolled = &node;
    for (const auto& child : node.children)
        if (child->shown)
            if (const std::optional<Found> found = Find(*child, id, scrolled)) return found;
    if (scrolled == nullptr || node.model->GetKind() != Detail::ElementModel::Kind::Lazy) return std::nullopt;
    std::size_t begin = 0;
    for (const LazySection& s : static_cast<const Detail::LazyModel&>(*node.model).sections) {
        for (std::size_t i = 0; s.id && i < s.count; ++i)
            if (s.id(i) == id) return Found{&node, begin + (s.header ? 1u : 0u) + i, scrolled};
        begin += Detail::LazyModel::Items(s);
    }
    return std::nullopt;
}

} // namespace

//@own: a ScrollViewReader's description
Element ScrollViewReader(std::function<Element(const ScrollViewProxy&)> content) {
    return Element(std::make_shared<Detail::ScrollReaderModel>(std::move(content)));
}

//@re D SwiftUI ScrollViewProxy.scrollTo(_:anchor:)
void ScrollViewProxy::ScrollTo(std::string id, std::optional<UnitPoint> anchor) const {
    if (requests_->owner == nullptr) return;
    const Transaction* const transaction = Detail::CurrentTransaction();
    requests_->waiting.push_back({std::move(id), anchor, transaction ? transaction->animation : Animation::None()});
    requests_->owner->graph->needsUpdate = requests_->owner->graph->scrollsTo = true;
}

//@own: what the readers were asked, in the tree's order
void Graph::Impl::ScrollToTargets(Node& node) {
    if (node.scrolls)
        for (const Detail::ScrollRequests::Request& request : std::exchange(node.scrolls->waiting, {})) ScrollToTarget(node, request);
    // By their number: a layout may give a lazy stack other rows.
    for (std::size_t i = 0; i < node.children.size(); ++i) ScrollToTargets(*node.children[i]);
}

// The anchor's point of the target goes over the same point of what shows, held to the content. The rows on the way are measured only once they
// are there, so it is done again until it moves less than half a point, 10 times at most. Without an anchor a target that shows whole stays, one
// past the end of what shows comes to the end and any other one to the start.
//@re D SwiftUICore LazySubviewPlacements.makeScrollCompletionTranslation
void Graph::Impl::ScrollToTarget(Node& reader, const Detail::ScrollRequests::Request& request) {
    constexpr int kPasses = 10;
    constexpr double kStays = 0.5;
    std::optional<UnitPoint> anchor = request.anchor;
    std::optional<Point> began;
    Scroller* scroller = nullptr;
    for (int pass = 0; pass < kPasses; ++pass) {
        const std::optional<Found> found = Find(reader, request.id, nullptr);
        if (!found) return;
        const Node& view = *found->scrolled;
        scroller = view.Spec().ScrolledBy();
        const auto& layout = static_cast<const ScrollViewLayout&>(view.Spec());
        const bool mirrored = view.context.direction == LayoutDirection::RightToLeft;
        const EdgeInsets m = layout.MarginsIn(view.target, view.context);
        const Point at = scroller->Position();
        const Rect shows{view.target.x + (mirrored ? m.trailing - at.x : m.leading + at.x), view.target.y + m.top + at.y, std::max(view.target.width - m.leading - m.trailing, 0.0),
                         std::max(view.target.height - m.top - m.bottom, 0.0)};
        const Rect r = found->row ? LazyBounds(*found->view, *found->row) : found->view->target;
        if (!anchor) {
            const double right = r.x + r.width, bottom = r.y + r.height, end = shows.x + shows.width, under = shows.y + shows.height;
            if ((r.x >= shows.x || !layout.Horizontal()) && (right <= end || !layout.Horizontal()) && (r.y >= shows.y || !layout.Vertical()) && (bottom <= under || !layout.Vertical())) return;
            anchor = UnitPoint{right > end ? 1.0 : 0.0, bottom > under ? 1.0 : 0.0};
            if (mirrored) anchor->x = 1.0 - anchor->x;
        }
        const double ax = mirrored ? 1.0 - anchor->x : anchor->x;
        const Point by{layout.Horizontal() ? r.x + ax * r.width - (shows.x + ax * shows.width) : 0.0, layout.Vertical() ? r.y + anchor->y * r.height - (shows.y + anchor->y * shows.height) : 0.0};
        const Point now = scroller->MoveTo({at.x + (mirrored ? -by.x : by.x), at.y + by.y});
        if (std::abs(now.x - at.x) < kStays && std::abs(now.y - at.y) < kStays) break;
        if (!began) began = at;
        Settle(available);
    }
    if (!began || scroller == nullptr || !request.animation.Animates()) return;
    // The rows on the way give the content other lengths, so where it ends is looked at again.
    scroller->ComeFrom(*began, request.animation, [requests = std::weak_ptr<Detail::ScrollRequests>(reader.scrolls), id = request.id, anchor] {
        if (const auto held = requests.lock()) ScrollViewProxy(held).ScrollTo(id, anchor);
    });
    Settle(available);
}

} // namespace Glassier::Runtime
