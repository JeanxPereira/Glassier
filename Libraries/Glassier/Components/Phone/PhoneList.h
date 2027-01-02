#pragma once

#include <Glassier/Components/List.h>
#include <Glassier/Runtime/View.h>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

// A List where the environment's idiom is Phone: UICollectionView's list of iOS 26 (Notes: UIKit\List24B156.md).
//
// Seams: PhoneRowDeselect (a pressed row's ground goes at once as the finger leaves),
// PhoneReorderLift (the shadow and the blur of a row that is moved), PhoneReorderScroll (the list does not scroll as a row is held at its end),
// PhonePinnedHeader (a plain list's floating header is on the list's ground, not on a scroll pocket), PhoneOutline (an outline has the Mac's rows).
namespace Glassier::Components {

Runtime::Element PhoneList(std::shared_ptr<const std::vector<Runtime::LazySection>> sections, std::function<std::string(std::size_t section, std::size_t row)> id, ListOptions options);

// What a link tells the row it is the content of: the row is pressed, not the link.
struct PhoneRowLink {
    std::function<void()> go;
};
struct PhoneRowKey {
    using Value = std::shared_ptr<PhoneRowLink>;
    static Value DefaultValue() { return nullptr; }
};
// The ground of the list a page is made of, for the bar over it.
struct PhoneGroundKey {
    using Value = std::optional<Color>;
    static Value DefaultValue() { return std::nullopt; }
    static void Reduce(Value& value, const Value& next) {
        if (next) value = next;
    }
};

// A row on its way to another place of its section.
struct PhoneRowMove {
    std::size_t section = 0, from = 0, to = 0;
    double pressed = 0.0;                // where the finger came down, in the rows' coordinates
    double start = 0.0, length = 0.0;    // where the row was
    double by = 0.0;
    bool operator==(const PhoneRowMove&) const = default;
    // Where a row of the section stands meanwhile.
    std::size_t PlaceOf(std::size_t row) const;
    // How far a row that is not the one moved stands from its own place.
    double ShiftOf(std::size_t row) const;
};
// The move with the finger at a height: the row goes before or after the one its middle is on.
PhoneRowMove MovedTo(PhoneRowMove move, double y, std::span<const Runtime::LazyRowPlace> rows);

// The titles an index shows in a height: all of them, or some with a dot for those between.
std::vector<std::string> IndexTitles(const std::vector<std::string>& titles, double height, double line);
// The title at a height of what shows of an index, none outside of it.
std::optional<std::size_t> IndexTitleAt(double y, double top, double height, std::size_t count);

} // namespace Glassier::Components
