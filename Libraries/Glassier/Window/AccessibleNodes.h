#pragma once

// A window's elements as the systems' bridges for screen readers share them (Windows/Accessibility.cpp, Linux/Accessibility.cpp): the tree by id, what an
// element can do, and what is told of one when it is another than it was.
#include <Glassier/Runtime/Accessibility.h>

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace Glassier::Platform {

class AccessibleNodes {
public:
    using Node = Runtime::AccessibilityNode;
    using Id = Runtime::AccessibilityId;
    struct Placed {
        const Node* node = nullptr;
        std::optional<Id> parent;
        std::size_t at = 0;   // among its parent's children
    };

    explicit AccessibleNodes(std::function<std::vector<Node>()> make) : make_(std::move(make)) {}
    // The views may be others than they were: the next question makes the tree again.
    void Stale() { stale_ = true; }
    // No tree any more, and none to come.
    void End();
    const std::vector<Node>& Tree();
    // An element of the tree as it is now; null once it has gone.
    const Placed* Find(const Id& id);

private:
    void Place(const std::vector<Node>& nodes, const std::optional<Id>& parent);

    std::function<std::vector<Node>()> make_;
    std::vector<Node> tree_;
    std::map<Id, Placed> places_;
    bool stale_ = true;
};

// Whether an element holds others of which some are selected, and those of them that are.
bool Selects(Runtime::AccessibilityRole role);
std::vector<Runtime::AccessibilityId> SelectedIn(const Runtime::AccessibilityNode& node);
// Whether it has a range; an action without a text for its value goes by a range of its own, one step each way.
bool Ranged(const Runtime::AccessibilityNode& node);
Runtime::AccessibilityNode::Range RangeOf(const Runtime::AccessibilityNode& node);
// To a value of its range, else a step towards it; whether it can.
bool SetRange(const Runtime::AccessibilityNode& node, double value);
// Whether its value is a text told by itself, and whether it is on or off: a switch and a check box, the marks of a menu too.
bool Valued(const Runtime::AccessibilityNode& node);
bool Toggles(const Runtime::AccessibilityNode& node);
// The element with the keys, the innermost, and the front one at a point of the body.
std::optional<Runtime::AccessibilityId> FocusIn(const std::vector<Runtime::AccessibilityNode>& nodes);
const Runtime::AccessibilityNode* ElementAt(const std::vector<Runtime::AccessibilityNode>& nodes, Point point);

struct AccessibleState {
    Runtime::AccessibilityRole role = Runtime::AccessibilityRole::None;
    std::string name, value;
    std::optional<int> checked;
    std::optional<bool> selected, expanded;
    std::optional<double> range;
    std::optional<Runtime::AccessibilityNode::Selection> selection;
    std::vector<Runtime::AccessibilityId> children;
};
using AccessibleStates = std::map<Runtime::AccessibilityId, AccessibleState>;
AccessibleStates StatesOf(const std::vector<Runtime::AccessibilityNode>& nodes);

} // namespace Glassier::Platform
