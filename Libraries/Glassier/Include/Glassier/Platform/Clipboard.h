#pragma once

#include <Glassier/Types.h>

#include <string>

// The system clipboard: its text, UTF-8, and its picture.
namespace Glassier::Platform {

// Empty when the clipboard holds no text or cannot be opened.
std::string ClipboardText();
bool SetClipboardText(const std::string& utf8);

// The picture the clipboard holds, or that of the first file it does, its longest side brought down to `maxPixelSize` (0: as it is). An empty Image without one.
Image ClipboardImage(int maxPixelSize = 0);
bool SetClipboardImage(const Image& image);

} // namespace Glassier::Platform
