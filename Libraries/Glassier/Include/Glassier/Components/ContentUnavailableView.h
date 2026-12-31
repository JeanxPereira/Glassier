#pragma once

#include <Glassier/Runtime/View.h>

#include <string>

// SwiftUI's ContentUnavailableView under a compact horizontal size class on the Mac, as large as it is offered with its content in the middle.
// Notes: SwiftUICore\ContentUnavailableView26B131.md.
//
//   EmptySearchStrings   ContentUnavailableView.search's strings are looked up by key in a table that is not among the files we have (SwiftUI's
//                        lproj folders are empty): the English ones here are those Apple shows in its documentation.
// Not here: the regular size class and the actions. Where it is not high enough for it all, it scrolls without the icon.
namespace Glassier::Components {

struct ContentUnavailableView {
    std::string title, symbol, description;
    Runtime::Element body() const;
    Runtime::Element Resolved(bool iconHidden) const;
    // ContentUnavailableView.search, over the text searched for.
    static ContentUnavailableView Search(const std::string& text);
};

} // namespace Glassier::Components
