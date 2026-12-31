#pragma once

#include <Glassier/Runtime/DrawTransform.h>
#include <Glassier/Types.h>

#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// What a screen reader is told of a view (Glassier-Evidence Notes\SwiftUI\Accessibility26B131.md). A leaf says what it is by the function its component
// gives it (LeafOptions::describe), which runs only when someone asks; the modifiers of Element say the rest. AccessibilityTree makes the
// elements of a draw list, and the platform's host gives them to the system (Platform/WindowHost.h).
//
// Open seams: AccessibilityLabelSource (where AppKit takes the name of a control without a title from is not read: a form's row names its value
// here), SymbolDescription (Apple's own words for a symbol are not read: a symbol is called by the words of its name), AccessibilitySpread (a label,
// a value or a hint around several elements that are not made one is given to each), CombinedLabels (which children's labels a combined element
// leaves out is not read: none here).
namespace Glassier::Runtime {

struct DrawItem;

enum class AccessibilityRole : std::uint8_t {
    None, Group, StaticText, Heading, Image, Link, Button, MenuButton, PopUpButton, CheckBox, Switch, RadioButton, RadioGroup, TabList, Tab, Slider, Stepper,
    Progress, TextField, SearchField, TextEditor, ComboBox, DateField, ColorWell, DisclosureTriangle, List, Outline, Table, Row, ColumnHeader, Toolbar, Menu, MenuItem,
    Separator, Dialog,
};

// AccessibilityTraits: what a view is, or how it is now. They may be put together.
enum class AccessibilityTraits : std::uint16_t {
    None = 0, IsButton = 1, IsHeader = 2, IsLink = 4, IsImage = 8, IsStaticText = 16, IsSearchField = 32, IsToggle = 64, IsSelected = 128, IsModal = 256,
};
constexpr AccessibilityTraits operator|(AccessibilityTraits a, AccessibilityTraits b) { return static_cast<AccessibilityTraits>(static_cast<unsigned>(a) | static_cast<unsigned>(b)); }
constexpr bool Has(AccessibilityTraits all, AccessibilityTraits one) { return (static_cast<unsigned>(all) & static_cast<unsigned>(one)) != 0; }

// accessibilityElement(children:): an element that hides them, one that holds them, one made of them all.
enum class AccessibilityChildren : std::uint8_t { Ignore, Contain, Combine };

// Why accessibilityAdjustableAction(_:) is called.
enum class AccessibilityAdjustment : std::uint8_t { Increment, Decrement };

// What a modifier says of the view it is around; what it leaves empty stays as the views inside have it.
struct AccessibilityProperties {
    std::optional<std::string> label = {}, value = {}, hint = {}, identifier = {};
    std::string name = {};   // the label of a control inside that has none
    bool named = false;      // the texts inside are that label
    AccessibilityRole role = AccessibilityRole::None;   // a component's own; an element is made for it
    AccessibilityTraits traits = AccessibilityTraits::None, removed = AccessibilityTraits::None;
    std::optional<AccessibilityChildren> children = {};
    std::optional<bool> hidden = {}, enabled = {}, selected = {}, expanded = {};
    double sortPriority = 0.0;
    int position = 0, count = 0;   // from 1, of a row among all of its list; 0 where that is not known
    std::function<void()> press = {}, select = {}, cancel = {};
    std::function<void(AccessibilityAdjustment)> adjust = {};
    std::function<void(bool)> expand = {};
};

// A modifier around a leaf, and the ones around it.
struct AccessibilityLink {
    std::uint64_t node = 0;
    Rect frame{};
    std::shared_ptr<const AccessibilityProperties> properties;
    std::shared_ptr<const AccessibilityLink> around;
    std::optional<DrawTransform> transform = {};
    std::optional<Rect> viewport = {};
};

struct AccessibilityId {
    std::uint64_t space = 0;   // the tree of views it is in, the host's to tell apart
    std::uint64_t node = 0;
    std::uint32_t part = 0;    // a segment of a control, a header's column; 0 for the whole
    auto operator<=>(const AccessibilityId&) const = default;
};

// An element as it is now. An action that is empty is one it does not have; they are run on the thread of its views, before those are laid out again.
struct AccessibilityNode {
    AccessibilityId id;
    AccessibilityRole role = AccessibilityRole::None;
    std::string label, value, hint, identifier, placeholder;
    Rect frame{};                     // in the body
    bool offscreen = false;           // scrolled out of sight
    bool enabled = true, focusable = false, focused = false, modal = false, editable = false;
    bool secret = false;              // a password: `value` has bullets for it
    std::optional<bool> selected, expanded;
    std::optional<int> checked;       // 0, 1, 2 for mixed
    struct Range {
        double value = 0.0, minimum = 0.0, maximum = 1.0, step = 0.0;
    };
    std::optional<Range> range;
    // Where the caret and the other end of the selection are in the value of a text to edit, in bytes.
    struct Selection {
        std::size_t anchor = 0, head = 0;
        bool operator==(const Selection&) const = default;
    };
    std::optional<Selection> selection;
    int position = 0, count = 0;
    double sortPriority = 0.0;
    std::function<void()> press, select, menu, cancel, focus, reveal;
    std::function<void(AccessibilityAdjustment)> adjust;
    std::function<void(double)> setValue;
    std::function<void(const std::string&)> setText;
    std::function<void(Selection)> selectText;
    std::function<void(bool)> expand;
    std::vector<AccessibilityNode> children;
};

// Says what a leaf is: its role, its texts and its parts, whose frames are in the leaf's own coordinates. A leaf left without a role is no element.
using AccessibilityDescribe = void (*)(const DrawItem& item, AccessibilityNode& node);

// What a leaf's input does for an action: a click at a point of it, and its press: Space where the keys take it, else a click at its middle.
std::function<void()> AccessibilityClick(const DrawItem& item, Point at);
std::function<void()> AccessibilityPress(const DrawItem& item);
std::function<void(AccessibilityAdjustment)> AccessibilityArrows(const DrawItem& item);

struct AccessibilityScene {
    std::span<const DrawItem> list;
    Point origin{};                                             // of the list in the body
    std::optional<std::uint64_t> focused = {};                  // the leaf with the keys
    std::function<void(std::uint64_t leaf)> focus = {};
    std::function<void(const Rect& frame, const Rect& viewport)> reveal = {};   // both in the list's coordinates
    std::uint64_t space = 0;
};
std::vector<AccessibilityNode> AccessibilityTree(const AccessibilityScene& scene);

// The keys are elsewhere, in a menu or a sheet over these: taken from every element; whether one had them.
bool Unfocus(std::vector<AccessibilityNode>& nodes);

// The element with an id in a tree; null without it.
const AccessibilityNode* FindAccessibility(std::span<const AccessibilityNode> tree, const AccessibilityId& id);

} // namespace Glassier::Runtime
