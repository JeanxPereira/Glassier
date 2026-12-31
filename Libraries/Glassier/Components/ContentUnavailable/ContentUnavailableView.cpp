#include <Glassier/Components/ContentUnavailableView.h>

#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Symbol/Name.h>

#include <limits>
#include <utility>
#include <vector>

namespace Glassier::Components {

// VStack(spacing: 3) { the label; VStack(spacing: 18) { the description } } in 20 on each side, no wider than 400, in all of the room. The label
// (0x19a6816cc) is VStack(spacing: 10) { the icon, system 36, tertiary; the title, bold }, title3 and primary; the description title3, secondary.
//@re D SwiftUI ResolvedContentUnavailableView.resolvedBody(iconHidden:)
Runtime::Element ContentUnavailableView::Resolved(bool iconHidden) const {
    using namespace Runtime;
    constexpr double kTitle3 = 15.0, kIcon = 36.0, kIconSpacing = 10.0, kSpacing = 3.0, kMargin = 20.0, kWidest = 400.0;
    const auto text = [](const std::string& of, bool bold, HierarchicalLevel level) {
        ControlOverlay look;
        look.text = of, look.pointSize = kTitle3, look.bold = bold;
        return LevelBlock(std::move(look), level, {.centered = true});
    };
    FlexFrameOptions widest, all;
    widest.maxWidth = kWidest;
    all.maxWidth = all.maxHeight = std::numeric_limits<double>::infinity();
    std::vector<Element> label;
    if (!iconHidden) label.push_back(LevelSymbol(symbol, kIcon, Symbol::MediumRegularScalars, HierarchicalLevel::Tertiary));
    label.push_back(text(title, true, HierarchicalLevel::Primary));
    return VStack({HorizontalAlignment::Center, kSpacing}, VStack({HorizontalAlignment::Center, kIconSpacing}, std::move(label)),
                  text(description, false, HierarchicalLevel::Secondary))
        .Padding(kMargin)
        .Frame(widest)
        .Frame(all);
}

// ViewThatFits(in: .vertical) { it all; ScrollView { it without the icon }.scrollBounceBehavior(.basedOnSize) }.
//@re D SwiftUI ResolvedContentUnavailableView.body.getter
Runtime::Element ContentUnavailableView::body() const {
    return Runtime::ViewThatFits({.horizontal = false}, std::vector<Runtime::Element>{Resolved(false), Runtime::Element(ScrollContainer{{}, Resolved(true)})});
}

//@re D SwiftUI static ContentUnavailableView<>.search.getter
ContentUnavailableView ContentUnavailableView::Search(const std::string& text) {
    return {"No Results for \xE2\x80\x9C" + text + "\xE2\x80\x9D", "magnifyingglass"_symbol, "Check the spelling or try a new search."};
}

} // namespace Glassier::Components
