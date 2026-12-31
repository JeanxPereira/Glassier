#include "Accessibility.h"
#include "Window/AccessibleNodes.h"
#include "Platform/SystemLocale.h"

#include "Window/AccessibleText.h"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <map>
#include <utility>

#include <systemd/sd-bus.h>

// sd-bus's tables are written by macros in C's own designators.
#pragma clang diagnostic ignored "-Wc99-extensions"
#pragma clang diagnostic ignored "-Wmissing-designated-field-initializers"

namespace Glassier::Platform {

namespace {

using Node = Runtime::AccessibilityNode;
using Id = Runtime::AccessibilityId;
using Role = Runtime::AccessibilityRole;
using Adjustment = Runtime::AccessibilityAdjustment;

constexpr const char* kPrefix = "/org/a11y/atspi/accessible";
constexpr const char* kRoot = "/org/a11y/atspi/accessible/root";
constexpr const char* kWindow = "/org/a11y/atspi/accessible/window";
constexpr const char* kNull = "/org/a11y/atspi/null";
constexpr const char* kStatus = "org.a11y.Bus";
constexpr const char* kStatusPath = "/org/a11y/bus";
constexpr double kBetween = 0.05;   // a motion makes a frame after another: what it changes is told a few times a second

struct Unref {
    void operator()(sd_bus* bus) const { sd_bus_close_unref(bus); }
    void operator()(sd_bus_message* message) const { sd_bus_message_unref(message); }
};
using Bus = std::unique_ptr<sd_bus, Unref>;
using Message = std::unique_ptr<sd_bus_message, Unref>;

// AtspiRole, by atspi-constants.h, and its name.
struct RoleName {
    std::uint32_t number;
    const char* name;
};
constexpr RoleName kFrame{23, "frame"}, kApplication{75, "application"};

//@own: the role of an element; a row is a tree's where an outline holds it
RoleName RoleOf(const Node& node, bool inOutline) {
    switch (node.role) {
    case Role::StaticText: return {29, "label"};
    case Role::Heading: return {83, "heading"};
    case Role::Image: return {27, "image"};
    case Role::Link: return {88, "link"};
    case Role::Button:
    case Role::ColorWell: return {43, "button"};
    case Role::MenuButton: return {129, "push button menu"};
    case Role::PopUpButton:
    case Role::ComboBox: return {11, "combo box"};
    case Role::CheckBox: return {7, "check box"};
    case Role::Switch: return {130, "switch"};
    case Role::RadioButton: return {44, "radio button"};
    case Role::RadioGroup: return {99, "grouping"};
    case Role::TabList: return {38, "page tab list"};
    case Role::Tab: return {37, "page tab"};
    case Role::Slider: return {51, "slider"};
    case Role::Stepper: return {52, "spin button"};
    case Role::DateField: return {12, "date editor"};
    case Role::Progress: return {42, "progress bar"};
    case Role::TextField:
        if (node.secret) return {40, "password text"};
        [[fallthrough]];
    case Role::SearchField: return {79, "entry"};
    case Role::TextEditor: return {61, "text"};
    case Role::DisclosureTriangle: return {62, "toggle button"};
    case Role::List:
    case Role::Table: return {31, "list"};
    case Role::Outline: return {65, "tree"};
    case Role::Row: return inOutline ? RoleName{91, "tree item"} : RoleName{32, "list item"};
    case Role::ColumnHeader: return {57, "table column header"};
    case Role::Toolbar: return {63, "tool bar"};
    case Role::Menu: return {33, "menu"};
    case Role::MenuItem: return node.checked ? RoleName{8, "check menu item"} : RoleName{35, "menu item"};
    case Role::Separator: return {50, "separator"};
    case Role::Dialog: return {16, "dialog"};
    case Role::Group:
    case Role::None: break;
    }
    return node.adjust ? RoleName{51, "slider"} : RoleName{39, "panel"};
}

// AtspiStateType's bits, by atspi-constants.h, and the names their events have.
struct StateName {
    int bit;
    const char* name;
};
constexpr int kActive = 1, kFocused = 12;
constexpr std::array<StateName, 21> kStates{{{kActive, "active"}, {4, "checked"}, {5, "collapsed"}, {7, "editable"}, {8, "enabled"}, {9, "expandable"}, {10, "expanded"},
                                             {11, "focusable"}, {kFocused, "focused"}, {16, "modal"}, {17, "multi-line"}, {22, "selectable"}, {23, "selected"}, {24, "sensitive"},
                                             {25, "showing"}, {26, "single-line"}, {30, "visible"}, {32, "indeterminate"}, {41, "checkable"}, {42, "has-popup"}, {43, "read-only"}}};
constexpr std::uint64_t kThere = 1ull << 8 | 1ull << 24 | 1ull << 25 | 1ull << 30;   // enabled, sensitive, showing, visible

//@own: whether it is a text to type in
bool Typed(const Node& node) { return node.role == Role::TextField || node.role == Role::SearchField || node.role == Role::TextEditor || node.editable; }

//@own: the states of an element as bits; the keys are only one's
std::uint64_t StateBits(const Node& node, bool focused) {
    std::uint64_t bits = 1ull << 30;
    const auto put = [&](int bit, bool on) { bits |= on ? 1ull << bit : 0; };
    const bool choice = node.role == Role::RadioButton, typed = Typed(node);
    put(8, node.enabled), put(24, node.enabled), put(25, !node.offscreen);
    put(11, node.focusable || focused), put(kFocused, focused), put(16, node.modal);
    put(7, node.editable), put(43, typed && !node.editable), put(17, node.role == Role::TextEditor), put(26, typed && node.role != Role::TextEditor);
    put(22, node.selected.has_value()), put(23, node.selected.value_or(false));
    put(9, node.expanded.has_value()), put(10, node.expanded.value_or(false)), put(5, node.expanded && !*node.expanded);
    put(41, Toggles(node) || choice), put(4, (Toggles(node) && *node.checked == 1) || (choice && node.selected.value_or(false))), put(32, Toggles(node) && *node.checked == 2);
    put(42, node.role == Role::MenuButton || node.role == Role::PopUpButton || node.role == Role::ComboBox);
    return bits;
}

struct NamedAction {
    const char* name;
    std::function<void(const Node&)> run;
};

//@own: what can be done to an element, the first as it is pressed
std::vector<NamedAction> ActionsOf(const Node& node) {
    std::vector<NamedAction> actions;
    if (node.press) actions.push_back({Toggles(node) ? "toggle" : "click", [](const Node& n) { if (n.press) n.press(); }});
    if (node.select) actions.push_back({"select", [](const Node& n) { if (n.select) n.select(); }});
    if (node.expand) actions.push_back({"expand or contract", [](const Node& n) { if (n.expand) n.expand(!n.expanded.value_or(false)); }});
    if (node.menu) actions.push_back({"menu", [](const Node& n) { if (n.menu) n.menu(); }});
    if (node.adjust) {
        actions.push_back({"increment", [](const Node& n) { if (n.adjust) n.adjust(Adjustment::Increment); }});
        actions.push_back({"decrement", [](const Node& n) { if (n.adjust) n.adjust(Adjustment::Decrement); }});
    }
    if (node.cancel) actions.push_back({"cancel", [](const Node& n) { if (n.cancel) n.cancel(); }});
    return actions;
}

//@own: whether an element's value is read as a text, by its characters
bool Reads(const Node& node) { return Valued(node) && !Ranged(node); }

// A reader keeps an object's role: a view that is another kind of element than it was is another object.
//@own: the object of an element
std::string PathOf(const Id& id, Role role) {
    return std::string(kPrefix) + "/n" + std::to_string(id.space) + "_" + std::to_string(id.node) + "_" + std::to_string(id.part) + "_" + std::to_string(static_cast<unsigned>(role));
}
//@own: the same for one that is there
std::string PathOf(const Node& node) { return PathOf(node.id, node.role); }

//@own: the element of an object's path
std::optional<Id> IdOf(const char* path) {
    unsigned long long space = 0, node = 0;
    unsigned part = 0;
    if (std::strncmp(path, kPrefix, std::strlen(kPrefix)) != 0 || std::sscanf(path + std::strlen(kPrefix), "/n%llu_%llu_%u_", &space, &node, &part) != 3) return std::nullopt;
    return Id{space, node, part};
}

//@own: a connection's messages handled; whether it still stands
bool Handled(sd_bus* bus) {
    int code = 0;
    while ((code = sd_bus_process(bus, nullptr)) > 0) {}
    return code >= 0 || code == -EBUSY;
}

} // namespace

struct AccessibilityBridge::Impl {
    Window window;
    AccessibleNodes nodes{[this] { return window.tree ? window.tree() : std::vector<Node>{}; }};
    std::string title, self, desktopName, desktopPath = kNull;
    Bus session, bus;   // the desktop's, which says whether there is a reader, and the readers' own
    bool asking = false, joined = false, come = true, changed = false, over = false;
    int applicationId = 0;
    double told = 0.0;
    // The object a message is for, found before its handler is called (Find).
    enum class Kind : std::uint8_t { Application, Window, Element };
    struct {
        Kind kind = Kind::Application;
        const AccessibleNodes::Placed* at = nullptr;
    } here;
    std::vector<std::pair<Id, std::function<void(const Node&)>>> waiting;
    // What the reader was told last.
    AccessibleStates states;
    std::map<Id, std::uint64_t> bits;
    std::vector<Id> roots;
    std::optional<Id> focused;
    bool active = false;

    //@own: the element of the message being answered
    const Node& Here() const { return *here.at->node; }
    //@own: whether an object is there, kept for the handler
    bool Locate(const char* path) {
        here = {};
        if (std::strcmp(path, kRoot) == 0) return true;
        here.kind = Kind::Window;
        if (std::strcmp(path, kWindow) == 0) return true;
        here.kind = Kind::Element;
        const std::optional<Id> id = IdOf(path);
        here.at = id ? nodes.Find(*id) : nullptr;
        return here.at != nullptr && PathOf(Here()) == path;
    }
    //@own: a row's list is an outline
    bool InOutline(const AccessibleNodes::Placed& placed) {
        for (const AccessibleNodes::Placed* at = &placed; at != nullptr; at = at->parent ? nodes.Find(*at->parent) : nullptr)
            if (at->node->role == Role::Outline) return true;
        return false;
    }
    //@own: the role of the object of the message
    RoleName RoleHere() {
        if (here.kind == Kind::Element) return RoleOf(Here(), Here().role == Role::Row && InOutline(*here.at));
        return here.kind == Kind::Window ? kFrame : kApplication;
    }
    //@own: the element with the keys, while the window has them
    std::optional<Id> Focused() { return window.active() ? FocusIn(nodes.Tree()) : std::nullopt; }
    //@own: the states of the object of the message
    std::uint64_t StatesHere() {
        if (here.kind == Kind::Element) return StateBits(Here(), Focused() == Here().id);
        return here.kind == Kind::Window && window.active() ? kThere | 1ull << kActive : kThere;
    }
    //@own: the elements in the object, the window's the first ones
    const std::vector<Node>& ChildrenHere() { return here.kind == Kind::Element ? Here().children : nodes.Tree(); }
    //@own: the place of the object in the body, or in what holds it
    Rect FrameHere(std::uint32_t coordinates) {
        const Size size = window.size();
        if (here.kind != Kind::Element) return {0.0, 0.0, size.width, size.height};
        Rect frame = Here().frame;
        if (const AccessibleNodes::Placed* const parent = coordinates == 2 && here.at->parent ? nodes.Find(*here.at->parent) : nullptr)
            frame.x -= parent->node->frame.x, frame.y -= parent->node->frame.y;
        return frame;
    }

    //@own: something to do to the element of the message once the reader has its answer: what it opens may run a loop of its own
    bool Later(std::function<void(const Node&)> action) {
        if (here.kind != Kind::Element || !Here().enabled) return false;
        waiting.emplace_back(Here().id, std::move(action));
        return true;
    }
    void Do(const Id& id, const std::function<void(const Node&)>& action);

    void Open();
    void Ask();
    void Turn(bool on);
    void Join(const char* address);
    void Embed();
    void Leave();
    void Tell(double now);
    void Baseline();
    template <class F>
    void Send(const std::string& path, const char* interface, const char* member, const char* minor, int first, int second, const F& value);
    void SendState(const std::string& path, const char* name, bool on);
    void SendChildren(const std::string& path, const std::vector<std::string>& before, const std::vector<std::string>& now);
};

namespace {

using Impl = AccessibilityBridge::Impl;
using Kind = Impl::Kind;

//@own: a method's reply, written by a function
template <class F>
int Reply(sd_bus_message* call, const F& fill) {
    sd_bus_message* made = nullptr;
    if (const int code = sd_bus_message_new_method_return(call, &made); code < 0) return code;
    const Message reply(made);
    fill(made);
    return sd_bus_message_send(made);
}
//@own: a truth as the bus has it
int Answer(sd_bus_message* call, bool yes) { return sd_bus_reply_method_return(call, "b", yes ? 1 : 0); }
//@own: a reference to an object of this program, to none without a path
int PutObject(sd_bus_message* to, const Impl& impl, const char* path) {
    return path != nullptr ? sd_bus_message_append(to, "(so)", impl.self.c_str(), path) : sd_bus_message_append(to, "(so)", "", kNull);
}

using Handler = int (*)(Impl& impl, sd_bus_message* message);
using Getter = int (*)(Impl& impl, sd_bus_message* reply);

//@own: a handler as sd-bus calls it
template <Handler H>
int Method(sd_bus_message* message, void* data, sd_bus_error*) { return H(*static_cast<Impl*>(data), message); }
//@own: a property as sd-bus reads it
template <Getter G>
int Get(sd_bus*, const char*, const char*, const char*, sd_bus_message* reply, void* data, sd_bus_error*) { return G(*static_cast<Impl*>(data), reply); }
//@own: a property as sd-bus sets it
template <Handler H>
int Set(sd_bus*, const char*, const char*, const char*, sd_bus_message* value, void* data, sd_bus_error*) { return H(*static_cast<Impl*>(data), value); }
//@own: whether an object is there and has an interface
template <bool (*Has)(const Impl&)>
int Find(sd_bus*, const char* path, const char*, void* data, void** found, sd_bus_error*) {
    auto& impl = *static_cast<Impl*>(data);
    if (!impl.Locate(path) || !Has(impl)) return 0;
    *found = data;
    return 1;
}

//@own: the reference of the element with an id
int AnswerElement(Impl& impl, sd_bus_message* call, const Node* node) {
    return Reply(call, [&](sd_bus_message* to) { PutObject(to, impl, node != nullptr ? PathOf(*node).c_str() : nullptr); });
}

// org.a11y.atspi.Accessible

//@own: every object
bool IsObject(const Impl&) { return true; }
//@own: the program's name, the window's title, an element's label
int GetName(Impl& i, sd_bus_message* to) {
    return sd_bus_message_append(to, "s", i.here.kind == Kind::Element ? i.Here().label.c_str() : i.here.kind == Kind::Window ? i.title.c_str() : i.window.program.c_str());
}
//@own: an element's hint
int GetDescription(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "s", i.here.kind == Kind::Element ? i.Here().hint.c_str() : ""); }
//@own: the desktop, the program, the window, an element
int GetParent(Impl& i, sd_bus_message* to) {
    if (i.here.kind == Kind::Application) return sd_bus_message_append(to, "(so)", i.desktopName.c_str(), i.desktopPath.c_str());
    if (i.here.kind == Kind::Window) return PutObject(to, i, kRoot);
    return PutObject(to, i, i.here.at->parent ? PathOf(*i.nodes.Find(*i.here.at->parent)->node).c_str() : kWindow);
}
//@own: the program has the window
int GetChildCount(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "i", i.here.kind == Kind::Application ? 1 : static_cast<int>(i.ChildrenHere().size())); }
//@own: the messages' language, as POSIX names it
int GetLocale(Impl&, sd_bus_message* to) {
    const std::vector<std::string> languages = SystemLanguages();
    std::string locale = languages.empty() ? "C" : languages.front();
    std::ranges::replace(locale, '-', '_');
    return sd_bus_message_append(to, "s", locale.c_str());
}
//@own: an element's identifier
int GetIdentifier(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "s", i.here.kind == Kind::Element ? i.Here().identifier.c_str() : ""); }
//@own: a child by its place
int GetChildAtIndex(Impl& i, sd_bus_message* call) {
    int at = 0;
    if (const int code = sd_bus_message_read(call, "i", &at); code < 0) return code;
    if (i.here.kind == Kind::Application) return Reply(call, [&](sd_bus_message* to) { PutObject(to, i, at == 0 ? kWindow : nullptr); });
    const std::vector<Node>& children = i.ChildrenHere();
    return AnswerElement(i, call, at >= 0 && static_cast<std::size_t>(at) < children.size() ? &children[static_cast<std::size_t>(at)] : nullptr);
}
//@own: all of them
int GetChildren(Impl& i, sd_bus_message* call) {
    return Reply(call, [&](sd_bus_message* to) {
        sd_bus_message_open_container(to, 'a', "(so)");
        if (i.here.kind == Kind::Application) PutObject(to, i, kWindow);
        else
            for (const Node& child : i.ChildrenHere()) PutObject(to, i, PathOf(child).c_str());
        sd_bus_message_close_container(to);
    });
}
//@own: the place among its parent's children; the desktop's order is not the program's to know
int GetIndexInParent(Impl& i, sd_bus_message* call) {
    return sd_bus_reply_method_return(call, "i", i.here.kind == Kind::Element ? static_cast<int>(i.here.at->at) : i.here.kind == Kind::Window ? 0 : -1);
}
//@own: none: a control's name is told with it
int GetRelationSet(Impl&, sd_bus_message* call) { return sd_bus_reply_method_return(call, "a(ua(so))", 0); }
//@own: the role
int GetRole(Impl& i, sd_bus_message* call) { return sd_bus_reply_method_return(call, "u", i.RoleHere().number); }
//@own: the role's name; a reader has its own words for it
int GetRoleName(Impl& i, sd_bus_message* call) { return sd_bus_reply_method_return(call, "s", i.RoleHere().name); }
//@own: the states, the low half first
int GetState(Impl& i, sd_bus_message* call) {
    const std::uint64_t bits = i.StatesHere();
    return sd_bus_reply_method_return(call, "au", 2, static_cast<std::uint32_t>(bits), static_cast<std::uint32_t>(bits >> 32));
}
//@own: a field's placeholder, a row's place in its list
int GetAttributes(Impl& i, sd_bus_message* call) {
    return Reply(call, [&](sd_bus_message* to) {
        sd_bus_message_open_container(to, 'a', "{ss}");
        sd_bus_message_append(to, "{ss}", "toolkit", "Glassier");
        if (i.here.kind == Kind::Element) {
            const Node& node = i.Here();
            if (!node.placeholder.empty()) sd_bus_message_append(to, "{ss}", "placeholder-text", node.placeholder.c_str());
            if (node.position > 0) sd_bus_message_append(to, "{ss}", "posinset", std::to_string(node.position).c_str());
            if (node.count > 0) sd_bus_message_append(to, "{ss}", "setsize", std::to_string(node.count).c_str());
        }
        sd_bus_message_close_container(to);
    });
}
//@own: the program's object
int GetApplication(Impl& i, sd_bus_message* call) {
    return Reply(call, [&](sd_bus_message* to) { PutObject(to, i, kRoot); });
}

//@own: the program's object
bool IsApplication(const Impl& i) { return i.here.kind == Kind::Application; }
//@own: what has a place
bool IsComponent(const Impl& i) { return i.here.kind != Kind::Application; }
// A reader keeps the interfaces too: a control that is not enabled now has them, and does nothing.
//@own: an element something can be done to
bool HasActions(const Impl& i) {
    if (i.here.kind != Kind::Element) return false;
    const Node& node = i.Here();
    return !node.enabled || !ActionsOf(node).empty();
}
//@own: an element with a number for its value
bool HasRange(const Impl& i) { return i.here.kind == Kind::Element && Ranged(i.Here()); }
//@own: an element whose children are chosen
bool HasSelection(const Impl& i) { return i.here.kind == Kind::Element && Selects(i.Here().role); }
//@own: an element whose value is a text
bool HasText(const Impl& i) { return i.here.kind == Kind::Element && Reads(i.Here()); }
//@own: a text that can be another
bool HasEditableText(const Impl& i) { return HasText(i) && Typed(i.Here()); }

struct Interface {
    const char* name;
    bool (*has)(const Impl&);
    sd_bus_object_find_t find;
    const sd_bus_vtable* table;
};
extern const std::array<Interface, 8> kInterfaces;

//@own: the interfaces an object has
int GetInterfaces(Impl& i, sd_bus_message* call) {
    return Reply(call, [&](sd_bus_message* to) {
        sd_bus_message_open_container(to, 'a', "s");
        for (const Interface& each : kInterfaces)
            if (each.has(i)) sd_bus_message_append(to, "s", each.name);
        sd_bus_message_close_container(to);
    });
}

constexpr std::uint64_t kOpen = SD_BUS_VTABLE_UNPRIVILEGED;

const sd_bus_vtable kAccessible[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("Name", "s", Get<GetName>, 0, 0),
    SD_BUS_PROPERTY("Description", "s", Get<GetDescription>, 0, 0),
    SD_BUS_PROPERTY("Parent", "(so)", Get<GetParent>, 0, 0),
    SD_BUS_PROPERTY("ChildCount", "i", Get<GetChildCount>, 0, 0),
    SD_BUS_PROPERTY("Locale", "s", Get<GetLocale>, 0, 0),
    SD_BUS_PROPERTY("AccessibleId", "s", Get<GetIdentifier>, 0, 0),
    SD_BUS_PROPERTY("HelpText", "s", Get<GetDescription>, 0, 0),
    SD_BUS_METHOD("GetChildAtIndex", "i", "(so)", Method<GetChildAtIndex>, kOpen),
    SD_BUS_METHOD("GetChildren", "", "a(so)", Method<GetChildren>, kOpen),
    SD_BUS_METHOD("GetIndexInParent", "", "i", Method<GetIndexInParent>, kOpen),
    SD_BUS_METHOD("GetRelationSet", "", "a(ua(so))", Method<GetRelationSet>, kOpen),
    SD_BUS_METHOD("GetRole", "", "u", Method<GetRole>, kOpen),
    SD_BUS_METHOD("GetRoleName", "", "s", Method<GetRoleName>, kOpen),
    SD_BUS_METHOD("GetLocalizedRoleName", "", "s", Method<GetRoleName>, kOpen),
    SD_BUS_METHOD("GetState", "", "au", Method<GetState>, kOpen),
    SD_BUS_METHOD("GetAttributes", "", "a{ss}", Method<GetAttributes>, kOpen),
    SD_BUS_METHOD("GetApplication", "", "(so)", Method<GetApplication>, kOpen),
    SD_BUS_METHOD("GetInterfaces", "", "as", Method<GetInterfaces>, kOpen),
    SD_BUS_VTABLE_END,
};

// org.a11y.atspi.Application

//@own: what the elements are made by
int GetToolkit(Impl&, sd_bus_message* to) { return sd_bus_message_append(to, "s", "Glassier"); }
//@own: the toolkit has no number
int GetVersion(Impl&, sd_bus_message* to) { return sd_bus_message_append(to, "s", ""); }
//@own: the version of the interfaces
int GetAtspiVersion(Impl&, sd_bus_message* to) { return sd_bus_message_append(to, "s", "2.1"); }
//@own: the number the registry gave
int GetApplicationId(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "i", i.applicationId); }
//@own: the same, given
int SetApplicationId(Impl& i, sd_bus_message* value) { return sd_bus_message_read(value, "i", &i.applicationId); }
//@own: the language, as a method
int AnswerLocale(Impl& i, sd_bus_message* call) {
    return Reply(call, [&](sd_bus_message* to) { GetLocale(i, to); });
}

const sd_bus_vtable kApplicationTable[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("ToolkitName", "s", Get<GetToolkit>, 0, 0),
    SD_BUS_PROPERTY("Version", "s", Get<GetVersion>, 0, 0),
    SD_BUS_PROPERTY("ToolkitVersion", "s", Get<GetVersion>, 0, 0),
    SD_BUS_PROPERTY("AtspiVersion", "s", Get<GetAtspiVersion>, 0, 0),
    SD_BUS_WRITABLE_PROPERTY("Id", "i", Get<GetApplicationId>, Set<SetApplicationId>, 0, kOpen),
    SD_BUS_METHOD("GetLocale", "u", "s", Method<AnswerLocale>, kOpen),
    SD_BUS_VTABLE_END,
};

// org.a11y.atspi.Component

//@own: a number of points
int Whole(double points) { return static_cast<int>(std::lround(points)); }
//@own: whether a point is in the object
int Contains(Impl& i, sd_bus_message* call) {
    int x = 0, y = 0;
    std::uint32_t coordinates = 0;
    if (const int code = sd_bus_message_read(call, "iiu", &x, &y, &coordinates); code < 0) return code;
    const Rect f = i.FrameHere(coordinates);
    return Answer(call, x >= f.x && y >= f.y && x < f.x + f.width && y < f.y + f.height);
}
//@own: the innermost element there, the object itself where it has none
int GetAccessibleAtPoint(Impl& i, sd_bus_message* call) {
    int x = 0, y = 0;
    std::uint32_t coordinates = 0;
    if (const int code = sd_bus_message_read(call, "iiu", &x, &y, &coordinates); code < 0) return code;
    Point at{static_cast<double>(x), static_cast<double>(y)};
    if (coordinates == 2) {
        const Rect mine = i.FrameHere(1), local = i.FrameHere(2);
        at.x += mine.x - local.x, at.y += mine.y - local.y;
    }
    return AnswerElement(i, call, ElementAt(i.ChildrenHere(), at));
}
//@own: the place and the size
int GetExtents(Impl& i, sd_bus_message* call) {
    std::uint32_t coordinates = 0;
    if (const int code = sd_bus_message_read(call, "u", &coordinates); code < 0) return code;
    const Rect f = i.FrameHere(coordinates);
    return sd_bus_reply_method_return(call, "(iiii)", Whole(f.x), Whole(f.y), Whole(f.width), Whole(f.height));
}
//@own: the place
int GetPosition(Impl& i, sd_bus_message* call) {
    std::uint32_t coordinates = 0;
    if (const int code = sd_bus_message_read(call, "u", &coordinates); code < 0) return code;
    const Rect f = i.FrameHere(coordinates);
    return sd_bus_reply_method_return(call, "ii", Whole(f.x), Whole(f.y));
}
//@own: the size
int GetSize(Impl& i, sd_bus_message* call) {
    const Rect f = i.FrameHere(1);
    return sd_bus_reply_method_return(call, "ii", Whole(f.width), Whole(f.height));
}
//@own: AtspiComponentLayer: a window, a popup, a widget
int GetLayer(Impl& i, sd_bus_message* call) { return sd_bus_reply_method_return(call, "u", i.here.kind == Kind::Window ? 7u : i.Here().role == Role::Menu ? 5u : 3u); }
//@own: no window is in another
int GetOrder(Impl&, sd_bus_message* call) { return sd_bus_reply_method_return(call, "n", -1); }
//@own: the keys to the element, brought into sight
int GrabFocus(Impl& i, sd_bus_message* call) {
    return Answer(call, i.here.kind == Kind::Element && i.Here().focus && i.Later([](const Node& n) {
        if (n.offscreen && n.reveal) n.reveal();
        if (n.focus) n.focus();
    }));
}
//@own: every element is whole
int GetAlpha(Impl&, sd_bus_message* call) { return sd_bus_reply_method_return(call, "d", 1.0); }
//@own: the element brought into sight
int ScrollTo(Impl& i, sd_bus_message* call) {
    return Answer(call, i.here.kind == Kind::Element && i.Here().reveal && i.Later([](const Node& n) { if (n.reveal) n.reveal(); }));
}

const sd_bus_vtable kComponent[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("Contains", "iiu", "b", Method<Contains>, kOpen),
    SD_BUS_METHOD("GetAccessibleAtPoint", "iiu", "(so)", Method<GetAccessibleAtPoint>, kOpen),
    SD_BUS_METHOD("GetExtents", "u", "(iiii)", Method<GetExtents>, kOpen),
    SD_BUS_METHOD("GetPosition", "u", "ii", Method<GetPosition>, kOpen),
    SD_BUS_METHOD("GetSize", "", "ii", Method<GetSize>, kOpen),
    SD_BUS_METHOD("GetLayer", "", "u", Method<GetLayer>, kOpen),
    SD_BUS_METHOD("GetMDIZOrder", "", "n", Method<GetOrder>, kOpen),
    SD_BUS_METHOD("GrabFocus", "", "b", Method<GrabFocus>, kOpen),
    SD_BUS_METHOD("GetAlpha", "", "d", Method<GetAlpha>, kOpen),
    SD_BUS_METHOD("ScrollTo", "u", "b", Method<ScrollTo>, kOpen),
    SD_BUS_VTABLE_END,
};

// org.a11y.atspi.Action

//@own: how many there are
int GetActionCount(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "i", static_cast<int>(ActionsOf(i.Here()).size())); }
//@own: the action a message names by its number; none past them
std::optional<NamedAction> ActionAsked(Impl& i, sd_bus_message* call) {
    int at = 0;
    std::vector<NamedAction> actions = ActionsOf(i.Here());
    if (sd_bus_message_read(call, "i", &at) < 0 || at < 0 || static_cast<std::size_t>(at) >= actions.size()) return std::nullopt;
    return std::move(actions[static_cast<std::size_t>(at)]);
}
//@own: an action's name
int GetActionName(Impl& i, sd_bus_message* call) {
    const std::optional<NamedAction> action = ActionAsked(i, call);
    return sd_bus_reply_method_return(call, "s", action ? action->name : "");
}
//@own: no more is said of an action, and none has a key of its own
int GetActionNothing(Impl&, sd_bus_message* call) { return sd_bus_reply_method_return(call, "s", ""); }
//@own: all of them
int GetActions(Impl& i, sd_bus_message* call) {
    return Reply(call, [&](sd_bus_message* to) {
        sd_bus_message_open_container(to, 'a', "(sss)");
        for (const NamedAction& each : ActionsOf(i.Here())) sd_bus_message_append(to, "(sss)", each.name, "", "");
        sd_bus_message_close_container(to);
    });
}
//@own: one of them done
int DoAction(Impl& i, sd_bus_message* call) {
    std::optional<NamedAction> action = ActionAsked(i, call);
    return Answer(call, action && i.Later(std::move(action->run)));
}

const sd_bus_vtable kAction[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("NActions", "i", Get<GetActionCount>, 0, 0),
    SD_BUS_METHOD("GetName", "i", "s", Method<GetActionName>, kOpen),
    SD_BUS_METHOD("GetLocalizedName", "i", "s", Method<GetActionName>, kOpen),
    SD_BUS_METHOD("GetDescription", "i", "s", Method<GetActionNothing>, kOpen),
    SD_BUS_METHOD("GetKeyBinding", "i", "s", Method<GetActionNothing>, kOpen),
    SD_BUS_METHOD("GetActions", "", "a(sss)", Method<GetActions>, kOpen),
    SD_BUS_METHOD("DoAction", "i", "b", Method<DoAction>, kOpen),
    SD_BUS_VTABLE_END,
};

// org.a11y.atspi.Value

//@own: the least
int GetMinimum(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "d", RangeOf(i.Here()).minimum); }
//@own: the most
int GetMaximum(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "d", RangeOf(i.Here()).maximum); }
//@own: a step
int GetIncrement(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "d", RangeOf(i.Here()).step); }
//@own: the value
int GetCurrentValue(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "d", RangeOf(i.Here()).value); }
//@own: the value in words, where the element has them
int GetValueText(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "s", i.Here().value.c_str()); }
//@own: another value
int SetCurrentValue(Impl& i, sd_bus_message* value) {
    double to = 0.0;
    if (const int code = sd_bus_message_read(value, "d", &to); code < 0) return code;
    if (!i.Here().setValue && !i.Here().adjust) return -EPERM;
    return i.Later([to](const Node& n) { SetRange(n, to); }) ? 1 : -EPERM;
}

const sd_bus_vtable kValue[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("MinimumValue", "d", Get<GetMinimum>, 0, 0),
    SD_BUS_PROPERTY("MaximumValue", "d", Get<GetMaximum>, 0, 0),
    SD_BUS_PROPERTY("MinimumIncrement", "d", Get<GetIncrement>, 0, 0),
    SD_BUS_WRITABLE_PROPERTY("CurrentValue", "d", Get<GetCurrentValue>, Set<SetCurrentValue>, 0, kOpen),
    SD_BUS_PROPERTY("Text", "s", Get<GetValueText>, 0, 0),
    SD_BUS_VTABLE_END,
};

// org.a11y.atspi.Selection

//@own: how many are chosen
int GetSelectedCount(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "i", static_cast<int>(SelectedIn(i.Here()).size())); }
//@own: one of the chosen
int GetSelectedChild(Impl& i, sd_bus_message* call) {
    int at = 0;
    if (const int code = sd_bus_message_read(call, "i", &at); code < 0) return code;
    const std::vector<Id> selected = SelectedIn(i.Here());
    return Reply(call, [&](sd_bus_message* to) {
        PutObject(to, i, at >= 0 && static_cast<std::size_t>(at) < selected.size() ? PathOf(*i.nodes.Find(selected[static_cast<std::size_t>(at)])->node).c_str() : nullptr);
    });
}
//@own: the child a message names by its place; null past them
const Node* ChildAsked(Impl& i, sd_bus_message* call) {
    int at = 0;
    const std::vector<Node>& children = i.Here().children;
    return sd_bus_message_read(call, "i", &at) < 0 || at < 0 || static_cast<std::size_t>(at) >= children.size() ? nullptr : &children[static_cast<std::size_t>(at)];
}
//@own: whether a child is chosen
int IsChildSelected(Impl& i, sd_bus_message* call) {
    const Node* const child = ChildAsked(i, call);
    return Answer(call, child != nullptr && child->selected.value_or(false));
}
//@own: a child chosen, as a press of it would where it has no other way
int SelectChild(Impl& i, sd_bus_message* call) {
    const Node* const child = ChildAsked(i, call);
    if (child == nullptr || !child->enabled || (!child->select && !child->press)) return Answer(call, false);
    i.waiting.emplace_back(child->id, [](const Node& n) {
        if (n.select) n.select();
        else if (n.press) n.press();
    });
    return Answer(call, true);
}
//@own: what these lists do not do by themselves: one is always chosen, or the pointer chooses many
int SelectNothing(Impl&, sd_bus_message* call) { return Answer(call, false); }

const sd_bus_vtable kSelection[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("NSelectedChildren", "i", Get<GetSelectedCount>, 0, 0),
    SD_BUS_METHOD("GetSelectedChild", "i", "(so)", Method<GetSelectedChild>, kOpen),
    SD_BUS_METHOD("SelectChild", "i", "b", Method<SelectChild>, kOpen),
    SD_BUS_METHOD("DeselectSelectedChild", "i", "b", Method<SelectNothing>, kOpen),
    SD_BUS_METHOD("IsChildSelected", "i", "b", Method<IsChildSelected>, kOpen),
    SD_BUS_METHOD("SelectAll", "", "b", Method<SelectNothing>, kOpen),
    SD_BUS_METHOD("ClearSelection", "", "b", Method<SelectNothing>, kOpen),
    SD_BUS_METHOD("DeselectChild", "i", "b", Method<SelectNothing>, kOpen),
    SD_BUS_VTABLE_END,
};

// org.a11y.atspi.Text

//@own: how long the text is
int GetCharacterCount(Impl& i, sd_bus_message* to) { return sd_bus_message_append(to, "i", CharacterCount(i.Here().value)); }
//@own: where the caret is; -1 in a text without one
int GetCaretOffset(Impl& i, sd_bus_message* to) {
    const Node& node = i.Here();
    return sd_bus_message_append(to, "i", node.selection ? CharacterOfByte(node.value, node.selection->head) : -1);
}
//@own: a part of the text
int GetText(Impl& i, sd_bus_message* call) {
    int from = 0, to = 0;
    if (const int code = sd_bus_message_read(call, "ii", &from, &to); code < 0) return code;
    return sd_bus_reply_method_return(call, "s", CharactersOf(i.Here().value, from, to).c_str());
}
//@own: a piece and where it is
int AnswerPiece(sd_bus_message* call, const TextPiece& piece) { return sd_bus_reply_method_return(call, "sii", piece.text.c_str(), piece.from, piece.to); }
//@own: the piece a character is in, by AtspiTextGranularity; a paragraph is a line
int GetStringAtOffset(Impl& i, sd_bus_message* call) {
    int at = 0;
    std::uint32_t granularity = 0;
    if (const int code = sd_bus_message_read(call, "iu", &at, &granularity); code < 0) return code;
    return AnswerPiece(call, PieceAt(i.Here().value, at, static_cast<TextUnit>(std::min(granularity, 3u))));
}
//@own: the piece at a character, before it or after it, by the older AtspiTextBoundaryType: a start or an end of each unit
template <int Step>
int GetTextNear(Impl& i, sd_bus_message* call) {
    int at = 0;
    std::uint32_t boundary = 0;
    if (const int code = sd_bus_message_read(call, "iu", &at, &boundary); code < 0) return code;
    const std::string& text = i.Here().value;
    const auto unit = static_cast<TextUnit>((std::min(boundary, 6u) + 1) / 2);
    const TextPiece piece = PieceAt(text, at, unit);
    if constexpr (Step < 0) return AnswerPiece(call, piece.from > 0 ? PieceAt(text, piece.from - 1, unit) : TextPiece{});
    if constexpr (Step > 0) return AnswerPiece(call, piece.to < CharacterCount(text) ? PieceAt(text, piece.to, unit) : TextPiece{piece.to, piece.to, {}});
    return AnswerPiece(call, piece);
}
//@own: a character
int GetCharacterAtOffset(Impl& i, sd_bus_message* call) {
    int at = 0;
    if (const int code = sd_bus_message_read(call, "i", &at); code < 0) return code;
    return sd_bus_reply_method_return(call, "i", static_cast<int>(CharacterAt(i.Here().value, at)));
}
//@own: none: the looks of a text are not told
int GetAttributeValue(Impl&, sd_bus_message* call) { return sd_bus_reply_method_return(call, "s", ""); }
//@own: none, the same over the whole text
int GetAttributeRun(Impl& i, sd_bus_message* call) { return sd_bus_reply_method_return(call, "a{ss}ii", 0, 0, CharacterCount(i.Here().value)); }
//@own: none
int GetDefaultAttributes(Impl&, sd_bus_message* call) { return sd_bus_reply_method_return(call, "a{ss}", 0); }
//@own: the caret and the selection put, between two characters
bool SelectCharacters(Impl& i, int anchor, int head) {
    if (!i.Here().selectText || anchor < 0) return false;
    return i.Later([anchor, head](const Node& n) {
        if (n.selectText) n.selectText({ByteOfCharacter(n.value, anchor), head < 0 ? n.value.size() : ByteOfCharacter(n.value, head)});
    });
}
//@own: the caret put
int SetCaretOffset(Impl& i, sd_bus_message* call) {
    int at = 0;
    if (const int code = sd_bus_message_read(call, "i", &at); code < 0) return code;
    return Answer(call, SelectCharacters(i, at, at));
}
//@own: whether something is selected
bool HasSelected(const Node& node) { return node.selection && node.selection->anchor != node.selection->head; }
//@own: one or none
int GetSelectionCount(Impl& i, sd_bus_message* call) { return sd_bus_reply_method_return(call, "i", HasSelected(i.Here()) ? 1 : 0); }
//@own: from where to where
int GetSelectedText(Impl& i, sd_bus_message* call) {
    int which = 0;
    if (const int code = sd_bus_message_read(call, "i", &which); code < 0) return code;
    const Node& node = i.Here();
    if (which != 0 || !HasSelected(node)) return sd_bus_reply_method_return(call, "ii", 0, 0);
    const auto [from, to] = std::minmax(node.selection->anchor, node.selection->head);
    return sd_bus_reply_method_return(call, "ii", CharacterOfByte(node.value, from), CharacterOfByte(node.value, to));
}
//@own: a selection where there is none
int AddSelection(Impl& i, sd_bus_message* call) {
    int from = 0, to = 0;
    if (const int code = sd_bus_message_read(call, "ii", &from, &to); code < 0) return code;
    return Answer(call, !HasSelected(i.Here()) && SelectCharacters(i, from, to));
}
//@own: the selection let go of, the caret where it is
int RemoveSelection(Impl& i, sd_bus_message* call) {
    int which = 0;
    if (const int code = sd_bus_message_read(call, "i", &which); code < 0) return code;
    if (which != 0 || !HasSelected(i.Here())) return Answer(call, false);
    const int caret = CharacterOfByte(i.Here().value, i.Here().selection->head);
    return Answer(call, SelectCharacters(i, caret, caret));
}
//@own: the selection made another
int SetSelection(Impl& i, sd_bus_message* call) {
    int which = 0, from = 0, to = 0;
    if (const int code = sd_bus_message_read(call, "iii", &which, &from, &to); code < 0) return code;
    return Answer(call, which == 0 && SelectCharacters(i, from, to));
}

const sd_bus_vtable kText[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_PROPERTY("CharacterCount", "i", Get<GetCharacterCount>, 0, 0),
    SD_BUS_PROPERTY("CaretOffset", "i", Get<GetCaretOffset>, 0, 0),
    SD_BUS_METHOD("GetText", "ii", "s", Method<GetText>, kOpen),
    SD_BUS_METHOD("GetStringAtOffset", "iu", "sii", Method<GetStringAtOffset>, kOpen),
    SD_BUS_METHOD("GetTextBeforeOffset", "iu", "sii", Method<GetTextNear<-1>>, kOpen),
    SD_BUS_METHOD("GetTextAtOffset", "iu", "sii", Method<GetTextNear<0>>, kOpen),
    SD_BUS_METHOD("GetTextAfterOffset", "iu", "sii", Method<GetTextNear<1>>, kOpen),
    SD_BUS_METHOD("GetCharacterAtOffset", "i", "i", Method<GetCharacterAtOffset>, kOpen),
    SD_BUS_METHOD("GetAttributeValue", "is", "s", Method<GetAttributeValue>, kOpen),
    SD_BUS_METHOD("GetAttributes", "i", "a{ss}ii", Method<GetAttributeRun>, kOpen),
    SD_BUS_METHOD("GetAttributeRun", "ib", "a{ss}ii", Method<GetAttributeRun>, kOpen),
    SD_BUS_METHOD("GetDefaultAttributes", "", "a{ss}", Method<GetDefaultAttributes>, kOpen),
    SD_BUS_METHOD("GetDefaultAttributeSet", "", "a{ss}", Method<GetDefaultAttributes>, kOpen),
    SD_BUS_METHOD("SetCaretOffset", "i", "b", Method<SetCaretOffset>, kOpen),
    SD_BUS_METHOD("GetNSelections", "", "i", Method<GetSelectionCount>, kOpen),
    SD_BUS_METHOD("GetSelection", "i", "ii", Method<GetSelectedText>, kOpen),
    SD_BUS_METHOD("AddSelection", "ii", "b", Method<AddSelection>, kOpen),
    SD_BUS_METHOD("RemoveSelection", "i", "b", Method<RemoveSelection>, kOpen),
    SD_BUS_METHOD("SetSelection", "iii", "b", Method<SetSelection>, kOpen),
    SD_BUS_VTABLE_END,
};

// org.a11y.atspi.EditableText

//@own: the whole text made another
int SetTextContents(Impl& i, sd_bus_message* call) {
    const char* text = nullptr;
    if (const int code = sd_bus_message_read(call, "s", &text); code < 0) return code;
    return Answer(call, i.Here().setText && i.Later([to = std::string(text)](const Node& n) { if (n.setText) n.setText(to); }));
}
//@own: a text put at a character, its length in bytes
int InsertText(Impl& i, sd_bus_message* call) {
    int at = 0, length = 0;
    const char* text = nullptr;
    if (const int code = sd_bus_message_read(call, "isi", &at, &text, &length); code < 0) return code;
    std::string come(text);
    if (length >= 0 && static_cast<std::size_t>(length) < come.size()) come.resize(static_cast<std::size_t>(length));
    return Answer(call, i.Here().setText && i.Later([at, come = std::move(come)](const Node& n) {
        if (n.setText) n.setText(std::string(n.value).insert(ByteOfCharacter(n.value, at), come));
    }));
}
//@own: a part of the text taken away
int DeleteText(Impl& i, sd_bus_message* call) {
    int from = 0, to = 0;
    if (const int code = sd_bus_message_read(call, "ii", &from, &to); code < 0) return code;
    return Answer(call, i.Here().setText && i.Later([from, to](const Node& n) {
        if (n.setText) n.setText(CharactersOf(n.value, 0, from) + (to < 0 ? std::string() : CharactersOf(n.value, std::max(from, to), -1)));
    }));
}

const sd_bus_vtable kEditableText[] = {
    SD_BUS_VTABLE_START(0),
    SD_BUS_METHOD("SetTextContents", "s", "b", Method<SetTextContents>, kOpen),
    SD_BUS_METHOD("InsertText", "isi", "b", Method<InsertText>, kOpen),
    SD_BUS_METHOD("DeleteText", "ii", "b", Method<DeleteText>, kOpen),
    SD_BUS_VTABLE_END,
};

const std::array<Interface, 8> kInterfaces{{
    {"org.a11y.atspi.Accessible", IsObject, Find<IsObject>, kAccessible},
    {"org.a11y.atspi.Application", IsApplication, Find<IsApplication>, kApplicationTable},
    {"org.a11y.atspi.Component", IsComponent, Find<IsComponent>, kComponent},
    {"org.a11y.atspi.Action", HasActions, Find<HasActions>, kAction},
    {"org.a11y.atspi.Value", HasRange, Find<HasRange>, kValue},
    {"org.a11y.atspi.Selection", HasSelection, Find<HasSelection>, kSelection},
    {"org.a11y.atspi.Text", HasText, Find<HasText>, kText},
    {"org.a11y.atspi.EditableText", HasEditableText, Find<HasEditableText>, kEditableText},
}};

} // namespace

//@own: something done to an element, on the tree as it is
void AccessibilityBridge::Impl::Do(const Id& id, const std::function<void(const Node&)>& action) {
    nodes.Stale();
    const AccessibleNodes::Placed* const at = nodes.Find(id);
    if (at == nullptr || !at->node->enabled) return;
    const Node node = *at->node;   // the action may make another tree
    const auto run = [&] { action(node); };
    if (window.perform) window.perform(run);
    else run();
    nodes.Stale();
    if (!over && window.acted) window.acted();
}

//@own: the session bus, listened to for a reader that comes and one that goes
void AccessibilityBridge::Impl::Open() {
    sd_bus* made = nullptr;
    if (sd_bus_open_user(&made) < 0) return;
    session.reset(made);
    const auto told = [](sd_bus_message*, void* data, sd_bus_error*) {
        static_cast<Impl*>(data)->Ask();
        return 0;
    };
    sd_bus_match_signal_async(made, nullptr, kStatus, kStatusPath, "org.freedesktop.DBus.Properties", "PropertiesChanged", told, nullptr, this);
    sd_bus_add_match_async(made, nullptr, "type='signal',sender='org.freedesktop.DBus',interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='org.a11y.Bus'", told, nullptr, this);
    Ask();
}

// The service is not started for the question: one that is not there has no reader.
//@own: whether there is a reader, asked
void AccessibilityBridge::Impl::Ask() {
    sd_bus_message* made = nullptr;
    if (sd_bus_message_new_method_call(session.get(), &made, kStatus, kStatusPath, "org.freedesktop.DBus.Properties", "GetAll") < 0) return;
    const Message call(made);
    sd_bus_message_append(made, "s", "org.a11y.Status");
    sd_bus_message_set_auto_start(made, 0);
    const auto answered = [](sd_bus_message* reply, void* data, sd_bus_error*) {
        bool on = false;
        if (sd_bus_message_is_method_error(reply, nullptr) == 0 && sd_bus_message_enter_container(reply, 'a', "{sv}") > 0) {
            while (sd_bus_message_enter_container(reply, 'e', "sv") > 0) {
                const char* name = nullptr;
                int value = 0;
                if (sd_bus_message_read(reply, "s", &name) < 0) break;
                if (std::strcmp(name, "IsEnabled") == 0 || std::strcmp(name, "ScreenReaderEnabled") == 0) {
                    if (sd_bus_message_read(reply, "v", "b", &value) < 0) break;
                    on = on || value != 0;
                } else if (sd_bus_message_skip(reply, "v") < 0) break;
                sd_bus_message_exit_container(reply);
            }
        }
        static_cast<Impl*>(data)->Turn(on);
        return 0;
    };
    sd_bus_call_async(session.get(), nullptr, made, answered, this, 0);
}

//@own: the readers' bus joined, or left
void AccessibilityBridge::Impl::Turn(bool on) {
    if (!on) return Leave();
    if (bus || std::exchange(asking, true)) return;
    const auto answered = [](sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& impl = *static_cast<Impl*>(data);
        impl.asking = false;
        const char* address = nullptr;
        if (sd_bus_message_is_method_error(reply, nullptr) == 0 && sd_bus_message_read(reply, "s", &address) > 0 && !impl.bus) impl.Join(address);
        return 0;
    };
    if (sd_bus_call_method_async(session.get(), nullptr, kStatus, kStatusPath, "org.a11y.Bus", "GetAddress", answered, this, "") < 0) asking = false;
}

//@own: a connection to the readers' bus, with the objects on it
void AccessibilityBridge::Impl::Join(const char* address) {
    sd_bus* made = nullptr;
    if (sd_bus_new(&made) < 0) return;
    Bus joining(made);
    const auto connected = [](sd_bus_message*, void* data, sd_bus_error*) {
        static_cast<Impl*>(data)->Embed();
        return 0;
    };
    bool good = sd_bus_set_address(made, address) >= 0 && sd_bus_set_bus_client(made, 1) >= 0 && sd_bus_set_trusted(made, 1) >= 0 && sd_bus_set_connected_signal(made, 1) >= 0;
    for (const Interface& each : kInterfaces) good = good && sd_bus_add_fallback_vtable(made, nullptr, kPrefix, each.name, each.table, each.find, this) >= 0;
    good = good && sd_bus_match_signal_async(made, nullptr, "org.freedesktop.DBus.Local", "/org/freedesktop/DBus/Local", "org.freedesktop.DBus.Local", "Connected", connected, nullptr, this) >= 0;
    if (good && sd_bus_start(made) >= 0) bus = std::move(joining), come = true;
}

//@own: the program put under the desktop of the registry
void AccessibilityBridge::Impl::Embed() {
    const char* unique = nullptr;
    if (sd_bus_get_unique_name(bus.get(), &unique) < 0) return;
    self = unique;
    const auto answered = [](sd_bus_message* reply, void* data, sd_bus_error*) {
        auto& impl = *static_cast<Impl*>(data);
        const char *name = nullptr, *path = nullptr;
        if (sd_bus_message_is_method_error(reply, nullptr) != 0 || sd_bus_message_read(reply, "(so)", &name, &path) < 0) return 0;
        impl.desktopName = name, impl.desktopPath = path;
        impl.Baseline();
        return 0;
    };
    sd_bus_call_method_async(bus.get(), nullptr, "org.a11y.atspi.Registry", kRoot, "org.a11y.atspi.Socket", "Embed", answered, this, "(so)", self.c_str(), kRoot);
}

//@own: the readers' bus let go of
void AccessibilityBridge::Impl::Leave() {
    bus.reset();
    joined = changed = false;
    self.clear(), desktopName.clear(), desktopPath = kNull;
    waiting.clear(), states.clear(), bits.clear(), roots.clear(), focused.reset();
}

//@own: what there is as the reader comes is no change, but for where the keys are
void AccessibilityBridge::Impl::Baseline() {
    joined = true, active = false;
    nodes.Stale();
    const std::vector<Node>& tree = nodes.Tree();
    states = StatesOf(tree);
    for (const auto& [id, state] : states) bits[id] = StateBits(*nodes.Find(id)->node, false);
    for (const Node& node : tree) roots.push_back(node.id);
    changed = true;
}

//@own: an event: a detail, two numbers and a value
template <class F>
void AccessibilityBridge::Impl::Send(const std::string& path, const char* interface, const char* member, const char* minor, int first, int second, const F& value) {
    sd_bus_message* made = nullptr;
    if (sd_bus_message_new_signal(bus.get(), &made, path.c_str(), interface, member) < 0) return;
    const Message signal(made);
    sd_bus_message_append(made, "sii", minor, first, second);
    value(made);
    sd_bus_message_append(made, "a{sv}", 0);
    sd_bus_send(bus.get(), made, nullptr);
}

constexpr const char* kObjectEvent = "org.a11y.atspi.Event.Object";

//@own: a state that is another
void AccessibilityBridge::Impl::SendState(const std::string& path, const char* name, bool on) {
    Send(path, kObjectEvent, "StateChanged", name, on ? 1 : 0, 0, [](sd_bus_message* to) { sd_bus_message_append(to, "v", "i", 0); });
}

//@own: the children that went and those that came; all of them when only their order is another
void AccessibilityBridge::Impl::SendChildren(const std::string& path, const std::vector<std::string>& before, const std::vector<std::string>& now) {
    if (before == now) return;
    const auto in = [](const std::vector<std::string>& paths, const std::string& each) { return std::ranges::find(paths, each) != paths.end(); };
    std::vector<std::string> kept, left;
    std::ranges::copy_if(before, std::back_inserter(kept), [&](const std::string& each) { return in(now, each); });
    std::ranges::copy_if(now, std::back_inserter(left), [&](const std::string& each) { return in(before, each); });
    const bool moved = kept != left;
    const auto send = [&](const char* minor, std::size_t at, const std::string& child) {
        Send(path, kObjectEvent, "ChildrenChanged", minor, static_cast<int>(at), 0, [&](sd_bus_message* to) { sd_bus_message_append(to, "v", "(so)", self.c_str(), child.c_str()); });
    };
    for (std::size_t i = before.size(); i-- > 0;)
        if (moved || !in(now, before[i])) send("remove", i, before[i]);
    for (std::size_t i = 0; i < now.size(); ++i)
        if (moved || !in(before, now[i])) send("add", i, now[i]);
}

//@own: what is another than the reader was told, the keys last
void AccessibilityBridge::Impl::Tell(double now) {
    told = now, changed = false;
    nodes.Stale();
    const std::vector<Node>& tree = nodes.Tree();
    const AccessibleStates before = std::exchange(states, StatesOf(tree));
    const std::map<Id, std::uint64_t> bitsBefore = std::exchange(bits, {});
    for (const auto& [id, state] : states) bits[id] = StateBits(*nodes.Find(id)->node, false);
    std::vector<Id> first;
    for (const Node& node : tree) first.push_back(node.id);
    const std::vector<Id> rootsBefore = std::exchange(roots, first);
    const std::optional<Id> keysBefore = std::exchange(focused, Focused());
    const bool activeBefore = std::exchange(active, window.active());
    if (active != activeBefore) {
        Send(kWindow, "org.a11y.atspi.Event.Window", active ? "Activate" : "Deactivate", "", 0, 0, [this](sd_bus_message* to) { sd_bus_message_append(to, "v", "s", title.c_str()); });
        SendState(kWindow, "active", active);
    }
    const auto paths = [](const AccessibleStates& in, const std::vector<Id>& ids) {
        std::vector<std::string> out;
        for (const Id& id : ids) out.push_back(PathOf(id, in.at(id).role));
        return out;
    };
    SendChildren(kWindow, paths(before, rootsBefore), paths(states, roots));
    for (const auto& [id, state] : states) {
        const auto was = before.find(id);
        if (was == before.end() || was->second.role != state.role) continue;
        const AccessibleState& old = was->second;
        const std::string path = PathOf(id, state.role);
        SendChildren(path, paths(before, old.children), paths(states, state.children));
        if (old.name != state.name) Send(path, kObjectEvent, "PropertyChange", "accessible-name", 0, 0, [&](sd_bus_message* to) { sd_bus_message_append(to, "v", "s", state.name.c_str()); });
        if (state.range && old.range != state.range) Send(path, kObjectEvent, "PropertyChange", "accessible-value", 0, 0, [&](sd_bus_message* to) { sd_bus_message_append(to, "v", "d", *state.range); });
        const Node& node = *nodes.Find(id)->node;
        if (const std::optional<TextChange> change = Reads(node) ? ChangeBetween(old.value, state.value) : std::nullopt) {
            const auto send = [&](const char* minor, const std::string& text) {
                if (!text.empty()) Send(path, kObjectEvent, "TextChanged", minor, change->at, CharacterCount(text), [&](sd_bus_message* to) { sd_bus_message_append(to, "v", "s", text.c_str()); });
            };
            send("delete", change->gone), send("insert", change->come);
        }
        if (state.selection && old.selection != state.selection) {
            const auto nothing = [](sd_bus_message* to) { sd_bus_message_append(to, "v", "s", ""); };
            Send(path, kObjectEvent, "TextCaretMoved", "", CharacterOfByte(state.value, state.selection->head), 0, nothing);
            if (HasSelected(node) || (old.selection && old.selection->anchor != old.selection->head)) Send(path, kObjectEvent, "TextSelectionChanged", "", 0, 0, nothing);
        }
        const std::uint64_t is = bits[id], other = is ^ bitsBefore.at(id);
        for (const StateName& each : kStates)
            if ((other >> each.bit & 1) != 0) SendState(path, each.name, (is >> each.bit & 1) != 0);
    }
    // A list whose chosen ones are others.
    for (const auto& [id, state] : states) {
        const Node& node = *nodes.Find(id)->node;
        if (!Selects(node.role) || !before.contains(id)) continue;
        const std::vector<Id> selected = SelectedIn(node);
        if (std::ranges::any_of(selected, [&](const Id& each) {
                const auto was = before.find(each);
                return was != before.end() && !was->second.selected.value_or(false);
            }))
            Send(PathOf(node), kObjectEvent, "SelectionChanged", "", 0, 0, [](sd_bus_message* to) { sd_bus_message_append(to, "v", "i", 0); });
    }
    const auto keys = [](const AccessibleStates& in, const std::optional<Id>& id) { return id && in.contains(*id) ? PathOf(*id, in.at(*id).role) : std::string(); };
    const std::string from = keys(before, keysBefore), to = keys(states, focused);
    if (from == to) return;
    if (!from.empty() && from == keys(states, keysBefore)) SendState(from, "focused", false);   // it is still there
    if (!to.empty()) SendState(to, "focused", true);
}

//@own: the desktop asked whether there is a reader
AccessibilityBridge::AccessibilityBridge(Window window) : impl_(std::make_unique<Impl>()) {
    impl_->window = std::move(window), impl_->title = impl_->window.program;
    impl_->Open();
}
//@own: defined where Impl is complete
AccessibilityBridge::~AccessibilityBridge() = default;

//@own: see the header
void AccessibilityBridge::SetTitle(const std::string& utf8) {
    if (std::exchange(impl_->title, utf8) == utf8 || !impl_->joined) return;
    impl_->Send(kWindow, kObjectEvent, "PropertyChange", "accessible-name", 0, 0, [&](sd_bus_message* to) { sd_bus_message_append(to, "v", "s", utf8.c_str()); });
}

//@own: see the header
void AccessibilityBridge::Changed() {
    if (!impl_->bus) return;
    impl_->nodes.Stale();
    impl_->changed = impl_->joined;
}

//@own: see the header
void AccessibilityBridge::Prepare(std::vector<pollfd>& files) const {
    for (sd_bus* const each : {impl_->session.get(), impl_->bus.get()}) {
        const int events = each != nullptr ? sd_bus_get_events(each) : 0;
        files.push_back({each != nullptr ? sd_bus_get_fd(each) : -1, static_cast<short>(std::max(events, 0)), 0});
    }
}

//@own: see the header
std::optional<double> AccessibilityBridge::NextTime() const {
    std::optional<double> next;
    const auto take = [&](double time) { next = std::min(next.value_or(time), time); };
    for (sd_bus* const each : {impl_->session.get(), impl_->bus.get()}) {
        std::uint64_t until = UINT64_MAX;
        if (each != nullptr && sd_bus_get_timeout(each, &until) > 0 && until != UINT64_MAX) take(static_cast<double>(until) * 1e-6);
    }
    if (impl_->changed) take(impl_->told + kBetween);
    if (!impl_->waiting.empty()) take(0.0);
    return next;
}

//@own: see the header
void AccessibilityBridge::Come() { impl_->come = true; }

//@own: see the header
void AccessibilityBridge::Work(double now) {
    Impl& impl = *impl_;
    if (impl.over) return;
    if (const std::optional<double> next = NextTime(); std::exchange(impl.come, false) || (next && *next <= now)) {
        if (impl.session && !Handled(impl.session.get())) impl.session.reset();
        if (impl.bus && !Handled(impl.bus.get())) impl.Leave();
    }
    while (!impl.waiting.empty()) {
        const auto [id, action] = std::move(impl.waiting.front());
        impl.waiting.erase(impl.waiting.begin());
        impl.Do(id, action);
        if (impl.over) return;
    }
    if (impl.changed && now >= impl.told + kBetween) impl.Tell(now);
}

//@own: see the header
void AccessibilityBridge::Close() {
    impl_->over = true;
    impl_->Leave();
    impl_->session.reset();
    impl_->nodes.End();
}

} // namespace Glassier::Platform
