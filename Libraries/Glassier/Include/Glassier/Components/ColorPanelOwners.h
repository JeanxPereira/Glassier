#pragma once

#include <Glassier/Types.h>

#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <vector>

// Who the colour panel works for: NSColorWell's shared list of active wells over +[NSColorPanel sharedColorPanel]. A well that becomes active
// alone makes the others resign; one that joins them leaves them active, and each hears every colour the panel sets.
// Notes: AppKit\ColorWell26B131.md.
namespace Glassier::Components {

struct ColorPanelOwner {
    std::function<void(Color)> changed;    // each colour the panel sets, while it is being chosen too, on the panel's thread
    std::function<void()> resigned = {};   // it is no longer active: another took the panel or the panel closed
    bool opacity = true;                   // supportsAlpha: without it the panel shows no opacity and every colour is opaque
    bool front = true;                     // orderColorPanelOnActivate: the panel comes for it; without it one that is open works for it too
};

class ColorPanelOwners {
public:
    // `alone`: the others resign first. What it answers is the owner's until it resigns.
    std::uint64_t Add(ColorPanelOwner owner, bool alone);
    // It asked to be no longer active, and is not told that it resigned.
    void Remove(std::uint64_t owner);
    void Tell(Color color) const;
    void ResignAll();
    // Whether the panel shows its opacity: every owner takes one.
    bool Opacity() const;
    bool Has(std::uint64_t owner) const;

private:
    struct Entry {
        std::uint64_t id = 0;
        ColorPanelOwner owner;
    };
    // What the owners do is called with the mutex let go of: they may ask for the panel again.
    mutable std::mutex mutex_;
    std::vector<Entry> entries_;
    std::uint64_t last_ = 0;
};

// The process's panel as a view of the kit asks for it, from any thread. GlassierApp has it (ColorPanelWindow.cpp): a program that shows a
// ColorPicker links it, and no other brings the panel's files.
std::uint64_t ActivateColorPanel(Color color, ColorPanelOwner owner, bool alone, std::optional<Appearance> appearance);
// The panel shows the colour an active owner was given by its program.
void ShowInColorPanel(std::uint64_t owner, Color color);
void ResignColorPanel(std::uint64_t owner);

} // namespace Glassier::Components
