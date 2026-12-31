#pragma once

#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <set>
#include <optional>
#include <string>
#include <vector>

// NSBrowser of macOS 27.2.1 (26B131): what is in what, a column for each level (Notes\AppKit\Browser26B131.md). The rows of a column are a List's.
//
// Two clicks on a divider make the column before it as wide as its rows are. With Option held a divider sizes every column: a drag makes them
// equal, two clicks fit each to its own rows, and with Shift too all to the widest.
// Open seams: BrowserAutoWidth (columns that share the browser's width).
namespace Glassier::Components {

struct BrowserItem {
    std::string id;
    std::string title;
    std::string symbol = {};                                    // before the title, a system symbol
    std::function<std::vector<BrowserItem>()> children = {};    // none for one that opens no column; asked for while it is chosen
};

struct ColumnBrowserOptions {
    std::string title = {};             // over the first column; the others have the title of what they are in
    bool titled = true;                 // the row of titles
    double columnWidth = 100.0;         // at first; the person drags the dividers
    double minimumColumnWidth = 100.0;
    std::function<void(const std::vector<std::string>& path)> activate = {};   // a double click on a row
    // Several rows of a column chosen at once: all those chosen in the last column with any. More than one open no column, and the path then ends
    // before them; one is the path's last.
    std::optional<Runtime::Binding<std::set<std::string>>> selection = {};
};

// `path` has the ids of the rows chosen, one for each column from the first on. Right goes into the row chosen and Left back out.
Runtime::Element ColumnBrowser(std::vector<BrowserItem> items, Runtime::Binding<std::vector<std::string>> path, ColumnBrowserOptions options = {});

// Where a key takes the path from a column: the path, and the column that has the focus then. Right on what opens no column goes to the row
// after it.
struct BrowserPlace {
    std::vector<std::string> path;
    std::size_t column = 0;
    bool operator==(const BrowserPlace&) const = default;
};
BrowserPlace BrowserForward(const std::vector<BrowserItem>& items, BrowserPlace from);
BrowserPlace BrowserBackward(BrowserPlace from);

} // namespace Glassier::Components
