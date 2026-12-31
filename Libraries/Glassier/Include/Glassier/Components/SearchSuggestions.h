#pragma once

#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// searchSuggestions(_:) with searchCompletion(_:): what a search field offers under itself while it is typed in, on the menu's glass, the field
// keeping the keys. Notes: SwiftUI\SearchSuggestions26B131.md.
//
// The list comes with a character typed or with the down arrow, the pointer or the arrows choose a row, Return or a press takes it, and Escape
// sends the list away.
//
// Open seams: SuggestionsWindow (AppKit's list is a window of its own that may leave the window it is of; this one is in the window and cut at
// its edges), SuggestionsSelection (whether the chosen row has the accent while the field keeps the keys is not read: it has it here, as the
// combo box's), SuggestionsSections (a header's and a separator's metrics are not read: there are none).
namespace Glassier::Components {

struct SearchSuggestion {
    std::string completion;                // what the field's text becomes
    std::string title = {};                // the row's, the completion without one
    std::string symbol = {};
    std::function<void()> action = {};     // told once the text is the completion
};
struct SearchSuggestionsKey {
    using Value = std::shared_ptr<const std::vector<SearchSuggestion>>;
    static Value DefaultValue() { return nullptr; }
};

// Where the list's window is under its field: 7 wider on each side, 3 below, never narrower than 200 between.
struct SuggestionsPlace {
    double x = 0.0, y = 0.0, width = 0.0;
    double room = 0.0;   // how tall it may be
};
SuggestionsPlace PlaceSuggestions(const Rect& field, Size window);
// The row an arrow leaves chosen among `count`: no wrap, and up from nothing is nothing.
std::optional<std::size_t> NextSuggestion(std::optional<std::size_t> chosen, std::size_t count, bool down);

inline constexpr double SuggestionsCornerRadius = 12.0;

// The list's rows, for the field that shows them. `reached` is the row the keys went to, which is scrolled to.
Runtime::Element SuggestionRows(std::shared_ptr<const std::vector<SearchSuggestion>> items, Runtime::State<std::optional<std::size_t>> chosen, Runtime::State<std::optional<std::string>> reached,
                                std::function<void(std::size_t)> take);

} // namespace Glassier::Components
