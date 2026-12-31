#include <Glassier/Components/SearchSuggestions.h>

#include <Glassier/Components/Button.h>
#include <Glassier/Components/ColorPalettes.h>
#include <Glassier/Components/ComboList.h>
#include <Glassier/Components/Label.h>
#include <Glassier/Components/Primitives.h>
#include <Glassier/Components/ScrollContainer.h>
#include <Glassier/Components/Text.h>

#include <algorithm>
#include <limits>
#include <utility>

namespace Glassier::Components {

namespace {

// The table's effective style 6, and the height SwiftUI's list gives a row that asks for none.
constexpr double kRowHeight = 28.0, kRowPadding = 9.0, kEnds = 5.0, kRowInset = 5.0, kSelectionRadius = 8.0;
constexpr double kWhole = std::numeric_limits<double>::infinity();

} // namespace

// What is under the field of the window, one point short of its edge.
//@re D SwiftUI sub_19B5C44FC
SuggestionsPlace PlaceSuggestions(const Rect& field, Size window) {
    SuggestionsPlace place;
    place.width = std::min(std::max(field.width, 200.0) + 14.0, window.width);
    place.x = std::clamp(field.x - 7.0, 0.0, window.width - place.width);
    place.y = field.y + field.height + 3.0;
    place.room = std::max(0.0, window.height - place.y - 1.0);
    return place;
}

//@re D SwiftUI sub_19B5C4434
std::optional<std::size_t> NextSuggestion(std::optional<std::size_t> chosen, std::size_t count, bool down) {
    if (count == 0 || (!chosen && !down)) return std::nullopt;
    if (!chosen) return 0;
    return down ? std::min(*chosen + 1, count - 1) : *chosen == 0 ? 0 : *chosen - 1;
}

//@own: the rows of the list, as tall as they are or as the room is
Runtime::Element SuggestionRows(std::shared_ptr<const std::vector<SearchSuggestion>> items, Runtime::State<std::optional<std::size_t>> chosen, Runtime::State<std::optional<std::string>> reached,
                                std::function<void(std::size_t)> take) {
    std::vector<Runtime::Element> rows;
    for (std::size_t i = 0; i < items->size(); ++i) {
        const SearchSuggestion& item = (*items)[i];
        const std::string& title = item.title.empty() ? item.completion : item.title;
        const bool selected = *chosen == i;
        const Appearance appearance = Runtime::Env<AppearanceKey>();
        const Color accent = AccentColor(appearance);
        Runtime::Element row = item.symbol.empty() ? Text(title).LineLimit(1) : Label(title, item.symbol);
        if (selected) row = std::move(row).ForegroundStyle(ComboRowTextColor(appearance, true));
        row = std::move(row).Padding(Runtime::EdgeInsets{0.0, kRowPadding, 0.0, kRowPadding}).Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .minHeight = kRowHeight, .maxHeight = kRowHeight, .alignment = Runtime::Alignment::Leading()});
        if (selected) row = std::move(row).Background(Shape(ShapeKind::RoundedRectangle, AlternateSelectedControlColor(accent, appearance), kSelectionRadius));
        rows.push_back(std::move(row)
                           .Overlay(TapArea([take, i] { take(i); }, {}, [chosen, i](bool over) {
                               if (over && *chosen != i) chosen = std::optional<std::size_t>(i);
                               else if (!over && *chosen == i) chosen = std::optional<std::size_t>();
                           }))
                           .AccessibilityElement()
                           .AccessibilityLabel(title)
                           .Id(std::to_string(i)));
    }
    const double height = kRowHeight * static_cast<double>(items->size()) + 2.0 * kEnds;
    Runtime::Element list = Runtime::VStack({Runtime::HorizontalAlignment::Leading, 0.0}, std::move(rows)).ScrollTargetLayout().Padding(Runtime::EdgeInsets{kEnds, kRowInset, kEnds, kRowInset});
    return Runtime::Element(ScrollContainer{{}, std::move(list)})
        .ScrollPosition(reached)
        .ScrollBounceBehavior(Runtime::ScrollBounceBehavior::BasedOnSize)
        .Frame(Runtime::FlexFrameOptions{.maxWidth = kWhole, .maxHeight = height});
}

} // namespace Glassier::Components

namespace Glassier::Runtime {

//@re D SwiftUI View.searchSuggestions(_:)
Element Element::SearchSuggestions(std::vector<Components::SearchSuggestion> suggestions) && {
    return std::move(*this).Environment<Components::SearchSuggestionsKey>(std::make_shared<const std::vector<Components::SearchSuggestion>>(std::move(suggestions)));
}

} // namespace Glassier::Runtime
