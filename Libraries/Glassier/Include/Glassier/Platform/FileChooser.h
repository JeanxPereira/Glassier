#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

// The platform's dialog that lets a person choose files: what fileImporter(allowedContentTypes: [.image]) opens on macOS. It blocks the
// calling thread until it closes, so a window runs it on a thread of its own.
namespace Glassier::Platform {

// A kind of file as the dialog names it, and its extensions: no dot, lower case.
struct FileKind {
    std::string name;
    std::vector<std::string> extensions = {};
};

// The file chosen among those with the extensions (no dot, lower case) of the kind `name` says, or any without extensions; none when the dialog was cancelled or could not
// open (then *error says why).
std::optional<std::filesystem::path> ChooseFile(const std::string& name, const std::vector<std::string>& extensions, std::string* error);
// Those chosen of the same files, as many as the person wants; empty when the dialog was cancelled or could not open.
std::vector<std::filesystem::path> ChooseFiles(const std::string& name, const std::vector<std::string>& extensions, std::string* error);
// The image file chosen, none as above.
std::optional<std::filesystem::path> ChooseImageFile(std::string* error);
// The folder chosen, none as above.
std::optional<std::filesystem::path> ChooseFolder(std::string* error);
// Where to write a file, `name` (UTF-8, no folder) offered, as one of the kinds; it asks before a file is replaced, and a name typed without an extension
// gets the first of its kind. None as above.
std::optional<std::filesystem::path> ChooseFileToSave(const std::string& name, const std::vector<FileKind>& kinds, std::string* error);

} // namespace Glassier::Platform
