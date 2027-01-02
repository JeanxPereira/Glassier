// Addresses are SwiftUI's.
#include <Glassier/Components/NavigationStack.h>

#include "Components/Phone/PhoneList.h"
#include "Components/Phone/PhoneNavigation.h"

#include <Glassier/Components/ActionButton.h>
#include <Glassier/Components/Button.h>
#include <Glassier/Components/GroupedForm.h>
#include <Glassier/Components/Idiom.h>
#include <Glassier/Components/PlainButton.h>
#include <Glassier/Components/PressInput.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/PushButton.h>
#include <Glassier/Components/Text.h>
#include <Glassier/Symbol/Name.h>
#include <GlassierWords/Strings.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace Glassier::Components {

using namespace GlassierWords;

namespace {

constexpr const char* TitleKind = "NavigationTitle";
constexpr const char* ItemsKind = "WindowToolbarItems";
constexpr const char* StackKind = "NavigationStack";

// A leaf without a size that says something to the window; an iPhone's page has a bar of its own, and its window hears nothing.
struct Told {
    const char* kind;
    std::shared_ptr<const void> what;
    //@own: see above
    Runtime::Element body() const {
        if (Runtime::Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone) return Runtime::HStack({}, std::vector<Runtime::Element>{});
        Runtime::LeafOptions leaf;
        leaf.kind = kind, leaf.payload = what;
        leaf.sizing = [](const Runtime::ProposedSize&) { return Size{}; };
        return Runtime::Leaf(std::move(leaf));
    }
};
//@own: see above
Runtime::Element Telling(const char* kind, std::shared_ptr<const void> what) { return Told{kind, std::move(what)}; }

// The pages one over the other in the middle; only the last is shown.
//@re D SwiftUI NavigationStackLayout
class PagesLayout final : public Runtime::LayoutSpec {
public:
    //@own: as large as the largest page
    Size SizeThatFits(const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        Size size;
        for (Runtime::LayoutChild* child : children) {
            const Size fits = child->SizeThatFits(proposal);
            size = {std::max(size.width, fits.width), std::max(size.height, fits.height)};
        }
        return size;
    }
    //@re D SwiftUI StackViewModifier.body(content:)
    std::vector<Runtime::Placement> Place(const Rect& bounds, const Runtime::ProposedSize& proposal, std::span<Runtime::LayoutChild* const> children, const Runtime::LayoutContext&) const override {
        std::vector<Runtime::Placement> placed;
        for (std::size_t i = 0; i < children.size(); ++i) {
            const Size size = children[i]->SizeThatFits(proposal);
            placed.push_back({{bounds.x + (bounds.width - size.width) * 0.5, bounds.y + (bounds.height - size.height) * 0.5, size.width, size.height}, proposal, i + 1 == children.size()});
        }
        return placed;
    }
};

//@own: a frame as wide as there is, and as high where asked
Runtime::FlexFrameOptions Whole(bool high) {
    Runtime::FlexFrameOptions frame;
    frame.maxWidth = std::numeric_limits<double>::infinity();
    if (high) frame.maxHeight = frame.maxWidth;
    return frame;
}

// A page of a sheet's stack, under a bar with the way back and the page's title where it has either.
struct SheetPage {
    Runtime::Element page;
    bool pushed = false;
    std::shared_ptr<const std::function<void()>> back;
    Runtime::State<std::string> title = std::string();

    //@re D SwiftUI StackSubstructure.Child.explicitNavBarValue.getter
    Runtime::Element body() const {
        using namespace Runtime;
        Element bar = pushed || !(*title).empty() ? Bar() : Element(Spacer(0.0)).Frame({.height = 0.0});
        return Element(page).OnPreferenceChange<TitleKey>([title = title](const std::string& now) { title = now; }).Frame(Whole(true))
            .SafeAreaInset(Edge::Top, HorizontalAlignment::Center, std::move(bar), 0.0);
    }
    // The button keeps its room on the root page.
    //@re D SwiftUI NavigationBar.body.getter
    Runtime::Element Bar() const {
        using namespace Runtime;
        FlexFrameOptions wide = Whole(false);
        wide.alignment = Alignment::Leading();
        return HStack({.alignment = VerticalAlignment::FirstTextBaseline, .spacing = 8.0}, BackButton(), Text(*title).Font(Font::Headline()).FontWeight(FontWeight::Bold).LineLimit(1))
            .Padding(EdgeInsets{0.0, 10.0, 0.0, 10.0}).Frame(wide);
    }
    //@re D SwiftUI SheetToolbarBackButton.body.getter
    Runtime::Element BackButton() const {
        return ActionButton("", "chevron.backward"_symbol, [back = back] { if (back) (*back)(); })
            .ButtonBorderShape(ButtonBorderShape::Circle()).ControlSize(ControlSize::ExtraLarge)
            .Accessibility({.label = "Back"_localized, .role = Runtime::AccessibilityRole::Button, .hidden = !pushed, .enabled = pushed})
            .Padding(Runtime::EdgeInsets{8.0, 0.0, 6.0, 0.0}).Disabled(!pushed).Opacity(pushed ? 1.0 : 0.0);
    }
};

// What a stack keeps: what its path last was, and what each page is known by, which stays while its step does.
struct StackKept {
    std::vector<NavigationPath::Step> steps;
    std::vector<std::uint64_t> ids;
    std::uint64_t next = 1;
    std::size_t shown = 0;   // how many pages were pushed
    std::optional<Runtime::Binding<NavigationPath>> path;
    std::shared_ptr<const Navigation> navigation;
    std::shared_ptr<const std::function<void()>> back;
    std::shared_ptr<PhoneStackState> phone;   // on an iPhone
};

// The body of a stack, with what it keeps.
struct StackView {
    Runtime::Element root;
    std::optional<Runtime::Binding<NavigationPath>> path;
    std::vector<NavigationDestination> destinations;
    Runtime::State<NavigationPath> own = NavigationPath();
    Runtime::State<std::shared_ptr<StackKept>> state = std::make_shared<StackKept>();
    Runtime::State<double> swiped = 0.0;   // how far a finger has the top page, a part of the width
    Runtime::State<int> tick = 0;

    //@own: a step's page: its own view, or its type's destination
    Runtime::Element PageOf(const NavigationPath::Step& step) const {
        if (step.view) return *step.view;
        const auto found = std::ranges::find(destinations, step.type, &NavigationDestination::type);
        return found == destinations.end() ? Runtime::Spacer(0.0) : found->page(step.value.get());
    }

    //@re D SwiftUI NavigationStackChildren.body.getter
    Runtime::Element body() const {
        using namespace Runtime;
        StackKept& kept = **state;
        const bool sheet = Env<InSheetKey>(), phone = !sheet && Env<InterfaceIdiomKey>() == InterfaceIdiom::Phone;
        if (phone != (kept.phone != nullptr)) kept.phone = phone ? std::make_shared<PhoneStackState>() : nullptr;
        kept.path = path ? *path : Binding<NavigationPath>(own);
        if (!kept.navigation) {
            // The binding of the last description is the one written.
            const std::weak_ptr<StackKept> there = *state;
            const auto change = [there](auto with) {
                const std::shared_ptr<StackKept> stack = there.lock();
                if (!stack) return;
                NavigationPath now = stack->path->Get();
                with(now);
                // A page of an iPhone's slides over the other by itself.
                if (stack->phone) Runtime::WithAnimation(Runtime::Animation::Spring(0.3, 1.0), [&] { stack->path->Set(std::move(now)); });
                else stack->path->Set(std::move(now));
            };
            const auto pop = [change] { change([](NavigationPath& now) { now.RemoveLast(); }); };
            kept.navigation = std::make_shared<const Navigation>(Navigation{[change](NavigationPath::Step step) { change([&](NavigationPath& now) { now.Append(std::move(step)); }); }, pop});
            kept.back = std::make_shared<const std::function<void()>>(pop);
        }
        const std::vector<NavigationPath::Step> steps = kept.path->Get().Steps();
        for (std::size_t i = 0; i < steps.size(); ++i) {
            if (i < kept.steps.size() && steps[i].Same(kept.steps[i])) continue;
            kept.ids.resize(i);   // what is over another page is another too
            kept.steps.resize(i, {});
            for (std::size_t k = i; k < steps.size(); ++k) kept.ids.push_back(kept.next++);
            break;
        }
        if (phone && kept.shown != steps.size()) kept.phone->moving = true, kept.phone->until.reset();
        kept.steps = steps, kept.ids.resize(steps.size()), kept.shown = steps.size();
        if (phone) {
            kept.phone->back = kept.navigation->pop;
            std::vector<Element> pages = {root};
            std::vector<std::string> names = {"root"};
            for (std::size_t i = 0; i < steps.size(); ++i) pages.push_back(PageOf(steps[i]).Id({})), names.push_back(std::to_string(kept.ids[i]));
            return PhonePages(kept.phone, std::move(pages), std::move(names), swiped, tick).Environment<NavigationKey>(kept.navigation);
        }

        const auto paged = [&](Element page, bool pushed) { return sheet ? Element(SheetPage{std::move(page), pushed, kept.back}) : page; };
        std::vector<Element> pages = {paged(root, false).ZIndex(0.0).Id("root")};
        for (std::size_t i = 0; i < steps.size(); ++i)
            pages.push_back(paged(PageOf(steps[i]).Id({}), true).Frame(Whole(true)).Transition(Transition::Move(Edge::Trailing)).ZIndex(static_cast<double>(i + 1)).Id(std::to_string(kept.ids[i])));
        return CustomLayout(std::make_shared<PagesLayout>(), std::move(pages))
            .Background(Telling(StackKind, steps.empty() ? nullptr : kept.back))
            .Environment<NavigationKey>(kept.navigation);
    }
};

// What a form's row is on while it is pressed, cut as the box is.
//@re D SwiftUI static Color.emphasizedGroupBackground
Runtime::Element PressedRow(bool pressed, const LinkRow& row, Appearance appearance) {
    const Color color = appearance == Appearance::Dark ? Color{1.0f, 1.0f, 1.0f, 0.05f} : Color{0.0f, 0.0f, 0.0f, 0.03f};
    return Shape(ShapeKind::RoundedRectangle, color, GroupedFormBoxCorner)
        .Padding(Runtime::EdgeInsets{row.first ? 0.0 : -GroupedFormBoxCorner, 0.0, row.last ? 0.0 : -GroupedFormBoxCorner, 0.0})
        .Clipped().Opacity(pressed ? 1.0 : 0.0);
}

// A link by the place it stands in.
struct LinkView {
    Runtime::Element label;
    NavigationPath::Step step;
    std::string title;
    Runtime::State<bool> pressed = false;

    //@re D SwiftUI NavigationLinkButtonStyle.makeBody(configuration:)
    Runtime::Element body() const {
        using namespace Runtime;
        const std::shared_ptr<const Navigation> navigation = Env<NavigationKey>();
        const bool enabled = Env<IsEnabledKey>() && navigation != nullptr;
        const LinkRow row = Env<LinkRowKey>();
        const auto go = [navigation, step = step] {
            if (navigation) navigation->push(step);
        };
        // An iPhone's row is pressed itself.
        if (const std::shared_ptr<PhoneRowLink> phone = Env<PhoneRowKey>()) {
            phone->go = enabled ? std::function<void()>(go) : nullptr;
            FlexFrameOptions wide;
            wide.maxWidth = std::numeric_limits<double>::infinity(), wide.alignment = Alignment::Leading();
            const double points = TextStyleSize(TextStyle::Body, InterfaceIdiom::Phone, Env<DynamicTypeSizeKey>());
            return HStack({.spacing = 8.0}, (title.empty() ? Element(label) : Text(title)).Environment<IsEnabledKey>(true).Opacity(enabled ? 1.0 : 0.5).Frame(wide),
                          LevelSymbol("chevron.forward"_symbol, points, Symbol::SmallSemiboldScalars, HierarchicalLevel::Tertiary))
                .Accessibility({.role = AccessibilityRole::Button, .enabled = enabled});
        }
        if (row.place == LinkPlace::Elsewhere) return title.empty() ? PlainButton(label, go).Disabled(!enabled) : PushButton(title, go).Disabled(!enabled);
        // The label is told it is enabled: a Text would halve itself again.
        Element shown = (title.empty() ? Element(label) : Text(title)).Environment<IsEnabledKey>(true).Opacity(enabled ? 1.0 : 0.5);
        if (row.place == LinkPlace::Form)
            shown = HStack({}, std::move(shown), Spacer(), LevelSymbol("chevron.forward"_symbol, 13.0, Symbol::SmallSemiboldScalars, enabled ? HierarchicalLevel::Tertiary : HierarchicalLevel::Quaternary));
        FlexFrameOptions wide;
        wide.maxWidth = std::numeric_limits<double>::infinity(), wide.alignment = Alignment::Leading();
        const EdgeInsets& in = row.insets;
        const EdgeInsets out{-in.top, -in.leading, -in.bottom, -in.trailing};
        if (row.place == LinkPlace::Form)   // GroupedFormFullRowButtonStyle: all of the row is the button
            return std::move(shown).Frame(wide).Padding(in).Background(PressedRow(*pressed, row, Env<AppearanceKey>()))
                .Overlay(Area(std::make_shared<PressInput>(pressed, go, enabled, InputHandler::FocusShape{}))).Padding(out)
                .Accessibility({.role = AccessibilityRole::Button, .enabled = enabled});
        return std::move(shown).Frame(wide).Padding(in).ContentShape().OnTapGesture([go, enabled] {
            if (enabled) go();
        }).Padding(out).Accessibility({.role = AccessibilityRole::Button, .enabled = enabled});
    }
};

} // namespace

//@own: a view pushed as it is
void NavigationPath::Append(Runtime::Element view) {
    Step step;
    step.type = typeid(Runtime::Element), step.value = view.Model(), step.view = std::move(view);
    steps_.push_back(std::move(step));
}

//@own: the stack with what it keeps
Runtime::Element NavigationStack::body() const { return StackView{root, path, destinations}; }

//@own: a link's view
Runtime::Element NavigationLinkTo(Runtime::Element label, NavigationPath::Step step, std::string title) { return LinkView{std::move(label), std::move(step), std::move(title)}; }
//@re D SwiftUI NavigationLink<>.init(_:destination:)
Runtime::Element NavigationLink(std::string title, Runtime::Element destination) {
    NavigationPath path;
    path.Append(std::move(destination));
    return NavigationLinkTo(Runtime::Spacer(), path.Steps().back(), std::move(title));
}

// What a page that is leaving says is no longer so.
//@own: the last of each in the list
NavigationBar NavigationBarOf(const Runtime::DrawList& list) {
    NavigationBar bar;
    for (const Runtime::DrawItem& item : list) {
        if (item.leaving) continue;
        if (item.kind == TitleKind) bar.title = std::static_pointer_cast<const std::string>(item.payload);
        else if (item.kind == ItemsKind) bar.items = std::static_pointer_cast<const std::vector<WindowToolbarItem>>(item.payload);
        else if (item.kind == StackKind) {
            bar.stack = true;
            if (item.payload) bar.back = std::static_pointer_cast<const std::function<void()>>(item.payload);
        }
    }
    return bar;
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.navigationTitle(_:)
Element Element::NavigationTitle(std::string title) && {
    return std::move(*this).Preference<Components::TitleKey>(title).Background(Components::Telling(Components::TitleKind, std::make_shared<const std::string>(std::move(title))));
}
//@re D SwiftUI View.toolbar(content:)
Element Element::WindowToolbar(std::vector<Components::WindowToolbarItem> items) && {
    const auto told = std::make_shared<const std::vector<Components::WindowToolbarItem>>(std::move(items));
    return std::move(*this).Preference<Components::BarItemsKey>(told).Background(Components::Telling(Components::ItemsKind, told));
}
//@re D SwiftUI View.navigationBarTitleDisplayMode(_:)
Element Element::NavigationBarTitleDisplayMode(Components::TitleDisplayMode mode) && { return std::move(*this).Preference<Components::TitleModeKey>(mode); }

} // namespace Glassier::Runtime
