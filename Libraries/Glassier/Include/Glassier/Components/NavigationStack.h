#pragma once

#include <Glassier/Components/WindowToolbar.h>
#include <Glassier/Runtime/View.h>

#include <algorithm>
#include <concepts>
#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <typeindex>
#include <utility>
#include <vector>

// SwiftUI's NavigationStack on the Mac: a page over another, each pushed by a link or by the program (Notes\SwiftUI\Navigation26B131.md and
// NavigationMotion26B131.md).
//
//   struct Library {
//       State<NavigationPath> path = NavigationPath();
//       Element body() const {
//           return NavigationStack{.root = Albums{}, .path = path, .destinations = {Destination<Album>([](const Album& a) { return Page{a}; })}};
//       }
//   };
//   NavigationLink("Blue", Album{7})   // anywhere below it
//
// The pages under the top one keep their states, and are neither drawn nor pressed. A page takes the place of another at once; it slides over it,
// and back, where the path is changed inside WithAnimation. The top page's NavigationTitle and WindowToolbar are the window's, and a button that
// goes back stands before them (GlassierApp/ViewWindow.h). In a sheet, which has no toolbar, each page has the button and its title over it.
//
// On an iPhone (Idiom.h) the bar is the page's own: the button back and the items on glass, those that are not navigational at the trailing end, and the title,
// large under them until the page scrolls. The pages slide by themselves, and fingers from left to right take the top one away.
//
// Open seams: LinkRowHighlight (what a list's row looks like while its link is pressed: here nothing changes), LinkLabelElsewhere (a link
// with a view for its label outside a list or a form has the plain button's look), StackToolbarMotion (whether the toolbar's items move as
// the page changes: here they are changed at once).
namespace Glassier::Components {

// What was pushed, the last on top: values, each shown by the destination of its type, and views.
class NavigationPath {
public:
    struct Step {
        std::type_index type = typeid(void);
        std::shared_ptr<const void> value = {};
        bool (*equal)(const void*, const void*) = nullptr;   // none for a value that cannot be told from another
        std::optional<Runtime::Element> view = {};
        // Whether another step is this one, for which its page stays.
        bool Same(const Step& other) const { return type == other.type && (value == other.value || (equal != nullptr && value && other.value && equal(value.get(), other.value.get()))); }
    };

    template <class T>
        requires(!std::convertible_to<T, Runtime::Element>)
    void Append(T value) {
        steps_.push_back({typeid(T), std::make_shared<const T>(std::move(value)), nullptr, {}});
        if constexpr (std::equality_comparable<T>) steps_.back().equal = [](const void* a, const void* b) { return *static_cast<const T*>(a) == *static_cast<const T*>(b); };
    }
    void Append(Runtime::Element view);
    void Append(Step step) { steps_.push_back(std::move(step)); }
    void RemoveLast(std::size_t count = 1) { steps_.resize(steps_.size() - std::min(count, steps_.size()), Step{}); }
    std::size_t Count() const { return steps_.size(); }
    bool Empty() const { return steps_.empty(); }
    const std::vector<Step>& Steps() const { return steps_; }

private:
    std::vector<Step> steps_;
};

// navigationDestination(for:destination:): the page of a pushed value of a type.
struct NavigationDestination {
    std::type_index type;
    std::function<Runtime::Element(const void*)> page;
};
template <class T, class F>
NavigationDestination Destination(F page) {
    return {typeid(T), [page = std::move(page)](const void* value) { return Runtime::Element(page(*static_cast<const T*>(value))); }};
}

struct NavigationStack {
    Runtime::Element root;
    std::optional<Runtime::Binding<NavigationPath>> path = {};   // without one the stack keeps it
    std::vector<NavigationDestination> destinations = {};
    Runtime::Element body() const;
};

// The stack around a view, for a page that goes on or back by itself; null outside one. Inside WithAnimation the page slides.
struct Navigation {
    std::function<void(NavigationPath::Step)> push;
    std::function<void()> pop;
};
struct NavigationKey {
    using Value = std::shared_ptr<const Navigation>;
    static Value DefaultValue() { return nullptr; }
};

// NavigationBarItem.TitleDisplayMode, on an iPhone: a large title under the bar, which the page takes along as it scrolls, or a small one in it. Automatic is
// as the page before has it, and large on the first. A Mac's title is its window's.
enum class TitleDisplayMode : std::uint8_t { Automatic, Inline, Large };

// Whether the views are a sheet's, told by what shows the sheet.
struct InSheetKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
};

// NavigationLink(_:value:) and NavigationLink(_:destination:): in a List's row its label alone, in a Form's (FormCellRow) the label and a chevron, the
// whole row pressed; a button anywhere else.
Runtime::Element NavigationLinkTo(Runtime::Element label, NavigationPath::Step step, std::string title = {});
template <class T>
    requires(!std::convertible_to<T, Runtime::Element>)
Runtime::Element NavigationLink(std::string title, T value) {
    NavigationPath path;
    path.Append(std::move(value));
    return NavigationLinkTo(Runtime::Spacer(), path.Steps().back(), std::move(title));
}
template <class T>
    requires(!std::convertible_to<T, Runtime::Element>)
Runtime::Element NavigationLink(Runtime::Element label, T value) {
    NavigationPath path;
    path.Append(std::move(value));
    return NavigationLinkTo(std::move(label), path.Steps().back());
}
Runtime::Element NavigationLink(std::string title, Runtime::Element destination);

// Where a link stands, told by the row it is in, and the row's insets around it.
enum class LinkPlace : std::uint8_t { Elsewhere, List, Form };
struct LinkRow {
    LinkPlace place = LinkPlace::Elsewhere;
    Runtime::EdgeInsets insets{};
    bool first = false, last = false;   // in a form's box, whose corners cut it
    bool operator==(const LinkRow&) const = default;
};
struct LinkRowKey {
    using Value = LinkRow;
    static Value DefaultValue() { return {}; }
};

// What the views of a tree say of the window's title bar: the title and the items their modifiers give, and how the innermost shown stack goes back,
// none while it is at its root.
struct NavigationBar {
    std::shared_ptr<const std::string> title;
    std::shared_ptr<const std::vector<WindowToolbarItem>> items;
    std::shared_ptr<const std::function<void()>> back;
    bool stack = false;
    bool operator==(const NavigationBar&) const = default;
};
NavigationBar NavigationBarOf(const Runtime::DrawList& list);

} // namespace Glassier::Components
