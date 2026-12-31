#include <Glassier/Components/TitlebarAccessory.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/PushButton.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <utility>

namespace Glassier::Components {

namespace {

constexpr double kWhole = std::numeric_limits<double>::infinity();
constexpr double kHideTime = 0.25;
constexpr double kScopeSpacing = 2.0, kScopesAcross = 8.0, kScopesDown = 5.0;

struct AccessoryBar {
    Runtime::Element view, content;
    bool shown = true;
    double height = 36.0;
    bool soft = false;

    //@re D AppKit -[NSTitlebarAccessoryViewController _startAnimatingPlacement:]
    Runtime::Element body() const {
        // What the bar holds stays where it is as the bar closes over it, and goes when it is closed.
        std::vector<Runtime::Element> held;
        if (shown)
            held.push_back(Runtime::Element(content)
                               .Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .alignment = Runtime::Alignment::Leading()})
                               .Frame(std::nullopt, height)
                               .Transition(Runtime::Transition::Offset(0.0, 0.0))
                               .Id("bar"));
        Runtime::Element bar = Runtime::ZStack(Runtime::Alignment::TopLeading(), std::move(held))
                                   .Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .alignment = Runtime::Alignment::TopLeading()})
                                   .Frame(std::nullopt, shown ? height : 0.0, Runtime::Alignment::Top())
                                   .Clipped()
                                   .Background(TitlebarMark(soft));
        return Runtime::Element(view).SafeAreaBar(true, std::move(bar), Runtime::HorizontalAlignment::Leading, 0.0).Animation(Runtime::Animation::EaseOut(kHideTime), shown);
    }
};

struct ScopedView {
    Runtime::Element content;
    std::vector<std::string> titles;
    Runtime::Binding<int> chosen;
    SearchScopeActivation activation = SearchScopeActivation::Automatic;
    std::optional<Runtime::Binding<std::string>> text = {};

    // The scopes are a picker whose options are toggles; the one that is on stays on when it is pressed.
    //@re D SwiftUI sub_19B9D43CC
    Runtime::Element body() const {
        std::vector<Runtime::Element> scopes;
        for (std::size_t i = 0; i < titles.size(); ++i) {
            const int own = static_cast<int>(i);
            scopes.push_back(ToggleButton(titles[i], Runtime::Binding<bool>([chosen = chosen, own] { return chosen.Get() == own; }, [chosen = chosen, own](bool) { chosen.Set(own); })));
        }
        const bool waits = activation == SearchScopeActivation::OnTextEntry && (!text || text->Get().empty());
        Runtime::Element bar = Runtime::HStack(Runtime::HStackOptions{Runtime::VerticalAlignment::Center, kScopeSpacing}, std::move(scopes))
                                   .ButtonStyle(ButtonStyle::AccessoryBar())
                                   .Padding(Runtime::EdgeInsets{kScopesDown, kScopesAcross, kScopesDown, kScopesAcross});
        return Runtime::Element(content).TitlebarAccessory(std::move(bar), !titles.empty() && !waits);
    }
};

} // namespace

//@own: the lowest edge among the bars that lie over the view's top
TitlebarBars TitlebarAccessoryEdge(Runtime::DrawSpan list, Point origin, const Rect& frame) {
    TitlebarBars bars;
    for (const Runtime::DrawItem& item : list) {
        if (item.kind != TitlebarAccessoryKind || item.leaving || item.frame.height <= 0.0) continue;
        const double x = origin.x + item.frame.x, y = origin.y + item.frame.y;
        if (x < frame.x + frame.width && x + item.frame.width > frame.x && y >= frame.y)
            bars.edge = std::max(bars.edge, y + item.frame.height), bars.soft = bars.soft && *static_cast<const bool*>(item.payload.get());
    }
    return bars;
}

//@own: a leaf that draws nothing, as large as the bar
Runtime::Element TitlebarMark(bool soft) {
    Runtime::LeafOptions mark;
    mark.kind = TitlebarAccessoryKind;
    mark.payload = std::make_shared<const bool>(soft);
    mark.sizing = [](const Runtime::ProposedSize& p) { return Size{p.width.value_or(0.0), p.height.value_or(0.0)}; };
    return Runtime::Leaf(std::move(mark));
}

//@own: see the header
Runtime::Element TitlebarBar(Runtime::Element view, Runtime::Element bar, bool shown, double height, bool soft) {
    return AccessoryBar{std::move(view), std::move(bar), shown, height, soft};
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@own: a safe area bar on top, no space between it and the view
Element Element::TitlebarAccessory(Element content, bool shown, double height) && {
    Element own = std::move(*this);
    return Element(Components::TitlebarBar(own, std::move(content), shown, height, false)).Carrying(own);
}

//@re D SwiftUI sub_19A860D58
Element Element::SearchScopes(std::vector<std::string> titles, Binding<int> chosen) && {
    Element own = std::move(*this);
    return Element(Components::ScopedView{own, std::move(titles), std::move(chosen)}).Carrying(own);
}

//@re D SwiftUI sub_19AD36F5C
Element Element::SearchScopes(std::vector<std::string> titles, Binding<int> chosen, Components::SearchScopeActivation activation, Binding<std::string> text) && {
    Element own = std::move(*this);
    return Element(Components::ScopedView{own, std::move(titles), std::move(chosen), activation, std::move(text)}).Carrying(own);
}

} // namespace Glassier::Runtime
