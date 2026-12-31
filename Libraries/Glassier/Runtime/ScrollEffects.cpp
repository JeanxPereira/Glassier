#include "Node.h"

#include <cmath>

// What goes by where a view is in its scroll view, looked at again as that scrolls without a layout: scrollTransition, visualEffect,
// onScrollVisibilityChange, and the views a scroll may stop at.
namespace Glassier::Runtime {

using Detail::Node;
using Kind = Detail::ElementModel::Kind;

namespace {

//@own: an effect that is looked at again as its scroll view moves
Element Seen(Element&& element, std::shared_ptr<const Detail::ScrollVisual> visual) {
    const Element own = element;
    return Element(std::make_shared<Detail::EffectModel>(std::move(element), std::move(visual))).Carrying(own);
}

//@own: what two rectangles have in common, empty where they do not meet
Rect Common(const Rect& a, const Rect& b) {
    const double x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::max(std::min(a.x + a.width, b.x + b.width) - x, 0.0), std::max(std::min(a.y + a.height, b.y + b.height) - y, 0.0)};
}

} // namespace

// The closure is asked for its three phases once; between them each number goes by the edges' progress.
//@re D SwiftUI View.scrollTransition(topLeading:bottomTrailing:axis:transition:)
Element Element::ScrollTransition(std::function<Runtime::VisualEffect(Runtime::ScrollTransitionPhase)> effect, ScrollTransitionOptions options) && {
    auto visual = std::make_shared<Detail::ScrollVisual>();
    visual->phases = {effect(Runtime::ScrollTransitionPhase::TopLeading), effect(Runtime::ScrollTransitionPhase::Identity), effect(Runtime::ScrollTransitionPhase::BottomTrailing)};
    visual->options = std::move(options);
    return Seen(std::move(*this), std::move(visual));
}
//@own: the closure asked again at each move
Element Element::VisualEffect(std::function<Runtime::VisualEffect(const GeometryProxy&)> effect) && {
    auto visual = std::make_shared<Detail::ScrollVisual>();
    visual->by = std::move(effect);
    return Seen(std::move(*this), std::move(visual));
}
//@re D SwiftUI View.onScrollVisibilityChange(threshold:_:)
Element Element::OnScrollVisibilityChange(std::function<void(bool)> action, double threshold) && {
    Detail::Listener listener;
    listener.visible = std::move(action), listener.threshold = threshold;
    return std::move(*this).WithListener(std::move(listener));
}
//@own: a mark on what the element holds
Element Element::ScrollTargetLayout(bool enabled) && {
    Detail::Listener listener;
    listener.scrollTargets = enabled;
    return std::move(*this).WithListener(std::move(listener));
}

//@own: everything that goes by the scroll views' positions, brought to where they are now
void Graph::Impl::Aim() {
    if (aims && root) Aim(*root, {}, nullptr);
}

// `moved`: what the scroll views around have moved it by.
//@re D SwiftUI ScrollTransitionEffect.effectValue(size:)
void Graph::Impl::Aim(Node& node, Point moved, const Seeing* seeing) {
    if (!node.shown) return;
    Seeing own;
    if (node.model->GetKind() == Kind::Layout && node.Spec().ScrolledBy() != nullptr) {
        const auto& layout = static_cast<const ScrollViewLayout&>(node.Spec());
        const Rect shows{node.target.x + moved.x, node.target.y + moved.y, node.target.width, node.target.height};
        own = {shows, seeing ? Common(shows, seeing->clipped) : shows, layout.Horizontal(), layout.Vertical()}, seeing = &own;
        const Point by = ScrolledBy(node);
        moved.x += by.x, moved.y += by.y;
    }
    const Rect frame{node.target.x + moved.x, node.target.y + moved.y, node.target.width, node.target.height};
    if (node.model->GetKind() == Kind::Effect) {
        if (const auto& visual = static_cast<const Detail::EffectModel&>(*node.model).visual; visual && visual->by) {
            bool asked = false;
            const std::optional<Rect> bounds = seeing ? std::optional(Rect{seeing->frame.x - frame.x, seeing->frame.y - frame.y, seeing->frame.width, seeing->frame.height}) : std::nullopt;
            node.visual = visual->by(GeometryProxy(frame, &asked, bounds));
        } else if (visual) {
            std::array<double, 2> whole{1.0, 1.0};
            const std::array configurations{&visual->options.topLeading, &visual->options.bottomTrailing};
            if (seeing) {
                const bool across = visual->options.axis ? *visual->options.axis == Axis::Horizontal : seeing->horizontal && !seeing->vertical;
                const bool mirrored = across && node.context.direction == LayoutDirection::RightToLeft;
                const double view = across ? frame.width : frame.height, container = across ? seeing->frame.width : seeing->frame.height;
                const double origin = mirrored ? frame.x + frame.width - seeing->frame.x - seeing->frame.width : across ? seeing->frame.x - frame.x : seeing->frame.y - frame.y;
                for (const std::size_t edge : {0u, 1u}) whole[edge] = configurations[edge]->Progress(view, origin, container, edge == 1);
            }
            const bool fresh = node.edges.empty();
            if (fresh) node.edges = {AnimatedValue(whole[0]), AnimatedValue(whole[1])};
            for (const std::size_t edge : {0u, 1u}) {
                if (fresh || node.edges[edge].Target() == whole[edge]) continue;
                const std::optional<Animation>& animation = configurations[edge]->GetAnimation();
                if (animation && animation->Animates()) node.edges[edge].SetTarget(whole[edge], animation->Value());
                else node.edges[edge].Jump(whole[edge]);
            }
        }
    }
    if (node.model->GetKind() == Kind::Listener) {
        const Detail::Listener& listener = static_cast<const Detail::ListenerModel&>(*node.model).listener;
        if (listener.visible && seeing) {
            const Rect seen = Common(frame, seeing->clipped);
            const double part = frame.width > 0.0 && frame.height > 0.0 ? std::min(seen.width / frame.width, seen.height / frame.height) : 0.0;
            if (const bool visible = part >= listener.threshold; node.visible != visible) node.visible = visible, actions.push_back([told = listener.visible, visible] { told(visible); });
        }
    }
    for (auto& child : node.children) Aim(*child, moved, seeing);
}

//@re D SwiftUI ScrollTransitionEffect.effectValue(size:)
Runtime::VisualEffect Graph::Impl::VisualOf(const Node& node) {
    const Detail::ScrollVisual& visual = *static_cast<const Detail::EffectModel&>(*node.model).visual;
    if (visual.by) return node.visual;
    if (node.edges.empty()) return visual.phases[1];
    return Mix(visual.phases[2], Mix(visual.phases[0], visual.phases[1], node.edges[0].Value()), node.edges[1].Value());
}

namespace {

//@own: the node of a scroll view that a scroller moves
const Node* ScrolledNode(const Node& node, const Scroller& scroller) {
    if (node.model->GetKind() == Kind::Layout && node.Spec().ScrolledBy() == &scroller) return &node;
    for (const auto& child : node.children)
        if (child->shown)
            if (const Node* const found = ScrolledNode(*child, scroller)) return found;
    return nullptr;
}

} // namespace

// Of a lazy stack, the rows that are there, the first one, and the one nearest to `about` by the mean of those measured.
//@re D SwiftUI ViewAlignedScrollTargetBehavior.makeTarget(context:)
std::vector<ScrollTargetView> Graph::ScrollTargets(const Scroller& scroller, Point about) const {
    std::vector<ScrollTargetView> out;
    const Node* const view = impl_->root ? ScrolledNode(*impl_->root, scroller) : nullptr;
    if (view == nullptr || view->children.empty()) return out;
    const Rect content = view->children.front()->target;
    const bool mirrored = view->context.direction == LayoutDirection::RightToLeft;
    const auto add = [&](std::string id, const Rect& r) { out.push_back({std::move(id), {mirrored ? content.x + content.width - r.x - r.width : r.x - content.x, r.y - content.y, r.width, r.height}}); };
    const auto rows = [&](const Node& node) {
        const auto& model = static_cast<const Detail::LazyModel&>(*node.model);
        const auto id = [&](std::size_t index) {
            const Detail::LazyModel::Item item = model.At(index);
            const LazySection& section = model.sections[item.section];
            return item.role == Detail::LazyModel::Role::Row && section.id ? section.id(item.row) : std::string();
        };
        std::set<std::size_t> told;
        for (const auto& child : node.children)
            if (child->shown && told.insert(child->position).second) add(child->explicitId ? *child->explicitId : id(child->position), child->target);
        if (model.count == 0 || !node.lazy) return;
        const bool down = model.axis == Axis::Vertical;
        const auto start = [&](std::size_t index) {
            const Rect r = impl_->LazyBounds(node, index);
            return down ? r.y - content.y : mirrored ? content.x + content.width - r.x - r.width : r.x - content.x;
        };
        std::size_t low = 0, high = model.count - 1;
        while (low < high)
            if (const std::size_t middle = (low + high + 1) / 2; start(middle) <= (down ? about.y : about.x)) low = middle;
            else high = middle - 1;
        for (const std::size_t index : {std::size_t{0}, low, std::min(low + 1, model.count - 1)})
            if (told.insert(index).second) add(id(index), impl_->LazyBounds(node, index));
    };
    const auto look = [&](auto& self, const Node& node, bool marked) -> void {
        if (!node.shown) return;
        const Kind kind = node.model->GetKind();
        if (kind == Kind::Layout && node.Spec().ScrolledBy() != nullptr) return;
        if (kind == Kind::Listener) marked = marked || static_cast<const Detail::ListenerModel&>(*node.model).listener.scrollTargets;
        if (marked && kind == Kind::Lazy) return rows(node);
        if (marked && (kind == Kind::Stack || node.children.size() > 1)) {
            for (const auto& child : node.children)
                if (child->shown) add(child->explicitId.value_or(""), child->target);
            return;
        }
        for (const auto& child : node.children) self(self, *child, marked);
    };
    look(look, *view->children.front(), false);
    return out;
}

} // namespace Glassier::Runtime
