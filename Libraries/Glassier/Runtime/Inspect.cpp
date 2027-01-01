#include <Glassier/Runtime/Inspect.h>

#include "Node.h"

#include <Glassier/Runtime/Accessibility.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string_view>
#include <utility>
#ifndef _WIN32
#include <cstdlib>
#include <cxxabi.h>
#endif

namespace Glassier::Runtime {

namespace {

using Detail::Node;
using ModelKind = Detail::ElementModel::Kind;

constexpr double kSlack = 1.0;        // what the rounding of a frame to pixels may be
constexpr double kOverlap = 2.0;      // two lines of text may share their leading
constexpr std::size_t kTextShown = 32;

//@own: a type's name as it is written in C++
std::string Written(std::type_index type) {
#ifdef _WIN32
    return type.name();
#else
    const std::unique_ptr<char, void (*)(void*)> name(abi::__cxa_demangle(type.name(), nullptr, nullptr, nullptr), std::free);
    return name ? name.get() : type.name();
#endif
}

//@own: the last name of a written type, without its template's arguments
std::string Short(std::string_view written) {
    for (const std::string_view word : {"struct ", "class "})
        if (written.starts_with(word)) written.remove_prefix(word.size());
    written = written.substr(0, written.find('<'));
    const std::size_t at = written.rfind("::");
    return std::string(at == std::string_view::npos ? written : written.substr(at + 2));
}

//@own: whether a written type is one of the kit's
bool OfKit(std::string_view written) {
    for (const std::string_view word : {"struct ", "class "})
        if (written.starts_with(word)) written.remove_prefix(word.size());
    return written.starts_with("Glassier::");
}

//@own: what a node is to who reads the list
LaidView::Kind KindOf(ModelKind kind) {
    switch (kind) {
    case ModelKind::Composite: return LaidView::Kind::View;
    case ModelKind::Stack:
    case ModelKind::Lazy: return LaidView::Kind::Stack;
    case ModelKind::Layout: return LaidView::Kind::Layout;
    case ModelKind::Leaf: return LaidView::Kind::Leaf;
    default: return LaidView::Kind::Modifier;
    }
}

//@own: what two rectangles share, empty where they do not meet
Rect Common(const Rect& a, const Rect& b) {
    const double x = std::max(a.x, b.x), y = std::max(a.y, b.y);
    return {x, y, std::max(std::min(a.x + a.width, b.x + b.width) - x, 0.0), std::max(std::min(a.y + a.height, b.y + b.height) - y, 0.0)};
}

//@own: a number of points, whole where it is
std::string Points(double value) {
    char text[32];
    std::snprintf(text, sizeof text, std::abs(value - std::round(value)) < 0.05 ? "%.0f" : "%.1f", value);
    return text;
}

//@own: the beginning of a text, cut between two characters
std::string Beginning(const std::string& text) {
    std::string line = text.substr(0, text.find('\n'));
    if (line.size() > kTextShown) {
        std::size_t end = kTextShown;
        while (end > 0 && (static_cast<unsigned char>(line[end]) & 0xC0) == 0x80) --end;
        line.resize(end);
    }
    return line.size() < text.size() ? line + "..." : line;
}

// What is around a node on the way down.
struct Around {
    std::size_t parent = LaidView::None;
    Point scrolled{};
    std::optional<Rect> viewport = {};
    bool across = false, down = false, moved = false, hidden = false;
};

//@own: a leaf's words, as it says them to a screen reader
std::string TextOf(const Node& node, const LeafOptions& leaf) {
    if (!leaf.describe) return {};
    DrawItem item{};
    item.node = node.id, item.kind = leaf.kind, item.frame = {0.0, 0.0, node.target.width, node.target.height}, item.settled = {node.target.width, node.target.height};
    item.values = item.targets = leaf.values, item.payload = leaf.payload, item.input = leaf.input;
    AccessibilityNode told;
    leaf.describe(item, told);
    return told.role == AccessibilityRole::None || told.role == AccessibilityRole::Image ? std::string() : told.label;
}

//@own: a node and those below it
void Collect(const Node& node, Around around, std::vector<LaidView>& out) {
    LaidView view;
    const ModelKind kind = node.model->GetKind();
    view.node = node.id, view.parent = around.parent, view.kind = KindOf(kind);
    view.id = node.explicitId.value_or("");
    const Rect& at = node.matched ? *node.matched : node.target;
    view.frame = {at.x + around.scrolled.x, at.y + around.scrolled.y, at.width, at.height};
    view.viewport = around.viewport, view.scrollsAcross = around.across, view.scrollsDown = around.down;
    if (kind == ModelKind::Matched) around.moved = true;
    if (kind == ModelKind::Effect) {
        const auto& effect = static_cast<const Detail::EffectModel&>(*node.model);
        if (effect.opacity && *effect.opacity <= 0.0) around.hidden = true;
        // What is scaled or turned is not where it was laid out.
        if (effect.geometry != Detail::EffectModel::Geometry::None || effect.visual) around.moved = true;
    }
    if (kind == ModelKind::Leaf) {
        const LeafOptions& leaf = static_cast<const Detail::LeafModel&>(*node.model).options;
        view.name = leaf.kind, view.text = TextOf(node, leaf);
        view.ideal = leaf.sizing ? leaf.sizing({}) : Size{};
        view.cut = leaf.cuts && leaf.cuts({node.target.width, node.target.height});
    } else if (kind == ModelKind::Stack) {
        const auto& stack = static_cast<const Detail::StackModel&>(*node.model);
        view.name = stack.axis == Axis::Horizontal ? "HStack" : "VStack", view.axis = stack.axis;
        // Without one of its own, what its first two children have between them.
        std::optional<double> spacing = node.spacing ? node.spacing : stack.spacing;
        if (!spacing && node.children.size() > 1) {
            const Rect &a = node.children[0]->target, &b = node.children[1]->target;
            spacing = stack.axis == Axis::Horizontal ? std::max(b.x - a.x - a.width, a.x - b.x - b.width) : b.y - a.y - a.height;
        }
        if (spacing) view.amounts.push_back({"spacing", *spacing});
    } else {
        const std::string written = Written(node.model->Type());
        view.name = Short(written), view.own = kind == ModelKind::Composite && !OfKit(written);
    }
    if (kind == ModelKind::Layout) {
        const LayoutSpec& spec = node.Spec();
        view.amounts = spec.Amounts();
        if (dynamic_cast<const OffsetLayout*>(&spec) || dynamic_cast<const PositionLayout*>(&spec)) around.moved = true;
        if (spec.ScrolledBy() != nullptr) {
            const auto& scroll = static_cast<const ScrollViewLayout&>(spec);
            around.viewport = around.viewport ? Common(*around.viewport, view.frame) : view.frame;
            around.across = around.across || scroll.Horizontal(), around.down = around.down || scroll.Vertical();
            const Point by = ScrolledBy(node);
            around.scrolled.x += by.x, around.scrolled.y += by.y;
        }
    }
    view.moved = around.moved, view.hidden = around.hidden;
    around.parent = out.size();
    out.push_back(std::move(view));
    for (const std::unique_ptr<Node>& child : node.children)
        if (child->shown) Collect(*child, around, out);
}

//@own: whether a part means something to who looks: a text, or a control with a label
bool Says(const LaidView& view) { return view.kind == LaidView::Kind::Leaf && !view.text.empty() && !view.hidden && view.frame.width > 0.0 && view.frame.height > 0.0; }

//@own: where a view is, in the words of a warning
std::string Place(const Rect& r) { return "at " + Points(r.x) + ", " + Points(r.y) + ", " + Points(r.width) + " by " + Points(r.height); }

} // namespace

//@own: see the header
std::vector<LaidView> Inspect(const Graph& graph) {
    std::vector<LaidView> out;
    if (graph.impl_->root) Collect(*graph.impl_->root, {}, out);
    return out;
}

//@own: the node keeps a layout of its own, or its stack's spacing
bool Adjust(Graph& graph, std::uint64_t id, std::size_t amount, double value) {
    const auto find = [id](auto& self, Node& node) -> Node* {
        if (node.id == id) return &node;
        for (const std::unique_ptr<Node>& child : node.children)
            if (Node* const found = self(self, *child)) return found;
        return nullptr;
    };
    Node* const node = graph.impl_->root ? find(find, *graph.impl_->root) : nullptr;
    if (node == nullptr) return false;
    if (node->model->GetKind() == ModelKind::Stack) return amount == 0 && (node->spacing = value, true);
    if (node->model->GetKind() != ModelKind::Layout || amount >= node->Spec().Amounts().size()) return false;
    std::shared_ptr<const LayoutSpec> with = node->Spec().With(amount, value);
    if (!with) return false;
    node->adjusted = std::move(with);
    return true;
}

//@own: the program's nearest view, and from it down the stacks and the views that have an id or a text
std::string PathOf(const std::vector<LaidView>& views, std::size_t view) {
    std::vector<std::string> parts;
    for (std::size_t at = view; at != LaidView::None; at = views[at].parent) {
        const LaidView& v = views[at];
        const bool named = !v.id.empty();
        if (at != view && v.kind == LaidView::Kind::Modifier) {
            // A modifier's identity is that of the view it is on.
            if (named && !parts.back().contains(" #" + v.id)) parts.back() += " #" + v.id;
            continue;
        }
        if (at == view || v.own || named || v.kind == LaidView::Kind::Stack) {
            std::string part = v.name;
            if (named) part += " #" + v.id;
            if (!v.text.empty()) part += " \"" + Beginning(v.text) + "\"";
            parts.push_back(std::move(part));
        }
        if (v.own && at != view) break;
    }
    std::string path;
    for (std::size_t i = parts.size(); i-- > 0;) path += parts[i] + (i == 0 ? "" : " > ");
    return path;
}

//@own: see the header
std::vector<LayoutWarning> LayoutWarnings(const std::vector<LaidView>& views, Size size) {
    std::vector<LayoutWarning> out;
    const Rect whole{0.0, 0.0, size.width, size.height};
    for (std::size_t i = 0; i < views.size(); ++i) {
        const LaidView& v = views[i];
        if (v.kind != LaidView::Kind::Leaf || v.text.empty() || v.hidden) continue;
        if (v.cut) {
            out.push_back({LayoutWarning::Kind::TextCut, i, LaidView::None,
                           "the text is cut: " + PathOf(views, i) + " takes " + Points(v.ideal.width) + " by " + Points(v.ideal.height) + " in one line and has " + Points(v.frame.width) + " by " + Points(v.frame.height)});
        }
        if (!Says(v) || v.moved) continue;
        // Along a way that scrolls the person may bring it into sight.
        const Rect shows = v.viewport ? *v.viewport : whole;
        const double across = v.scrollsAcross ? 0.0 : std::max(shows.x - v.frame.x, v.frame.x + v.frame.width - shows.x - shows.width);
        const double down = v.scrollsDown ? 0.0 : std::max(shows.y - v.frame.y, v.frame.y + v.frame.height - shows.y - shows.height);
        if (std::max(across, down) > kSlack)
            out.push_back({LayoutWarning::Kind::Outside, i, LaidView::None,
                           "out of sight: " + PathOf(views, i) + ", " + Place(v.frame) + ", is " + Points(std::max(across, down)) + " past " + (v.viewport ? "its scroll view" : "the edge of the window") + (across >= down ? " across" : " down")});
    }
    // What each child of a stack draws, against the children before it.
    struct Part {
        std::size_t leaf, child;
    };
    std::vector<std::vector<Part>> stacks(views.size());
    for (std::size_t i = 0; i < views.size(); ++i) {
        if (!Says(views[i]) || views[i].moved) continue;
        for (std::size_t child = i, at = views[i].parent; at != LaidView::None; child = at, at = views[at].parent)
            if (views[at].axis) stacks[at].push_back({i, child});
    }
    for (const std::vector<Part>& parts : stacks) {
        // Once for two children, however many of their parts meet.
        std::vector<std::pair<std::size_t, std::size_t>> told;
        for (std::size_t b = 0; b < parts.size(); ++b)
            for (std::size_t a = 0; a < b; ++a) {
                const Part &one = parts[a], &two = parts[b];
                if (one.child == two.child || std::ranges::find(told, std::pair(one.child, two.child)) != told.end()) continue;
                const Rect both = Common(views[one.leaf].frame, views[two.leaf].frame);
                if (both.width <= kOverlap || both.height <= kOverlap) continue;
                told.emplace_back(one.child, two.child);
                out.push_back({LayoutWarning::Kind::Overlap, two.leaf, one.leaf,
                               "drawn over each other by " + Points(both.width) + " by " + Points(both.height) + ": " + PathOf(views, two.leaf) + " and " + PathOf(views, one.leaf)});
            }
    }
    return out;
}

} // namespace Glassier::Runtime
