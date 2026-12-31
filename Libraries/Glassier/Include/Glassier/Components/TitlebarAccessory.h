#pragma once

#include <Glassier/Runtime/Input.h>
#include <Glassier/Runtime/View.h>
#include <Glassier/Types.h>

#include <cstdint>

// The bar under a window's toolbar, NSTitlebarAccessoryViewController's with the layout attribute .bottom, and SwiftUI's search scopes, which are
// one (26B131). Notes: AppKit\TitlebarAccessory26B131.md, SwiftUI\SearchSuggestions26B131.md (section 6).
// Open seams: ScopesPresented (whether the scopes also wait for the search to be open is not read; they show at once), ScopesLatch (scopes that
// wait for the text go again when it is empty, the search's own end being told to nobody here).
namespace Glassier::Components {

// searchScopes(activation:): with the first the scopes show while there are any; with the second only once something has been typed, until
// the search is empty again.
enum class SearchScopeActivation : std::uint8_t { Automatic, OnTextEntry };

inline constexpr const char* TitlebarAccessoryKind = "TitlebarAccessory";

// `view` under such a bar; `soft` for one that is a platter of its own (NSScrollEdgeEffectStyle.soft), what scrolls behind it going softly.
Runtime::Element TitlebarBar(Runtime::Element view, Runtime::Element bar, bool shown, double height, bool soft);

// What tells the window that the view it lies behind is such a bar.
Runtime::Element TitlebarMark(bool soft);

// How far down the bars over a scroll view reach, `frame` its place and `origin` the list's root's; 0 without any. Soft where they all are.
struct TitlebarBars {
    double edge = 0.0;
    bool soft = true;
};
TitlebarBars TitlebarAccessoryEdge(Runtime::DrawSpan list, Point origin, const Rect& frame);

} // namespace Glassier::Components
