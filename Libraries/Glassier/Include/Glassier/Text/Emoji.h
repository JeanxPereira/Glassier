#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <string_view>
#include <vector>

namespace Glassier::Text {

// The emoji of every line shaped with its point size (ShapeOptions::pointSize) from here on come from this font (Asset::EmojiFont): called once,
// before the first text. The file, 192 MB, is mapped and only the pictures drawn are read. False when it is not there or is not Apple's emoji
// font: an emoji is then a letter the system font lacks.
bool UseEmoji(const std::filesystem::path& font);

// A part of a line in one font.
struct FontRun {
    std::size_t from = 0, to = 0;   // bytes
    bool emoji = false;
    bool operator==(const FontRun&) const = default;
};
// The line parted between a font and the emoji font, by what each has a glyph for. An emoji of several characters (a flag, a skin tone, a
// family, a keycap) is never parted. One the font has too is the font's, unless U+FE0F asks for the emoji.
std::vector<FontRun> FontRuns(std::string_view utf8, const std::function<bool(char32_t)>& font, const std::function<bool(char32_t)>& emoji);

} // namespace Glassier::Text
