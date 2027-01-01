#pragma once

#include <Glassier/Types.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

// The system clipboard: its text, UTF-8, its picture and its files.
namespace Glassier::Platform {

// Empty when the clipboard holds no text or cannot be opened.
std::string ClipboardText();
bool SetClipboardText(const std::string& utf8);

// The picture the clipboard holds, or that of the first file it does, its longest side brought down to `maxPixelSize` (0: as it is). An empty Image without one.
Image ClipboardImage(int maxPixelSize = 0);
bool SetClipboardImage(const Image& image);
// Whether ClipboardImage would have a picture that is not a file's, which is not read to know it.
bool ClipboardHasImage();

// The files the clipboard holds, as a file manager copies them.
std::vector<std::filesystem::path> ClipboardFiles();

// Another number each time the clipboard holds something else, whoever put it there: with it a program knows whether what it copied last is still the newest.
std::uint64_t ClipboardChanges();

} // namespace Glassier::Platform
