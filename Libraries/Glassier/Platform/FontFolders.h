#pragma once

#include <filesystem>
#include <vector>

namespace Glassier::Platform {

// Where the system keeps the fonts of every person and those of this one.
std::vector<std::filesystem::path> FontFolders();

} // namespace Glassier::Platform
