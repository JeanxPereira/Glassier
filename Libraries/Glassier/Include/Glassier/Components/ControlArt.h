#pragma once

#include <Glassier/Types.h>

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

// What some controls draw of the system's appearance catalogs (Aqua.car, DarkAqua.car, Assets.car): colours and bitmaps. A HostingView hands it to its
// content through the environment, so a program never loads any of it.
namespace Glassier::Components {

struct DatePickerLook;
struct LevelIndicatorArt;
struct SpinnerArt;
struct TableLook;
struct TabPaneArt;

class ControlArt {
public:
    explicit ControlArt(std::filesystem::path resources);
    ~ControlArt();
    // The one of an assets root, kept for the process.
    static std::shared_ptr<const ControlArt> Of(const std::filesystem::path& resources);

    const std::filesystem::path& Resources() const;
    // Each is read when a control first asks for it, from any thread; null, the reason told once on stderr, when it cannot be.
    std::shared_ptr<const TabPaneArt> TabPane() const;
    std::shared_ptr<const SpinnerArt> Spinner() const;
    std::shared_ptr<const LevelIndicatorArt> Levels() const;
    std::shared_ptr<const TableLook> Table(Appearance appearance) const;
    std::shared_ptr<const DatePickerLook> DatePicker(Appearance appearance) const;
    // A colour the catalogs name for the system ("linkColor", "systemRedColor"); none when they do not.
    std::optional<Color> SystemColor(std::string_view name, Appearance appearance) const;
    // A template picture of the appearance's catalog in white, at one or two pixels to a point, to be multiplied by a colour; null when it has none.
    std::shared_ptr<const Image> Template(const std::string& facet, int scale) const;
    // An image well's frame, at one or two pixels to a point.
    std::shared_ptr<const Image> ImageWell(Appearance appearance, bool enabled, int scale) const;

private:
    struct Read;
    std::unique_ptr<Read> read_;
};

struct ControlArtKey {
    using Value = std::shared_ptr<const ControlArt>;
    static Value DefaultValue() { return nullptr; }
};

} // namespace Glassier::Components
