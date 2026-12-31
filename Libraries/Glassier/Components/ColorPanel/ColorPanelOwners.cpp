#include <Glassier/Components/ColorPanelOwners.h>

#include <algorithm>
#include <utility>

namespace Glassier::Components {

//@re D AppKit -[NSColorWell activate:]
std::uint64_t ColorPanelOwners::Add(ColorPanelOwner owner, bool alone) {
    std::vector<Entry> gone;
    std::uint64_t id = 0;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        if (alone) gone.swap(entries_);
        entries_.push_back({id = ++last_, std::move(owner)});
    }
    for (const Entry& entry : gone)
        if (entry.owner.resigned) entry.owner.resigned();
    return id;
}

//@re D AppKit -[NSColorWell deactivate]
void ColorPanelOwners::Remove(std::uint64_t owner) {
    std::vector<Entry> gone;   // let go of after the mutex
    const std::lock_guard<std::mutex> lock(mutex_);
    const auto at = std::ranges::find(entries_, owner, &Entry::id);
    if (at == entries_.end()) return;
    gone.push_back(std::move(*at));
    entries_.erase(at);
}

//@re D AppKit +[NSColorWell colorPanelColorChanged:]
void ColorPanelOwners::Tell(Color color) const {
    std::vector<Entry> entries;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        entries = entries_;
    }
    for (const Entry& entry : entries)
        if (entry.owner.changed) entry.owner.changed(entry.owner.opacity ? color : Color{color.r, color.g, color.b, 1.0f});
}

//@re D AppKit -[NSColorWell windowWillClose:]
void ColorPanelOwners::ResignAll() {
    std::vector<Entry> gone;
    {
        const std::lock_guard<std::mutex> lock(mutex_);
        gone.swap(entries_);
    }
    for (const Entry& entry : gone)
        if (entry.owner.resigned) entry.owner.resigned();
}

//@re D AppKit -[NSColorWell _updateSharedPanelShowsAlpha]
bool ColorPanelOwners::Opacity() const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return std::ranges::all_of(entries_, [](const Entry& entry) { return entry.owner.opacity; });
}

//@own: whether the owner is still active
bool ColorPanelOwners::Has(std::uint64_t owner) const {
    const std::lock_guard<std::mutex> lock(mutex_);
    return std::ranges::contains(entries_, owner, &Entry::id);
}

} // namespace Glassier::Components
