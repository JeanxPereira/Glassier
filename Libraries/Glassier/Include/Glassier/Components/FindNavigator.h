#pragma once

#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// The find bar of a TextEditor, AppKit's NSTextFinder in its small size (Notes\AppKit\FindBar26B131.md). Control+F opens it over the text and Control+H with the
// row that replaces; what is typed is searched at once, every match shows through a veil over the text and the current one is on yellow. Return and Control+G go
// to the next one, with Shift to the one before; Escape or Done closes it and leaves the match selected.
//
//     TextEditor(notes).FindNavigator(finding)     // opened by the program too
//     TextEditor(notes).FindDisabled()             // no bar; .ReplaceDisabled() one without its Replace
//
// Open seams: FindBarSizes (the rows are as high as the small controls are here, 20, where the nib of the bar has 19 and 16), FindBarBanner (its material inside
// the scroll view's edge), FindBarSegments (the two arrows are a small control group's, where the nib has segments 16 wide), FindPatterns (Insert Pattern, the
// recent searches and Include Attachments of the magnifier's menu), FindPulse (how long the match takes to grow is one of two lengths, 0.12 s or 0.3, and what
// chooses is not read: 0.3 here), FindReturnInReplace (what Return does in the field that replaces: here the next match).
namespace Glassier::Components {

enum class FindMatching : std::uint8_t { Contains, StartsWith, FullWord };
struct FindOptions {
    bool ignoreCase = true;    // and the marks over letters
    bool wrapsAround = true;
    FindMatching matching = FindMatching::Contains;
    bool operator==(const FindOptions&) const = default;
};
using FindMatches = std::vector<std::pair<std::size_t, std::size_t>>;
// Where a text has another, in bytes from one to the other, no two of them over each other.
FindMatches FindIn(const std::string& text, const std::string& what, const FindOptions& options = {});

// What an editor keeps of its search.
struct FindModel {
    std::string what, with;
    FindOptions options;
    std::uint64_t pulses = 0;   // each time another match became the current one
    // The matches in a text, searched again when it or what is searched is another.
    const FindMatches& In(const std::string& text);

private:
    std::string text_, sought_;
    FindOptions by_;
    FindMatches matches_;
};

// FindNavigator's binding; null without one.
struct FindNavigatorKey {
    using Value = std::shared_ptr<const Runtime::Binding<bool>>;
    static Value DefaultValue() { return nullptr; }
};
struct FindDisabledKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
};
struct ReplaceDisabledKey {
    using Value = bool;
    static Value DefaultValue() { return false; }
};

} // namespace Glassier::Components
