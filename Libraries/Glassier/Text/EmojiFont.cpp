#include "EmojiFont.h"

#include "Material/ImageOps.h"
#include <Glassier/Platform/ImageIo.h>
#include <Glassier/Text/Emoji.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include <hb-ot.h>

namespace Glassier::Text {

namespace {

using Bytes = std::span<const std::uint8_t>;

constexpr const char* kFace = ".AppleColorEmojiUI";
constexpr std::size_t kKept = 256;

//@own: a big-endian number of the font, 0 past the table's end
std::uint32_t Read16(Bytes bytes, std::size_t at) { return at + 2 <= bytes.size() ? static_cast<std::uint32_t>(bytes[at] << 8 | bytes[at + 1]) : 0; }
//@own: the same of four bytes
std::uint32_t Read32(Bytes bytes, std::size_t at) { return Read16(bytes, at) << 16 | Read16(bytes, at + 2); }
//@own: the same with a sign
int ReadSigned16(Bytes bytes, std::size_t at) { return static_cast<std::int16_t>(Read16(bytes, at)); }
//@own: a part of a table, empty when it is not all there
Bytes Part(Bytes bytes, std::size_t at, std::size_t size) { return at <= bytes.size() && size <= bytes.size() - at ? bytes.subspan(at, size) : Bytes{}; }

//@re D CoreText TFont::GetEffectiveSize
double EffectiveSize(double pointSize) {
    const double more = pointSize <= 16.0 ? pointSize * 0.25 : pointSize < 24.0 ? (24.0 - pointSize) * 0.5 : 0.0;
    return more == 0.0 ? pointSize + 0.0001 : pointSize + more;
}

// What UseEmoji set, and its lock.
struct Chosen { std::mutex mutex; std::shared_ptr<const EmojiFont> font; };
//@own: made at its first use
Chosen& TheChosen() {
    static Chosen chosen;
    return chosen;
}

} // namespace

//@own: the font every line's emoji come from (see Emoji.h)
bool UseEmoji(const std::filesystem::path& font) {
    std::shared_ptr<const EmojiFont> loaded = EmojiFont::Load(font);
    const bool found = loaded != nullptr;
    Chosen& chosen = TheChosen();
    const std::lock_guard<std::mutex> lock(chosen.mutex);
    chosen.font = std::move(loaded);
    return found;
}

//@own: what UseEmoji set
std::shared_ptr<const EmojiFont> EmojiFont::Current() {
    Chosen& chosen = TheChosen();
    const std::lock_guard<std::mutex> lock(chosen.mutex);
    return chosen.font;
}

//@own: the system font falls back to the UI face, TDescriptorSource::CopyEmojiFontDescriptor's choice for a system UI descriptor
std::shared_ptr<const EmojiFont> EmojiFont::Load(const std::filesystem::path& path) {
    std::shared_ptr<EmojiFont> made(new EmojiFont());
    made->file_ = Platform::MappedFile::Open(path, nullptr);
    if (!made->file_) return nullptr;
    const Bytes file = made->file_->Bytes();
    made->blob_ = hb_blob_create(reinterpret_cast<const char*>(file.data()), static_cast<unsigned>(file.size()), HB_MEMORY_MODE_READONLY, nullptr, nullptr);
    for (unsigned i = 0; i < hb_face_count(made->blob_) && made->face_ == nullptr; ++i) {
        hb_face_t* const face = hb_face_create(made->blob_, i);
        char name[64] = {};
        unsigned length = sizeof(name);
        hb_ot_name_get_utf8(face, HB_OT_NAME_ID_POSTSCRIPT_NAME, HB_LANGUAGE_INVALID, &length, name);
        if (std::strcmp(name, kFace) == 0) made->face_ = face, made->directory_ = Read32(file, 12 + 4 * std::size_t{i});
        else hb_face_destroy(face);
    }
    if (made->face_ == nullptr) return nullptr;
    made->font_ = hb_font_create(made->face_);
    made->unitsPerEm_ = hb_face_get_upem(made->face_), made->glyphs_ = hb_face_get_glyph_count(made->face_);
    hb_font_set_scale(made->font_, static_cast<int>(made->unitsPerEm_), static_cast<int>(made->unitsPerEm_));
    hb_font_make_immutable(made->font_);
    made->sbix_ = made->Table("sbix"), made->trak_ = made->Table("trak"), made->loca_ = made->Table("loca"), made->glyf_ = made->Table("glyf");
    made->longOffsets_ = Read16(made->Table("head"), 50) != 0;
    if (made->sbix_.empty() || made->unitsPerEm_ <= 0.0) return nullptr;
    return made;
}

//@own: releases HarfBuzz's handles; the file is unmapped after them
EmojiFont::~EmojiFont() {
    if (font_ != nullptr) hb_font_destroy(font_);
    if (face_ != nullptr) hb_face_destroy(face_);
    if (blob_ != nullptr) hb_blob_destroy(blob_);
}

//@own: a table where the file has it
Bytes EmojiFont::Table(const char* tag) const {
    const Bytes file = file_->Bytes();
    for (std::size_t i = 0, count = Read16(file, directory_ + 4); i < count; ++i) {
        const std::size_t record = directory_ + 12 + 16 * i;
        if (record + 16 <= file.size() && std::memcmp(file.data() + record, tag, 4) == 0) return Part(file, Read32(file, record + 8), Read32(file, record + 12));
    }
    return {};
}

//@own: whether the cmap has a character
bool EmojiFont::Has(char32_t character) const {
    hb_codepoint_t glyph = 0;
    return hb_font_get_nominal_glyph(font_, character, &glyph) != 0;
}

// The track of value 0, between the two sizes around, in whole units.
//@re D CoreText TAATTrakTable::UnscaledTrackAmountForSize
double EmojiFont::Track(double pointSize) const {
    const std::size_t data = Read16(trak_, 6);
    if (data == 0) return 0.0;
    const std::size_t tracks = Read16(trak_, data), count = Read16(trak_, data + 2), sizes = Read32(trak_, data + 4);
    for (std::size_t i = 0; i < tracks; ++i) {
        const std::size_t track = data + 8 + 8 * i;
        if (Read32(trak_, track) != 0 || count == 0) continue;
        const std::size_t values = Read16(trak_, track + 6);
        const auto size = [&](std::size_t k) { return static_cast<std::int32_t>(Read32(trak_, sizes + 4 * k)) / 65536.0; };
        const auto value = [&](std::size_t k) { return static_cast<double>(ReadSigned16(trak_, values + 2 * k)); };
        if (pointSize <= size(0)) return value(0);
        for (std::size_t k = 1; k < count; ++k)
            if (pointSize <= size(k)) return std::trunc(std::lerp(value(k - 1), value(k), (pointSize - size(k - 1)) / (size(k) - size(k - 1))));
        return value(count - 1);
    }
    return 0.0;
}

// The advances at the effective size with the font's own track, in whole points.
//@re D CoreText TFont::GetAdvancesForGlyphs
void EmojiFont::Shape(std::string_view utf8, std::size_t from, std::size_t to, double pointSize, double unitsPerPoint, ShapedLine& line) const {
    hb_buffer_t* const buffer = hb_buffer_create();
    hb_buffer_add_utf8(buffer, utf8.data(), static_cast<int>(utf8.size()), static_cast<unsigned>(from), static_cast<int>(to - from));
    hb_buffer_set_direction(buffer, HB_DIRECTION_LTR);
    hb_buffer_set_script(buffer, HB_SCRIPT_COMMON);
    hb_buffer_set_language(buffer, hb_language_from_string("en", -1));
    hb_shape(font_, buffer, nullptr, 0);
    unsigned count = 0;
    const hb_glyph_info_t* const info = hb_buffer_get_glyph_infos(buffer, &count);
    const hb_glyph_position_t* const position = hb_buffer_get_glyph_positions(buffer, &count);
    const double perUnit = EffectiveSize(pointSize) / unitsPerEm_, track = Track(pointSize);
    for (unsigned i = 0; i < count; ++i) {
        ShapedGlyph glyph;
        glyph.glyphId = info[i].codepoint, glyph.cluster = info[i].cluster, glyph.emoji = true;
        if (position[i].x_advance != 0) glyph.advance = std::round(perUnit * (position[i].x_advance + track)) * unitsPerPoint;
        glyph.xOffset = position[i].x_offset * perUnit * unitsPerPoint, glyph.yOffset = position[i].y_offset * perUnit * unitsPerPoint;
        line.glyphs.push_back(glyph);
    }
    hb_buffer_destroy(buffer);
}

// The first of the font's sizes that is not under the one asked, else its last.
//@re D CoreText TFont::FindColorBitmapForGlyph
std::optional<EmojiFont::Picture> EmojiFont::Find(std::uint32_t glyph, double pixels) const {
    if (glyph >= glyphs_) return std::nullopt;
    std::optional<Picture> found;
    for (std::size_t i = 0, count = Read32(sbix_, 4); i < count; ++i) {
        const std::size_t strike = Read32(sbix_, 8 + 4 * i);
        const auto record = [&](std::uint32_t of) {
            const std::size_t begin = Read32(sbix_, strike + 4 + 4 * std::size_t{of}), end = Read32(sbix_, strike + 8 + 4 * std::size_t{of});
            return end > begin + 8 ? Part(sbix_, strike + begin, end - begin) : Bytes{};
        };
        Bytes picture = record(glyph);
        bool flipped = false;
        // 'dupe' is another glyph's picture, 'flip' the same from right to left.
        if (picture.size() >= 10 && (std::memcmp(picture.data() + 4, "dupe", 4) == 0 || std::memcmp(picture.data() + 4, "flip", 4) == 0)) {
            flipped = picture[4] == 'f';
            const std::uint32_t other = Read16(picture, 8);
            picture = other < glyphs_ ? record(other) : Bytes{};
        }
        if (picture.empty() || std::memcmp(picture.data() + 4, "png ", 4) != 0) continue;
        found = Picture{picture.subspan(8), static_cast<int>(Read16(sbix_, strike)), flipped};
        if (found->ppem >= pixels) break;
    }
    return found;
}

//@own: the lower left corner of a glyph's box in glyf, in units; a glyph without one is at its origin
Point EmojiFont::BoxOrigin(std::uint32_t glyph) const {
    const std::size_t at = longOffsets_ ? Read32(loca_, 4 * std::size_t{glyph}) : 2 * std::size_t{Read16(loca_, 2 * std::size_t{glyph})};
    const std::size_t end = longOffsets_ ? Read32(loca_, 4 * std::size_t{glyph} + 4) : 2 * std::size_t{Read16(loca_, 2 * std::size_t{glyph} + 2)};
    if (end <= at) return {};
    return {static_cast<double>(ReadSigned16(glyf_, at + 2)), static_cast<double>(ReadSigned16(glyf_, at + 4))};
}

// Below the baseline by an eighth of the size and half of what the size gained, in whole pixels; the text's colour does not count.
//@re D CoreText CTFontDrawGlyphsWithAdvancesInternal
void EmojiFont::Draw(Image& image, std::uint32_t glyph, double pointSize, double scale, double x, double y) const {
    const double size = EffectiveSize(pointSize), perUnit = size / unitsPerEm_, asked = std::round(scale * size);
    const std::optional<Picture> picture = Find(glyph, asked);
    if (!picture || asked < 1.0) return;
    const Point box = BoxOrigin(glyph);
    const double left = x + scale * perUnit * (0.4 * Track(pointSize) + box.x);
    const double bottom = y - scale * (perUnit * box.y - 0.125 * pointSize - 0.5 * (size - pointSize));
    const std::lock_guard<std::mutex> lock(mutex_);
    auto kept = std::ranges::find_if(kept_, [&](const Kept& one) { return one.glyph == glyph && one.pixels == static_cast<int>(asked); });
    if (kept == kept_.end()) {
        Image drawn = LoadImageBytes(picture->png, 0, nullptr);
        if (drawn.width == 0) return;
        if (picture->flipped)
            for (int row = 0; row < drawn.height; ++row)
                for (int a = 0, b = drawn.width - 1; a < b; ++a, --b) std::swap_ranges(drawn.Pixel(a, row), drawn.Pixel(a, row) + 4, drawn.Pixel(b, row));
        if (picture->ppem != static_cast<int>(asked)) drawn = ResizeBilinear(drawn, asked / picture->ppem);
        kept_.push_front({glyph, static_cast<int>(asked), std::move(drawn)});
        if (kept_.size() > kKept) kept_.pop_back();
    } else kept_.splice(kept_.begin(), kept_, kept);
    const Image& drawn = kept_.front().image;
    CompositeOver(image, drawn, static_cast<int>(std::lround(left)), static_cast<int>(std::lround(bottom)) - drawn.height);
}

} // namespace Glassier::Text
