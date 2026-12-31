#include "TextRuns.h"

#include "../Platform/Icu.h"
#include "FontFaceImpl.h"

#include <Glassier/Text/Emoji.h>

#include <algorithm>

namespace Glassier::Text {

namespace {

struct Character {
    std::size_t at = 0;   // its first byte
    char32_t code = 0;
};

//@own: the text's characters, as HarfBuzz reads its UTF-8
std::vector<Character> Characters(std::string_view utf8) {
    hb_buffer_t* const buffer = hb_buffer_create();
    hb_buffer_add_utf8(buffer, utf8.data(), static_cast<int>(utf8.size()), 0, static_cast<int>(utf8.size()));
    unsigned count = 0;
    const hb_glyph_info_t* const info = hb_buffer_get_glyph_infos(buffer, &count);
    std::vector<Character> all;
    for (unsigned i = 0; i < count; ++i) all.push_back({info[i].cluster, info[i].codepoint});
    hb_buffer_destroy(buffer);
    return all;
}

//@own: the marks that only say which way text goes or where it breaks: no font is looked for to draw them
bool Unseen(char32_t c) { return (c >= 0x200B && c <= 0x200F) || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x206F) || c == 0xFEFF; }

//@own: the text as ICU takes it; `of`, when asked for, each unit's character and one past the last
std::vector<UChar> Wide(const std::vector<Character>& text, std::vector<std::size_t>* of) {
    std::vector<UChar> wide;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char32_t c = text[i].code;
        const std::size_t before = wide.size();
        if (c >= 0x10000) wide.push_back(static_cast<UChar>(0xD7C0 + (c >> 10))), wide.push_back(static_cast<UChar>(0xDC00 + (c & 0x3FF)));
        else wide.push_back(static_cast<UChar>(c));
        if (of != nullptr) of->insert(of->end(), wide.size() - before, i);
    }
    if (of != nullptr) of->push_back(text.size());
    return wide;
}

struct Stretch {
    std::size_t from = 0, to = 0;   // characters
    bool rightToLeft = false;
};

//@own: the Unicode bidirectional algorithm's runs from left to right, ICU's; the whole text as one when it refuses
std::vector<Stretch> VisualStretches(const std::vector<Character>& text) {
    std::vector<std::size_t> of;
    const std::vector<UChar> wide = Wide(text, &of);
    std::vector<Stretch> runs;
    UErrorCode status = U_ZERO_ERROR;
    UBiDi* const bidi = ubidi_openSized(static_cast<int32_t>(wide.size()), 0, &status);
    ubidi_setPara(bidi, wide.data(), static_cast<int32_t>(wide.size()), UBIDI_DEFAULT_LTR, nullptr, &status);
    const int32_t count = ubidi_countRuns(bidi, &status);
    for (int32_t i = 0; U_SUCCESS(status) && i < count; ++i) {
        int32_t start = 0, length = 0;
        const UBiDiDirection direction = ubidi_getVisualRun(bidi, i, &start, &length);
        runs.push_back({of[static_cast<std::size_t>(start)], of[static_cast<std::size_t>(start + length)], direction == UBIDI_RTL});
    }
    ubidi_close(bidi);
    if (runs.empty()) runs.push_back({0, text.size(), false});
    return runs;
}

} // namespace

//@own: ICU's, of the first strong letter
bool StartsRightToLeft(std::string_view utf8) {
    const std::vector<UChar> wide = Wide(Characters(utf8), nullptr);
    return ubidi_getBaseDirection(wide.data(), static_cast<int32_t>(wide.size())) == UBIDI_RTL;
}

//@own: the line cut where its font, its script or its direction changes
std::vector<TextRun> TextRuns(const FontFace& face, FontCascade* cascade, const EmojiFont* emoji, std::string_view utf8, double weight, double pointSize) {
    const std::vector<Character> text = Characters(utf8);
    hb_unicode_funcs_t* const unicode = hb_unicode_funcs_get_default();
    std::vector<bool> pictures(text.size());
    if (emoji != nullptr) {
        const auto ours = [&](char32_t c) {
            hb_codepoint_t glyph = 0;
            return hb_font_get_nominal_glyph(face.Handle().hbFont, c, &glyph) != 0;
        };
        for (std::size_t i = 0; const FontRun& run : FontRuns(utf8, ours, [&](char32_t c) { return emoji->Has(c); }))
            for (; i < text.size() && text[i].at < run.to; ++i) pictures[i] = run.emoji;
    }
    // What each is drawn with. A mark, and what joins letters, stays with the letter before it when its font has it.
    std::vector<FontCascade::Found> fonts(text.size());
    std::vector<hb_script_t> scripts(text.size());
    hb_script_t last = HB_SCRIPT_LATIN;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (pictures[i]) continue;
        const char32_t c = text[i].code;
        const auto has = [&](const FontFace& one) {
            hb_codepoint_t glyph = 0;
            return hb_font_get_nominal_glyph(one.Handle().hbFont, c, &glyph) != 0;
        };
        const hb_unicode_general_category_t kind = hb_unicode_general_category(unicode, c);
        const bool follows = kind == HB_UNICODE_GENERAL_CATEGORY_NON_SPACING_MARK || kind == HB_UNICODE_GENERAL_CATEGORY_SPACING_MARK || kind == HB_UNICODE_GENERAL_CATEGORY_ENCLOSING_MARK || c == 0x200C || c == 0x200D;
        if (follows && i > 0 && fonts[i - 1].face && has(*fonts[i - 1].face)) fonts[i] = fonts[i - 1];
        else if (cascade != nullptr && !Unseen(c) && !has(face)) fonts[i] = cascade->For(c, weight, pointSize);
        const hb_script_t script = hb_unicode_script(unicode, c);
        if (script != HB_SCRIPT_COMMON && script != HB_SCRIPT_INHERITED && script != HB_SCRIPT_UNKNOWN) last = script;
        // The line's own font is shaped as Latin throughout, as a line without other fonts is, but for what is written from right to left.
        scripts[i] = fonts[i].face || hb_script_get_horizontal_direction(last) == HB_DIRECTION_RTL ? last : HB_SCRIPT_LATIN;
    }
    std::vector<TextRun> runs;
    for (const Stretch& stretch : VisualStretches(text)) {
        const std::size_t first = runs.size();
        for (std::size_t i = stretch.from; i < stretch.to;) {
            std::size_t end = i + 1;
            while (end < stretch.to && pictures[end] == pictures[i] && fonts[end].face == fonts[i].face && scripts[end] == scripts[i]) ++end;
            runs.push_back({text[i].at, end < text.size() ? text[end].at : utf8.size(), stretch.rightToLeft, pictures[i], scripts[i], fonts[i]});
            i = end;
        }
        if (stretch.rightToLeft) std::reverse(runs.begin() + static_cast<std::ptrdiff_t>(first), runs.end());
    }
    return runs;
}

} // namespace Glassier::Text
