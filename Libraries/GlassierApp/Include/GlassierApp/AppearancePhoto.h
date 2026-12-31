#pragma once

#include <Glassier/Types.h>

#include <filesystem>
#include <string>
#include <string_view>

namespace Glassier::App {

// A photograph of Appearance settings' own, read in its catalog: "apple-park", "architecture", "pond" (HEIF files in Display P3, which the
// platform's decoder reads) or "rainbow". Its longest side is at most `maxPixelSize` (0: as it is; the rainbow always is). Empty, and *error set,
// when it cannot be read.
Image AppearancePhoto(const std::filesystem::path& assets, std::string_view name, int maxPixelSize, std::string* error);

} // namespace Glassier::App
