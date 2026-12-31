#include <Glassier/Components/Paragraph.h>

#include "../../Platform/Icu.h"
#include "../../Text/Utf8.h"

#include <algorithm>
#include <optional>

namespace Glassier::Components {

//@own: no Apple counterpart in this layer: greedy line breaking at spaces over a LabelMeasure (SwiftUI's Text is typeset by CoreText, not read)
ParagraphLayout LayoutParagraph(const LabelMeasure& measure, const std::string& utf8, double pointSize, double scale, double width,
                                std::vector<std::string>& seams) {
    ParagraphLayout layout;
    if (utf8.empty()) return layout;
    seams.emplace_back("ParagraphBreaking: lines are broken at spaces by measured width, not by CoreText's typesetter");
    std::vector<std::string> words;
    std::size_t start = 0;
    while (start < utf8.size()) {
        const std::size_t space = utf8.find(' ', start);
        if (space == std::string::npos) {
            words.push_back(utf8.substr(start));
            break;
        }
        if (space > start) words.push_back(utf8.substr(start, space - start));
        start = space + 1;
    }
    std::string line;
    const auto flush = [&] {
        if (line.empty()) return;
        const Size size = measure.Measure(line, pointSize, scale, seams);
        layout.lines.push_back({line, size});
        layout.size.width = std::max(layout.size.width, size.width);
        layout.lineHeight = std::max(layout.lineHeight, size.height);
        line.clear();
    };
    for (const std::string& word : words) {
        if (line.empty()) {
            line = word;
            continue;
        }
        const std::string joined = line + " " + word;
        if (measure.Measure(joined, pointSize, scale, seams).width <= width) {
            line = joined;
        } else {
            flush();
            line = word;
        }
    }
    flush();
    layout.size.height = layout.lineHeight * static_cast<double>(layout.lines.size());
    return layout;
}

namespace {

// What CTLineCreateTruncatedLine allows past the width (GetTable's default).
//@re D CoreText __ZN10TTruncator16TruncateEndCharsEldR5TLinePh
constexpr double kTolerance = 0.0002;

//@own: whether a byte begins a character of UTF-8
bool Begins(const std::string& text, std::size_t at) { return at >= text.size() || (static_cast<unsigned char>(text[at]) & 0xC0) != 0x80; }

// The characters that fit in the width less the token's, then without the white space they end in, then the token.
//@re D CoreText __ZN10TTruncator16TruncateEndCharsEldR5TLinePh
std::string CutAtEnd(const std::string& text, const std::vector<double>& offsets, std::size_t from, double room) {
    std::size_t end = from;
    for (std::size_t i = from + 1; i <= text.size(); ++i)
        if (Begins(text, i) && offsets[i] - offsets[from] <= room + kTolerance) end = i;
    while (end > from && text[end - 1] == ' ') --end;
    return text.substr(from, end - from) + "\xE2\x80\xA6";
}

//@own: whether a character's script is written without spaces, or breaks inside its words
bool BreaksWithoutSpaces(char32_t c) {
    return (c >= 0x0E00 && c < 0x0F00) || (c >= 0x1000 && c < 0x10A0) || (c >= 0x1780 && c < 0x1800) || (c >= 0x2E80 && c < 0xA000) || (c >= 0xAC00 && c < 0xD7B0) || (c >= 0xF900 && c < 0xFB00) || (c >= 0xFF00 && c < 0xFFF0) || c >= 0x20000;
}

//@own: the way a text goes by its first letter that has one; nullopt when nothing in it goes from right to left
std::optional<bool> Direction(const std::string& utf8) {
    bool any = false;
    std::vector<UChar> wide;
    for (std::size_t i = 0; i < utf8.size();) {
        const char32_t c = Text::NextCharacter(utf8, i);
        const UCharDirection way = u_charDirection(static_cast<UChar32>(c));
        any = any || way == U_RIGHT_TO_LEFT || way == U_RIGHT_TO_LEFT_ARABIC;
        if (c >= 0x10000) wide.push_back(static_cast<UChar>(0xD7C0 + (c >> 10))), wide.push_back(static_cast<UChar>(0xDC00 + (c & 0x3FF)));
        else wide.push_back(static_cast<UChar>(c));
    }
    if (!any) return std::nullopt;
    UErrorCode status = U_ZERO_ERROR;
    UBiDi* const bidi = ubidi_openSized(static_cast<int32_t>(wide.size()), 0, &status);
    ubidi_setPara(bidi, wide.data(), static_cast<int32_t>(wide.size()), UBIDI_DEFAULT_LTR, nullptr, &status);
    const bool rightToLeft = U_SUCCESS(status) && (ubidi_getParaLevel(bidi) & 1) != 0;
    ubidi_close(bidi);
    return rightToLeft;
}

//@own: a syllable of Korean
bool Hangul(char32_t c) { return c >= 0xAC00 && c < 0xD7B0; }

} // namespace

//@own: spaces, and ICU's line boundaries where they are not enough
std::vector<std::size_t> LineBreaks(const std::string& utf8) {
    std::vector<std::size_t> breaks;
    std::vector<UChar> wide;
    std::vector<std::size_t> bytes;   // of each unit
    std::vector<char32_t> codes;      // of each unit's character
    bool needed = false;
    for (std::size_t i = 0; i < utf8.size();) {
        const std::size_t begins = i;
        const char32_t c = Text::NextCharacter(utf8, i);
        if (c == ' ') breaks.push_back(begins);
        needed = needed || BreaksWithoutSpaces(c);
        const bool pair = c >= 0x10000;
        for (int k = 0; k < (pair ? 2 : 1); ++k) bytes.push_back(begins), codes.push_back(c), wide.push_back(static_cast<UChar>(!pair ? c : k == 0 ? 0xD7C0 + (c >> 10) : 0xDC00 + (c & 0x3FF)));
    }
    if (!needed) return breaks;
    UErrorCode status = U_ZERO_ERROR;
    UBreakIterator* const lines = ubrk_open(UBRK_LINE, "", wide.data(), static_cast<int32_t>(wide.size()), &status);
    if (U_FAILURE(status)) return breaks;
    for (int32_t at = ubrk_next(lines); at != UBRK_DONE; at = ubrk_next(lines)) {
        const auto i = static_cast<std::size_t>(at);
        // The space before it says so already.
        if (i >= wide.size() || codes[i - 1] == ' ' || (Hangul(codes[i - 1]) && Hangul(codes[i]))) continue;
        breaks.push_back(bytes[i]);
    }
    ubrk_close(lines);
    std::ranges::sort(breaks);
    return breaks;
}

//@own: the regular's or the semibold's lines
std::vector<std::string> LimitedLines(const LabelMeasure& measure, const std::string& utf8, double pointSize, bool semibold, double scale, double width, std::size_t limit) {
    return LimitedLines(measure, utf8, pointSize, semibold ? TextWeight::Semibold : TextWeight::Regular, scale, width, limit);
}

//@own: the lines of a weight alone
std::vector<std::string> LimitedLines(const LabelMeasure& measure, const std::string& utf8, double pointSize, TextWeight weight, double scale, double width, std::size_t limit) {
    return LimitedLines(measure, utf8, pointSize, Text::TextFace{.weight = weight}, scale, width, limit);
}

namespace {

// A paragraph's lines after those there are; `more` is whether another paragraph follows, which a last line is cut for.
//@own: greedy line breaking over the line's carets, the last line by CutAtEnd
void AppendLines(const LabelMeasure& measure, const std::string& utf8, double pointSize, const Text::TextFace& face, double scale, double width, std::size_t limit, bool more, std::vector<std::string>& lines) {
    const auto offsetsOf = [&](const std::string& text) { return measure.Offsets(text, pointSize, face, scale); };
    const std::vector<double> offsets = offsetsOf(utf8);
    const std::vector<std::size_t> breaks = LineBreaks(utf8);
    std::size_t from = 0;
    while (from < utf8.size() && utf8[from] == ' ') ++from;
    while (from < utf8.size()) {
        const bool last = limit != 0 && lines.size() + 1 == limit;
        if (offsets.back() - offsets[from] <= width + kTolerance && !(last && more)) {
            lines.push_back(utf8.substr(from));
            break;
        }
        if (last) {
            lines.push_back(CutAtEnd(utf8, offsets, from, width - offsetsOf("\xE2\x80\xA6").back()));
            break;
        }
        // The last break whose line fits, else as many characters as do, one at the least.
        std::size_t end = from, whole = from;
        for (std::size_t i = from + 1; i <= utf8.size(); ++i) {
            if (!Begins(utf8, i)) continue;
            const bool fits = offsets[i] - offsets[from] <= width + kTolerance;
            if (fits || end == from) end = i;
            if (fits && std::ranges::binary_search(breaks, i)) whole = i;
            if (!fits) break;
        }
        const std::size_t to = whole > from ? whole : end;
        lines.push_back(utf8.substr(from, to - from));
        for (from = to; from < utf8.size() && utf8[from] == ' ';) ++from;
    }
}

} // namespace

//@own: each paragraph's lines, up to the limit; a new line at the text's end begins none
std::vector<std::string> LimitedLines(const LabelMeasure& measure, const std::string& utf8, double pointSize, const Text::TextFace& face, double scale, double width, std::size_t limit) {
    std::vector<std::string> lines;
    const std::size_t size = utf8.ends_with('\n') ? utf8.size() - 1 : utf8.size();
    const bool several = utf8.find('\n') < size;
    for (std::size_t from = 0; from <= size && (limit == 0 || lines.size() < limit);) {
        const std::size_t to = std::min(utf8.find('\n', from), size), before = lines.size();
        AppendLines(measure, utf8.substr(from, to - from), pointSize, face, scale, width, limit, to < size, lines);
        if (several && lines.size() == before) lines.emplace_back();
        from = to + 1;
    }
    // A line drawn by itself goes the paragraph's way: a mark that is not seen says so where its own letters would not.
    if (const std::optional<bool> way = lines.size() > 1 ? Direction(utf8) : std::nullopt)
        for (std::string& line : lines)
            if (Direction(line).value_or(false) != *way) line.insert(0, *way ? "\u200F" : "\u200E");
    return lines;
}

} // namespace Glassier::Components
