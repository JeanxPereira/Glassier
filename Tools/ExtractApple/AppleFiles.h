#pragma once

#include <span>
#include <string>

// Apple's files copied from a system's root (a mounted disk, or a folder that holds its files at their paths) to the same paths under an assets root.
namespace AppleFiles {

// Each of `paths`, a folder with everything in it; 0 on success, 2 when one is missing or cannot be copied.
int Copy(std::span<const char* const> paths, const std::string& root, const std::string& out);
// The language folders (<language>.lproj) of each of `folders`; 0 on success, 2 when a folder has none or one cannot be copied.
int CopyLanguages(std::span<const char* const> folders, const std::string& root, const std::string& out);

} // namespace AppleFiles
