#pragma once

#include <Glassier/Platform/MappedFile.h>
#include <Glassier/Text/Shaper.h>
#include <Glassier/Types.h>

#include <cstdint>
#include <list>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include <hb.h>

namespace Glassier::Text {

// Apple Color Emoji's face for the system's own text, .AppleColorEmojiUI, read in place. Any thread may use it.
class EmojiFont {
public:
    static std::shared_ptr<const EmojiFont> Load(const std::filesystem::path& path);
    // What UseEmoji set; null without one.
    static std::shared_ptr<const EmojiFont> Current();
    ~EmojiFont();
    EmojiFont(const EmojiFont&) = delete;
    EmojiFont& operator=(const EmojiFont&) = delete;

    bool Has(char32_t character) const;
    // The glyphs of bytes [from, to) of a line, their numbers in units of 1 / `unitsPerPoint` points, after those of `line`.
    void Shape(std::string_view utf8, std::size_t from, std::size_t to, double pointSize, double unitsPerPoint, ShapedLine& line) const;
    // A glyph's picture over `image`, its origin at (x, y) in pixels.
    void Draw(Image& image, std::uint32_t glyph, double pointSize, double scale, double x, double y) const;

private:
    struct Picture { std::span<const std::uint8_t> png; int ppem = 0; bool flipped = false; };
    struct Kept { std::uint32_t glyph = 0; int pixels = 0; Image image; };

    EmojiFont() = default;
    std::span<const std::uint8_t> Table(const char* tag) const;
    std::optional<Picture> Find(std::uint32_t glyph, double pixels) const;
    Point BoxOrigin(std::uint32_t glyph) const;
    double Track(double pointSize) const;

    std::unique_ptr<Platform::MappedFile> file_;
    std::size_t directory_ = 0;
    std::span<const std::uint8_t> sbix_, trak_, loca_, glyf_;
    bool longOffsets_ = false;
    unsigned glyphs_ = 0;
    double unitsPerEm_ = 0.0;
    hb_blob_t* blob_ = nullptr;
    hb_face_t* face_ = nullptr;
    hb_font_t* font_ = nullptr;
    mutable std::mutex mutex_;
    mutable std::list<Kept> kept_;
};

} // namespace Glassier::Text
