#pragma once

#include <Glassier/Runtime/AnimatedValue.h>
#include <Glassier/Runtime/Gesture.h>
#include <Glassier/Runtime/View.h>

#include <functional>
#include <optional>
#include <vector>

// UIPageControl, a dot for each page, and the pages one beside another that it counts (Notes: UIKit\PageControl24B156.md). Its colours are for what lies under
// it to show: white dots, over a picture or a colour, or over the control's own platter.
//
// Open seams: PageControlMaterial (the platter is the Mac's thin material, not iOS's), PageControlJog (a finger held past an end does not go on page by page),
// PagedTabDots (how far over the bottom SwiftUI puts the dots is not read: here on the edge).
namespace Glassier::Components {

// UIPageControl.BackgroundStyle: the platter under the dots while a finger is on them, always, or never.
enum class PageControlBackground : std::uint8_t { Automatic, Prominent, Minimal };

// How the dots lie when there is no room for them all: a window of them goes with the page, and those at its ends are smaller.
struct PageDots {
    int count = 0;
    double dot = 0.0;     // a dot's size
    double width = 0.0;   // the control's
    int Visible() const;
    // The first dot shown, from where it was, for a page that may be between two.
    double Start(double from, double page) const;
    // How large a dot is drawn, 0 to 1.
    double Scale(int page, double start) const;
    double Center(double page, double start) const;
    // The page at a place, its fraction how far across it.
    double PageAt(double x, double start) const;
};

// A control under a finger or a pointer.
class PageControlModel {
public:
    // `precise`: a press goes to the dot under it, as a pointer's does; a finger's goes one page on or back.
    void Down(double x, const PageDots& dots, int page, bool precise, double time);
    // The page to go to.
    std::optional<int> Move(double x, double time);
    std::optional<int> Up();
    void Cancel() { held_ = scrubbing_ = false; }
    // The press has lasted long enough to scrub at `now`; when to ask again.
    std::optional<double> Due(double now);
    bool Scrubbing() const { return scrubbing_; }

    double start = 0.0;   // the first dot shown
    Runtime::AnimatedValue shown{0.0};
    bool laid = false;

private:
    int Clamped(double page) const;
    PageDots dots_;
    bool held_ = false, scrubbing_ = false, past_ = false, precise_ = false;
    int page_ = 0;
    double from_ = 0.0, x_ = 0.0, offset_ = 0.0, time_ = 0.0, lastTap_ = -1.0, lastTapX_ = 0.0;
    int lastWay_ = 0;
    std::optional<double> since_;
    Runtime::VelocitySampler velocity_;
};

Runtime::Element PageControl(int pages, int current, std::function<void(int)> action, PageControlBackground background = PageControlBackground::Automatic);
//@own: the binding's value and its write
inline Runtime::Element PageControl(int pages, Runtime::Binding<int> current, PageControlBackground background = PageControlBackground::Automatic) {
    return PageControl(pages, *current, current.Setter(), background);
}

// PageTabViewStyle.IndexDisplayMode: the dots when there is more than one page, always, or never.
enum class PageIndexDisplay : std::uint8_t { Automatic, Always, Never };

// TabView(selection:) in the style .page: one page fills the room, and a scroll across brings the next.
Runtime::Element PagedTabView(std::vector<Runtime::Element> pages, Runtime::Binding<int> selection, PageIndexDisplay index = PageIndexDisplay::Automatic,
                              PageControlBackground background = PageControlBackground::Automatic);

} // namespace Glassier::Components
