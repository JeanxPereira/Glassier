#pragma once

#include <Glassier/Types.h>

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// A colour list (.clr) as macOS 27.2.1 keeps it (Notes\AppKit\ColorPickerPalettes26B131.md): a bundle folder <Name>.clr holding the
// file <Name>.clr, a binary property list made by NSKeyedArchiver whose root holds NSKeys (the colours' names, in order) and NSColors.
namespace Glassier::Asset {

struct NamedColor {
    std::string name;
    // The colour in sRGB, straight; none for a catalog colour (NSColorSpace 6), which names a system colour.
    std::optional<Color> color;
    std::string catalog, catalogColor;   // NSCatalogName and NSColorName of a catalog colour
};

struct ColorList {
    std::string name;
    std::vector<NamedColor> colors;
};

// The list of the bundle `clr` (…/Colors/Crayons.clr); none and *error when it cannot be read.
std::optional<ColorList> ReadColorList(const std::filesystem::path& clr, std::string* error);

} // namespace Glassier::Asset
