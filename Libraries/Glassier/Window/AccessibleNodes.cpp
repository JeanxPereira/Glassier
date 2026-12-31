#include "AccessibleNodes.h"

#include <utility>

namespace Glassier::Platform {

using Node = Runtime::AccessibilityNode;
using Id = Runtime::AccessibilityId;
using Role = Runtime::AccessibilityRole;

//@own: see the header
void AccessibleNodes::End() {
    make_ = nullptr, stale_ = false;
    places_.clear(), tree_.clear();
}

//@own: the tree as the views are now, each element by its id
const std::vector<Node>& AccessibleNodes::Tree() {
    if (!std::exchange(stale_, false)) return tree_;
    places_.clear();
    tree_ = make_ ? make_() : std::vector<Node>{};
    Place(tree_, std::nullopt);
    return tree_;
}

//@own: see the header
const AccessibleNodes::Placed* AccessibleNodes::Find(const Id& id) {
    Tree();
    const auto it = places_.find(id);
    return it == places_.end() ? nullptr : &it->second;
}

//@own: the elements of a list and those in them
void AccessibleNodes::Place(const std::vector<Node>& nodes, const std::optional<Id>& parent) {
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        places_.emplace(nodes[i].id, Placed{&nodes[i], parent, i});
        Place(nodes[i].children, nodes[i].id);
    }
}

//@own: see the header
bool Selects(Role role) { return role == Role::RadioGroup || role == Role::TabList || role == Role::List || role == Role::Outline || role == Role::Table; }

//@own: the parts and the rows that are selected, not those of an element inside that selects for itself
std::vector<Id> SelectedIn(const Node& node) {
    std::vector<Id> selected;
    const auto gather = [&](auto& self, const std::vector<Node>& nodes) -> void {
        for (const Node& each : nodes) {
            if (each.selected.value_or(false)) selected.push_back(each.id);
            else if (!Selects(each.role)) self(self, each.children);
        }
    };
    gather(gather, node.children);
    return selected;
}

//@own: see the header
bool Ranged(const Node& node) { return node.range.has_value() || (node.adjust && node.role != Role::DateField); }
//@own: see the header
Node::Range RangeOf(const Node& node) { return node.range.value_or(Node::Range{0.0, -1.0, 1.0, 1.0}); }

//@own: see the header
bool SetRange(const Node& node, double value) {
    const double now = RangeOf(node).value;
    if (node.setValue) node.setValue(value);
    else if (node.adjust && value != now) node.adjust(value > now ? Runtime::AccessibilityAdjustment::Increment : Runtime::AccessibilityAdjustment::Decrement);
    return node.setValue || node.adjust;
}

//@own: see the header
bool Valued(const Node& node) {
    return node.editable || !node.value.empty() || node.role == Role::ComboBox || node.role == Role::TextField || node.role == Role::SearchField || node.role == Role::TextEditor;
}
//@own: see the header
bool Toggles(const Node& node) { return node.checked.has_value() && node.role != Role::RadioButton && node.role != Role::Tab; }

//@own: see the header
std::optional<Id> FocusIn(const std::vector<Node>& nodes) {
    for (const Node& node : nodes) {
        if (const std::optional<Id> inside = FocusIn(node.children)) return inside;
        if (node.focused) return node.id;
    }
    return std::nullopt;
}

//@own: the last of the elements there, the innermost
const Node* ElementAt(const std::vector<Node>& nodes, Point p) {
    for (auto it = nodes.rbegin(); it != nodes.rend(); ++it) {
        if (const Node* const inside = ElementAt(it->children, p)) return inside;
        const Rect& f = it->frame;
        if (!it->offscreen && p.x >= f.x && p.y >= f.y && p.x < f.x + f.width && p.y < f.y + f.height) return &*it;
    }
    return nullptr;
}

//@own: what is told of every element
AccessibleStates StatesOf(const std::vector<Node>& nodes) {
    AccessibleStates out;
    const auto gather = [&](auto& self, const std::vector<Node>& list) -> void {
        for (const Node& node : list) {
            AccessibleState& state = out[node.id];
            state.role = node.role, state.name = node.label, state.value = Valued(node) ? node.value : std::string(), state.checked = Toggles(node) ? node.checked : std::nullopt;
            state.selected = node.selected, state.expanded = node.expanded, state.selection = node.selection;
            if (node.range) state.range = node.range->value;
            for (const Node& child : node.children) state.children.push_back(child.id);
            self(self, node.children);
        }
    };
    gather(gather, nodes);
    return out;
}

} // namespace Glassier::Platform
