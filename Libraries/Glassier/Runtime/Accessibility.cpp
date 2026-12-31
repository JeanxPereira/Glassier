// Addresses are SwiftUI's.
#include <Glassier/Runtime/Accessibility.h>

#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <iterator>
#include <utility>

namespace Glassier::Runtime {

//@own: the focus taken from every element below; whether one had it
bool Unfocus(std::vector<AccessibilityNode>& nodes) {
    bool had = false;
    for (AccessibilityNode& node : nodes) {
        had = std::exchange(node.focused, false) || had;
        had = Unfocus(node.children) || had;
    }
    return had;
}

namespace {

using Node = AccessibilityNode;
using Role = AccessibilityRole;

// The first of these that matches (0x19b575b0c).
//@re D SwiftUI AccessibilityNullableOptionSet<Trait>.role
Role RoleOf(AccessibilityTraits traits) {
    using T = AccessibilityTraits;
    if (Has(traits, T::IsToggle)) return Role::CheckBox;
    if (Has(traits, T::IsLink)) return Role::Link;
    if (Has(traits, T::IsButton)) return Role::Button;
    if (Has(traits, T::IsHeader)) return Role::Heading;
    if (Has(traits, T::IsSearchField)) return Role::SearchField;
    if (Has(traits, T::IsImage)) return Role::Image;
    if (Has(traits, T::IsStaticText)) return Role::StaticText;
    return Role::None;
}

//@own: the roles a trait takes the place of: a control stays what it is
bool Plain(Role role) { return role == Role::None || role == Role::Group || role == Role::StaticText || role == Role::Image; }

//@own: the roles whose rows have the keys of the whole
bool HoldsRows(Role role) { return role == Role::List || role == Role::Outline || role == Role::Table; }

//@own: whether two rectangles have a part in common
bool Meet(const Rect& a, const Rect& b) { return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height && b.y < a.y + a.height; }

// What the leaves that are no element of their own leave to the element made around them.
struct Loose {
    std::optional<std::uint64_t> keys;   // the leaf that takes them
    bool focused = false;
    std::function<void()> press, menu;
    std::string help;

    //@own: the front one's, a press that lies over a view being its own
    void Take(Loose&& other) {
        if (other.keys && (!focused || other.focused)) keys = other.keys, focused = other.focused;
        if (other.press) press = std::move(other.press);
        if (other.menu) menu = std::move(other.menu);
        if (help.empty()) help = std::move(other.help);
    }
};

struct Open {
    std::shared_ptr<const AccessibilityLink> link;   // none for the root
    std::vector<Node> nodes;
    Loose loose;
};

//@own: texts one after another; the localized comma separator of SwiftUI's joined labels is the comma of every language it is not read for
void Join(std::string& to, const std::string& more, const char* between = ", ") {
    if (more.empty()) return;
    if (!to.empty()) to += between;
    to += more;
}

//@own: the names of the texts in an element, else of its pictures: what a button or a row is called by
std::string NameOf(const std::vector<Node>& nodes) {
    std::string texts, others;
    const auto gather = [&](auto& self, const std::vector<Node>& of) -> void {
        for (const Node& node : of) {
            const bool text = node.role == Role::StaticText || node.role == Role::Heading;
            Join(text ? texts : others, !node.label.empty() ? node.label : text ? node.value : std::string());
            if (node.label.empty()) self(self, node.children);
        }
    };
    gather(gather, nodes);
    return texts.empty() ? others : texts;
}

//@own: the names given to the controls inside that have none, texts being names themselves
void NameControls(std::vector<Node>& nodes, const std::string& name) {
    for (Node& node : nodes) {
        if (node.role == Role::Group) NameControls(node.children, name);
        else if (node.role != Role::StaticText && node.role != Role::Heading && node.role != Role::Image && node.label.empty()) node.label = name;
    }
}

//@own: the row or the tab that is selected, at any depth
Node* SelectedRow(std::vector<Node>& nodes) {
    for (Node& node : nodes) {
        if ((node.role == Role::Row || node.role == Role::Tab) && node.selected.value_or(false)) return &node;
        if (Node* const inside = SelectedRow(node.children)) return inside;
    }
    return nullptr;
}

//@own: the rows that do not have the keys themselves: the focus on one is their list's, with the row selected
void RowsFocus(std::vector<Node>& nodes, const std::function<void()>& focus) {
    for (Node& node : nodes) {
        if (node.role == Role::Row && !node.focus && node.enabled)
            node.focusable = true, node.focus = [focus, select = node.select] {
                if (focus) focus();
                if (select) select();
            };
        if (node.role == Role::Row || node.role == Role::Group) RowsFocus(node.children, focus);
    }
}

//@own: whether there is nothing in an element but what its name says
bool OnlyNames(const std::vector<Node>& nodes) {
    return std::ranges::all_of(nodes, [](const Node& node) {
        return (node.role == Role::StaticText || node.role == Role::Image || node.role == Role::Heading) && !node.press && !node.menu && !node.adjust && node.children.empty();
    });
}

//@own: what a modifier says, over what the element had
void Say(const AccessibilityProperties& p, Node& node) {
    if (p.label) node.label = *p.label;
    if (p.value) node.value = *p.value;
    if (p.hint) node.hint = *p.hint;
    if (p.identifier) node.identifier = *p.identifier;
    if (p.enabled) node.enabled = *p.enabled;
    if (p.selected) node.selected = p.selected;
    if (p.expanded) node.expanded = p.expanded;
    if (p.sortPriority != 0.0) node.sortPriority = p.sortPriority;
    if (p.position != 0) node.position = p.position, node.count = p.count;
    if (p.press) node.press = p.press;
    if (p.select) node.select = p.select;
    if (p.cancel) node.cancel = p.cancel;
    if (p.adjust) node.adjust = p.adjust;
    if (p.expand) node.expand = p.expand;
    if (Has(p.traits, AccessibilityTraits::IsSelected)) node.selected = true;
    if (Has(p.traits, AccessibilityTraits::IsModal)) node.modal = true;
    if (Has(p.removed, AccessibilityTraits::IsSelected)) node.selected.reset();
    if (const Role role = RoleOf(p.traits); role != Role::None && Plain(node.role)) node.role = role;
    else if (p.removed != AccessibilityTraits::None && RoleOf(p.removed) == node.role) node.role = Role::StaticText;
}

// The children by their explicit priority alone, else in the tree's order (0x19b8c91a0).
//@re D SwiftUI AccessibilityChildBehavior.Combine
void Sort(std::vector<Node>& nodes) { std::ranges::stable_sort(nodes, std::ranges::greater{}, &Node::sortPriority); }

// Labels, values and hints joined, identifiers with a hyphen; the first press is the element's.
//@re D SwiftUI AccessibilityChildBehavior.Combine
void Merge(Node& into, std::vector<Node>& nodes) {
    for (Node& node : nodes) {
        Join(into.label, node.label.empty() && node.role == Role::StaticText ? node.value : node.label);
        if (node.role != Role::StaticText) Join(into.value, node.value);
        Join(into.hint, node.hint);
        Join(into.identifier, node.identifier, "-");
        if (!into.press && node.press) into.press = std::move(node.press);
        if (!into.adjust && node.adjust) into.adjust = std::move(node.adjust);
        if (!into.menu && node.menu) into.menu = std::move(node.menu);
        if (!into.checked) into.checked = node.checked;
        if (!into.selected) into.selected = node.selected;
        if (node.focusable && (!into.focusable || node.focused)) into.focusable = true, into.focused = node.focused, into.focus = std::move(node.focus);
        Merge(into, node.children);
    }
}

class Builder {
public:
    explicit Builder(const AccessibilityScene& scene) : scene_(scene) { open_.emplace_back(); }

    //@own: a leaf in the elements around it
    void Add(const DrawItem& item) {
        Follow(item.accessibility);
        Loose loose = LooseOf(item);
        Node node;
        if (item.describe) item.describe(item, node);
        Open& in = open_.back();
        if (node.role == Role::None) return in.loose.Take(std::move(loose));
        node.id = {scene_.space, item.node, 0};
        Place(node, item.frame, item.transform, item.viewport ? item.viewport : item.outerClip ? std::optional(item.outerClip->frame) : std::nullopt);
        const auto keys = [&](Node& of) { of.focusable = of.enabled, of.focus = FocusOf(item.node); };
        if (loose.keys) keys(node), node.focused = loose.focused;
        std::uint32_t part = 0;
        for (Node& child : node.children) {
            child.id = {scene_.space, item.node, ++part};
            const Rect at{item.mirrored ? item.frame.x + item.frame.width - child.frame.x - child.frame.width : item.frame.x + child.frame.x, item.frame.y + child.frame.y, child.frame.width, child.frame.height};
            Place(child, at, item.transform, item.viewport);
            child.enabled = child.enabled && node.enabled;
            if (loose.keys) keys(child);
        }
        // The part that is selected stands for a control that has the keys.
        if (node.focused)
            if (const auto at = std::ranges::find_if(node.children, [](const Node& child) { return child.selected.value_or(false); }); at != node.children.end()) node.focused = false, at->focused = true;
        if (node.hint.empty()) node.hint = std::move(loose.help);
        if (!node.press && node.role != Role::RadioGroup && node.role != Role::TabList) node.press = std::move(loose.press);
        if (!node.menu) node.menu = std::move(loose.menu);
        if (!node.enabled) Still(node);
        in.nodes.push_back(std::move(node));
    }

    //@own: the whole tree
    std::vector<Node> Finish() {
        while (open_.size() > 1) Close();
        Sort(open_.front().nodes);
        return std::move(open_.front().nodes);
    }

private:
    //@own: an element that is disabled does nothing
    static void Still(Node& node) {
        node.press = node.select = nullptr, node.adjust = nullptr, node.setValue = nullptr, node.setText = nullptr, node.expand = nullptr;
        for (Node& child : node.children) Still(child);
    }

    //@own: the frame in the body, and whether what is around it shows any of it
    void Place(Node& node, const Rect& frame, const std::optional<DrawTransform>& transform, const std::optional<Rect>& shown) const {
        const Rect at = transform ? transform->Around(frame) : frame;
        node.frame = {at.x + scene_.origin.x, at.y + scene_.origin.y, at.width, at.height};
        if (!shown) return;
        node.offscreen = !Meet(frame, *shown);
        if (scene_.reveal && !transform) node.reveal = [reveal = scene_.reveal, frame, port = *shown] { reveal(frame, port); };
    }

    std::function<void()> FocusOf(std::uint64_t leaf) const {
        if (!scene_.focus) return nullptr;
        return [focus = scene_.focus, leaf] { focus(leaf); };
    }

    //@own: what a leaf's input and the modifiers around it do
    Loose LooseOf(const DrawItem& item) const {
        Loose loose;
        if (item.input && (item.input->Focusable() || item.input->TakesText() || item.input->FocusOnPress())) loose.keys = item.node, loose.focused = scene_.focused == item.node;
        if (item.input && !item.describe && item.hits) loose.press = AccessibilityPress(item);
        for (const ResponderLink* link = item.responders.get(); link; link = link->around.get()) {
            const Responder& r = *link->responder;
            const Point middle{link->frame.width * 0.5, link->frame.height * 0.5};
            if (loose.help.empty()) loose.help = r.help;
            if (!link->enabled || !item.hits) continue;
            if (!loose.menu && r.secondary) loose.menu = [middle, frame = link->frame, secondary = r.secondary] { secondary({frame.x + middle.x, frame.y + middle.y}, middle, {frame.width, frame.height}); };
            // The default action of a view with a tap gesture.
            if (!loose.press && r.gesture && r.gesture->kind == Gesture::Kind::Tap && r.gesture->count == 1 && r.gesture->ended)
                loose.press = [at = middle, ended = r.gesture->ended] { ended(DragValue{.location = at, .start = at}); };
        }
        return loose;
    }

    //@own: the modifiers around the next leaf: those it is not in are closed, the others opened, the outermost first
    void Follow(const std::shared_ptr<const AccessibilityLink>& link) {
        std::vector<std::shared_ptr<const AccessibilityLink>> chain;
        for (std::shared_ptr<const AccessibilityLink> l = link; l; l = l->around) chain.push_back(l);
        std::ranges::reverse(chain);
        std::size_t same = 0;
        while (same < chain.size() && same + 1 < open_.size() && open_[same + 1].link->node == chain[same]->node) ++same;
        while (open_.size() > same + 1) Close();
        for (; same < chain.size(); ++same) open_.push_back({chain[same], {}, {}});
    }

    //@own: the innermost modifier with all that is in it, given to the one around it
    void Close() {
        Open done = std::move(open_.back());
        open_.pop_back();
        Open& in = open_.back();
        const AccessibilityLink& link = *done.link;
        const AccessibilityProperties& p = *link.properties;
        if (p.hidden.value_or(false)) return;
        if (p.named || !p.name.empty()) NameControls(done.nodes, p.named ? NameOf(done.nodes) : p.name);
        const bool says = p.label || p.value || p.press || p.adjust || RoleOf(p.traits) != Role::None;
        if (p.children || p.role != Role::None || (done.nodes.empty() && says)) in.nodes.push_back(Make(link, done));
        else {
            for (Node& node : done.nodes) Say(p, node);
            std::ranges::move(done.nodes, std::back_inserter(in.nodes));
            in.loose.Take(std::move(done.loose));
        }
    }

    //@own: an element of a modifier's own over what is in it
    Node Make(const AccessibilityLink& link, Open& done) const {
        const AccessibilityProperties& p = *link.properties;
        Node node;
        node.id = {scene_.space, link.node, 0};
        node.role = p.role;
        Place(node, link.frame, link.transform, link.viewport);
        Sort(done.nodes);
        const bool rows = HoldsRows(p.role), container = rows || p.role == Role::Group || p.role == Role::Toolbar || p.role == Role::Dialog || p.children == AccessibilityChildren::Contain;
        const bool within = p.children && *p.children != AccessibilityChildren::Contain && Unfocus(done.nodes);
        if (p.children == AccessibilityChildren::Combine) Merge(node, done.nodes);
        else if (p.children != AccessibilityChildren::Ignore) {
            if (!container && !p.label) node.label = NameOf(done.nodes);
            if (container || !OnlyNames(done.nodes)) node.children = std::move(done.nodes);
        }
        if (node.role == Role::None) node.role = p.children == AccessibilityChildren::Contain ? Role::Group : RoleOf(p.traits);
        if (node.role == Role::None) node.role = node.press ? Role::Button : Role::StaticText;
        Say(p, node);
        if (!container) {
            if (!node.press) node.press = std::move(done.loose.press);
            if (!node.menu) node.menu = std::move(done.loose.menu);
        }
        if (node.hint.empty()) node.hint = std::move(done.loose.help);
        if (within) node.focused = true;
        if (done.loose.keys) node.focusable = true, node.focus = FocusOf(*done.loose.keys), node.focused = node.focused || done.loose.focused;
        // The keys are the whole list's: the row that is selected is where they are.
        if (rows) {
            const bool inside = Unfocus(node.children);
            node.focused = node.focused || inside;
            RowsFocus(node.children, node.focus);
        }
        if (container && node.focused) {
            if (Node* const row = SelectedRow(node.children)) node.focused = false, row->focused = row->focusable = true;
        }
        if (!node.enabled) Still(node);
        return node;
    }

    const AccessibilityScene& scene_;
    std::vector<Open> open_;
};

} // namespace

//@own: see the header
std::function<void()> AccessibilityClick(const DrawItem& item, Point at) {
    if (!item.input) return nullptr;
    return [input = item.input, at, size = Size{item.frame.width, item.frame.height}] {
        input->OnPointer(PointerPhase::Down, at, size, 1, {});
        input->OnPointer(PointerPhase::Up, at, size, 1, {});
    };
}

//@own: see the header
std::function<void()> AccessibilityPress(const DrawItem& item) {
    if (!item.input) return nullptr;
    return [input = item.input, click = AccessibilityClick(item, {item.frame.width * 0.5, item.frame.height * 0.5})] {
        if (!input->Focusable() || !input->OnKey(Key::Space, KeyPhase::Down, {})) return click();
        input->OnKey(Key::Space, KeyPhase::Up, {});
    };
}

//@own: see the header
std::function<void(AccessibilityAdjustment)> AccessibilityArrows(const DrawItem& item) {
    if (!item.input) return nullptr;
    return [input = item.input](AccessibilityAdjustment which) {
        const Key key = which == AccessibilityAdjustment::Increment ? Key::Up : Key::Down;
        input->OnKey(key, KeyPhase::Down, {}), input->OnKey(key, KeyPhase::Up, {});
    };
}

//@own: the leaves that show, each in the elements its modifiers make
std::vector<AccessibilityNode> AccessibilityTree(const AccessibilityScene& scene) {
    Builder builder(scene);
    for (const DrawItem& item : scene.list)
        if (!item.leaving && !item.drops && ShownOpacity(item) > 0.0) builder.Add(item);
    return builder.Finish();
}

//@own: see the header
const AccessibilityNode* FindAccessibility(std::span<const AccessibilityNode> tree, const AccessibilityId& id) {
    for (const AccessibilityNode& node : tree) {
        if (node.id == id) return &node;
        if (const AccessibilityNode* const inside = FindAccessibility(node.children, id)) return inside;
    }
    return nullptr;
}

namespace {

//@own: a modifier that says one thing
Element Saying(Element view, AccessibilityProperties properties) { return std::move(view).Accessibility(std::move(properties)); }

} // namespace

//@own: the modifier around the element
Element Element::Accessibility(AccessibilityProperties properties) && {
    Responder r;
    r.accessibility = std::make_shared<const AccessibilityProperties>(std::move(properties));
    return std::move(*this).Responds(std::move(r));
}
//@re D SwiftUI View.accessibilityLabel(_:)
Element Element::AccessibilityLabel(std::string label) && { return Saying(std::move(*this), {.label = std::move(label)}); }
//@re D SwiftUI View.accessibilityValue(_:)
Element Element::AccessibilityValue(std::string value) && { return Saying(std::move(*this), {.value = std::move(value)}); }
//@re D SwiftUI View.accessibilityHint(_:)
Element Element::AccessibilityHint(std::string hint) && { return Saying(std::move(*this), {.hint = std::move(hint)}); }
//@re D SwiftUI View.accessibilityIdentifier(_:)
Element Element::AccessibilityIdentifier(std::string identifier) && { return Saying(std::move(*this), {.identifier = std::move(identifier)}); }
//@re D SwiftUI View.accessibilityHidden(_:)
Element Element::AccessibilityHidden(bool hidden) && { return Saying(std::move(*this), {.hidden = hidden}); }
//@re D SwiftUI View.accessibilityAddTraits(_:)
Element Element::AccessibilityAddTraits(AccessibilityTraits traits) && { return Saying(std::move(*this), {.traits = traits}); }
//@re D SwiftUI View.accessibilityRemoveTraits(_:)
Element Element::AccessibilityRemoveTraits(AccessibilityTraits traits) && { return Saying(std::move(*this), {.removed = traits}); }
//@re D SwiftUI View.accessibilityElement(children:)
Element Element::AccessibilityElement(AccessibilityChildren children) && { return Saying(std::move(*this), {.children = children}); }
//@re D SwiftUI View.accessibilitySortPriority(_:)
Element Element::AccessibilitySortPriority(double priority) && { return Saying(std::move(*this), {.sortPriority = priority}); }
//@re D SwiftUI View.accessibilityAction(_:_:)
Element Element::AccessibilityAction(std::function<void()> action) && { return Saying(std::move(*this), {.press = std::move(action)}); }
//@re D SwiftUI View.accessibilityAdjustableAction(_:)
Element Element::AccessibilityAdjustableAction(std::function<void(AccessibilityAdjustment)> action) && { return Saying(std::move(*this), {.adjust = std::move(action)}); }

} // namespace Glassier::Runtime
